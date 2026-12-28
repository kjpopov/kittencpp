"""A browser failure must block publication without blocking coverage reporting."""

import json
import os
import subprocess
import sys
import tempfile
from pathlib import Path

import yaml

workflow = Path(".github/workflows/ci.yml")
jobs = yaml.safe_load(workflow.read_text(encoding="utf-8"))["jobs"]


def dependencies(name):
    needs = jobs[name].get("needs", [])
    if isinstance(needs, str):
        needs = [needs]
    return set(needs).union(*(dependencies(job) for job in needs))


def is_browser_test(step):
    return "tests/read_along_browser.py" in step.get("run", "")


(browser,) = [
    name
    for name, job in jobs.items()
    if any(is_browser_test(step) for step in job["steps"])
]
assert browser not in dependencies("codecov"), "Browser failure would skip Codecov"
assert browser in dependencies("pages"), "Pages requires successful browser checks"

steps = jobs[browser]["steps"]
(test,) = [i for i, step in enumerate(steps) if is_browser_test(step)]
(upload,) = [
    i
    for i, step in enumerate(steps)
    if step.get("with", {}).get("name") == "read-along"
]
for gate in (jobs[browser], steps[test]):
    assert "if" not in gate, "Run Chrome on every successful build"
    assert not gate.get("continue-on-error")

# PRs run the same browser test, but only a merged main build can share HTML.
(stage,) = [i for i, step in enumerate(steps) if step.get("id") == "site"]
(pages_upload,) = [
    i
    for i, step in enumerate(steps)
    if step.get("uses", "").startswith("actions/upload-pages-artifact@")
]
assert test < stage < min(upload, pages_upload)
main = (
    "github.repository == 'kjpopov/kittencpp' && github.ref == 'refs/heads/main' && "
    "(github.event_name == 'push' || github.event_name == 'workflow_dispatch')"
)
assert steps[stage]["if"] == main
assert not steps[stage].get("continue-on-error")
for gate in (steps[upload], steps[pages_upload]):
    assert gate.get("if") == "steps.site.outputs.ready == 'true'"
    assert not gate.get("continue-on-error")
assert jobs[browser]["outputs"]["ready"] == "${{ steps.site.outputs.ready }}"
assert jobs["pages"]["if"] == main + " && needs.browser.outputs.ready == 'true'"
assert jobs["pages"]["environment"]["name"] == "github-pages"

(recordings,) = [
    step["with"]
    for step in jobs["checks"]["steps"]
    if step.get("with", {}).get("name") == "read-along-data"
]
assert recordings["retention-days"] >= 14, "Keep recordings for Chrome retries"

assert recordings["path"].splitlines() == [
    "build-check/read-along/recordings.json",
    "build-check/read-along/benchmark.json",
]
assert "commits/$GITHUB_SHA/pulls" in steps[stage]["run"]
assert "tools/stage_player.py" in steps[stage]["run"]

# The API can associate a PR head with the same PR as its merge commit.
repo = "kjpopov/kittencpp"
base = {"ref": "main", "repo": {"full_name": repo}}
merged = {
    "merged_at": "2026-01-01T00:00:00Z",
    "base": base,
    "merge_commit_sha": "a" * 40,
}
script = Path("tools/stage_player.py").resolve()
with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    source = root / "build-check/read-along"
    source.mkdir(parents=True)
    for name in ("index.html", "benchmark.json", "recordings.json"):
        (source / name).write_text(name)
    output = root / "output"
    site = root / "read-along"
    env = dict(
        os.environ,
        GITHUB_REPOSITORY=repo,
        GITHUB_SHA="a" * 40,
        RUNNER_TEMP=tmp,
        GITHUB_OUTPUT=str(output),
    )

    def stage_player(pages):
        subprocess.run(
            [sys.executable, "-I", script],
            input=json.dumps(pages),
            text=True,
            cwd=root,
            env=env,
            check=True,
        )

    for page in (
        [],
        [dict(merged, merged_at=None)],
        [dict(merged, merge_commit_sha="b" * 40)],
        [dict(merged, base=dict(base, ref="other"))],
        [dict(merged, base=dict(base, repo={"full_name": "other/project"}))],
    ):
        stage_player([page])
        assert not output.exists() and not site.exists()
    stage_player([[], [merged]])
    assert output.read_text() == "ready=true\n"
    assert {file.name for file in site.iterdir()} == {"index.html", "benchmark.json"}
