# Contributing to kittencpp

Start with the [build guide](build.md) and [roadmap](roadmap.md). Branch from the latest `main` and keep each pull request focused on one change. Add regression tests for fixes, update the relevant guides and check off completed roadmap items. See [AGENTS.md](../AGENTS.md) for project conventions and the full verification policy.

## Before pushing

Commit your changes, including new files, so the review covers the complete PR. From the repository root, with `origin/main` up to date:

```sh
git diff --check origin/main...HEAD
./check.sh
coderabbit review --base origin/main --agent
```

Use the authenticated [CodeRabbit CLI](https://coderabbit.ai/cli) locally. Address relevant findings, commit fixes and rerun verification before every push. Report any blockers. Open your PR against `main` with the problem, solution, commands, results and untested cases. If speech changes, include an example, voice, speed and what to listen for. Leave merging to the maintainer.

## Technology vocabulary

Add terms to [packs/technology.dict](../packs/technology.dict) in alphabetical order using the [dictionary format](usage.md#dictionary-format-version-1). Include a short sentence and the intended reading in your PR. The dictionary test loads the pack and checks every term against the model. Use a listening review for pronunciation choices.

## Listening reviews

Place short PCM WAVs under the primary checkout’s ignored `build-listening/` directory. From that checkout, use Python 3 to create a self-contained, offline page:

```sh
python3 -I tools/listening_review.py --name pacing --title 'Reading pace' \
  --group 'Eleanor at 1×' 'How natural is the pause after “boat”?' \
  build-listening/first.wav build-listening/second.wav
```

Repeat `--group` with a label, cue and filenames for other comparisons. Each page embeds up to 32 MiB of WAVs and needs a unique name. Open `build-listening/pacing.html`, enter feedback, and generate and copy the prompt before closing the tab. Notes are temporary. The prompt includes all filenames, cues and feedback. Keep the page private because it contains the recordings. See the [listening-review skill](../.agents/skills/listening-review/SKILL.md) for the review workflow.

### Blind A/B comparisons

Use `--pair` for preference tests. Repeat it for additional pairs. Keep labels and questions neutral and vary one thing at a time.

```sh
python3 -I tools/listening_review.py --name rhythm --title 'Reading rhythm' \
  --pair 'Sentence break' 'Which pause sounds more natural after “boat”?' \
  build-listening/first.wav build-listening/second.wav
```

The generator shuffles the pairs and independently assigns A and B within each pair. Reloading keeps the same assignments. Generate a fresh page per listener. Share only the HTML. It embeds the audio without source filenames, WAV metadata or visible durations. Titles, labels and cues are visible. Recognizable voices or differences in the audio can still give a variant away.

Replay A and B as needed. Choose A, B, **No preference** or **Unsure**, or skip the pair. The copied prompt includes the session ID and numbered responses. After collecting feedback, use `build-listening/keys/<session>.json` to match each pair number and cue to the original files. Keep this key local; losing it means the assignments cannot be recovered from the report alone.

## Local checks

The full checks require Clang and matching `llvm-cov` and `llvm-profdata` tools. Apple supplies these with the command line tools. On Ubuntu 24.04 install `clang llvm` and run `CC=clang CXX=clang++ ./check.sh` from a clean build directory.

`./check.sh` runs ShellCheck, actionlint, clang-format, OSV Scanner on `conan.lock`, a strict release build, clang-tidy including Clang Static Analyzer, a build with AddressSanitizer and UndefinedBehaviorSanitizer, an LLVM coverage build and a [Python platform wheel](python.md). The release, sanitizer and coverage builds run the English voice, grammar, Markdown and CLI tests. The wheel build sets `BUILD_TESTING=OFF` and runs the installed-package smoke test in `tests/wheel.py` instead. LeakSanitizer runs on Linux. Sanitizer instrumentation covers project code; the SDK is prebuilt.

- Format C++ with `uvx clang-format@23.1.8 -i include/*.hpp src/*.hpp src/*.cpp tests/*.cpp`.
- Run `./check.sh wheel` to stage the model and build just the wheel. This uses a managed Python 3.12 interpreter. Build on Apple Silicon or Ubuntu 24.04 x86-64. The script installs the wheel offline in a fresh environment and checks its dependencies, notices, synthesis and resume. Each successful build prints its own wheel path. Linux Clang and the optional macOS workflow upload that exact file and retain it for seven days.
- Run `./check.sh coverage` for just the coverage build and tests. The summary and `build-check/coverage/lcov.info` cover `src/` and `include/`. Local runs never upload coverage.

### Test the read-along player

After `./check.sh` generates the page, run the browser check on your trusted local build. The test runs the page's JavaScript with network access disabled in the browser context. It checks every word range while paused, then plays the recordings to test live highlighting, keyboard navigation, seeking across chunks and switching voices.

```sh
uv run --isolated --no-project --python 3.12 --with playwright==1.66.1 \
  python -I tests/read_along_browser.py build-check/read-along/index.html
```

The browser check is optional locally. It uses installed Chrome by default; append `msedge` to use Microsoft Edge.

In CI, the Linux Clang job passes the recordings and benchmark to a separate Chrome job as JSON. The Chrome job renders the player from the same commit and tests it on PRs and on `main`. Codecov depends only on the native checks, so a browser failure or timeout leaves coverage reporting available.

### Review read-along changes

Treat all PR artifacts as untrusted. Opening a downloaded player runs JavaScript supplied by the contributor, even offline. Review the changes to the template, generator and workflow as text. Use the Chrome job log to check playback; avoid opening HTML from PRs, including older ZIPs. A green check, GitHub sign-in and the page’s own content security policy do not establish trust.

PR runs pass only `recordings.json` and `benchmark.json` in `read-along-data`. The maintainer’s merge into `main` is the review decision. Before sharing the playable ZIP or staging Pages, CI checks that the exact commit is the merge result of a PR into this repository’s `main`. Direct pushes without a matching merge, scheduled runs and forks skip publication. Pages also requires successful native, browser and CodeQL jobs.

If Chrome fails, retry the failed job while `read-along-data` is available (14 days). After the recordings expire:

- **Open PR:** Rerun all jobs to regenerate the recordings. [GitHub allows reruns for 30 days](https://docs.github.com/en/actions/how-tos/manage-workflow-runs/re-run-workflows-and-jobs) from the initial run. After that, push a new commit to the PR branch to trigger fresh CI.
- **Merged examples:** Use **Actions → CI → Run workflow** on `main` to rebuild the current examples.

## GitHub Actions

After pushing, check the Linux Clang and GCC builds, Linux leak detection and CodeQL results for C++ and Actions. Dependabot checks action pins weekly. OSV coverage depends on published advisories; review SDK and model updates separately.

Linux Clang CI keeps the LCOV report as a `coverage` artifact for seven days. A separate job publishes it to [Codecov](https://app.codecov.io/gh/kjpopov/kittencpp) using GitHub OIDC. Pull requests from forks produce the artifact and skip the upload. The README badge tracks `main`.

Hosted **macOS checks** are optional. For releases or large changes, maintainers can choose **Actions → macOS checks → Run workflow** and select a branch, or run `gh workflow run macos.yml --ref main` (replace `main` with a branch or tag containing the workflow). This runs `./check.sh all` with Apple Clang independently of regular CI.

## Update dependencies

After the initial build, edit `conanfile.txt` or the local recipe, then regenerate all pins. `--lockfile=""` prevents Conan from retaining the old recipe revision:

```sh
uvx conan@2.36.0 export recipes/kitten-text-processing --no-remote
uvx conan@2.36.0 lock create . -pr:a "$PWD/build-check/profile" -s:a compiler.cppstd=23 --update --lockfile="" --lockfile-out=conan.lock
```

Review the lock diff and rerun `./check.sh`.

### Refresh bundled OpenSSL on Linux

The Linux wheel contains a private copy of `libcrypto`. Track Ubuntu security updates for `libssl3t64` separately from the Conan lockfile. When a fix ships, update `libssl3t64` and `libssl-dev` on a clean Ubuntu 24.04 builder, record the patched package version with `dpkg-query -W libssl3t64`, and rerun `./check.sh` with Clang. Confirm the wheel smoke test passes and distribute the rebuilt wheel with its build ID and package version. Use a new package version for a published release. Ask users to [reinstall the wheel](python.md#refresh-a-linux-installation) and restart their readers.
