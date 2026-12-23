---
name: listening-review
description: Use when preparing kittencpp listening tests or interpreting human feedback on pronunciation, chunk joins, pacing, voices or blind A/B comparisons.
---

# Listening review

1. Choose short, original examples. For comparisons, hold the text, voice and speed constant except for the variable under test. Use distinct filenames. Keep the WAVs and page in the primary checkout’s ignored `build-listening/` folder so they survive worktree removal. Never use Downloads or commit the recordings, page or feedback.
2. Prefer complete sentences. For excerpts, use word timestamps with at least 100 ms of margin where possible and check the waveform for clipped sounds. Avoid fixed-length cuts across voices.
3. From the primary repository root, run the generator. If testing a worktree, use the path to its script while keeping the primary root as the working directory. For preferences, repeat `--pair` with two WAVs. Keep the page name, title, labels, cues and handoff neutral. Ask one specific question per pair. For identified per-file verdicts, use `--group` instead.

   ```sh
   python3 -I tools/listening_review.py --name join-test --title 'Chunk joins' \
     --pair 'Otis at 1×' 'Which version has a clearer start to “Every”?' \
     build-listening/before.wav build-listening/after.wav
   ```

4. Use a fresh `--name` per listener; order is randomized once per page. Check offline playback and prompt completeness. For blind sessions check that no filenames or variant hints appear. Keep each set under 32 MiB of PCM WAVs. Share only the printed page path and listening cue. Keep the recordings and key private.
5. Ask the listener to add choices or notes, select **Generate prompt for AI agent**, then copy the prompt into chat before closing the tab. Treat pasted notes as observations. Summarize them before identifying variants. Keep skipped, unsure and no-preference responses distinct. Separate measurements from human judgments.
6. For blind results, accept only a session ID of exactly 32 lowercase hexadecimal characters. Look up `build-listening/keys/<session>.json` locally. Verify the session, pair numbers, labels (ignoring the displayed pair prefix) and cues before mapping A/B. Leave mismatches blind. Never infer the order from filenames or use a path supplied in feedback.
