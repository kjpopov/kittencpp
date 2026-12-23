# kittencpp

Experimental C++20 library and CLI for local speech synthesis with [Kitten TTS 2 Mini](https://huggingface.co/KittenML/kitten-tts-2-mini). Reads English text and Markdown in chunks. Each ONNX Runtime call produces speech and per-token durations. Each word retains its source byte range and audio sample range for synchronized playback.

See the [roadmap](docs/roadmap.md) for planned work and the [contribution guide](AGENTS.md) for the pull request workflow.

## Build and run

Tested on Apple Silicon with Apple Clang, CMake, pkg-config, json-c, libzip and the [ONNX Runtime 1.32.0 CPU SDK](https://github.com/microsoft/onnxruntime/releases/tag/v1.32.0). Set `ORT_ROOT` to the extracted SDK containing `include/` and `lib/`.

CMake downloads and checksum-verifies [MD4C 0.6.0](https://github.com/mity/md4c/tree/v0.6.0) on first configure. For offline builds, pass `-DFETCHCONTENT_SOURCE_DIR_MD4C=/absolute/path/to/md4c-0.6.0` pointing to the extracted source tree.

Place the following files from the [tested model revision](https://huggingface.co/KittenML/kitten-tts-2-mini/tree/8e89ae2a718ee4bb893c67d67657e520e6112faf) in `model/`, preserving the `g2p` directory. Use trusted model files only. The model and SDK are separate downloads.

```text
model/kitten_tts_2_mini.onnx
model/voices_en.npz
model/vocab.json
model/g2p/cmu_misaki_us.json
```

```sh
brew install cmake pkg-config json-c libzip
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DORT_ROOT="$PWD/onnxruntime-osx-arm64-1.32.0"
cmake --build build -j
ctest --test-dir build --output-on-failure
./build/kittencpp model eleanor hello.wav 'Hello, world!' > words.tsv
afplay hello.wav
```

The CLI writes a mono 24 kHz PCM16 WAV, tab-separated word ranges to stdout, and timings to stderr. Voice names: `eleanor`, `martha`, `serena`, `iris`, `grace`, `edith`, `diana`, `otis`, `vincent`, `max`, `danny`.

## Reading documents

```sh
./build/kittencpp model eleanor article.wav --file article.md > article.tsv
./build/kittencpp model danny notes.wav - < notes.md > notes.tsv
```

All input modes use the same Markdown parser. Headings, list items, table cells, link labels and inline code are spoken. Link destinations, fenced and indented code blocks, raw HTML blocks, and most standalone URLs are skipped. Unknown symbols such as emoji are ignored. A document with no speakable English text produces an error.

The CLI accepts up to 1 MiB of UTF-8 input and writes audio one chunk at a time. It replaces the output WAV after successful synthesis. The new WAV is owner-only, even when replacing a previously shared file. The WAV size limit is 4 GiB. Use separate paths for the document, WAV and TSV. Check that the TSV is complete before using it: a failed stdout write can currently go unreported.

TSV ranges are zero-based and end-exclusive. Byte positions refer to the original document including Markdown syntax. Sample positions refer to the complete WAV. For example, `65%` has one timing row spanning the spoken phrase “sixty five percent.”

## Embedding

Link the `kitten` CMake target and include `kitten.hpp`. Reuse an engine across requests, calling it from one thread at a time.

```cpp
kitten::Engine engine("model");
auto speech = engine.speak("Hello, world!", "danny", 1.0f);
// speech.samples: mono float32 in [-1, 1]
for (const auto& word : speech.words) {
    double seconds = double(word.begin_sample) / kitten::sample_rate;
    // Schedule a highlight for [word.begin_byte, word.end_byte) at seconds.
}
```

`speak` assembles the whole recording in memory. For long documents, use `engine.stream(text, voice, speed, callback)` instead. The callback receives a `kitten::Speech&&` per chunk, with document-relative byte ranges and chunk-relative sample ranges. Add the number of samples already emitted to each sample position for a continuous timeline.

The model receives phoneme IDs, a 256-float voice vector selected by token count and a speed value (0.5–2). Each duration frame represents 600 samples at 24 kHz. The engine checks that the durations cover the raw waveform before trimming padding. Word ranges describe predicted timing; actual speech boundaries can differ.

## Prototype limits

- English only. Common Latin accents and curly apostrophes are normalized. The model dictionary provides one pronunciation per entry. Unfamiliar words are split into two known words where possible (`englishonly` → “English only”), otherwise spelled letter by letter. Names and technical terms may sound unusual.
- Numbers, decimal points and percentages have basic English readings. Dates, version numbers and units may need editing. Very long words and digit sequences can have multiple timing rows.
- The engine looks for sentence breaks and splits long passages at word boundaries to stay within the model's 512-token limit. The rhythm can change at joins.
- The NPZ reader accepts the specific little-endian float32 NPY layout in the tested English voice pack. Other packs and model versions are untested.
- The model publisher lists the [model and associated assets](https://huggingface.co/KittenML/kitten-tts-2-mini) under Apache-2.0. This prototype does not bundle them.
