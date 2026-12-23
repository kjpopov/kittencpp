# Read a document aloud

After [building kittencpp](build.md), run these examples from the repository root. The CLI writes a mono 24 kHz PCM16 WAV, prints tab-separated word timings to stdout and writes one progress line per chunk to stderr.

```sh
./build-check/release/kittencpp build-check/model eleanor hello.wav 'Hello, world!' > words.tsv
./build-check/release/kittencpp build-check/model danny article.wav --file article.md > article.tsv
./build-check/release/kittencpp build-check/model iris notes.wav - < notes.md > notes.tsv
```

Use `-` to read from stdin. Redirect stdout to `/dev/null` if you only want the recording.

## Reading profiles

Choose a profile after the WAV path and before the text, `--file` or `-`:

```sh
./build-check/release/kittencpp build-check/model danny article.wav --profile narration --file article.md > article.tsv
```

- `adaptive` (default) starts with a short chunk, then uses longer chunks for the rest of the document.
- `interactive` keeps chunks short throughout, so a reader can receive audio and timings more frequently.
- `narration` uses longer chunks from the start. Try it for a recording with fewer pauses between chunks.

The engine looks for paragraph and sentence breaks, then clause punctuation such as commas or semicolons. It can keep a short ending with the previous sentence. That can delay the first audio for a short passage. Profiles preserve words and source ranges, but rhythm and sample timings can differ. A normalized amount like `$12.50` stays together even when it exceeds a short chunk's target.

The CLI publishes the WAV when synthesis finishes. For playback as chunks arrive, use the [streaming API](embedding.md#stream-long-documents).

## Voices

Replace `eleanor` with any of the 11 English voices: `eleanor`, `martha`, `serena`, `iris`, `grace`, `edith`, `diana`, `otis`, `vincent`, `max`, `danny`.

## What gets read

All input modes use the same Markdown parser. It reads headings, list items, table cells, link labels and inline code. It skips link destinations, fenced and indented code blocks, raw HTML blocks and most standalone URLs. Unknown symbols such as emoji are ignored. A document with no speakable English text produces an error.

Markdown character references are decoded once. `&#65;` reads as “A” and `caf&eacute;` reads like `café` with one timing row for the full source spelling. Unknown names, escaped ampersands and inline code stay literal. A standalone `&` reads as “and.”

## English grammar

The default Conan build reads prices prefixed with `$`, `£` or `€`, 12-hour times with `am`/`pm` or `AM`/`PM`, and measurements in `kg`.

```markdown
Pay **$12.50** at [5:45 pm](https://example.org) for 3.5 kg.
```

You'll hear “Pay twelve dollars fifty cents at five forty five PM for three point five kilograms.” Each expression gets one timing row spanning the full spoken phrase. The byte range covers the original expression, including any internal emphasis markers or character references.

Prices accept up to nine whole digits, optional thousands separators and one or two decimal places. A following `million`, `billion` or `trillion` stays in the same highlight: `$2.5 million` reads “two point five million dollars.” A single regular or nonbreaking space can separate the parts of an expression. Inline code and the manual build use basic number readings only.

## Word timings

The TSV columns are `word`, `begin_byte`, `end_byte`, `begin_sample` and `end_sample`. Ranges start at zero and exclude their end. Byte positions refer to the original UTF-8 document, including Markdown syntax. Sample positions refer to the complete WAV. Divide a sample position by 24,000 to get seconds. Timing is predicted and can differ from the audible word boundaries.

- `65%` has one timing row covering “sixty five percent.”
- `hel**lo**` is spoken as “hello” with one row covering bytes `[0, 7)`. The `word` column contains `hel**lo`, including the markers between the letters and excluding the closing markers.

## Limits and output files

- English only. Common Latin accents and curly apostrophes are normalized. The dictionary gives one pronunciation per entry. Unfamiliar words are split into two known words where possible (`englishonly` → “English only”), otherwise spelled letter by letter. Names and technical terms may sound unusual.
- Dates, versions and some units may need editing. Very long words and digit sequences can have multiple timing rows. The engine looks for sentence breaks and splits long passages at word boundaries to stay within 512 tokens per chunk. The rhythm can change at joins.
- The CLI accepts up to 1 MiB of UTF-8 input and writes audio one chunk at a time. The WAV size limit is 4 GiB. The new WAV is owner-only, even when replacing a previously shared file.
- Use separate paths for the document, WAV and TSV. The CLI replaces the WAV only after successful synthesis and timing output. If a timing write or flush fails, discard any partial TSV. The destination WAV remains unchanged.
