# Build kittencpp

## Prerequisites

The build script supports Apple Silicon macOS and x86-64 Linux. You'll need Git, a C++23 compiler, CMake 3.20+, Python 3.8+, Make, Bash, curl, tar, shasum and [uv](https://docs.astral.sh/uv/getting-started/installation/).

- **macOS:** Install the Xcode command line tools with `xcode-select --install`, then run `brew install cmake python uv` with [Homebrew](https://brew.sh/).
- **Ubuntu 24.04:** Run `sudo apt install git build-essential cmake python3 curl libdigest-sha-perl libssl-dev` and install uv using the link above.

Linux builds use OpenSSL libcrypto for SHA-256. macOS uses CommonCrypto. Both build methods use Python's standard library to generate the HTML5 character reference table. The CLI and C++ library run without Python.

## First build

```sh
git clone https://github.com/kjpopov/kittencpp.git
cd kittencpp
./check.sh release
```

The first build needs network access. The script runs Conan 2 through `uvx` with a private build profile. `conan.lock` pins recipe revisions for MD4C, json-c, libzip, zlib and Kitten Text Processing. The script downloads the ONNX Runtime 1.32.0 CPU SDK and model files separately, checks their SHA-256 hashes and keeps them under `build-check/`.

The script also converts Mini's English pronunciation checkpoint to `build-check/model/g2p/english.onnx` (about 3 MB). `uv` runs [the exporter](../tools/export_g2p.py) in an isolated Python 3.12 environment on first setup. The script verifies both the checkpoint and the exported model. Keep this file unchanged in `build-check/`; use [a separate path for replacements](g2p.md). Inference runs entirely in C++.

Once the tests pass, [make your first recording](usage.md). To reset the build or change compilers, remove `build-check/` and repeat the online build.

## Offline rebuilds

Keep `build-check/model/`, the SDK archive in `build-check/`, and the uv and Conan caches. With the same toolchain, run `./check.sh offline` to verify the assets, rebuild and run the release tests without downloads. If a cached dependency is missing, rerun `./check.sh release` online. The full [contributor checks](CONTRIBUTING.md) require network access.

## Offline model discovery

`./check.sh release` prepares a portable English Mini bundle in `build-check/model/`. Copy the directory, including `share/`, to a trusted location. The source checkpoint in `g2p/g2p_bart_en_us/` is only needed for rebuilding. You can leave it out of the copy.

Use `@mini` as the model argument in the CLI, desktop reader, C++, C or Python. This selects the effective user's account home from the operating system and looks in `Library/Caches/kittencpp/mini-en-v1` on macOS or `.cache/kittencpp/mini-en-v1` on Linux. Runtime discovery ignores `HOME`, `XDG_CACHE_HOME` and `KITTEN_MODEL_DIR`. The CMake setting `KITTEN_MODEL_DIR` controls staging and tests.

For a bundle elsewhere, pass `@mini:/absolute/path` from a trusted application setting. For example, from the repository root:

```sh
./build-check/release/kittencpp "@mini:$PWD/build-check/model" eleanor price.wav --sources 'Pay **$12.50** now.'
```

Both forms check [the pinned SHA-256 hashes](../tools/mini-en-v1.sha256) of all 12 files once per engine, including the pronunciation model, grammar and notices. The cache directory can be a symlink. Before copying any files, staging rejects symlinks below the bundle root, directories in place of asset files, and files that block required directories. Missing, changed or symlinked files inside the bundle stop loading. There are no downloads or searches in the working directory. Keep the directory private and unchanged while in use. Reuse an engine across readings.

Explicit directory paths bypass discovery and checksum checks so applications can load trusted custom models. Use `./@mini` for a literal directory named `@mini`. Legacy directories without `share/kitten_text_processing/` use basic number readings. Copy `share/` from the standard build to enable price, time and measurement normalization in a compatible custom bundle. The [Python platform wheels](python.md) include the native libraries. Other consumers must install them separately.

## Wheel licenses and notices

The project is available under [MIT](../LICENSE-MIT) or [Apache-2.0](../LICENSE-APACHE). Each platform wheel declares both license texts and the bundled components' notices in `License-File` metadata. Keep the installed `kittencpp-*.dist-info/licenses/` directory with redistributions.

The `third-party/` subdirectories cover ONNX Runtime and its dependencies, MD4C, json-c, libzip, zlib, Kitten Text Processing (including NeMo and Sacremoses), CPython's HTML entity data, and OpenSSL on Linux. The model bundle has [separate terms](https://huggingface.co/KittenML/kitten-tts-2-mini) and includes its own English grammar notices.

## English grammar and licenses

The standard build stages the [English grammar](usage.md#english-grammar) in `share/kitten_text_processing/en/` inside the model directory. Each engine loads its own grammar when it opens the model. Synthesis no longer reads the Conan cache. When configuring CMake directly with Conan, set `-DKITTEN_STAGE_MINI=ON` and `-DKITTEN_MODEL_DIR=/absolute/path/to/model` to stage the grammar and verify the pinned bundle. Use a dedicated directory. CMake checks all model and package inputs before replacing the grammar and notices there.

The [local recipe](../recipes/kitten-text-processing/conanfile.py) verifies the [Kitten Text Processing 0.1.0 source](https://github.com/KittenML/kitten-text-processing/tree/1988d61ca82d51ad11cb4a541ac61e1f46677eb4) and uses the upstream exporter to check and unpack only the English grammar (about 6.5 MiB). The package includes `LICENSE`, `NOTICE` and `LICENSE-SACREMOSES` under `share/licenses/kitten_text_processing/`. Keep these files with redistributions to cover the Apache-2.0 code and NeMo-derived grammar and the MIT-licensed Sacremoses tables.

The publisher lists the [model and associated assets](https://huggingface.co/KittenML/kitten-tts-2-mini) under Apache-2.0. This repository does not bundle them.

## Manual build with system libraries

This alternative skips Conan and uses basic number readings only. Install pkg-config, json-c, libzip and the [ONNX Runtime 1.32.0 CPU SDK](https://github.com/microsoft/onnxruntime/releases/tag/v1.32.0). Set `ORT_ROOT` to the extracted SDK containing `include/` and `lib/`.

CMake downloads and checksum-verifies [MD4C 0.6.0](https://github.com/mity/md4c/tree/v0.6.0) on first configure. For offline builds, pass `-DFETCHCONTENT_SOURCE_DIR_MD4C=/absolute/path/to/md4c-0.6.0` pointing to the extracted source tree.

Place these files from the [tested model revision](https://huggingface.co/KittenML/kitten-tts-2-mini/tree/8e89ae2a718ee4bb893c67d67657e520e6112faf) in `model/`, preserving the `g2p` directory. Use trusted model files only.

```text
model/kitten_tts_2_mini.onnx
model/voices_en.npz
model/vocab.json
model/g2p/cmu_misaki_us.json
```

For [neural pronunciation](usage.md#unfamiliar-words), copy the verified `g2p/english.onnx` from the first build or [export it manually](g2p.md). This file is optional. Without it the engine spells unresolved words. Set `-DKITTEN_TEST_MINI_G2P=ON` to run the extra tests against the pinned model.

Example on Apple Silicon, with the SDK extracted in the repository root:

```sh
brew install cmake python pkg-config json-c libzip
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DORT_ROOT="$PWD/onnxruntime-osx-arm64-1.32.0"
cmake --build build -j
ctest --test-dir build --output-on-failure
./build/kittencpp model eleanor hello.wav 'Hello, world!' > words.tsv
afplay hello.wav
```
