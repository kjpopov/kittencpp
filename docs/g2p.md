# Replace the English pronunciation model

The English fallback predicts phonemes for a single unfamiliar word. The voice model, dictionaries and audio timings are independent of the predictor. You can upgrade the predictor or train one with a different architecture as long as its ONNX export follows the interface below.

## Install or upgrade

`./check.sh release` prepares the default model. For a manual export, put `config.json` and `model.safetensors` from the [tested Mini checkpoint](https://huggingface.co/KittenML/kitten-tts-2-mini/tree/8e89ae2a718ee4bb893c67d67657e520e6112faf/g2p/g2p_bart_en_us) together. Run from the repository root with a new output path:

```sh
uv run --no-project --no-config tools/export_g2p.py build-check/model/g2p/g2p_bart_en_us build-check/candidate.onnx
./build-check/release/kittencpp build-check/model eleanor build-check/candidate.wav \
  --g2p-model build-check/candidate.onnx --sources 'Priyanka uses Jupyter and CLI.'
```

The exporter targets Mini's single-layer, single-head English BART. Check architecture, weights and token order before using a new checkpoint. For a different architecture supply your own ONNX export. Only load trusted files; the interface checks cannot verify model provenance or pronunciation quality.

Compare the candidate with the default and `--no-g2p` on the same inputs. Look for `g2p` in the source column, compare word ranges and listen to full sentences. The default build checks eight reference predictions from the pinned checkpoint. When updating that pin, verify the upstream revision, input hashes, output hash in `check.sh` and reference readings in `tests/g2p.cpp`.

Use `--g2p-model FILE` or [the C++ API](embedding.md#configure-neural-pronunciation) to select a candidate. In a deployed model directory, install it as `g2p/english.onnx` for automatic discovery. Restart the CLI or recreate the engine to reload. To roll back, select the previous file or remove the optional model to restore spelling. No downloads occur during synthesis.

## ONNX interface v1

Use ONNX Runtime 1.32 CPU-compatible operators and string metadata `kittencpp.g2p` = `1`. The engine checks the names, ranks, types and dimensions at load time. There is no batch dimension.

| Tensor | Type and shape | Contents |
| --- | --- | --- |
| Input `letters` | `int64[N]`, dynamic | `[1, …grapheme IDs, 2]`, up to 32 characters plus delimiters |
| Input `prefix` | `int64[M]`, dynamic | Decoder history, initially `[1]` |
| Output `logits` | `float32[50]` | Finite next-token scores for the last prefix position |

Each Unicode code point below has the ID of its zero-based position. The four underscores stand for reserved IDs: padding (0), start (1), end (2) and unknown (3). Input is English text after accent and apostrophe folding, preserving ASCII case and removing inline formatting.

```text
letters: ____AIOWYbdfhijklmnpstuvwz'-.BCDEFGHJKLMNPQRSTUVXZacegoqrxy
sounds:  ____AIOWYbdfhijklmnpstuvwzæðŋɑɔəɛɜɡɪɹɾʃʊʌʒʔʤʧˈˌθᵊᵻ
```

The engine selects the first maximum, appends that ID to the prefix and repeats until ID 2. Mini predicts an extra start ID on the first step; a replacement can emit its first phoneme immediately. The engine maps `ɾ` to `T` and `ʔ` to `t` for the voice model. A stop request is checked between steps.

The engine spells the word if decoding gives no sounds, invalid reserved IDs, consecutive or dangling stress marks, nonfinite scores, or no end token within 63 steps. An incompatible graph or runtime execution error raises an exception.
