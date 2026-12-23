# kittencpp roadmap

Check off each item in the PR that delivers it. Split larger items into smaller tasks as needed.

## Working today

- [x] Native C++23 inference with Kitten TTS 2 Mini and all 11 English voices.
- [x] Markdown, file and stdin input, basic number reading, compound splitting and spelling fallback.
- [x] Automatic chunking, streaming audio, WAV output and word timings tied to the original document.

## P0 · Document correctness

- [x] Read `hel**lo**` as one word while retaining its original byte range.
- [x] Decode numeric and named HTML entities in Markdown, including `&#65;` and `&eacute;`.
- [x] Preserve text after a literal ampersand in prose and inline code, e.g. `& hello;`.
- [x] Report timing output failures before replacing the destination WAV. Test with unwritable stdout.
- [x] Compare `stream` and `speak` timestamps directly across multiple chunks in the smoke test.

### Native text normalization

- [x] Package [Kitten Text Processing](https://github.com/KittenML/kitten-text-processing) with a pinned Conan recipe. Start with the English grammar, document offline builds and include Apache-2.0, NeMo and Sacremoses notices.
- [x] Normalize visible text after Markdown parsing. Map each expanded phrase back to the original UTF-8 range so `$12.50` can be highlighted as a single amount. Test emphasis, links, punctuation and chunk boundaries.

## P1 · English pronunciation

- [ ] Add a native grapheme-to-phoneme fallback for unfamiliar words and names. Keep spelling for initialisms.
- [ ] Support custom pronunciations and choose readings from context, e.g. “I read yesterday” vs. “I read every day.”
- [x] Test 12-hour times, dollar, pound and euro prices, and kilograms in sentences (`5:45 pm`, `$12.50`, `3.5 kg`).
- [ ] Extend coverage to abbreviations, dates, other time formats, currencies, units and ranges.
- [ ] Handle software versions, math and multipliers such as `v1.2.3` and `1.5×` without breaking decimals.
- [ ] Compare normalized text, phonemes and token IDs with the upstream Mini frontend on a shared corpus. Document deliberate differences.

## P1 · Models and CLI

Keep the existing positional CLI working as commands are added.

- [ ] `models pull`: download pinned model revisions, verify checksums, cache assets and discover installed models. Support `--offline` and test missing or corrupted files.
- [ ] `voices list`: show available voices, language and metadata from installed packs.
- [ ] `speak`: support `--input`, stdin, `--output` and `--timestamps` with TSV and JSON word ranges. Expose speed and inference thread count.
- [ ] `play`: stream audio to the local output device as chunks arrive.

## P1 · Quality and performance

- [x] Lock Conan dependencies and share build, lint, dependency and sanitizer checks between local development and CI.
- [x] Generate LLVM coverage for the library and CLI, publish Linux reports to Codecov and link the dashboard from the README badge.
- [ ] Build a small regression corpus for pronunciation, skipped words, long silences and timestamp drift against aligned speech.
- [ ] `benchmark`: add `--repeat`, `--tokens-only` and JSON diagnostics via `--report`. Record model load, time to first audio, normalization, phonemization and inference times, peak memory, audio duration, real-time factor, chunk sizes and longest silence.
- [ ] Compare INT8 and INT4 Mini on the same hardware, voices and documents. Publish quality samples, model size, speed and memory results.
- [ ] Test long documents, malformed input and interrupted writes in CI, including sanitizer builds.

## P2 · Rhythm and long documents

- [ ] Plan chunks within the token budget, preferring sentence and clause boundaries. Merge short chunks and test continuation punctuation when splitting long sentences.
- [ ] Compare joins across voices on long passages. Test adaptive RMS-based silence trimming, fades and pauses at headings, lists, tables and paragraphs. Verify word timings after each adjustment.

## P2 · Integrations and releases

- [ ] Try streaming playback and synchronized highlighting in a screen reader.
- [ ] Separate language-specific normalization and pronunciation from inference. Load and test additional Kitten language packs independently.
- [ ] Provide a C API for language bindings, including streaming callbacks, ownership and error handling.
- [ ] Verify Linux, Windows and macOS packages. Publish installation instructions and release binaries.
- [x] Choose a project license: MIT or Apache-2.0, at your option.
- [ ] Include both license texts and document third-party notices before the first release.

## Research · Model-dependent features

Keep Mini ONNX as the default. Record runtime cost, model compatibility, license terms and redistribution requirements before adopting any additional model or backend.

- [ ] Benchmark alternative inference backends, including GGUF models and ternary weights, against Mini on CPU.
- [ ] Investigate emotion tags, vocal events and sampling presets with models that support expressive speech.
- [ ] Evaluate reference-audio voice cloning, including speaker consent, local processing and model licensing.
