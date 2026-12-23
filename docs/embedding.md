# Embed kittencpp in a C++23 app

Link the `kitten` CMake target and include [`kitten.hpp`](../include/kitten.hpp). Pass the path to the [model directory](build.md) to `kitten::Engine`. Reuse an engine across requests, calling it from one thread at a time.

## Generate a recording

```cpp
kitten::Engine engine("build-check/model");
auto speech = engine.speak("Hello, world!", "danny", 1.0f);
// speech.samples: mono float32 in [-1, 1]
for (const auto& word : speech.words) {
    double seconds = double(word.begin_sample) / kitten::sample_rate;
    // Schedule a highlight for [word.begin_byte, word.end_byte) at seconds.
}
```

`speak` assembles the whole recording in memory. Each word has a byte range in the original UTF-8 document and a sample range in the complete recording. Both ranges exclude their end. See [word timings](usage.md#word-timings) for Markdown examples.

## Stream long documents

Use `engine.stream(text, voice, speed, callback)` to receive a `kitten::Speech&&` per chunk. Byte offsets still refer to the original document. Sample positions start at zero in each chunk. Add the number of samples already emitted to each position for a continuous timeline.

Both methods accept a [reading profile](usage.md#reading-profiles) as their final argument. The default is `kitten::ReadingProfile::adaptive`. For example:

```cpp
engine.stream(text, "danny", 1.0f, callback, kitten::ReadingProfile::interactive);
auto recording = engine.speak(text, "danny", 1.0f, kitten::ReadingProfile::narration);
```

Each call plans the same chunk boundaries for the same document and profile, independent of callback timing. Interactive mode looks for a Markdown block or sentence end after 36 tokens and aims to stay within 104 tokens. Narration uses 110 and 240 respectively. Adaptive switches from interactive to narration after the first chunk.

The planner looks ahead to avoid leaving fewer than 24 tokens (interactive) or 48 tokens (narration) at the end. If the passage exceeds the target without a suitable block or sentence break, the planner tries clause punctuation, then a word boundary. A single long pronunciation can exceed the target; the 512-token model limit includes padding.

After the first chunk, the engine checks the waveform for speech inside the model's predicted leading silence. It keeps a 25 ms lead-in when available and moves the first highlight to the frame containing the early sound. Use the timings returned with each recording: small variations in the waveform can change how much padding is trimmed.

## Model details

The model receives phoneme IDs, a 256-float voice vector selected by token count and a speed value (0.5–2). Each duration frame represents 600 samples at 24 kHz. The engine checks that the durations cover the raw waveform before trimming padding. Word ranges describe predicted timing; actual speech boundaries can differ.

The NPZ reader accepts the specific little-endian float32 NPY layout in the tested English voice pack. Other packs and model versions are untested.
