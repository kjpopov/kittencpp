"""Stage a tested player only for the exact merge result of a main PR."""

import json
import os
import shutil
import sys
from pathlib import Path

# gh api --paginate --slurp returns an array of pages of associated PRs.
pages = json.load(sys.stdin)
if not any(
    pr["merged_at"] is not None
    and pr["merge_commit_sha"] == os.environ["GITHUB_SHA"]
    and pr["base"]["ref"] == "main"
    and pr["base"]["repo"]["full_name"] == os.environ["GITHUB_REPOSITORY"]
    for page in pages
    for pr in page
):
    print("Skipping publication: no merged main PR for this commit.")
    sys.exit(0)

site = Path(os.environ["RUNNER_TEMP"]) / "read-along"
site.mkdir()
for name in ("index.html", "benchmark.json"):
    shutil.copyfile(Path("build-check/read-along") / name, site / name)
with open(os.environ["GITHUB_OUTPUT"], "a", encoding="utf-8") as output:
    print("ready=true", file=output)
