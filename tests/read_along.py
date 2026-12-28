"""Check the standalone read-along artifact using only the standard library."""

import base64
import hashlib
import html
import io
import json
import sys
import wave
from pathlib import Path
from statistics import median

root = Path(sys.argv[1])
report = json.loads((root / "benchmark.json").read_text(encoding="utf-8"))
page = (root / "index.html").read_text(encoding="utf-8")
for tag in ("script", "style"):
    content = page.split(f"<{tag}>", 1)[1].split(f"</{tag}>", 1)[0]
    digest = base64.b64encode(hashlib.sha256(content.encode()).digest()).decode()
    assert f"{tag}-src 'sha256-{digest}'" in page
embedded = page.split('<div hidden id="data">', 1)[1].split("</div>", 1)[0]
data = json.loads(html.unescape(embedded))
assert report["sample_rate"] == data["rate"] == 24000
assert [clip["voice"] for clip in data["clips"]] == ["eleanor", "otis", "iris"]
for clip, example in zip(data["clips"], report["examples"], strict=True):
    assert example["text"] == clip["text"] and example["voice"] == clip["voice"]
    runs = example["runs"]
    assert all(0 < run["first_chunk_ms"] <= run["stream_ms"] for run in runs)
    assert example["median"]["stream_ms"] == median(r["stream_ms"] for r in runs)
    with wave.open(io.BytesIO(base64.b64decode(clip["wav"], validate=True))) as wav:
        assert (wav.getnchannels(), wav.getsampwidth(), wav.getframerate()) == (
            1,
            2,
            24000,
        )
        frames = wav.getnframes()
        assert frames / data["rate"] == runs[-1]["audio_s"]
        assert len(wav.readframes(frames)) == 2 * frames
    text = clip["text"].encode()
    last_byte = last_sample = 0
    labels = []
    for word in clip["words"]:
        assert last_byte <= word["begin"] < word["end"] <= len(text)
        assert last_sample <= word["start"] < word["stop"] <= frames
        labels.append(text[word["begin"] : word["end"]].decode())
        last_byte, last_sample = word["end"], word["stop"]
    if clip["voice"] == "eleanor":
        assert {"Café", "$12.50", "3.5 kg", "5:45 pm"} <= set(labels)
    elif clip["voice"] == "otis":
        assert [
            w["source"] for label, w in zip(labels, clip["words"]) if label == "read"
        ] == ["context", "builtin"]
    else:
        assert runs[-1]["chunks"] >= 2
        assert clip["words"][labels.index("lighthouse")]["chunk"] == 1
        assert clip["words"][labels.index("sunrise")]["chunk"] == 2
    print(f"Verified {clip['voice']}: {len(labels)} word ranges, {frames} samples")
