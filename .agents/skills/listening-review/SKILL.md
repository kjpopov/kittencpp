---
name: listening-review
description: Use when human listening feedback is needed on kittencpp WAVs, including pronunciation, chunk joins, pacing, voice comparisons and audio regressions.
---

# Listening review

1. Choose short, original examples. For comparisons, hold the text, voice and speed constant except for the variable under test. Use distinct filenames. Keep the WAVs and page in the primary checkout’s ignored `build-listening/` folder so they survive worktree removal. Never use Downloads or commit the recordings, page or feedback.
2. From the primary repository root, run the generator. If testing a worktree, use the path to its script while keeping the primary root as the working directory. Use a fresh `--name` for each run. Repeat `--group` for each listening task. Give the listener a timestamp or word and one specific question.

   ```sh
   python3 -I tools/listening_review.py --name join-test --title 'Chunk joins' \
     --group 'Otis at 1×' 'At 1.50 s, is the first vowel of “Every” clear?' \
     build-listening/before.wav build-listening/after.wav
   ```

3. Check the standalone HTML opens offline, the intended clips play and the prompt lists every file. Keep each set under 32 MiB of PCM WAVs. Share the printed local path, review context and listening cue with the user. The page embeds audio. Keep it private.
4. Ask the listener to add verdicts or notes, select **Generate prompt for AI agent**, then copy the prompt into chat before closing the tab. Treat pasted notes as observations. Leave skipped clips and unconfirmed listening tasks open. Separate measured results from human judgments.
