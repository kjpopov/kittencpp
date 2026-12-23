# Working on kittencpp

## Pull requests

- Start from the latest `main` and use a short-lived branch such as `fix/decimal-reading` or `feat/english-g2p`. Keep each PR focused on one change.
- Check [the roadmap](docs/roadmap.md) for related work. Tick an item in the PR that implements and verifies it. Leave partial work unchecked.
- Add a regression test for each bug fix. Update the relevant [guides](README.md#guides) when the CLI, public API, dependencies, or model requirements change. Keep the README examples in sync.
- Before **every push**, including updates to an open PR, complete the verification sequence below. Commit new files first so the review includes them. Address relevant findings, commit fixes and rerun verification. If a check or the local CodeRabbit CLI cannot run, report the blocker before pushing.
- Open a PR against `main`. Include the problem, the change, commands run, results, and any untested cases. For audible changes, include a short input, voice, speed, and what to listen for. Leave merging to the maintainer.

## Code and data

- Keep inference local and native C++23. The public API lives in `include/kitten.hpp`; Markdown and pronunciation in `src/frontend.cpp`; ONNX inference and timing in `src/kitten.cpp`; CLI and WAV output in `src/main.cpp`.
- Preserve half-open byte ranges in the original UTF-8 input. `Engine::stream` sample ranges start at each chunk; `Engine::speak` and CLI timestamps use the complete recording. Test both sides of a chunk boundary when changing timing.
- Keep each inference within 512 tokens including padding. Check model output types, sizes, and durations before using them.
- Keep models, SDKs, builds, generated audio, timing files, and personal documents out of Git. Use small, original text fixtures for tests.
- When a human needs to assess speech, follow the [listening-review skill](.agents/skills/listening-review/SKILL.md). Store samples and generated pages under `build-listening/` in the primary checkout. Keep Downloads clear.

## Verification

Follow the [build guide](docs/build.md) for prerequisites and the [contribution guide](docs/CONTRIBUTING.md) for check details. From the repository root, with `origin/main` up to date:

```sh
git diff --check origin/main...HEAD
./check.sh
coderabbit review --base origin/main --agent
```

Run the full script even if `./check.sh release` passed. After pushing, check the GitHub Actions results, including Linux leak detection and CodeQL. Keep CodeRabbit local; never add its credentials to the workflow.

Hosted macOS checks are optional. Leave them to the maintainer unless explicitly requested. Local `./check.sh` is still required on macOS.
