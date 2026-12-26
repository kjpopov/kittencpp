# Use kittencpp from C or another language

The [C11 header](../include/kitten.h) exposes the same native engine as the [C++ API](embedding.md). ABI 1 supports **complete recordings** with the default dictionaries, adaptive chunking and the installed model's optional English G2P. Synthesis blocks until the entire recording is ready. Run it on a worker for interactive apps and budget memory for the whole recording. Streaming and cancellation are [planned](roadmap.md).

## Try a recording

Run `./check.sh release` from the repository root following the [build guide](build.md). Save this as `build-check/hello.c`:

```c
#include <kitten.h>
#include <stdio.h>

int main(void) {
    if (kitten_abi_version() != KITTEN_ABI_VERSION) return 1;
    kitten_engine *engine = NULL;
    kitten_speech *speech = NULL;
    const char text[] = "🍏 Café. Pay **$12.50** now.";
    kitten_status status = kitten_engine_create("build-check/model", &engine);
    if (status == KITTEN_OK) {
        status = kitten_engine_speak(engine, text, sizeof text - 1, "eleanor", 1.0f, &speech);
    }
    kitten_engine_destroy(engine);
    if (status != KITTEN_OK) {
        puts(kitten_status_message(status));
        return 1;
    }
    size_t count;
    const float *samples = kitten_speech_samples(speech, &count);
    if (samples) printf("%.3f seconds\n", (double)count / kitten_sample_rate());
    for (size_t i = 0; i < kitten_speech_word_count(speech); ++i) {
        kitten_word word;
        status = kitten_speech_word(speech, i, &word);
        if (status != KITTEN_OK) break;
        printf("%s: bytes [%zu, %zu), samples [%zu, %zu)\n",
               word.text, word.begin_byte, word.end_byte, word.begin_sample, word.end_sample);
    }
    kitten_speech_destroy(speech);
    return status == KITTEN_OK ? 0 : 1;
}
```

```sh
cc -std=c11 -Iinclude build-check/hello.c -Lbuild-check/release -lkitten_c \
  -Wl,-rpath,"$PWD/build-check/release" -o build-check/hello
./build-check/hello
```

With the English grammar, `$12.50` occupies bytes `[18, 24)` and gets one sample range for the entire amount. See the [C test](../tests/c_api.c) for reuse, error handling and multi-chunk timings.

## Binding contract

- Link the `kitten_c` CMake target or load the trusted library by absolute path: `build-check/release/libkitten_c.1.dylib` on macOS or `build-check/release/libkitten_c.so.1` on Linux. Keep the ONNX Runtime SDK and the [grammar cache](build.md#english-grammar-and-licenses) available. This build still depends on local asset paths.
- Check `kitten_abi_version()` before creating handles. ABI 1 freezes existing function signatures, status values and `kitten_word` layout. Additions can introduce new symbols. Check for those symbols before using optional features. Incompatible changes require a new ABI number and shared library major version.
- Map `kitten_status` to a signed 32-bit integer. Zero means success. Creation and synthesis return a null output handle on failure. `kitten_status_message` returns static text; no C++ exceptions or exception messages cross the boundary.
- Pass valid buffers, lengths and writable output pointers. The model directory and voice are NUL-terminated. Use a [lowercase voice name](usage.md) and speed from 0.5 through 2.0. Pass the exact UTF-8 document byte count, excluding any terminator (1 byte to 1 MiB, no embedded NUL). Input buffers may be released when the call returns.
- Treat handles as opaque pointers. Serialize calls on one engine and reuse it across requests. Destroy handles with their matching library functions exactly once, after all readers have finished. A recording survives engine reuse or destruction. Never free samples or strings separately. Copy borrowed data before releasing its recording.
- Use native `size_t` for lengths and offsets. Samples are mono float32 in `[-1, 1]`, currently 24 kHz. Divide sample offsets by `kitten_sample_rate()` for seconds. All ranges are half-open and refer to the entire document and recording. `text` is the exact source slice, including internal Markdown. `source` identifies the [pronunciation source](usage.md). Map UTF-8 byte boundaries to UTF-16 positions before highlighting in JavaScript.
