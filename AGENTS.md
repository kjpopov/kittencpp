# Working on kittencpp

## Pull requests

- Start from the latest `main` and use a short-lived branch such as `fix/decimal-reading` or `feat/english-g2p`. Keep each PR focused on one change.
- Check [the roadmap](docs/roadmap.md) for related work. Tick an item in the PR that implements and verifies it. Leave partial work unchecked.
- Add a regression test for each bug fix. Update the README when the CLI, public API, dependencies, or model requirements change.
- Before pushing, run the **local CodeRabbit CLI** on the complete branch diff: `coderabbit review --base origin/main --agent`. Commit new files first so the review includes them. Address relevant findings and recheck changed code. If the review cannot run, report the blocker before pushing.
- Open a PR against `main`. Include the problem, the change, commands run, results, and any untested cases. For audible changes, include a short input, voice, speed, and what to listen for. Leave merging to the maintainer.

## Code and data

- Keep inference local and native C++20. The public API lives in `include/kitten.hpp`; Markdown and pronunciation in `src/frontend.cpp`; ONNX inference and timing in `src/kitten.cpp`; CLI and WAV output in `src/main.cpp`.
- Preserve half-open byte ranges in the original UTF-8 input. `Engine::stream` sample ranges start at each chunk; `Engine::speak` and CLI timestamps use the complete recording. Test both sides of a chunk boundary when changing timing.
- Keep each inference within 512 tokens including padding. Check model output types, sizes, and durations before using them.
- Keep models, SDKs, builds, generated audio, timing files, and personal documents out of Git. Use small, original text fixtures for tests.

## Verification

Follow the [README](README.md#build-and-run) for prerequisites and the tested model revision. From the repository root, with `ORT_ROOT` set to the extracted ONNX Runtime SDK:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DORT_ROOT="$ORT_ROOT"
cmake --build build -j
ctest --test-dir build --output-on-failure
git diff --check origin/main...HEAD
```

Both test suites require model assets. For buffer, parser, or lifetime changes, also run the tests in a build with AddressSanitizer and UndefinedBehaviorSanitizer enabled. State which checks you could run.
