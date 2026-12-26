"""Exercise offline discovery from an unrelated working directory."""

import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

cli, model = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve()
with tempfile.TemporaryDirectory() as folder:
    root = Path(folder)
    env = dict(os.environ, HOME=str(root), XDG_CACHE_HOME=str(root / "cache"))
    env.pop("KITTEN_MODEL_DIR", None)
    bundle = root / "cache/kittencpp/mini-en-v1"
    output = root / "speech.wav"

    def run(directory="@mini", *, error=None, dest=output):
        result = subprocess.run(
            [cli, directory, "eleanor", dest, "--sources", "Pay **$12.50** now."],
            check=False,
            env=env,
            cwd=root,
            capture_output=True,
            text=True,
        )
        if error:
            if result.returncode != 1 or result.stdout or error not in result.stderr:
                raise RuntimeError(f"Expected {error}: {result}")
            return
        result.check_returncode()
        rows = [line.split("\t") for line in result.stdout.splitlines()[1:]]
        if (
            len(rows) != 3
            or rows[1][:3] != ["$12.50", "6", "12"]
            or rows[1][-1] != "generated"
        ):
            raise RuntimeError(f"Lost the price: {rows}")
        return rows

    run(error="kitten_tts_2_mini.onnx")
    shutil.copytree(model, bundle)
    reference = run()
    bundle = bundle.rename(root / "Moved model é")
    env["KITTEN_MODEL_DIR"] = str(bundle)
    if run() != reference:
        raise RuntimeError("Moving the bundle changed timings")
    env["KITTEN_MODEL_DIR"] = "relative"
    run(error="absolute")
    if run(bundle) != reference:
        raise RuntimeError("Explicit model directory did not take precedence")
    # A configured but incomplete bundle must not fall back to the user cache.
    env.pop("XDG_CACHE_HOME")
    cache = root / ("Library/Caches" if sys.platform == "darwin" else ".cache")
    default = cache / "kittencpp/mini-en-v1"
    default.parent.mkdir(parents=True, exist_ok=True)
    default.symlink_to(bundle, target_is_directory=True)
    env["KITTEN_MODEL_DIR"] = ""
    if run() != reference:
        raise RuntimeError("Default user cache did not resolve the same model")
    env["KITTEN_MODEL_DIR"] = str(root / "missing")
    run(error="kitten_tts_2_mini.onnx")
    env["KITTEN_MODEL_DIR"] = str(bundle)
    original = output.read_bytes()
    for name in (
        "vocab.json",
        "g2p/english.onnx",
        "share/kitten_text_processing/en/tagger.fst",
    ):
        path = bundle / name
        run(error="WAV path", dest=path)
        saved = path.rename(root / "saved")
        run(error=name)
        data = saved.read_bytes()
        path.write_bytes(data[:-1] + bytes([data[-1] ^ 1]))
        run(error=name)
        saved.replace(path)
    if output.read_bytes() != original:
        raise RuntimeError("A failed load replaced the recording")
