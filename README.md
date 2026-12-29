# kittencpp

[![Latest release](https://img.shields.io/github/v/release/kjpopov/kittencpp)](https://github.com/kjpopov/kittencpp/releases/latest)
[![CI](https://github.com/kjpopov/kittencpp/actions/workflows/ci.yml/badge.svg)](https://github.com/kjpopov/kittencpp/actions/workflows/ci.yml)
[![Codecov coverage on main](https://codecov.io/gh/kjpopov/kittencpp/branch/main/graph/badge.svg)](https://app.codecov.io/gh/kjpopov/kittencpp)
[![License: MIT OR Apache-2.0](https://img.shields.io/badge/license-MIT%20OR%20Apache--2.0-blue)](#license)

**Turn Markdown into speech and follow along, word by word.**

kittencpp reads English text aloud in 11 voices using [Kitten TTS 2 Mini](https://huggingface.co/KittenML/kitten-tts-2-mini). It runs offline on your CPU after setup. Your documents stay on your machine.

Give it a Markdown article and you get a WAV recording plus word timings for highlighting the original text. It reads link labels, skips fenced code blocks and keeps phrases like `$12.50` together as you hear “twelve dollars fifty cents.”

## Listen and follow along

**[Play the interactive examples](https://kjpopov.github.io/kittencpp/)** in your browser. Select any word to hear it in context. No installation or sign-in required.

[Eleanor · At the café](https://kjpopov.github.io/kittencpp/#eleanor) · [Otis · Two ways to read](https://kjpopov.github.io/kittencpp/#otis) · [Iris · Into the harbor](https://kjpopov.github.io/kittencpp/#iris)

[View benchmark results](https://kjpopov.github.io/kittencpp/benchmark.json) · [Run the benchmark yourself](examples/read-along/#generate-the-page-and-run-the-benchmark)

## Try it

[Download the latest release](https://github.com/kjpopov/kittencpp/releases/latest) for the source and Python wheels. The [Mini model bundle](docs/build.md#offline-model-discovery) is separate.

On Apple Silicon macOS or x86-64 Linux, [install the prerequisites](docs/build.md#prerequisites), then run these commands from the repository root:

```sh
./check.sh release
./build-check/release/kittencpp build-check/model eleanor hello.wav 'Hello, world!'
```

Open `hello.wav` in your audio player. To hear Danny read a document and save the timings alongside it:

```sh
./build-check/release/kittencpp build-check/model danny article.wav --file article.md > article.tsv
```

## Guides

[Voices and word timings](docs/usage.md) · [Build and offline setup](docs/build.md) · [C++ library](docs/embedding.md) · [C API](docs/c-api.md) · [Python](docs/python.md) · [Contributing](docs/CONTRIBUTING.md) · [Roadmap](docs/roadmap.md)

## License

Dual-licensed under the MIT License or the Apache License 2.0, at your option.
