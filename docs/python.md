# Read Markdown from Python

Use Python 3.10+ with the standard library. The platform wheel includes `libkitten_c` and ONNX Runtime. The [verified Mini model](build.md#offline-model-discovery) stays separate so you can reuse it across virtual environments and upgrades.

## Install a platform wheel

Use a wheel from a trusted build for Apple Silicon (macOS 14+) or Linux x86-64 (glibc 2.39+, such as Ubuntu 24.04). The Linux wheel also bundles OpenSSL libcrypto. For a local build, follow the [prerequisites](build.md#prerequisites) and run `./check.sh wheel` from the repository root. This prepares `build-check/model/` and prints the exact path of the verified wheel.

Each verified build gets a unique directory under `build-check/dist/`. Overlapping `check.sh` runs in the same checkout take turns using the shared build cache. A new build leaves earlier wheels intact, even if it fails. Use the path printed by your successful build and delete old build directories when you no longer need them.

After a successful build, set `wheel` to the printed path, or use the exact path of a trusted wheel you already have. For example, on Apple Silicon:

```sh
# Replace the example build directory with the one in your “Verified wheel” line.
wheel=build-check/dist/build-a1b2c3d4/kittencpp-0.1.1-py3-none-macosx_14_0_arm64.whl
uv venv --python 3.12 build-check/venv
uv pip install --offline --no-deps --python build-check/venv/bin/python "$wheel"
```

The example uses the model prepared by the local build. If you keep the verified Mini bundle elsewhere, replace `build-check/model` with the directory containing `vocab.json` and `share/`, for example `/opt/models/mini-en-v1`.

Run the example with `build-check/venv/bin/python` from the repository root:

```python
from pathlib import Path

from kittencpp import Engine

bundle = Path('build-check/model').resolve(strict=True)
model = f'@mini:{bundle}'
text = '🍏 Café. Pay **$12.50** now.'
with Engine(model) as engine:
    print(engine.voices)
    recording = engine.speak(text, 'eleanor')
    print(len(recording.samples) / engine.sample_rate, 'seconds')
    for word in recording.words:
        print(word.text, word.begin_byte, word.end_byte, word.source)
```

`Engine('@mini')` selects the account cache. Both selectors verify the bundle offline. Explicit directory paths support trusted custom assets. Keep paths under application control.

Each `Speech` owns a read-only `memoryview` of mono float32 samples in native byte order (24 kHz) and a tuple of `Word` objects. Both remain valid after the callback returns or the engine closes. `begin_byte` and `end_byte` index the original **UTF-8 bytes**. Use `text.encode()[word.begin_byte:word.end_byte].decode()` to recover the source. All ranges exclude their end.

## Refresh a Linux installation

System OpenSSL updates leave the wheel’s bundled `libcrypto` unchanged. When a [rebuilt Linux wheel](CONTRIBUTING.md#refresh-bundled-openssl-on-linux) is available, stop the reader and set `wheel` to the exact path of the patched build. Reinstall it in each environment, even if its version is unchanged:

```sh
uv pip install --offline --no-deps --no-cache --reinstall --python build-check/venv/bin/python "$wheel"
```

Restart the reader to load the updated library. You can reuse the model directory.

## Stream from a selection

Continue with the same `model` and `text`. A click inside the price resumes at the whole amount with the English grammar. Pass the entire document so earlier Markdown and pronunciation cues stay available.

```python
from kittencpp import Request

def receive(chunk):
    # Queue chunk.samples for playback here. Use the playback clock for highlighting.
    for word in chunk.words:
        start = chunk.sample_offset + word.begin_sample
        end = chunk.sample_offset + word.end_sample
        print(word.text, start, end)

stop = Request()
with Engine(model) as engine:
    engine.stream(text, 'eleanor', receive, request=stop, profile='interactive',
                  resume_byte=text.encode().index(b'50'), boundary='word')
```

- `stream` calls `receive` synchronously on the calling thread. Word sample positions are local to the chunk. Each new stream starts its playback timeline at zero. A selection at the document end produces no callbacks.
- Choose `boundary='word'` (default), `'sentence'` or `'paragraph'`, and `profile='adaptive'` (default), `'interactive'` or `'narration'`. Both `speak` and `stream` take `speed=1.0` (0.5–2.0) and up to 1 MiB of nonempty UTF-8 text without NULs.
- For a UI, run `stream` on a worker. Call `stop.cancel()` from a controller thread or the callback. Callback return values are ignored. Each request is single-use; repeated stops are safe. Cancellation can race normal completion. An observed stop raises `Cancelled`.
- To seek, cancel the old request, wake any callback waiting on a full queue, drop old playback data and wait for the worker to finish. Start another stream with a fresh request. The wrapper releases native request and recording handles automatically.
- Reuse an engine serially. `close()` is idempotent; concurrent calls, reentry, closing a busy engine or synthesis after closing raise `RuntimeError`. Prefer a `with` block and join workers before leaving it.
- Invalid values raise `ValueError`, native allocation failures raise `MemoryError`, and library compatibility, model and synthesis failures raise `KittenError`. Catch `Cancelled` before its parent `KittenError`. Callback exceptions stop delivery and propagate back to the caller. A failed stream may already have delivered audio.

To read `17:00` as “five p.m.”, use `Engine(model, hour_style='am-pm')` with bindings built from this checkout. The [whole-hour style](usage.md#english-grammar) applies to both `speak` and `stream` and keeps a single highlight for the original time. The default is `'hundreds'`. The AM/PM option requires the English grammar and `libkitten_c` 1.2 or later. The published v0.1.1 wheel predates this option.

## Supply your own library

For a source checkout, `./check.sh release` builds the library and `uv pip install ./python` installs the Python bindings alone. Pass a trusted [libkitten_c](c-api.md) 1.1 or later with ABI 1 by absolute path. `library=` also overrides the platform wheel's bundled library.

```python
import ctypes
import sys
from pathlib import Path

from kittencpp import Engine

build = Path('build-check').resolve(strict=True)
name = 'libkitten_c.1.dylib' if sys.platform == 'darwin' else 'libkitten_c.so.1'
lib = ctypes.CDLL(str((build / 'release' / name).resolve(strict=True)))
with Engine(f'@mini:{build}/model', library=lib) as engine:
    print(engine.voices)
```

Run `ctest --test-dir build-check/release -R python_api --output-on-failure` to test the bindings when CMake found Python 3.10+. The release and coverage builds use the real shared library. The sanitizer build exercises the same ABI through native C tests because the host Python interpreter lacks the sanitizer runtime.
