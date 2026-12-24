"""Check Mini's optional English fallback through the public CLI."""

from pathlib import Path
import subprocess
import sys
import tempfile


cli, model = sys.argv[1], Path(sys.argv[2])
with tempfile.TemporaryDirectory() as folder:
    root = Path(folder)
    output = root / "out.wav"
    custom = root / "replacement.onnx"
    custom.write_bytes((model / "g2p/english.onnx").read_bytes())

    def run(*args, directory=model, dest=output, success=True):
        proc = subprocess.run([cli, directory, "eleanor", dest, "--sources", *args], capture_output=True)
        if success:
            proc.check_returncode()
            return [line.split(b"\t") for line in proc.stdout.splitlines()[1:]]
        if proc.returncode <= 0 or proc.stdout:
            raise RuntimeError("Incompatible options or model accepted")

    sentence = "Pri**yanka** uses Jupyter and C**LI**."
    expected = [b"g2p", b"builtin", b"g2p", b"builtin", b"spelling"]
    default = run(sentence)
    if [row[-1] for row in default] != expected or default[0][:3] != [b"Pri**yanka", b"0", b"10"]:
        raise RuntimeError(f"Unexpected default readings: {default}")
    if run("--g2p-model", custom, sentence) != default:
        raise RuntimeError("Replacement changed pronunciation or timing")
    spelled = run("--no-g2p", sentence)
    if [row[-1] for row in spelled] != [b"spelling" if x == b"g2p" else x for x in expected]:
        raise RuntimeError("Cannot disable neural fallback")
    # Simulate a pre-G2P model directory and explicitly opt it in.
    old = root / "legacy"
    (old / "g2p").mkdir(parents=True)
    for name in ("voices_en.npz", "vocab.json", "kitten_tts_2_mini.onnx", "g2p/cmu_misaki_us.json"):
        (old / name).symlink_to((model / name).resolve())
    if run(sentence, directory=old) != spelled or run("--g2p-model", custom, sentence, directory=old) != default:
        raise RuntimeError("Legacy model selection failed")
    words = root / "names.dict"
    words.write_text("kitten-dictionary 1\nPriyanka say red\n", encoding="utf-8")
    if run("--dictionary", words, sentence)[0][-1] != b"user":
        raise RuntimeError("Neural fallback displaced user dictionary")
    original = output.read_bytes()
    run("--no-g2p", "--g2p-model", custom, sentence, success=False)
    run("--g2p-model", root / "missing", sentence, success=False)
    run("--g2p-model", custom, sentence, dest=custom, success=False)
    if custom.read_bytes() != (model / "g2p/english.onnx").read_bytes():
        raise RuntimeError("Model file overwritten")
    # A loadable graph with an incompatible protocol must also be rejected.
    old_version = custom.read_bytes().replace(b"kittencpp.g2p\x12\x011", b"kittencpp.g2p\x12\x012")
    custom.write_bytes(old_version)
    run("--g2p-model", custom, sentence, success=False)
    custom.write_bytes(b"invalid model")
    run("--g2p-model", custom, sentence, success=False)
    if output.read_bytes() != original:
        raise RuntimeError("Failed request replaced existing recording")
