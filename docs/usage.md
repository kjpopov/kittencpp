# Read a document aloud

After [building kittencpp](build.md), run these examples from the repository root. The CLI writes a mono 24 kHz PCM16 WAV, prints tab-separated word timings to stdout and writes one progress line per chunk to stderr.

```sh
./build-check/release/kittencpp build-check/model eleanor hello.wav 'Hello, world!' > words.tsv
./build-check/release/kittencpp build-check/model danny article.wav --file article.md > article.tsv
./build-check/release/kittencpp build-check/model iris notes.wav - < notes.md > notes.tsv
```

Use a trusted model directory or [`@mini` or `@mini:/absolute/path` for verified offline discovery](build.md#offline-model-discovery). Use `-` to read from stdin. Redirect stdout to `/dev/null` if you only want the recording.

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

On Apple Silicon, the speech model uses up to six inference threads when the fastest CPU cluster has more than four cores. Other hosts and Macs without that hardware information keep the four-thread default. This setting applies to each engine, including the Python and C bindings.

## Pronunciation dictionaries

Use a local dictionary to change how a word sounds while keeping one highlight for the original spelling. For example, make “read” rhyme with “reed” and spell out “API”:

```sh
cat > build-check/words.dict <<'EOF'
kitten-dictionary 1
API say ay pee eye
read phones ɹˈid
EOF
./build-check/release/kittencpp build-check/model eleanor build-check/example.wav \
  --dictionary build-check/words.dict 'I read the A**PI**.'
```

The last timing row covers `A**PI` in the source and all three spoken letters in the recording. You can combine `--dictionary` and `--profile` in either order before the text, `--file` or `-`.

### Layer dictionaries and domain packs

Try the optional [technology pack](../packs/technology.dict) with a technical document:

```sh
./build-check/release/kittencpp build-check/model eleanor build-check/tech.wav \
  --pack packs/technology.dict --sources 'The API returns JSON.'
```

In this example, the model supplies API (`builtin`) and the pack reads JSON as “Jason” (`pack:1`). The pack leaves CLI to the engine’s letter-by-letter spelling.

Add any of these options before the input. The first matching word wins in this order:

1. `--application-dictionary FILE` for readings required by an application.
2. `--dictionary FILE` for your personal preferences.
3. `--pack FILE` for domain vocabulary. Repeat this option to load more packs. Earlier packs take priority.
4. The model's built-in English dictionary with [contextual pronunciation](#contextual-pronunciation), then compound splitting, [neural pronunciation](#unfamiliar-words) when available, and spelling.

All files are local version 1 dictionaries. The engine checks every entry, even when another file takes priority. For example, to read SQL as “sequel”, add `SQL say sequel` to your personal dictionary. You can keep using the technology pack unchanged.

`--sources` adds a `source` column to the timing rows: `application`, `user`, `pack:1` (first pack), `pack:2` (second pack), `builtin`, `context`, `compound`, `g2p`, `spelling` or `generated` (numbers, symbols and normalized phrases). The default output keeps its five columns.

### Dictionary format, version 1

Save a UTF-8 file up to 1 MiB with `kitten-dictionary 1` on line 1. Use LF or CRLF and single spaces between fields. Empty lines after the header are fine. Each entry has one of two forms:

- `WORD say WORDS` reads one or more words directly from the built-in English dictionary. These lookups ignore overrides, so entries cannot refer to each other.
- `WORD phones PHONEMES` supplies Mini's case-sensitive English symbols. Use a single space between spoken words. Place stress marks (`ˈ`, `ˌ`) before a sound. The accepted symbols come from the model's English lexicon: `AIOTWYbdfhijklmnpstuvwzæðŋɑɔəɛɜɡɪɹʃʊʌʒʤʧˈˌθᵊᵻ`.

Write dictionary words with 1–32 ASCII letters or internal straight apostrophes. Matching ignores case and follows the reader's accent and apostrophe normalization, so `cafe` matches “Café”. Overrides apply to source words, including inline code. They leave the words generated for numbers, symbols and normalized phrases unchanged.

Each pronunciation must fit in 508 model tokens including spaces and stress marks. The first invalid entry stops loading with its line number, including duplicate words, unknown respellings and unsupported symbols. Use separate paths for the dictionary, WAV and timing output.

## Contextual pronunciation

In `Ask Dr. Rivera and Prof. Chen.` the reader says “Doctor” and “Professor.” It also recognizes `Mr.` (mister), `Mrs.` (missus) and `Ms.` (miz). Each title includes the period in its highlight. The name has its own highlight, and the period creates no sentence break. The pronunciation source is `context` unless a dictionary overrides the title’s letters, such as `dr`.

Use the capitalization shown and a single space, nonbreaking space or tab before a capitalized name. The title and name must be in the same text run, such as a single link label. Inline code stays literal. This rule uses capitalization as a clue and can misread a street address followed by another sentence, such as “Oak Dr. Next stop…”

The engine uses nearby words to choose between common readings of **read**, **lead** and **wind**. Try both tenses in the same recording:

```sh
./build-check/release/kittencpp build-check/model eleanor build-check/context.wav \
  --sources 'I read every day. I read yesterday.'
```

The first “read” rhymes with “reed” (`context`); the second rhymes with “red” (`builtin`). Other examples include “lead the team” vs. “lead paint” and “a cold wind” vs. “wind the clock”.

These rules look up to four words back and six ahead. They stop at pauses, inline code and generated phrases. They work across audio chunks and when resuming at a word. Ambiguous phrases can still sound wrong: “I read the book” defaults to the past tense. Application, user and pack entries always take priority. The rules work with or without neural pronunciation.

## Unfamiliar words

The standard build enables Mini's local English grapheme-to-phoneme (G2P) model. Try the same sentence with and without it:

```sh
./build-check/release/kittencpp build-check/model eleanor build-check/names.wav --sources 'Priyanka uses Jupyter and CLI.'
./build-check/release/kittencpp build-check/model eleanor build-check/letters.wav --sources --no-g2p 'Priyanka uses Jupyter and CLI.'
```

`Priyanka` and `Jupyter` use `g2p` by default. `CLI` stays spelled out. After dictionary and compound lookup, the engine tries G2P on words of at least three characters with a lowercase letter and a vowel (including Y). This keeps unknown all-caps initialisms spelled out. The model sees one word at a time. Add a dictionary entry to correct a name or force a particular reading of a known word.

Older model directories without `g2p/english.onnx` keep spelling. Use `--g2p-model FILE` to load a [compatible replacement](g2p.md) from a trusted local path. Choose either that option or `--no-g2p`. A missing explicit file or incompatible model stops loading before synthesis.

## Voices

Replace `eleanor` with any of the 11 English voices: `eleanor`, `martha`, `serena`, `iris`, `grace`, `edith`, `diana`, `otis`, `vincent`, `max`, `danny`.

## What gets read

All input modes use the same Markdown parser. It reads headings, list items, table cells, link labels and inline code. It skips link destinations, fenced and indented code blocks, raw HTML blocks and most standalone URLs. Unknown symbols such as emoji are ignored. A document with no speakable English text produces an error.

Markdown character references are decoded once. `&#65;` reads as “A” and `caf&eacute;` reads like `café` with one timing row for the full source spelling. Unknown names, escaped ampersands and inline code stay literal. A standalone `&` reads as “and.”

In prose, `v1.2.3` reads “version one point two point three” and `V3.12` reads “version three point twelve.” Each version has one highlight. Selecting a dot or any digit resumes at the start of the version. Use a standalone `v` or `V` prefix attached to two or three dot-separated numbers of up to six digits each. Leading zeros are spoken digit by digit. Inline code, bare decimals, and versions with prerelease or build suffixes keep their basic readings.

Write a multiplier as a number followed immediately by `×` or lowercase `x`. Both `1.5×` and `1.5x` read “one point five times” with one highlight. Selecting the suffix resumes at the number. This also works with `1.5&times;`. Inline code and expressions with a second numeric operand, such as `2×3` or `2x 3`, keep their separate readings.

## English grammar

With the bundled grammar, the default Conan build reads prices prefixed with `$`, `£` or `€`, clock times, ISO calendar dates, and common metric measurements and ranges.

```markdown
Pay **$12.50** at [5:45 pm](https://example.org) for 3.5 kg.
```

You'll hear “Pay twelve dollars fifty cents at five forty five PM for three point five kilograms.” Each expression gets one timing row spanning the full spoken phrase. The byte range covers the original expression, including any internal emphasis markers or character references.

Use `am`/`pm` or `AM`/`PM` for 12-hour times. For a 24-hour clock, use two digits each for hours and minutes (`00:00` through `23:59`). Selecting either part highlights the entire time. Times with seconds, single-digit hours without AM/PM, and invalid times keep their basic number readings.

Choose how bare whole hours sound with `--hour-style` before the input:

```sh
./build-check/release/kittencpp build-check/model otis build-check/train.wav --hour-style am-pm 'Depart at 14:05 and arrive at 17:00.'
```

| Style | `07:00` | `17:00` |
| --- | --- | --- |
| `hundreds` (default) | oh seven hundred | seventeen hundred |
| `am-pm` | seven a.m. | five p.m. |

Both styles keep “midnight” for `00:00`, “noon” for `12:00`, and “fourteen oh five” for `14:05`. Explicit AM/PM times keep their own reading. Selecting `am-pm` requires the English grammar; the CLI reports an error if it is unavailable.

Use `YYYY-MM-DD` for calendar dates from 1000 through 2999. For example, `2024-02-29` reads “February twenty ninth twenty twenty four.” Selecting any digit resumes at the start of the date. Invalid dates such as `2023-02-29` and ambiguous formats such as `02/03/2024` keep their basic number readings.

For measurements, use `mm`, `cm`, `m`, `km`, `mg`, `g`, `kg`, `ml`/`mL`, `l`/`L` or `ms`. Use a hyphen or en dash and put the shared unit at the end: `1.5–2 km` reads “one point five to two kilometers” with one highlight. Each value accepts up to nine whole digits, optional thousands separators and up to six decimal places. Rates such as `km/h` and squared units such as `m²` are outside this grammar.

Prices accept up to nine whole digits, optional thousands separators and one or two decimal places. A following `million`, `billion` or `trillion` stays in the same highlight: `$2.5 million` reads “two point five million dollars.” A single regular or nonbreaking space can separate the parts of an expression. Inline code and the manual build use basic number readings only.

## Word timings

The TSV columns are `word`, `begin_byte`, `end_byte`, `begin_sample` and `end_sample`. Ranges start at zero and exclude their end. Byte positions refer to the original UTF-8 document, including Markdown syntax. Sample positions refer to the complete WAV. Divide a sample position by 24,000 to get seconds. Timing is predicted and can differ from the audible word boundaries.

- `65%` has one timing row covering “sixty five percent.”
- `hel**lo**` is spoken as “hello” with one row covering bytes `[0, 7)`. The `word` column contains `hel**lo`, including the markers between the letters and excluding the closing markers.

## Limits and output files

- English only. Common Latin accents and curly apostrophes are normalized. The dictionary gives one pronunciation per entry. Unfamiliar words are split into two known words where possible (`englishonly` → “English only”), then handled by the [unfamiliar word fallback](#unfamiliar-words). Names and technical terms may sound unusual.
- Dates, versions and some units may need editing. Very long words and digit sequences can have multiple timing rows. The engine looks for sentence breaks and splits long passages at word boundaries to stay within 512 tokens per chunk. The rhythm can change at joins.
- The CLI accepts up to 1 MiB of UTF-8 input and writes audio one chunk at a time. The WAV size limit is 4 GiB. The new WAV is owner-only, even when replacing a previously shared file.
- Use separate paths for the document, WAV and TSV. The CLI replaces the WAV only after successful synthesis and timing output. If a timing write or flush fails, discard any partial TSV. The destination WAV remains unchanged.
