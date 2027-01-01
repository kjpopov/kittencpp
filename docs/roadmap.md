# kittencpp roadmap

Build an offline C++ speech engine for natural document narration and interactive readers. Keep the original document, spoken phrases and audio synchronized as readers navigate.

We use [Semantic Versioning](https://semver.org/). During 0.x, the public API can change between minor releases. Reserve patch releases for compatible fixes. The C ABI has its own version.

Future versions are proposed milestones. Check off each item in the PR that verifies it. Move unfinished work to a later milestone when cutting a release.

## [v0.1.0](https://github.com/kjpopov/kittencpp/releases/tag/v0.1.0) · First release

- [x] Native C++23 inference with Kitten TTS 2 Mini and all 11 English voices.
- [x] Markdown, file and stdin input, basic number reading, compound splitting and spelling fallback.
- [x] Automatic chunking, streaming audio, WAV output and word timings tied to the original document.

### Speech and document correctness

- [x] Preserve word starts at chunk joins. Detect leading silence from the waveform, keep a short lead-in and adjust sample ranges after trimming. Check all 11 voices and compare `stream` with `speak` across joins.
- [x] Listen for clipped syllables at chunk joins across all 11 voices. Include Otis at 1× starting a new chunk with “Every reader noticed.”
- [x] Support randomized [blind A/B listening reviews](CONTRIBUTING.md#blind-ab-comparisons) with a separate local answer key and anonymous sample labels.
- [x] Follow up on the first listening review: retest “without” in complete sentences, check voice consistency across joins and compare pause lengths with identical surrounding speech.

- [x] Read `hel**lo**` as one word while retaining its original byte range.
- [x] Decode numeric and named HTML entities in Markdown, including `&#65;` and `&eacute;`.
- [x] Preserve text after a literal ampersand in prose and inline code, e.g. `& hello;`.
- [x] Report timing output failures before replacing the destination WAV. Test with unwritable stdout.
- [x] Compare `stream` and `speak` timestamps directly across multiple chunks in the smoke test.

### Native text normalization

- [x] Package [Kitten Text Processing](https://github.com/KittenML/kitten-text-processing) with a pinned Conan recipe. Start with the English grammar, document offline builds and include Apache-2.0, NeMo and Sacremoses notices.
- [x] Normalize visible text after Markdown parsing. Map each expanded phrase back to the original UTF-8 range so `$12.50` can be highlighted as a single amount. Test emphasis, links, punctuation and chunk boundaries.

### Interactive reading and narration

- [x] Offer interactive, narration and adaptive profiles. Default to adaptive: start with a short phrase, then plan longer chunks. Use the same deterministic plan for `stream` and `speak` with identical settings.
- [x] Prefer paragraph, sentence and clause boundaries before falling back to words. Merge short endings within the 512-token limit, including padding. Measure time to first audio.
- [x] Reduce first-buffer latency on Apple Silicon and compare the first chunk’s words and timings with the four-thread baseline.
- [x] Support [cooperative cancellation](embedding.md#stop-a-reading). Measure stop latency, prevent further callbacks after cancellation completes and verify that the loaded engine can be reused.
- [x] [Resume from a UTF-8 byte offset](embedding.md#resume-at-a-selection) with configurable word, sentence or paragraph boundaries. Preserve Markdown context and treat a click inside `$12.50` as a selection of the whole amount.
- [x] Test click-to-seek and synchronized highlighting in a [reader example](embedding.md#try-the-interactive-reader) using the engine's source ranges. Let the application buffer playback, replay cached audio and prioritize synthesis at the new position.

### Language bindings and assets

- [x] Publish a [versioned C ABI](c-api.md) and shared library with opaque handles, status codes, complete recordings and original byte and sample ranges. Test ownership and reuse from C.
- [x] Add [streaming callbacks](c-api.md#stream-from-a-click), request cancellation, resume boundaries, reading profiles and voice enumeration. Document buffer lifetime and test cancellation with a blocked consumer.
- [x] Build a thin [Python `ctypes` package](python.md) with explicit cleanup, exceptions and tests for streaming, stopping and seeking.
- [x] Discover [verified model assets and the English grammar offline](build.md#offline-model-discovery), independently of the build tree and Conan cache.
- [x] Package [Python wheels](python.md) for macOS arm64 and Linux x86-64. Verify native runtime dependencies, licenses and third-party notices in clean environments.

### Screen-reader migration (private application)

These results come from local tests and the maintainer’s feedback on the private screen-reader PRs. The public engine CI covers the bindings separately.

- [x] Add Kitten as a selectable backend with a reusable engine, cancellation and a one-chunk queue between synthesis and the WebSocket ([reader #3](https://github.com/kjpopov/screen-reader/pull/3)). Stream PCM with UTF-8 ranges in the original Markdown and word timings.
- [x] Verify browser text mapping in Brave and Edge. All six spoken ranges highlighted in order during live playback and cached 1.5× replay. Seeking back to Café and jumping to a price during synthesis both passed.
- [x] Compare latency and memory before migration. On an M3 Pro, four sentences with alignment off gave median first PCM of 560 ms (Kitten/Eleanor) and 182 ms (Woof/Juno) over three warm requests. Peak process RSS was 470 and 342 MiB respectively.
- [x] Complete a maintainer listening and navigation check, then retire Woof, estimated timings and the PyTorch aligner ([reader #4](https://github.com/kjpopov/screen-reader/pull/4)). This was a usability check; comparative listening quality remains unmeasured.

### English pronunciation

- [x] Document a [versioned dictionary format](usage.md#pronunciation-dictionaries) for respellings and validated phonemes. Report invalid entries with line numbers and preserve one source range per override.
- [x] Resolve application overrides, user dictionaries, optional domain packs and the built-in dictionary in that order. Start with a [community technology pack](../packs/technology.dict). Keep synthesis offline and expose which source supplied a pronunciation.
- [x] Evaluate Mini's [replaceable English grapheme-to-phoneme model](g2p.md) after dictionary lookup and compound splitting. Compare unfamiliar names and technical terms with spelling in a blind listening test before enabling it by default. Keep spelling for initialisms.
- [x] Choose [readings from context](usage.md#contextual-pronunciation) for `read`, `lead` and `wind`, including “I read yesterday” vs. “I read every day.”
- [x] Test 12-hour times, dollar, pound and euro prices, and kilograms in sentences (`5:45 pm`, `$12.50`, `3.5 kg`).

### Quality and distribution

- [x] Publish a [standalone integration benchmark and playable read-along examples](../examples/read-along/) using the public Python wheel, with downloadable recordings, UTF-8 highlights and click-to-seek.
- [x] Lock Conan dependencies and share build, lint, dependency and sanitizer checks between local development and CI.
- [x] Generate LLVM coverage for the library and CLI, publish Linux reports to Codecov and link the dashboard from the README badge.
- [x] Choose a project license: MIT or Apache-2.0, at your option.
- [x] Include both license texts and [document third-party notices](build.md#wheel-licenses-and-notices) before the first release.

## v0.1.1 · Wheel builds and read-along previews

- [x] Resolve both the installed package path and the virtual environment prefix in the wheel smoke test. Cover an environment reached through a symlink.
- [x] Give each verified wheel build a distinct output path so a later run cannot replace or remove the file before installation. Test overlapping builds.
- [x] Run the read-along player in a headless browser in CI. Check word highlighting, seeking across chunks, keyboard controls and exclusive playback.
- [x] Keep public previews limited to reviewed builds. Make the trust boundary explicit for PR artifacts containing JavaScript, including in reviewer instructions.

## v0.2.0 · Pronunciation and phrasing

- [ ] Compare long sentences and short endings in a blind listening test against the previous planner.
- [ ] Investigate weak initial consonants in Danny’s “She will lead the team tomorrow.” Compare complete sentences starting with sh, s, f, th and w across voices, including repeated runs and the untrimmed model output.
- [x] Read metric lengths, masses, volumes and milliseconds, including shared-unit ranges such as `1.5–2 km`. Keep one highlight when resuming inside the range.
- [ ] Investigate the slight pause after “to” in Iris’s “The path climbs 1,200-1,500 m.” Compare the range with its spelled-out reading and blind-test “twelve hundred to fifteen hundred meters” across voices. Preserve both values and a single highlight.
- [x] Read valid ISO calendar dates like `2024-02-29` as one phrase. Keep the full date highlighted when resuming inside it.
- [x] Read 24-hour times like `14:05` as one phrase. Keep the hour and minutes together when resuming.
- [x] Make whole-hour readings configurable: offer “seven a.m.” and “five p.m.” alongside “oh seven hundred” and “seventeen hundred.” Preserve midnight, noon and a single highlight for the original time in both styles.
- [x] Expand `Dr.`, `Prof.`, `Mr.`, `Mrs.` and `Ms.` before capitalized names. Keep the period in the title highlight and preserve sentence seeking.
- [ ] Extend coverage to other abbreviations, date and time formats, currencies, additional units and ranges.
- [x] Read two- and three-part versions such as `v3.12` and `v1.2.3` as a single selectable phrase without changing decimals.
- [x] Read standalone multipliers such as `1.5×` and `1.5x` as one selectable phrase, preserving decimal digits.
- [ ] Extend support for version suffixes and mathematical expressions without breaking decimals.
- [ ] Compare normalized text, phonemes and token IDs with the upstream Mini frontend on a shared corpus. Document deliberate differences.
- [ ] Compare continuation punctuation, fades and pauses at headings, lists, tables and paragraphs across voices. Verify word timings after each adjustment.
- [ ] Build a small regression corpus for pronunciation, skipped words, long silences and timestamp drift against aligned speech.

## v0.3.0 · Model setup and CLI

Keep the existing positional CLI working as commands are added.

- [ ] `models pull`: download pinned model revisions, verify checksums and cache assets using the same manifest and location as `@mini`. Support `--offline` and test missing or corrupted files.
- [ ] `voices list`: show available voices, language and metadata from installed packs.
- [ ] `speak`: support `--input`, stdin, `--output` and `--timestamps`. Expose speed and inference thread count.
- [ ] `play`: stream audio to the local output device as chunks arrive.

## v0.4.0 · Timing and subtitle exports

Keep WAV and TSV. Derive every export from half-open UTF-8 byte ranges in the original document and integer sample positions. Convert chunk-relative positions to the recording timeline before rounding timestamps.

- [ ] Add versioned JSON for complete recordings and JSON Lines for incremental output. Include sample rate, source text, spoken form and byte and sample ranges. Verify that combining streamed records reproduces the complete timeline.
- [ ] Export WebVTT and SRT with word or sentence cues. Test visible Markdown text, normalized phrases and sentence cues spanning chunks. Check cue boundaries against sample positions to within 1 ms, including the last cue of a long document.

## v0.5.0 · Performance and reliability

- [ ] `benchmark`: add `--repeat`, `--tokens-only` and JSON diagnostics via `--report`. Record model load, time to first audio, normalization, phonemization and inference times, peak memory, audio duration, real-time factor, chunk sizes and longest silence.
- [ ] Compare INT8 and INT4 Mini on the same hardware, voices and documents. Publish quality samples, model size, speed and memory results.
- [ ] Test long documents, malformed input and interrupted writes in CI, including sanitizer builds.

## v0.6.0 · Languages and bindings

- [ ] Separate language-specific normalization and pronunciation from inference. Load and test additional Kitten language packs independently.
- [ ] Wrap the C ABI for Rust and Swift with automatic handle cleanup.
- [ ] Provide JavaScript/TypeScript bindings and prototype a talking OpenCode plugin with local playback and a stop control.

## v0.7.0 · Desktop reader

- [ ] Improve the look and usability of the [Qt reader](embedding.md#try-the-interactive-reader). Let readers paste text directly, choose a comfortable font and adjust its size. Start with large, legible text and keep click-to-seek and highlighting accurate as text reflows.

## v1.0.0 · Stable public interfaces

- [ ] Document compatibility guarantees for the CLI, native and Python APIs, timing files and subtitles. Verify that the v0.4.0 exports still work with the release candidate.
- [ ] Verify Linux, Windows and macOS packages. Publish installation instructions and release binaries.

## Beyond v1.0.0 · Research

### Model-dependent features

Keep Mini ONNX as the default. Record runtime cost, model compatibility, license terms and redistribution requirements before adopting any additional model or backend.

- [ ] Benchmark alternative inference backends, including GGUF models and ternary weights, against Mini on CPU.
- [ ] Investigate emotion tags, vocal events and sampling presets with models that support expressive speech.
- [ ] Evaluate reference-audio voice cloning, including speaker consent, local processing and model licensing.

### Document-to-audio publishing

- [ ] Build audiobook chapters from document headings and recording timestamps.
- [ ] Prototype EPUB Media Overlays for synchronized text and narration in accessible ebooks.
- [ ] Export a document with its audio and highlighting data for synchronized reading offline.
