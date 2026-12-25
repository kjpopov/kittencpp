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
        lines = result.stdout.splitlines()
        header = b"word\tbegin_byte\tend_byte\tbegin_sample\tend_sample"
        if lines[0] != header + (b"\tsource" if "--sources" in args else b""):
            raise RuntimeError(f"Unexpected timing header: {lines[0]!r}")
        return [row.split(b"\t") for row in lines[1:]]

    reference = rows("I reed the ay pee eye.")
    actual = rows("--dictionary", words, "--profile", "adaptive", "I read the A**PI**.")
    if len(actual) != 4 or actual[-1][:3] != [b"A**PI", b"11", b"16"]:
        raise RuntimeError(f"Unexpected source ranges: {actual!r}")
    expected = [row[3:] for row in reference[:3]] + [[reference[3][3], reference[-1][4]]]
    if [row[3:] for row in actual] != expected:
        raise RuntimeError("Overrides do not match the equivalent spoken phrase")

    passage = "I read every day. I read yesterday."
    actual = rows("--sources", passage)
    reference = rows("I reed every day. I red yesterday.")
    if ([row[-1] for row in actual if row[0] == b"read"] != [b"context", b"builtin"] or
            [row[3:5] for row in actual] != [row[3:] for row in reference]):
        raise RuntimeError(f"Unexpected contextual readings or timings: {actual!r}")

    # Test all tiers in one sentence. Each layer supplies a distinct reading
    # even where lower-priority files also define the same word.
    app = Path(directory) / "app.dict"
    first = Path(directory) / "first.dict"
    second = Path(directory) / "second.dict"
    app.write_bytes(header + b"one say blue")
    words.write_bytes(header + b"one say red\nTWO say green")
    first.write_bytes(header + b"two say red\nthree say yellow")
    second.write_bytes(header + b"three say red\nfour say white")
    layers = ["--pack", first, "--dictionary", words, "--pack", second, "--application-dictionary", app]
    text = "One two th**ree** four five."
    reference = rows("Blue green yellow white five.")
    actual = rows("--sources", *layers, text)
    if [row[-1] for row in actual] != [b"application", b"user", b"pack:1", b"pack:2", b"builtin"]:
        raise RuntimeError(f"Unexpected pronunciation sources: {actual!r}")
    if [row[3:5] for row in actual] != [row[3:] for row in reference]:
        raise RuntimeError("Pronunciation precedence changed the spoken words")
    if rows(*layers, text) != [row[:5] for row in actual]:
        raise RuntimeError("Source reporting changed the default timings")
    fallback = rows("--sources", "englishonly zxq 12 + one.")
    if [row[-1] for row in fallback] != [b"compound", b"spelling", b"generated", b"generated", b"builtin"]:
        raise RuntimeError(f"Unexpected fallback sources: {fallback!r}")

    tech = Path(__file__).resolve().parents[1] / "packs" / "technology.dict"
    keys = [line.split()[0] for line in tech.read_text(encoding="utf-8").splitlines()[1:] if line]
    packed = rows("--pack", tech, "--sources", " ".join(keys))
    if not keys or [row[0].decode() for row in packed if row[-1] == b"pack:1"] != keys:
        raise RuntimeError("Technology pack entries must resolve as single spoken words")

    defaults = rows("--pack", tech, "--sources", "API CLI JSON YAML NGINX")
    if [row[-1] for row in defaults] != [b"builtin", b"spelling", b"pack:1", b"pack:1", b"pack:1"]:
        raise RuntimeError(f"Unexpected technology pack readings: {defaults!r}")

    original = wav.read_bytes()
    for path in [app, first, second]:
        copy = path.read_bytes()
        same = subprocess.run([*command, path, *layers, "Hi"], capture_output=True)
        if same.returncode != 1 or path.read_bytes() != copy:
            raise RuntimeError("A layered dictionary was overwritten")
    second.write_bytes(header + b"one say red\nONE say white")
    invalid = subprocess.run([*command, wav, *layers, "Hi"], capture_output=True)
    if invalid.returncode != 1 or b"pack:2" not in invalid.stderr or b"line 3:" not in invalid.stderr:
        raise RuntimeError("A shadowed duplicate entry must still identify the offending file and line")
    if invalid.stdout or wav.read_bytes() != original:
        raise RuntimeError("Invalid domain pack changed the output")
    words.write_bytes(valid)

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
