# Read along with three voices

[Open the player](https://kjpopov.github.io/kittencpp/) or [view the benchmark report](https://kjpopov.github.io/kittencpp/benchmark.json). No account is required. Each recording includes the word timings from the same synthesis run.

- **Eleanor · At the café.** Select `$12.50`, `3.5 kg` or `5:45 pm`. Each spoken phrase maps to one range in the original Markdown.
- **Otis · Two ways to read.** Select the first and second “read” to compare a habit with a past event.
- **Iris · Into the harbor.** Jump to “sunrise” and then back to “lighthouse” across a chunk boundary.

Use Tab and Enter to jump between words. Seeking replays the recorded audio. The line below the text shows each word’s byte range, playback time, chunk number and pronunciation source. Watch the source switch from `context` to `builtin` as Otis reads the two sentences.

## Offline playback

Sign in to GitHub and choose a [successful main CI run](https://github.com/kjpopov/kittencpp/actions/workflows/ci.yml?query=branch%3Amain+is%3Asuccess) for a merged PR in `kjpopov/kittencpp`. Under **Artifacts**, download **read-along** (available for 14 days). Extract the ZIP and open `index.html` to play all three recordings.

If a recent run succeeded but **read-along** is missing, GitHub may have linked the merge commit to its PR after CI checked it. Ask a maintainer to rerun CI on that commit once GitHub shows the link.

Only open a player from a build you trust. The HTML runs JavaScript even offline. Avoid HTML from pull request artifacts, including older downloads. See [how to review read-along changes](../../docs/CONTRIBUTING.md#review-read-along-changes).

## Generate the page and run the benchmark

Follow the [Python installation guide](../../docs/python.md#install-a-platform-wheel) to build and install a local wheel in `build-check/venv`. From the repository root:

```sh
build-check/venv/bin/python -I examples/read-along/generate.py --repeat 3
```

The generator prints the page's `file:` URL. It uses `build-check/model` and writes `index.html`, `benchmark.json` and an intermediate `recordings.json` in `build-check/read-along`. Override those paths with `--model` and `--output`. Run `./check.sh` to build and test the same example with a fresh wheel.

To rebuild the player from those recordings without running synthesis, use `python3 -I examples/read-along/generate.py --render-only`. CI uses this step to test the player in a separate browser job. Only the HTML and benchmark go into the final ZIP and GitHub Pages.

[generate.py](generate.py) loads the verified Mini bundle once. For each passage it warms up once, then measures the requested number of complete streams using the interactive profile at 1×. The page embeds the final run of each passage. The report includes individual measurements and medians:

- `engine_load_ms`: opening the engine and verifying the assets, once per process.
- `first_chunk_ms`: time from calling `stream` to entering the first Python callback. This excludes device latency and playback buffering.
- `stream_ms`: time until `stream` returns, including callbacks. WAV conversion and HTML generation happen outside the timer.
- `real_time_factor`: stream time divided by audio duration. A value of 0.2 means five seconds of audio took one second to generate.
- `peak_mib`: peak resident memory of the generator process through synthesis and WAV conversion, including Python and the retained clips.

Compare runs on the same machine with the same inputs, model and power settings. Record the Git revision with the report. CI runner performance varies.

## How highlighting works

Each chunk's word timings start at sample zero. The generator adds `chunk.sample_offset` to each range, then writes one mono WAV per passage. [player.html](player.html) is a template: the generator fills it with audio and timing data. The browser uses `TextEncoder` and `TextDecoder` for UTF-8 byte ranges, so the emoji and accent in `🍏 Café` don't shift later highlights. It compares the current audio sample with each half-open word interval and clears the highlight during pauses.
