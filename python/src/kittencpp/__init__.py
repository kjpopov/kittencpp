"""Local speech synthesis with libkitten_c."""

import ctypes as c
import sys
import weakref
from collections.abc import Callable
from contextlib import contextmanager
from dataclasses import dataclass
from os import PathLike, fspath
from pathlib import Path
from threading import Lock

from ._native import API, Cancelled, Handle, KittenError, Options, Receive, Size, WordView

__all__ = ["Cancelled", "Engine", "KittenError", "Request", "Speech", "Word"]


@dataclass(frozen=True, slots=True)
class Word:
    """Original UTF-8 byte range and local sample range, both half-open."""

    begin_byte: int
    end_byte: int
    begin_sample: int
    end_sample: int
    text: str
    source: str


@dataclass(frozen=True, slots=True)
class Speech:
    """Owned mono float32 audio. Add sample_offset to word times for stream positions."""

    samples: memoryview
    words: tuple[Word, ...]
    sample_offset: int


def _copy(api: API, speech: Handle, offset: int) -> Speech:
    count = Size()
    ptr = api.samples(speech, c.byref(count))
    if count.value and not ptr:
        raise KittenError("Missing sample buffer")
    audio = bytes((c.c_float * count.value).from_address(ptr)) if count.value else b""
    words = []
    w = WordView()
    for index in range(api.word_count(speech)):
        api.check(api.word(speech, index, c.byref(w)))
        words.append(
            Word(
                w.begin_byte,
                w.end_byte,
                w.begin_sample,
                w.end_sample,
                w.text.decode(),
                w.source.decode(),
            )
        )
    return Speech(memoryview(audio).cast("f"), tuple(words), offset)


class Request:
    """One stream's stop control. Safe to cancel from a different thread."""

    def __init__(self):
        self._lock = Lock()
        self._used = False
        self._cancelled = False
        self._active = None

    def __copy__(self):
        raise TypeError("Cannot copy a request")

    def cancel(self) -> None:
        with self._lock:
            self._cancelled = True
            if self._active is not None:
                api, handle = self._active
                api.cancel(handle)

    @contextmanager
    def _start(self, api: API):
        # Cancellation holds the same lock until the native call returns. Destroy
        # only after detaching so a late cancel can never touch a freed request.
        handle = Handle()
        try:
            with self._lock:
                if self._used:
                    raise RuntimeError("Request already used")
                self._used = True
                if self._cancelled:
                    raise Cancelled("Speech synthesis cancelled")
                api.check(api.request_create(c.byref(handle)))
                self._active = (api, handle)
            yield handle
        finally:
            if handle:
                with self._lock:
                    self._active = None
                api.request_destroy(handle)


def _encode(value: str) -> bytes:
    if not isinstance(value, str):
        raise TypeError("Expected a string")
    if not value or "\0" in value:
        raise ValueError("Expected a nonempty string without NUL characters")
    return value.encode()


def _inputs(text: str, voice: str, speed: float):
    data = _encode(text)
    if len(data) > 1024 * 1024 or not 0.5 <= speed <= 2:
        raise ValueError("Expected up to 1 MiB of UTF-8 and speed between 0.5 and 2")
    return data, len(data), _encode(voice), speed


def _bundled_library() -> c.CDLL:
    name = "libkitten_c.dylib" if sys.platform == "darwin" else "libkitten_c.so"
    path = Path(__file__).resolve().with_name(name)
    if not path.is_file() or path.is_symlink():
        raise KittenError("Install a kittencpp platform wheel or supply library=ctypes.CDLL(...)")
    try:
        return c.CDLL(str(path))
    except OSError as exc:
        raise KittenError(f"Cannot load bundled {name}: {exc}") from exc


class Engine:
    """Reusable engine for one call at a time. Use as a context manager or call close()."""

    def __init__(
        self,
        model_dir: str | PathLike[str],
        *,
        library: c.CDLL | None = None,
        hour_style: str = "hundreds",
    ):
        api = self._api = API(
            _bundled_library() if library is None else library, hour_style=hour_style
        )
        self._lock = Lock()
        self._handle = Handle()
        self._release = weakref.finalize(self, api.destroy, self._handle)
        # Shutdown can race an active daemon worker. Only finalize unreachable engines.
        self._release.atexit = False
        api.check(api.create(_encode(fspath(model_dir)), c.byref(self._handle)))
        self.sample_rate = api.sample_rate
        self.voices = tuple(
            api.voice_name(self._handle, i).decode() for i in range(api.voice_count(self._handle))
        )

    def __copy__(self):
        raise TypeError("Cannot copy an engine")

    def __enter__(self):
        if not self._release.alive:
            raise RuntimeError("Engine is closed")
        return self

    def __exit__(self, *exc):
        self.close()

    @contextmanager
    def _exclusive(self):
        # Do not block: callbacks could otherwise deadlock against their own engine.
        if not self._lock.acquire(blocking=False):
            raise RuntimeError("Engine is busy")
        try:
            yield
        finally:
            self._lock.release()

    def close(self) -> None:
        """Release the idle engine. Repeated calls are safe."""
        with self._exclusive():
            self._release()

    def speak(self, text: str, voice: str, *, speed: float = 1.0) -> Speech:
        """Return a complete recording with document-wide timings."""
        with self._exclusive():
            if not self._release.alive:
                raise RuntimeError("Engine is closed")
            speech = Handle()
            try:
                self._api.check(
                    self._api.speak(self._handle, *_inputs(text, voice, speed), c.byref(speech))
                )
                return _copy(self._api, speech, 0)
            finally:
                self._api.release(speech)

    def stream(
        self,
        text: str,
        voice: str,
        receive: Callable[[Speech], None],
        *,
        speed: float = 1.0,
        profile: str = "adaptive",
        resume_byte: int = 0,
        boundary: str = "word",
        request: Request | None = None,
    ) -> None:
        """Call receive on this thread for each chunk. Cancelled signals an observed stop."""
        if not callable(receive):
            raise TypeError("Expected a callable")
        inputs = _inputs(text, voice, speed)
        if not isinstance(resume_byte, int) or not 0 <= resume_byte <= len(inputs[0]):
            raise ValueError("Invalid UTF-8 byte offset")
        options = Options(
            resume_byte,
            ("word", "sentence", "paragraph").index(boundary),
            ("adaptive", "interactive", "narration").index(profile),
        )
        stop = Request() if request is None else request
        if not isinstance(stop, Request):
            raise TypeError("Expected a Request")
        failure = None

        @Receive
        def deliver(chunk, offset, _user):
            nonlocal failure
            try:
                receive(_copy(self._api, chunk, offset))
                return 0
            except BaseException as exc:  # noqa: BLE001
                # ctypes would otherwise discard exceptions at the C boundary.
                failure = exc
                return 1

        with self._exclusive():
            if not self._release.alive:
                raise RuntimeError("Engine is closed")
            with stop._start(self._api) as handle:
                status = self._api.stream(
                    self._handle, handle, *inputs, c.byref(options), deliver, None
                )
            if failure is not None:
                raise failure
            self._api.check(status)
