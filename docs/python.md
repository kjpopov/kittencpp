# Read Markdown from Python

The `kittencpp` package uses Python 3.10+ and the standard library. Speech runs in [libkitten_c](c-api.md) 1.1 or later with ABI 1. The Python package currently ships separately from the native library, its dependencies and the model.

## Try a local build

From a trusted checkout, follow the [build prerequisites](build.md#prerequisites), then run:

```sh
./check.sh release
uv venv --python 3.12 build-check/venv
uv pip install --python build-check/venv/bin/python ./python
```

Run this example with `build-check/venv/bin/python` from the same repository root. In an application, load your verified library from an absolute, trusted installation path. Keep paths under application control. The bindings accept an already loaded `ctypes.CDLL` and never search for libraries or download assets.

```python
import ctypes
import sys
from pathlib import Path

from kittencpp import Engine

build = Path('build-check').resolve(strict=True)
name = 'libkitten_c.1.dylib' if sys.platform == 'darwin' else 'libkitten_c.so.1'
lib = ctypes.CDLL(str((build / 'release' / name).resolve(strict=True)))
text = '🍏 Café. Pay **$12.50** now.'
with Engine(build / 'model', library=lib) as engine:
    print(engine.voices)
    recording = engine.speak(text, 'eleanor')
    print(len(recording.samples) / engine.sample_rate, 'seconds')
    for word in recording.words:
        print(word.text, word.begin_byte, word.end_byte, word.source)
```

For [verified offline discovery](build.md#offline-model-discovery), use `Engine("@mini", library=lib)` for the account cache or `Engine(f"@mini:{build.resolve()}/model", library=lib)` for a specific bundle. The native engine performs the checks. Explicit paths support your own trusted assets.

Each `Speech` owns a read-only `memoryview` of mono float32 samples in native byte order (24 kHz) and a tuple of `Word` objects. Both remain valid after the callback returns or the engine closes. `begin_byte` and `end_byte` index the original **UTF-8 bytes**. Use `text.encode()[word.begin_byte:word.end_byte].decode()` to recover the source. All ranges exclude their end.

## Stream from a selection

Continue with the same `build`, `lib` and `text`. A click inside the price resumes at the whole amount with the English grammar. Pass the entire document so earlier Markdown and pronunciation cues stay available.

```python
from kittencpp import Request

def receive(chunk):
    # Queue chunk.samples for playback here. Use the playback clock for highlighting.
    for word in chunk.words:
        start = chunk.sample_offset + word.begin_sample
        end = chunk.sample_offset + word.end_sample
        print(word.text, start, end)

stop = Request()
with Engine(build / 'model', library=lib) as engine:
    engine.stream(text, 'eleanor', receive, request=stop, profile='interactive',
                  resume_byte=text.encode().index(b'50'), boundary='word')
```

- `stream` calls `receive` synchronously on the calling thread. Word sample positions are local to the chunk. Each new stream starts its playback timeline at zero. A selection at the document end produces no callbacks.
- Choose `boundary='word'` (default), `'sentence'` or `'paragraph'`, and `profile='adaptive'` (default), `'interactive'` or `'narration'`. Both `speak` and `stream` take `speed=1.0` (0.5–2.0) and up to 1 MiB of nonempty UTF-8 text without NULs.
- For a UI, run `stream` on a worker. Call `stop.cancel()` from a controller thread or the callback. Callback return values are ignored. Each request is single-use; repeated stops are safe. Cancellation can race normal completion. An observed stop raises `Cancelled`.
- To seek, cancel the old request, wake any callback waiting on a full queue, drop old playback data and wait for the worker to finish. Start another stream with a fresh request. The wrapper releases native request and recording handles automatically.
- Reuse an engine serially. `close()` is idempotent; concurrent calls, reentry, closing a busy engine or synthesis after closing raise `RuntimeError`. Prefer a `with` block and join workers before leaving it.
- Invalid values raise `ValueError`, native allocation failures raise `MemoryError`, and library compatibility, model and synthesis failures raise `KittenError`. Catch `Cancelled` before its parent `KittenError`. Callback exceptions stop delivery and propagate back to the caller. A failed stream may already have delivered audio.

Run `ctest --test-dir build-check/release -R python_api --output-on-failure` to test the bindings when CMake found Python 3.10+. The release and coverage builds use the real shared library. The sanitizer build exercises the same ABI through native C tests because the host Python interpreter lacks the sanitizer runtime.
