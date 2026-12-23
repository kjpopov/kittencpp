# kittencpp

[![CI](https://github.com/kjpopov/kittencpp/actions/workflows/ci.yml/badge.svg)](https://github.com/kjpopov/kittencpp/actions/workflows/ci.yml)
[![Codecov coverage on main](https://codecov.io/gh/kjpopov/kittencpp/branch/main/graph/badge.svg)](https://app.codecov.io/gh/kjpopov/kittencpp)

Experimental C++23 library and CLI for local speech synthesis with [Kitten TTS 2 Mini](https://huggingface.co/KittenML/kitten-tts-2-mini). Reads English text and Markdown in chunks. Each ONNX Runtime call produces speech and per-token durations. Each word retains its source byte range and audio sample range for synchronized playback.

See the [roadmap](docs/roadmap.md) for planned work and the [contribution guide](AGENTS.md) for the pull request workflow.

## Build and run

On Apple Silicon macOS or x86-64 Linux, install a C++23 compiler, CMake 3.20+, Python 3.8+, Make, Bash, curl, tar, shasum and [uv](https://docs.astral.sh/uv/getting-started/installation/). For example, on macOS install the Xcode command line tools and run `brew install cmake python uv`. On Ubuntu 24.04 install `build-essential cmake python3 curl libdigest-sha-perl` and uv.

Both build methods use Python's standard library to generate the HTML5 character reference table. The library and CLI run without Python.

```sh
./check.sh release
./build-check/release/kittencpp build-check/model eleanor hello.wav 'Hello, world!' > words.tsv
```

The script uses uvx to run Conan 2 with a private build profile. `conan.lock` pins recipe revisions for MD4C, json-c, libzip, zlib and Kitten Text Processing. The script downloads the upstream ONNX Runtime 1.32.0 CPU SDK and model files separately, checks their SHA-256 hashes and keeps them under `build-check/`. A network connection is needed for setup. Inference runs locally. Delete `build-check/` to reset the build or change compilers.

### Offline rebuilds

Run `./check.sh release` once online. Keep `build-check/model/`, the SDK archive in `build-check/`, and the uv and Conan caches. With the same toolchain, run `./check.sh offline` to verify the assets, rebuild and run the release tests without downloads. If a cached dependency is missing, rerun the online command. The full contributor checks still require network access.

### English grammar

The Conan build uses [Kitten Text Processing 0.1.0](https://github.com/KittenML/kitten-text-processing/tree/1988d61ca82d51ad11cb4a541ac61e1f46677eb4) for prices prefixed with `$`, `£` or `€`, 12-hour times with `am`/`pm` or `AM`/`PM`, and measurements in `kg`. For example:

```markdown
Pay **$12.50** at [5:45 pm](https://example.org) for 3.5 kg.
```

This reads “Pay twelve dollars fifty cents at five forty five PM for three point five kilograms.” Each expression has a single timing row spanning the full spoken phrase. The byte range covers the original expression, including any internal emphasis markers or character references. Inline code keeps the basic number readings.

Prices accept up to nine whole digits, optional thousands separators and one or two decimal places. A following `million`, `billion` or `trillion` stays in the same highlight: `$2.5 million` reads “two point five million dollars.” A single regular or nonbreaking space can separate the parts of an expression.

The grammar loads locally on first use from the Conan package path recorded at build time. Keep that package in the cache while using the build. The manual build below uses basic number readings only.

The [local recipe](recipes/kitten-text-processing/conanfile.py) verifies the source archive and uses the upstream exporter to check and unpack only the English grammar (about 6.5 MiB). The package includes `LICENSE`, `NOTICE` and `LICENSE-SACREMOSES` under `share/licenses/kitten_text_processing/`. Keep these files with redistributions to cover the Apache-2.0 code and NeMo-derived grammar and the MIT-licensed Sacremoses tables.

### Contributor checks

Run `./check.sh` before pushing. It runs ShellCheck, actionlint, clang-format, OSV Scanner on `conan.lock`, a strict release build, clang-tidy including Clang Static Analyzer, a build with AddressSanitizer and UndefinedBehaviorSanitizer, and an LLVM coverage build. Each build runs the English voice, Markdown and CLI tests. LeakSanitizer runs on Linux. Sanitizer instrumentation covers project code; the SDK is prebuilt.

Run `./check.sh coverage` for just the coverage build and tests. The full and coverage checks need Clang and matching `llvm-cov` and `llvm-profdata` tools. Apple supplies these with the command line tools. On Ubuntu 24.04 install `clang llvm` and run `CC=clang CXX=clang++ ./check.sh` from a clean build directory. The summary and `build-check/coverage/lcov.info` cover `src/` and `include/`. Local runs never upload coverage.

Linux Clang CI keeps the LCOV report as a `coverage` artifact for seven days. A separate job publishes it to [Codecov](https://app.codecov.io/gh/kjpopov/kittencpp) using GitHub OIDC. Pull requests from forks produce the artifact and skip the upload. The badge tracks the latest report on `main`.

CI runs the full checks with Clang and a GCC release build on Linux. GitHub runs CodeQL on C++ and Actions. Dependabot checks action pins weekly. OSV coverage depends on published advisories; review SDK and model updates separately.

Hosted **macOS checks** are optional and manual. For releases or large changes, choose **Actions → macOS checks → Run workflow** and select a branch, or run `gh workflow run macos.yml --ref main` (replace `main` with a branch or tag containing the workflow). This runs `./check.sh all` with Apple Clang independently of regular CI.

To update dependencies after the initial build, edit `conanfile.txt` or the local recipe, then regenerate all pins. `--lockfile=""` prevents Conan from retaining the old recipe revision:

```sh
uvx conan@2.36.0 export recipes/kitten-text-processing --no-remote
uvx conan@2.36.0 lock create . -pr:a "$PWD/build-check/profile" -s:a compiler.cppstd=23 --update --lockfile="" --lockfile-out=conan.lock
```

Review the lock diff and rerun `./check.sh`. Format sources with `uvx clang-format@23.1.8 -i include/*.hpp src/*.hpp src/*.cpp tests/*.cpp`.

### Manual build with system libraries

For a build without Conan, install pkg-config, json-c, libzip and the [ONNX Runtime 1.32.0 CPU SDK](https://github.com/microsoft/onnxruntime/releases/tag/v1.32.0). Set `ORT_ROOT` to the extracted SDK containing `include/` and `lib/`.

CMake downloads and checksum-verifies [MD4C 0.6.0](https://github.com/mity/md4c/tree/v0.6.0) on first configure. For offline builds, pass `-DFETCHCONTENT_SOURCE_DIR_MD4C=/absolute/path/to/md4c-0.6.0` pointing to the extracted source tree.

Place the following files from the [tested model revision](https://huggingface.co/KittenML/kitten-tts-2-mini/tree/8e89ae2a718ee4bb893c67d67657e520e6112faf) in `model/`, preserving the `g2p` directory. Use trusted model files only. The model and SDK are separate downloads.

```text
model/kitten_tts_2_mini.onnx
model/voices_en.npz
model/vocab.json
model/g2p/cmu_misaki_us.json
```

```sh
brew install cmake python pkg-config json-c libzip
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DORT_ROOT="$PWD/onnxruntime-osx-arm64-1.32.0"
cmake --build build -j
ctest --test-dir build --output-on-failure
./build/kittencpp model eleanor hello.wav 'Hello, world!' > words.tsv
afplay hello.wav
```

The CLI writes a mono 24 kHz PCM16 WAV, tab-separated word ranges to stdout, and timings to stderr. Voice names: `eleanor`, `martha`, `serena`, `iris`, `grace`, `edith`, `diana`, `otis`, `vincent`, `max`, `danny`.

## Reading documents

```sh
./build-check/release/kittencpp build-check/model eleanor article.wav --file article.md > article.tsv
./build-check/release/kittencpp build-check/model danny notes.wav - < notes.md > notes.tsv
```

All input modes use the same Markdown parser. Headings, list items, table cells, link labels and inline code are spoken. Link destinations, fenced and indented code blocks, raw HTML blocks, and most standalone URLs are skipped. Unknown symbols such as emoji are ignored. A document with no speakable English text produces an error.

The CLI accepts up to 1 MiB of UTF-8 input and writes audio one chunk at a time. It replaces the output WAV after successful synthesis and timing output. The new WAV is owner-only, even when replacing a previously shared file. The WAV size limit is 4 GiB.

Use separate paths for the document, WAV and TSV. If a timing write or flush fails, the CLI exits with an error and leaves the destination WAV unchanged. Discard any partial TSV on failure. To skip saving timings, redirect stdout to `/dev/null`.

TSV ranges are zero-based and end-exclusive. Byte positions refer to the original document including Markdown syntax. Sample positions refer to the complete WAV. For example, `65%` has one timing row spanning the spoken phrase “sixty five percent.”

Emphasis inside a word preserves its pronunciation and timing. `hel**lo**` is spoken as “hello” with one row covering bytes `[0, 7)`. The `word` column contains the original slice `hel**lo`, including the markers between the letters and excluding the closing markers.

Markdown character references are decoded once before pronunciation. For example, `&#65;` reads as “A” and `caf&eacute;` reads like `café` with one timing row for the full source spelling. Unknown names, escaped ampersands and inline code stay literal. A standalone `&` reads as “and.”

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

## License

Dual-licensed under the MIT License or the Apache License 2.0, at your option.
