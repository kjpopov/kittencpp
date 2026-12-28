"""Hand a verified wheel to the installer without reusing an earlier build's path."""

import os
import re
import sys
import tempfile
from pathlib import Path

wheel = Path(sys.argv[1])
dist = Path.cwd() / "build-check/dist"
if dist.is_symlink() or wheel.is_symlink() or not wheel.is_file():
    sys.exit("Expected a local wheel and output directory")
# This name also becomes part of the upload action's path input.
if not re.fullmatch(r"kittencpp-[A-Za-z0-9._+-]+\.whl", wheel.name):
    sys.exit("Unexpected wheel filename")

# Both directories are on the same filesystem. Rename only after all smoke tests pass.
folder = Path(tempfile.mkdtemp(prefix="build-", dir=dist))
target = wheel.rename(folder / wheel.name)
if output := os.environ.get("GITHUB_OUTPUT"):
    with open(output, "a", encoding="utf-8") as stream:
        print(f"wheel={target.relative_to(Path.cwd())}", file=stream)
print(f"Verified wheel: {target}")
