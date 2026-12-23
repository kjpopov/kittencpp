# kittencpp roadmap

Check off each item in the PR that delivers it. Split larger items into smaller tasks as needed.

## Working today

- [x] Native C++23 inference with Kitten TTS 2 Mini and all 11 English voices.
- [x] Markdown, file and stdin input, basic number reading, compound splitting and spelling fallback.
- [x] Automatic chunking, streaming audio, WAV output and word timings tied to the original document.

## First fixes

- [ ] Read `hel**lo**` as one word while retaining its original byte range.
- [ ] Decode numeric and named HTML entities in Markdown, including `&#65;` and `&eacute;`.
- [ ] Preserve text after a literal ampersand in prose and inline code, e.g. `& hello;`.
- [ ] Report timing output failures before replacing the destination WAV. Test with unwritable stdout.
- [ ] Compare `stream` and `speak` timestamps directly across multiple chunks in the smoke test.

## English pronunciation and rhythm

- [ ] Add a native grapheme-to-phoneme fallback for unfamiliar words and names. Keep spelling for initialisms.
- [ ] Support custom pronunciations and choose readings from context, e.g. “I read yesterday” vs. “I read every day.”
- [ ] Expand abbreviations, dates, currencies, measurements, ranges and software versions.
- [ ] Improve pauses at headings, lists, tables and chunk boundaries. Compare long passages across voices.

## Quality and performance

- [x] Lock Conan dependencies and share build, lint, dependency and sanitizer checks between local development and CI.
- [ ] Build a small regression corpus for pronunciation, skipped words, long silences and timestamp drift against aligned speech.
- [ ] Benchmark startup, first audio, peak memory and real-time speed. Compare INT8 and INT4 model quality and performance.
- [ ] Test long documents, malformed input and interrupted writes in CI, including sanitizer builds.

## Integrations and releases

- [ ] Expose CLI speed control, voice listing and optional JSON word timestamps.
- [ ] Try streaming playback and synchronized highlighting in a screen reader.
- [ ] Evaluate additional Kitten language packs and their pronunciation requirements.
- [ ] Verify Linux and Windows builds alongside macOS. Publish installation instructions and release binaries.
- [x] Choose a project license: MIT or Apache-2.0, at your option.
- [ ] Include both license texts and document third-party notices before the first release.
