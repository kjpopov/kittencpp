"""Private ctypes declarations for include/kitten.h, ABI 1, library 1.1+."""

import ctypes as c


class WordView(c.Structure):
    _fields_ = [
        ("begin_byte", c.c_size_t),
        ("end_byte", c.c_size_t),
        ("begin_sample", c.c_size_t),
        ("end_sample", c.c_size_t),
        ("text", c.c_char_p),
        ("source", c.c_char_p),
    ]


class Options(c.Structure):
    _fields_ = [("resume_byte", c.c_size_t), ("boundary", c.c_int32), ("profile", c.c_int32)]


Handle = c.c_void_p
Size = c.c_size_t
Status = c.c_int32
String = c.c_char_p
Receive = c.CFUNCTYPE(c.c_int32, Handle, Size, c.c_void_p)


class KittenError(RuntimeError):
    """Native library, model or synthesis error."""


class Cancelled(KittenError):
    """Synthesis observed a stop request."""


class API:
    def __init__(self, library: c.CDLL, *, hour_style: str):
        if not isinstance(library, c.CDLL) or isinstance(library, c.PyDLL):
            raise TypeError("Pass a trusted ctypes.CDLL for libkitten_c")

        def bind(name, result, *args):
            # Indexing returns a private function object. Leave the caller's CDLL untouched.
            try:
                fn = library["kitten_" + name]
            except AttributeError as exc:
                if name == "engine_create_with_hour_style":
                    raise KittenError("AM/PM hour style requires libkitten_c 1.2 or later") from exc
                raise KittenError("Requires libkitten_c 1.1 or later with ABI 1") from exc
            fn.argtypes, fn.restype = args, result
            return fn

        if bind("abi_version", c.c_uint32)() != 1:
            raise KittenError("Expected libkitten_c ABI 1")
        self.sample_rate = bind("sample_rate", c.c_uint32)()
        self.message = bind("status_message", String, Status)
        if hour_style == "am-pm":
            create = bind(
                "engine_create_with_hour_style", Status, String, c.c_int32, c.POINTER(Handle)
            )
            self.create = lambda path, out: create(path, 1, out)  # KITTEN_HOUR_AM_PM
        elif hour_style == "hundreds":
            self.create = bind("engine_create", Status, String, c.POINTER(Handle))
        else:
            raise ValueError("hour_style must be 'hundreds' or 'am-pm'")
        self.destroy = bind("engine_destroy", None, Handle)
        self.voice_count = bind("engine_voice_count", Size, Handle)
        self.voice_name = bind("engine_voice_name", String, Handle, Size)
        self.request_create = bind("request_create", Status, c.POINTER(Handle))
        self.cancel = bind("request_cancel", None, Handle)
        self.request_destroy = bind("request_destroy", None, Handle)
        self.speak = bind(
            "engine_speak", Status, Handle, String, Size, String, c.c_float, c.POINTER(Handle)
        )
        self.stream = bind(
            "engine_stream",
            Status,
            Handle,
            Handle,
            String,
            Size,
            String,
            c.c_float,
            c.POINTER(Options),
            Receive,
            c.c_void_p,
        )
        self.release = bind("speech_destroy", None, Handle)
        self.samples = bind("speech_samples", c.c_void_p, Handle, c.POINTER(Size))
        self.word_count = bind("speech_word_count", Size, Handle)
        self.word = bind("speech_word", Status, Handle, Size, c.POINTER(WordView))

    def check(self, status: int) -> None:
        if status:
            error = {1: ValueError, 4: MemoryError, 5: Cancelled}.get(status, KittenError)
            raise error(self.message(status).decode())
