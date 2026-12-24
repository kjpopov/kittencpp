"""Exercise the pronunciation file through the CLI and the real English model."""

from pathlib import Path
import subprocess
import sys
import tempfile


with tempfile.TemporaryDirectory() as directory:
    words = Path(directory) / "words.dict"
    wav = Path(directory) / "example.wav"
    command = [sys.argv[1], sys.argv[2], "eleanor"]
    header = b"kitten-dictionary 1\r\n"
    valid = header + "API say ay pee eye\r\nread phones ɹˈid".encode()
    words.write_bytes(valid)

    def rows(*args):
        result = subprocess.run([*command, wav, *args], capture_output=True, check=True)
        return [row.split(b"\t") for row in result.stdout.splitlines()[1:]]

    reference = rows("I reed the ay pee eye.")
    actual = rows("--dictionary", words, "--profile", "adaptive", "I read the A**PI**.")
    if len(actual) != 4 or actual[-1][:3] != [b"A**PI", b"11", b"16"]:
        raise RuntimeError(f"Unexpected source ranges: {actual!r}")
    expected = [row[3:] for row in reference[:3]] + [[reference[3][3], reference[-1][4]]]
    if [row[3:] for row in actual] != expected:
        raise RuntimeError("Overrides do not match the equivalent spoken phrase")

    original = wav.read_bytes()
    same = subprocess.run([*command, words, "--dictionary", words, "Hi"], capture_output=True)
    if same.returncode != 1 or words.read_bytes() != valid:
        raise RuntimeError("The dictionary and WAV paths must be different")
    for content, line in [
        (b"kitten-dictionary 2\n", 1),
        (header + b"\nread say abcdxqz", 3),
        (valid + b"\napi say see", 4),
        (header + b"api phonemes eye", 2),
        (header + b"bad-key say hello", 2),
        (header + b"api say ay  pee", 2),
        (header + b"api phones ", 2),
        (header + b"api phones i!", 2),
        (header + "api phones iˈ".encode(), 2),
        (header + "api phones ˈˈi".encode(), 2),
        (header + b"api phones i  i", 2),
        (header + b"api phones i ", 2),
        (header + b"a" * 33 + b" say hello", 2),
        (header + b"api phones i\x00", 2),
        (header + b"api phones i\xff", 2),
        (header + b"api phones " + b"i" * 509, 2),
    ]:
        words.write_bytes(content)
        result = subprocess.run([*command, wav, "--dictionary", words, "Hi"], capture_output=True)
        if result.returncode != 1 or f"line {line}:".encode() not in result.stderr:
            raise RuntimeError(f"Expected dictionary error on line {line}: {result.stderr!r}")
        if result.stdout or wav.read_bytes() != original:
            raise RuntimeError("An invalid dictionary changed the output")
