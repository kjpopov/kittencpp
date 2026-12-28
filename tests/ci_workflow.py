"""A browser failure must block publication without blocking coverage reporting."""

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
assert not jobs[browser].get("continue-on-error")
assert not steps[test].get("continue-on-error")
assert test < upload, "Test the player before uploading it"
