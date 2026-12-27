"""Exercise offline discovery from an unrelated working directory."""

import os
import pwd
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

cli, model = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve()
with tempfile.TemporaryDirectory() as folder:
    root = Path(folder)
    env = dict(os.environ, HOME=str(root), XDG_CACHE_HOME=str(root / "cache"))
    bundle = root / "Moved model é"
    env["KITTEN_MODEL_DIR"] = str(root / "ignored")
    output = root / "speech.wav"

    def run(directory=None, *, error=None, dest=output):
        if directory is None:
            directory = f"@mini:{bundle}"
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

    # An inherited environment must never redirect the default cache. If the
    # account already has a bundle, avoid touching it during this test.
    try:
        home = Path(pwd.getpwuid(os.geteuid()).pw_dir)
    except KeyError:
        home = None
    if home is None or not home.is_absolute() or not home.is_dir():
        run("@mini", error="@mini:/absolute/path")
    else:
        cache = home / ("Library/Caches" if sys.platform == "darwin" else ".cache")
        default = (cache / "kittencpp/mini-en-v1").resolve()
        if not default.exists():
            run("@mini", error=str(default))
            env.pop("KITTEN_MODEL_DIR")
            run("@mini", error=str(default))
            env.pop("XDG_CACHE_HOME")
            run("@mini", error=str(default))

    run("@mini:relative", error="absolute")
    run("@mini:", error="absolute")
    run(error="kitten_tts_2_mini.onnx")
    shutil.copytree(model, bundle)
    reference = run()
    bundle = bundle.rename(root / "Relocated bundle")
    if run() != reference or run(bundle) != reference:
        raise RuntimeError("Moving the bundle changed timings")
    env["KITTEN_MODEL_DIR"] = str(bundle)
    run(f"@mini:{root / 'missing'}", error="kitten_tts_2_mini.onnx")
    # Resolve a linked cache before checking paths inside the bundle.
    linked = root / "linked cache"
    linked.symlink_to(bundle.parent, target_is_directory=True)
    if run(f"@mini:{linked / bundle.name}") != reference:
        raise RuntimeError("Linked cache changed timings")
    original = output.read_bytes()
    # Even a byte-identical file outside the requested directory is disallowed.
    link = bundle / "vocab.json"
    target = link.rename(root / "outside.json")
    link.symlink_to(target)
    run(error="vocab.json")
    link.unlink()
    target.replace(link)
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

    # A damaged Conan package must leave the installed bundle intact.
    grammar = root / "package/kitten_text_processing"
    shutil.copytree(bundle / "share", grammar.parent)
    notice = grammar.parent / "licenses/kitten_text_processing/NOTICE"
    notice.write_bytes(b"damaged package")
    installed = bundle / "share/licenses/kitten_text_processing/NOTICE"
    before = installed.read_bytes()
    stage = Path(__file__).resolve().parents[1] / "cmake/Mini.cmake"
    script = root / "stage.cmake"
    script.write_text(
        'cmake_minimum_required(VERSION 3.20)\ninclude("${MINI_MODULE}")\n'
    )

    def configure(directory, error=None):
        result = subprocess.run(
            [
                sys.argv[3],
                f"-DMINI_MODULE={stage}",
                "-DKITTEN_CONAN=ON",
                "-DKITTEN_STAGE_MINI=ON",
                f"-DKITTEN_MODEL_DIR={directory}",
                f"-DKittenTextProcessing_DATA_DIR={grammar}",
                "-P",
                script,
            ],
            cwd=root,
            capture_output=True,
            text=True,
            check=False,
        )
        if error is None:
            result.check_returncode()
        elif result.returncode == 0 or error not in result.stderr:
            raise RuntimeError(f"Expected staging error {error}: {result}")

    configure(bundle, "Unexpected Mini asset checksum")
    if installed.read_bytes() != before:
        raise RuntimeError("Failed staging replaced the installed notice")

    # A linked package source is copied. A link in the bundle would survive staging.
    notice.unlink()
    source = root / "source notice"
    source.write_bytes(before)
    notice.symlink_to(source)
    installed.unlink()
    configure(linked / bundle.name)
    if installed.is_symlink() or run() != reference:
        raise RuntimeError("Staged bundle cannot be used directly")
    for name in ("vocab.json", "g2p", "share/licenses"):
        path = bundle / name
        saved = path.rename(root / "saved")
        path.symlink_to(saved, target_is_directory=saved.is_dir())
        run(error=name)
        configure(bundle, "Linked Mini asset")
        path.unlink()
        saved.replace(path)

    # configure_file treats an existing directory as a container for its input.
    # A collision on the last file must fail before an earlier file is copied.
    earlier = bundle / "share/kitten_text_processing/en/metadata.json"
    earlier.unlink()
    installed.unlink()
    installed.mkdir()
    configure(bundle, "Mini asset path is a directory")
    if earlier.exists() or any(installed.iterdir()):
        raise RuntimeError("Staging wrote files before rejecting a directory collision")
    installed.rmdir()
    configure(bundle)
    if run() != reference:
        raise RuntimeError("Restaging after a directory collision changed timings")

    # A blocked parent of a later notice must leave the installed grammar intact.
    licenses = bundle / "share/licenses"
    licenses.rename(root / "saved licenses")
    licenses.write_bytes(b"blocked")
    earlier.write_bytes(b"previous metadata")
    configure(bundle, "Mini asset parent is not a directory")
    if (
        earlier.read_bytes() != b"previous metadata"
        or licenses.read_bytes() != b"blocked"
    ):
        raise RuntimeError("Staging modified files before rejecting a blocked parent")
    licenses.unlink()
    configure(bundle)
    if run() != reference:
        raise RuntimeError("Restaging after a blocked parent changed timings")
