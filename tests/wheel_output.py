"""A failed wheel rebuild must not leave a previous wheel ready for installation."""

import os
import shutil
import subprocess
import tempfile
from pathlib import Path

with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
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
    for mode in ("all", "wheel"):
        previous = dist / "kittencpp-old.whl"
        previous.write_bytes(b"previous")
        failed = subprocess.run([script, mode], env=env, check=False)
        assert failed.returncode == 42, failed
        assert not previous.exists(), mode
        assert other.read_bytes() == b"keep"
