"""A failed build must leave earlier wheels intact and advertise no output."""

import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp).resolve()
    script = root / "check.sh"
    shutil.copy2(Path(__file__).resolve().parents[1] / "check.sh", script)
    dist = root / "build-check/dist"
    dist.mkdir(parents=True)
    other = dist / "other.whl"
    other.write_bytes(b"keep")
    # Stop before lint or the first download, without network access.
    for tool in ("uvx", "curl"):
        stub = root / tool
        stub.write_text("#!/bin/sh\nexit 42\n")
        stub.chmod(0o755)
    env = dict(os.environ, PATH=str(root) + os.pathsep + os.environ["PATH"])
    output = root / "step-output"
    env["GITHUB_OUTPUT"] = str(output)
    for mode in ("all", "wheel"):
        previous = dist / "kittencpp-old.whl"
        previous.write_bytes(b"previous")
        failed = subprocess.run([script, mode], env=env, check=False)
        assert failed.returncode == 42, failed
        assert previous.read_bytes() == b"previous", mode
        assert not output.exists(), mode
        assert other.read_bytes() == b"keep"

    # Simultaneous handoffs of identically named wheels must stay independently installable.
    publish = Path(__file__).resolve().parents[1] / "tools/publish_wheel.py"
    name = "kittencpp-0.1.0-py3-none-macosx_14_0_arm64.whl"
    builds = []
    for marker in (b"first", b"second"):
        stage = Path(tempfile.mkdtemp(dir=dist))
        wheel = stage / name
        wheel.write_bytes(marker)
        step = stage / "step-output"
        process = subprocess.Popen(
            [sys.executable, "-I", publish, wheel],
            cwd=root,
            env=dict(env, GITHUB_OUTPUT=str(step)),
            stdout=subprocess.PIPE,
            text=True,
        )
        builds.append((process, step, marker))

    # Delay both installations until the second build has finished.
    results = [process.communicate(timeout=30)[0] for process, _, _ in builds]
    for (process, step, marker), message in zip(builds, results):
        assert process.returncode == 0, message
        key, value = step.read_text().strip().split("=", 1)
        target = root / value
        assert key == "wheel" and target.parent.parent == dist and target.name == name
        assert message.strip() == f"Verified wheel: {target}"
        assert target.read_bytes() == marker
