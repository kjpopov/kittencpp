"""Check timing output alongside progress messages and on write failures."""

import os
import subprocess
import sys
import tempfile
from pathlib import Path


def check_failure(case, stdout, *, close_stdout=False):
    with tempfile.TemporaryDirectory() as directory:
        wav = Path(directory) / "article.wav"
        wav.write_bytes(b"original")
        command = [sys.argv[1], sys.argv[2], "eleanor", wav, "Hello, world!"]
        if close_stdout:
            command = ["sh", "-c", 'exec "$@" >&-', "sh", *command]
        result = subprocess.run(command, check=False, stdout=stdout, stderr=subprocess.PIPE)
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
    for args in [
        ["--profile"],
        ["--profile", "interactive"],
        ["--profile", "unknown", text],
        ["--hour-style"],
        ["--hour-style", "am-pm"],
        ["--hour-style", "unknown", text],
        ["--hour-style", "hundreds", "--hour-style", "am-pm", text],
    ]:
        result = subprocess.run(
            [sys.argv[1], sys.argv[2], "eleanor", wav, *args], check=False, capture_output=True
        )
        if result.returncode != 2 or wav.read_bytes() != original:
            raise RuntimeError(f"invalid option arguments accepted: {args}")

    def timings(*args):
        command = [sys.argv[1], sys.argv[2], "eleanor", wav, "--sources", *args]
        output = subprocess.run(command, check=True, capture_output=True).stdout
        return [line.split(b"\t") for line in output.splitlines()[1:]]

    default = timings("17:00")
    if timings("--hour-style", "hundreds", "17:00") != default:
        raise RuntimeError("Explicit hundreds style differs from the default")
    if len(default) == 1:  # Clock normalization requires the English grammar.
        spoken = timings("--hour-style", "am-pm", "17:00")
        reference = timings("5:00 PM")
        if spoken != [[b"17:00", b"0", b"5", *reference[0][3:]]] or spoken == default:
            raise RuntimeError(f"Unexpected AM/PM reading: {spoken!r}")

# Diagnostics must never end up inside the audio if descriptor 2 was closed.
with tempfile.TemporaryDirectory() as directory:
    wav = Path(directory) / "article.wav"
    result = subprocess.run(
        ["sh", "-c", 'exec "$@" 2>&-', "sh", sys.argv[1], sys.argv[2], "eleanor", wav, "Hello!"],
        stdout=subprocess.PIPE,
        check=True,
    )
    audio = wav.read_bytes()
    if (
        b"Hello\t" not in result.stdout
        or b"Chunks:" in audio
        or len(audio) != int.from_bytes(audio[4:8], "little") + 8
    ):
        raise RuntimeError("closed stderr: invalid WAV or missing timing output")
