"""Time the public Python streaming API and build an offline read-along page."""

import argparse
import base64
import hashlib
import html
import io
import json
import platform
import resource
import sys
import wave
from array import array
from importlib.metadata import version
from pathlib import Path
from statistics import median
from time import perf_counter

EXAMPLES = [
    (
        "At the café",
        "eleanor",
        "Select the price, weight or time. Each spoken phrase gets one highlight.",
        "🍏 Café menu. Pay **$12.50** for 3.5 kg of apples. Pick them up at 5:45 pm.",
    ),
    (
        "Two ways to read",
        "otis",
        "Play each “read” to hear how the tense changes its pronunciation.",
        (
            "I read every morning. Yesterday I read a story about a ship. "
            "A cold wind filled the sails as the sun rose over the harbor."
        ),
    ),
    (
        "Into the harbor",
        "iris",
        "Jump to “sunrise” in the second chunk. Its timing includes the first chunk.",
        (
            "The lighthouse blinked twice. The little boat slipped past the rocks. "
            "By sunrise, the crew could see the blue roofs of the village."
        ),
    ),
]


def measure(engine, text, voice):
    chunks = []
    first = None

    def receive(chunk):
        nonlocal first
        if first is None:
            first = perf_counter()
        chunks.append(chunk)

    start = perf_counter()
    engine.stream(text, voice, receive, profile="interactive")
    elapsed = perf_counter() - start
    if first is None:
        raise RuntimeError("No audio received")
    duration = sum(len(chunk.samples) for chunk in chunks) / engine.sample_rate
    return chunks, {
        "first_chunk_ms": round((first - start) * 1000, 2),
        "stream_ms": round(elapsed * 1000, 2),
        "audio_s": duration,
        "real_time_factor": round(elapsed / duration, 4),
        "chunks": len(chunks),
    }


def recording(text, chunks, rate):
    source = text.encode()
    pcm = array("h")
    words = []
    for number, chunk in enumerate(chunks, start=1):
        offset = chunk.sample_offset
        if offset != len(pcm):
            raise ValueError("Discontinuous stream")
        pcm.extend(max(-32768, min(32767, round(x * 32768))) for x in chunk.samples)
        for word in chunk.words:
            start = offset + word.begin_sample
            stop = offset + word.end_sample
            if not offset <= start < stop <= len(pcm):
                raise ValueError("Word outside audio chunk")
            a, b = word.begin_byte, word.end_byte
            if source[a:b].decode() != word.text:
                raise ValueError("Word disagrees with source")
            words.append(
                {
                    "begin": a,
                    "end": b,
                    "start": start,
                    "stop": stop,
                    "chunk": number,
                    "source": word.source,
                }
            )

    if sys.byteorder == "big":
        pcm.byteswap()
    buffer = io.BytesIO()
    with wave.open(buffer, "wb") as audio:
        audio.setparams((1, 2, rate, 0, "NONE", ""))
        audio.writeframes(pcm.tobytes())
    return words, base64.b64encode(buffer.getvalue()).decode("ascii")


def generate(model, repeat, output):
    from kittencpp import Engine

    selector = f"@mini:{model.resolve(strict=True)}"
    start = perf_counter()
    with Engine(selector) as engine:
        load_ms = (perf_counter() - start) * 1000
        report = {
            "package": version("kittencpp"),
            "python": platform.python_version(),
            "platform": platform.platform(),
            "model": "mini-en-v1",
            "profile": "interactive",
            "speed": 1.0,
            "sample_rate": engine.sample_rate,
            "engine_load_ms": round(load_ms, 2),
            "examples": [],
        }
        clips = []
        for title, voice, cue, text in EXAMPLES:
            measure(engine, text, voice)  # One warm-up per fixture.
            runs = []
            for _ in range(repeat):
                chunks, stats = measure(engine, text, voice)
                runs.append(stats)
            words, wav = recording(text, chunks, engine.sample_rate)
            item = {"title": title, "voice": voice, "text": text, "runs": runs}
            item["median"] = {key: median(run[key] for run in runs) for key in runs[0]}
            report["examples"].append(item)
            clips.append(
                {
                    "title": title,
                    "voice": voice,
                    "text": text,
                    "cue": cue,
                    "words": words,
                    "wav": wav,
                }
            )
            print(f"{voice}: {item['median']['first_chunk_ms']:.1f} ms to first chunk")

    # ru_maxrss includes Python, the engine and the recordings held so far.
    peak = resource.getrusage(resource.RUSAGE_SELF).ru_maxrss
    report["peak_mib"] = round(
        peak / (1024**2 if sys.platform == "darwin" else 1024), 2
    )
    output.mkdir(parents=True, exist_ok=True)
    (output / "benchmark.json").write_text(
        json.dumps(report, indent=2) + "\n", encoding="utf-8"
    )
    (output / "recordings.json").write_text(
        json.dumps({"rate": report["sample_rate"], "clips": clips}), encoding="utf-8"
    )


def render(output):
    recordings = json.loads((output / "recordings.json").read_text(encoding="utf-8"))
    template = Path(__file__).with_name("player.html").read_text(encoding="utf-8")
    # Allow only the player's own script and stylesheet, including offline.
    for tag in ("script", "style"):
        content = template.split(f"<{tag}>", 1)[1].split(f"</{tag}>", 1)[0]
        digest = hashlib.sha256(content.encode()).digest()
        template = template.replace(
            "{{" + tag + "}}", base64.b64encode(digest).decode()
        )
    payload = html.escape(json.dumps(recordings))
    page = output / "index.html"
    page.write_text(template.replace("<!-- recordings -->", payload), encoding="utf-8")
    print(page.resolve().as_uri())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--model", type=Path, default=Path("build-check/model"))
    parser.add_argument("--output", type=Path, default=Path("build-check/read-along"))
    parser.add_argument("--repeat", type=int, default=3)
    parser.add_argument(
        "--render-only",
        action="store_true",
        help="reuse recordings.json in the output directory",
    )
    args = parser.parse_args()
    if args.repeat < 1:
        parser.error("--repeat must be positive")
    if not args.render_only:
        generate(args.model, args.repeat, args.output)
    render(args.output)
