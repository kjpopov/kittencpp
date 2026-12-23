"""Check timing output alongside progress messages and on write failures."""

import os
from pathlib import Path
import subprocess
import sys
import tempfile


def check_failure(case, stdout, *, close_stdout=False):
    with tempfile.TemporaryDirectory() as directory:
        wav = Path(directory) / "article.wav"
        wav.write_bytes(b"original")
        command = [sys.argv[1], sys.argv[2], "eleanor", wav, "Hello, world!"]
        if close_stdout:
            command = ["sh", "-c", 'exec "$@" >&-', "sh", *command]
        result = subprocess.run(command, stdout=stdout, stderr=subprocess.PIPE)
        if result.returncode != 1 or b"Cannot write timings" not in result.stderr:
            raise RuntimeError(f"{case}: exit {result.returncode}, stderr: {result.stderr!r}")
        if wav.read_bytes() != b"original" or list(wav.parent.iterdir()) != [wav]:
            raise RuntimeError(f"{case}: replaced the WAV or left a temporary file")


with open(os.devnull, "rb") as readonly:
    check_failure("read-only stdout", readonly)

reader, writer = os.pipe()
os.close(reader)
with os.fdopen(writer, "wb") as broken_pipe:
    check_failure("broken pipe", broken_pipe)

check_failure("closed stdout", None, close_stdout=True)

# A terminal displays both streams together. Force a second chunk after the first sentence.
with tempfile.TemporaryDirectory() as directory:
    wav = Path(directory) / "article.wav"
    text = (
        "The committee reviewed the annual budget and decided that several important projects "
        "would continue through the coming winter season without further delay. "
        "Benchmark results were ready for the team to review in the morning."
    )
    result = subprocess.run(
        [sys.argv[1], sys.argv[2], "eleanor", wav, "--profile", "narration", text],
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        check=True,
    )
    if b" s\nBenchmark\t" not in result.stdout or b" s\nLoad: " not in result.stdout:
        raise RuntimeError(f"expected separate progress and timing lines: {result.stdout!r}")
    original = wav.read_bytes()
    for args in [["--profile"], ["--profile", "interactive"], ["--profile", "unknown", text]]:
        result = subprocess.run([sys.argv[1], sys.argv[2], "eleanor", wav, *args], capture_output=True)
        if result.returncode != 2 or wav.read_bytes() != original:
            raise RuntimeError(f"invalid profile arguments accepted: {args}")

# Diagnostics must never end up inside the audio if descriptor 2 was closed.
with tempfile.TemporaryDirectory() as directory:
    wav = Path(directory) / "article.wav"
    result = subprocess.run(
        ["sh", "-c", 'exec "$@" 2>&-', "sh", sys.argv[1], sys.argv[2], "eleanor", wav, "Hello!"],
        stdout=subprocess.PIPE,
        check=True,
    )
    audio = wav.read_bytes()
    if b"Hello\t" not in result.stdout or b"Chunks:" in audio or len(audio) != int.from_bytes(audio[4:8], "little") + 8:
        raise RuntimeError("closed stderr: invalid WAV or missing timing output")
