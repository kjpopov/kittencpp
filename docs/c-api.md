# Use kittencpp from C or another language

The [C11 header](../include/kitten.h) exposes the same native engine as the [C++ API](embedding.md). Use `kitten_engine_speak` for a complete recording or [stream from a click](#stream-from-a-click) for interactive playback. Both use the default dictionaries and optional English G2P. Both block the calling thread.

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

Library 1.2 adds `kitten_engine_create_with_hour_style("build-check/model", KITTEN_HOUR_AM_PM, &engine)` to read `17:00` as “five p.m.” This requires the [English grammar](usage.md#english-grammar); a missing grammar returns `KITTEN_MODEL_ERROR`. Use `KITTEN_HOUR_HUNDREDS` or the original `kitten_engine_create` for the default. The choice applies to every recording and stream from that engine. ABI 1 and the existing option layouts are unchanged.

## Stream from a click

Call `kitten_engine_stream` on a worker. The callback runs synchronously on that same thread. This example starts inside an amount, then prints each highlight on the new playback timeline. Save it as `build-check/stream.c` and use the compile command above with `stream` in place of `hello`.

```c
#include <kitten.h>
#include <stdio.h>
#include <string.h>

static int32_t receive(const kitten_speech *chunk, size_t offset, void *user) {
    size_t n;
    const float *samples = kitten_speech_samples(chunk, &n);
    if (!samples) return 1;
    // A player could copy n floats into its bounded playback queue here.
    for (size_t i = 0; i < kitten_speech_word_count(chunk); ++i) {
        kitten_word word;
        if (kitten_speech_word(chunk, i, &word) != KITTEN_OK) return 1;
        printf("%s: bytes [%zu, %zu), samples [%zu, %zu)\n", word.text,
               word.begin_byte, word.end_byte, offset + word.begin_sample, offset + word.end_sample);
    }
    *(size_t *)user += n;
    return 0;
}

int main(void) {
    if (kitten_abi_version() != KITTEN_ABI_VERSION) return 1;
    const char text[] = "🍏 Café. Pay **$12.50** now.";
    kitten_stream_options options = {
        .resume_byte = (size_t)(strstr(text, "50") - text),
        .boundary = KITTEN_WORD,
        .profile = KITTEN_INTERACTIVE
    };
    kitten_engine *engine = NULL;
    kitten_request *request = NULL;
    size_t total = 0;
    kitten_status status = kitten_engine_create("build-check/model", &engine);
    if (status == KITTEN_OK) status = kitten_request_create(&request);
    if (status == KITTEN_OK) {
        status = kitten_engine_stream(engine, request, text, sizeof text - 1, "eleanor", 1.0f,
                                      &options, receive, &total);
    }
    kitten_request_destroy(request);
    kitten_engine_destroy(engine);
    printf("%s: %zu samples\n", kitten_status_message(status), total);
    return status == KITTEN_OK ? 0 : 1;
}
```

- **Voices.** Iterate from zero to `kitten_engine_voice_count(engine) - 1` using `i < count`. `kitten_engine_voice_name(engine, i)` returns an alphabetically sorted ID from the English voice archive. Copy the string before destroying the engine. The engine validates style data when synthesizing.
- **Selection.** Pass the entire original document. With the English grammar, a click on `50` selects `$12.50`. `KITTEN_SENTENCE` starts at `Pay` and `KITTEN_PARAGRAPH` at `Café`. A click in whitespace or hidden markup selects the next spoken word before rewinding. A nonzero position beyond the last word through the document length succeeds without a callback. See [resume semantics](embedding.md).
- **Profiles.** `NULL` options or `{0}` start at byte zero with `KITTEN_ADAPTIVE`. Choose `KITTEN_INTERACTIVE` for shorter chunks or `KITTEN_NARRATION` for longer ones. Each new stream starts its sample timeline at zero.
- **Lifetime.** The callback borrows the chunk, audio and strings until it returns. Copy anything the player will use later. Never destroy a borrowed chunk. Keep the callback, user state and inputs alive until the stream call returns. Catch language exceptions inside the callback and return nonzero to stop.

### Stop or seek

1. Create a fresh request for each stream. Return nonzero from the callback or call `kitten_request_cancel(request)` from another thread. A pre-cancelled request produces no callbacks. Repeated cancellation is safe while the request is alive.
2. Wake a callback waiting on a full queue and discard old buffered audio. Cancellation is cooperative: a callback can still be in progress, and the library cannot interrupt application code. Stop accepting data for the old request.
3. Wait for the stream and all cancellation calls to return before destroying the request. Observed stops return `KITTEN_CANCELLED`; completion may win a race with Stop. Earlier chunks may already have been delivered even if synthesis fails later. Reuse the engine with a new request and the selected byte offset. See the [blocked consumer test](../tests/c_stream.c).

## Binding contract

- Link the `kitten_c` CMake target or load the trusted library by absolute path: `build-check/release/libkitten_c.1.dylib` on macOS or `build-check/release/libkitten_c.so.1` on Linux. Keep ONNX Runtime available. Pass `"@mini"` to `kitten_engine_create` for [verified offline discovery](build.md#offline-model-discovery) or supply a trusted directory.
- Check `kitten_abi_version()` before creating handles. ABI 1 freezes existing function signatures, status values and the layouts of `kitten_word` and `kitten_stream_options`. Library 1.1 adds streaming, request handles and voice discovery. Additions can introduce new symbols. Check for those symbols before using optional features. Incompatible changes require a new ABI number and shared library major version.
- Map `kitten_status` to a signed 32-bit integer. Zero means success. Creation and synthesis return a null output handle on failure. `kitten_status_message` returns static text; no C++ exceptions or exception messages cross the boundary.
- Pass valid buffers, lengths and writable output pointers. The model directory and voice are NUL-terminated. Use a [lowercase voice name](usage.md) and speed from 0.5 through 2.0. Pass the exact UTF-8 document byte count, excluding any terminator (1 byte to 1 MiB, no embedded NUL). Input buffers may be released when the call returns.
- Treat handles as opaque pointers. Serialize calls on one engine and reuse it across requests. Destroy handles with their matching library functions exactly once, after all readers have finished. A recording survives engine reuse or destruction. Never free samples or strings separately. Copy borrowed data before releasing its recording.
- Use native `size_t` for lengths and offsets. Samples are mono float32 in `[-1, 1]`, currently 24 kHz. Divide sample offsets by `kitten_sample_rate()` for seconds. All ranges are half-open. Byte ranges refer to the original document. Sample ranges are relative to the recording or current chunk. `text` is the exact source slice, including internal Markdown. `source` identifies the [pronunciation source](usage.md). Map UTF-8 byte boundaries to UTF-16 positions before highlighting in JavaScript.
