# Embed kittencpp in a C++23 app

Link the `kitten` CMake target and include [`kitten.hpp`](../include/kitten.hpp). Pass `"@mini"` for [verified offline discovery](build.md#offline-model-discovery) or a trusted model directory to `kitten::Engine`. Reuse an engine across requests, calling it from one thread at a time. `engine.voice_names()` returns the sorted voice IDs from the loaded English archive. The reference stays valid for the engine lifetime.

## Try the interactive reader

The [Qt example](../examples/reader) opens a local UTF-8 document and shows the original Markdown. Click a word to start reading there, even while another passage is playing. **Stop** cancels generation and clears the device queue. **Read from start** returns to the beginning.

After the [first build](build.md#first-build), install Qt 6.2+ with Widgets, Multimedia and Test (`qt6-base-dev qt6-multimedia-dev` on Ubuntu). On macOS, choose a Qt build compatible with your SDK. Pass `-DCMAKE_PREFIX_PATH=/path/to/Qt/version/macos` on the first CMake command if Qt is outside the default search path.

```sh
cmake -S . -B build-check/release -DKITTEN_READER=ON
cmake --build build-check/release --parallel 4
ctest --test-dir build-check/release -R reader --output-on-failure
printf '%s\n' '🍏 Café. Pay [**$12.50**](url) now.' > build-check/example.md
build-check/release/kitten_reader build-check/model build-check/example.md
```

Try clicking the last digit of `$12.50`. With the English grammar, the whole amount stays highlighted as Eleanor reads it at 1×. The example needs a default output device that accepts mono 24 kHz float audio. Qt is optional; set `-DKITTEN_READER=OFF` to disable the example again.

- The widget maps Qt cursor positions to UTF-8 byte offsets, accounting for emoji and CRLF line endings. The playback cursor follows samples consumed by Qt. Device and Bluetooth latency can still affect what you hear.
- The app keeps up to three previous chunks and buffers ahead on one worker. A click inside a cached word reuses the audio. Other clicks cancel the worker and start a new interactive stream at the selected byte. The cache belongs to the app and disappears on exit.

## Generate a recording

```cpp
kitten::Engine engine("build-check/model");
auto speech = engine.speak("Hello, world!", "danny", 1.0f);
// speech.samples: mono float32 in [-1, 1]
for (const auto& word : speech.words) {
    double seconds = double(word.begin_sample) / kitten::sample_rate;
    // Schedule a highlight for [word.begin_byte, word.end_byte) at seconds.
}
```

`speak` assembles the whole recording in memory. Each word has a byte range in the original UTF-8 document and a sample range in the complete recording. Both ranges exclude their end. See [word timings](usage.md#word-timings) for Markdown examples.

To read `17:00` as “five p.m.”, construct `kitten::Engine engine("build-check/model", {}, kitten::HourStyle::am_pm);`. The same optional third argument works with `Engine::with_dictionaries`. The [whole-hour style](usage.md#english-grammar) applies to both `speak` and `stream` for that engine. It defaults to `HourStyle::hundreds`. Requesting `am_pm` without the English grammar throws at construction.

## Override pronunciations

Pass the path to a [version 1 dictionary](usage.md#pronunciation-dictionaries) when constructing the engine:

```cpp
kitten::Engine reader("build-check/model", "build-check/words.dict");
auto result = reader.speak("I read the API.");
```

The engine reads and validates the dictionary once. An invalid entry throws `std::runtime_error` with the line number. Construct a new engine to reload edits. Both `speak` and `stream` keep a single `Word` for each override, including when resuming inside it.

Use `Engine::with_dictionaries` to combine local files. Every field is optional. The [lookup order](usage.md#layer-dictionaries-and-domain-packs) is application, user, packs in order, then built-in vocabulary.

```cpp
kitten::Dictionaries files;
files.packs = {"packs/technology.dict"};
// Set files.application or files.user to add higher-priority dictionaries.
auto reader = kitten::Engine::with_dictionaries("build-check/model", files);
auto result = reader.speak("The API returns JSON.");
// result.words[1].source == "builtin"  (API)
// result.words[3].source == "pack:1"   (JSON)
```

`Word::source` reports the pronunciation chosen for that word in both `stream` and `speak`. A [contextual reading](usage.md#contextual-pronunciation) has source `context`. When resuming inside a word, the engine can use earlier words from the same passage even though playback skips them. Pack numbers start at one and follow `files.packs`. The single-file constructor treats its dictionary as the user layer.

### Configure neural pronunciation

Both constructors look for `g2p/english.onnx` under the model directory by default. Pass `Dictionaries` to disable it or load a [replacement model](g2p.md):

```cpp
kitten::Dictionaries files;
files.g2p_model = std::nullopt; // Disable. An empty path enables automatic discovery.
auto spelling = kitten::Engine::with_dictionaries("build-check/model", files);
files.g2p_model = "models/custom-english.onnx";
auto custom = kitten::Engine::with_dictionaries("build-check/model", files);
```

A neural reading has `Word::source == "g2p"`. The engine caches up to 1,024 case-sensitive predictions. Construct a new engine when switching models.

## Stream long documents

Use `engine.stream(text, voice, speed, callback)` to receive a `kitten::Speech&&` per chunk. Byte offsets still refer to the original document. Sample positions start at zero in each chunk. Add the number of samples already emitted to each position for a continuous timeline.

Both methods accept a [reading profile](usage.md#reading-profiles) followed by an optional `std::stop_token`. The default profile is `kitten::ReadingProfile::adaptive`. For example:

```cpp
engine.stream(text, "danny", 1.0f, callback, kitten::ReadingProfile::interactive);
auto recording = engine.speak(text, "danny", 1.0f, kitten::ReadingProfile::narration);
```

Each call plans the same chunk boundaries for the same document and profile, independent of callback timing. Interactive mode looks for a Markdown block or sentence end after 36 tokens and aims to stay within 104 tokens. Narration uses 110 and 240 respectively. Adaptive switches from interactive to narration after the first chunk.

The planner looks ahead to avoid leaving fewer than 24 tokens (interactive) or 48 tokens (narration) at the end. If the passage exceeds the target without a suitable block or sentence break, the planner tries clause punctuation, then a word boundary. A single long pronunciation can exceed the target; the 512-token model limit includes padding.

After the first chunk, the engine checks the waveform for speech inside the model's predicted leading silence. It keeps a 25 ms lead-in when available and moves the first highlight to the frame containing the early sound. Use the timings returned with each recording: small variations in the waveform can change how much padding is trimmed.

## Stop a reading

Give each reading its own stop token. For example, run synthesis on a `std::jthread` (include `<thread>` and `<exception>`) and keep the engine, document and callback alive until the thread finishes:

```cpp
std::exception_ptr failure;
std::jthread reader([&](std::stop_token stop) {
    try {
        engine.stream(text, "eleanor", 1.f, callback,
                      kitten::ReadingProfile::interactive, stop);
    } catch (const kitten::Cancelled&) {
        // The reader stopped or moved to another passage.
    } catch (...) {
        failure = std::current_exception();
    }
});

// When the user presses Stop:
reader.request_stop();
reader.join();
if (failure) std::rethrow_exception(failure);
// The same engine is ready for a new request.
```

The engine checks for cancellation while preparing text and asks ONNX Runtime to interrupt active inference. A stop request can race with a callback or normal completion. Callbacks run synchronously on the synthesis thread; an active callback must return before cancellation can finish. Once `stream` exits there are no outstanding callbacks. You can also request a stop from a callback using a `std::stop_source`; avoid joining the worker from itself.

When either method observes a stop request, it throws `kitten::Cancelled`. `speak` discards the partial recording. For streaming playback, the application owns previously delivered audio and should clear its playback queue when stopping. To measure synthesis stop latency locally, run `ctest --test-dir build-check/release -V -R '^cancellation$'` after a release build.

## Resume at a selection

Pass the **entire original Markdown** and a zero-based UTF-8 byte offset. For example, a click on the cents in this link selects the whole price in the default Conan build:

```cpp
std::string_view document = "# Cart\n\nReady? Pay [**$12.50**](url) now.";
kitten::ResumeFrom selection{document.find("50"), kitten::ResumeBoundary::word};
auto audio = engine.speak(document, "eleanor", 1.f,
                          kitten::ReadingProfile::interactive, {}, selection);
// audio.words.front().text == "$12.50"
```

For streaming, use `engine.stream(document, voice, speed, callback, profile, stop, selection)`. Wait for the previous call to finish, clear queued playback and use a fresh stop token. The engine parses the full document to preserve Markdown context and synthesizes only the resumed passage. The returned words keep their original byte ranges. A new audio timeline starts with this call; each streamed chunk still has its own sample positions.

A byte inside a word selects its whole timing range, even inside a multibyte character. In whitespace or hidden Markdown, the next spoken word is selected. Choose where to start relative to that word:

- `word` (default): the selected word or normalized expression.
- `sentence`: rewind to the previous sentence break. The engine uses `.`, `!`, `?`, ellipses, hard line breaks and Markdown block boundaries. It skips the period in [recognized titles](usage.md#contextual-pronunciation) such as `Dr. Lee`. Other abbreviations can introduce extra breaks.
- `paragraph`: rewind to the start of the Markdown block, such as a heading, paragraph, list item or table row. Soft and hard line breaks stay within the paragraph.

If there is no next word after a nonzero offset, including at `document.size()`, `speak` returns empty audio and `stream` makes no callbacks. A larger offset throws `std::out_of_range`. Byte zero keeps the usual full-document behavior, including the error for input with no speakable words.

## Model details

The model receives phoneme IDs, a 256-float voice vector selected by token count and a speed value (0.5–2). Each duration frame represents 600 samples at 24 kHz. The engine checks that the durations cover the raw waveform before trimming padding. Word ranges describe predicted timing; actual speech boundaries can differ.

The NPZ reader accepts the specific little-endian float32 NPY layout in the tested English voice pack. Other packs and model versions are untested.
