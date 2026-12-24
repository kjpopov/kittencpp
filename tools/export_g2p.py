# /// script
# requires-python = ">=3.12,<3.13"
# dependencies = ["onnx==1.24.0", "safetensors==0.8.0", "numpy==2.5.5", "ml-dtypes==0.7.0", "protobuf==7.37.1"]
# ///
"""Export Mini's single-layer, single-head English BART to the kittencpp G2P v1 interface."""

import argparse
import json
from pathlib import Path

import numpy as np
from onnx import TensorProto, checker, helper, numpy_helper
from safetensors.numpy import load_file


def export(directory):
    config = json.loads((directory / "config.json").read_text(encoding="utf-8"))
    required = dict(
        model_type="bart", encoder_layers=1, decoder_layers=1, encoder_attention_heads=1,
        decoder_attention_heads=1, activation_function="gelu", scale_embedding=False,
        bos_token_id=1, decoder_start_token_id=1, eos_token_id=2, max_position_embeddings=64,
        grapheme_chars="____AIOWYbdfhijklmnpstuvwz'-.BCDEFGHJKLMNPQRSTUVXZacegoqrxy",
        phoneme_chars="____AIOWYbdfhijklmnpstuvwzæðŋɑɔəɛɜɡɪɹɾʃʊʌʒʔʤʧˈˌθᵊᵻ",
    )
    if any(config.get(key) != value for key, value in required.items()):
        raise ValueError("Expected Mini's English BART configuration")
    weights = load_file(directory / "model.safetensors")
    nodes, constants = [], []

    def constant(value):
        name = f"c{len(constants)}"
        constants.append(numpy_helper.from_array(np.asarray(value), name))
        return name

    def op(kind, *args, **attrs):
        name = f"v{len(nodes)}"
        nodes.append(helper.make_node(kind, args, [name], **attrs))
        return name

    def linear(x, layer):
        w, b = weights[layer + ".weight"], weights[layer + ".bias"]
        return op("Add", op("MatMul", x, constant(w.T)), constant(b))

    def norm(x, layer):
        return op("LayerNormalization", x, constant(weights[layer + ".weight"]),
                  constant(weights[layer + ".bias"]), epsilon=1e-5)

    embedding = constant(weights["model.shared.weight"])
    scale = constant(np.float32(config["d_model"] ** -0.5))
    zero = constant([0])

    def block(side, ids, encoder=None):
        prefix = f"model.{side}."
        length = op("Shape", ids)
        positions = constant(weights[prefix + "embed_positions.weight"][2:])  # BART's position offset
        x = op("Add", op("Gather", embedding, ids), op("Slice", positions, zero, length))
        x = norm(x, prefix + "layernorm_embedding")
        prefix += "layers.0."
        for attention in (["self_attn"] if encoder is None else ["self_attn", "encoder_attn"]):
            layer = prefix + attention
            memory = x if attention == "self_attn" else encoder
            q = linear(x, layer + ".q_proj")
            k = linear(memory, layer + ".k_proj")
            v = linear(memory, layer + ".v_proj")
            scores = op("MatMul", op("Mul", q, scale), op("Transpose", k))
            if encoder is not None and attention == "self_attn":
                # Each decoder position can see only its own prefix.
                mask = constant(np.triu(np.full((64, 64), -np.inf, np.float32), k=1))
                scores = op("Add", scores, op("Slice", mask, constant([0, 0]), op("Shape", scores)))
            context = op("MatMul", op("Softmax", scores, axis=-1), v)
            x = norm(op("Add", x, linear(context, layer + ".out_proj")), layer + "_layer_norm")
        ff = op("Gelu", linear(x, prefix + "fc1"))
        return norm(op("Add", x, linear(ff, prefix + "fc2")), prefix + "final_layer_norm")

    encoded = block("encoder", "letters")
    decoded = block("decoder", "prefix", encoded)
    last = op("Gather", decoded, constant(-1))
    head = weights.get("lm_head.weight", weights["model.shared.weight"])
    logits = op("Add", op("MatMul", last, constant(head.T)), constant(weights["final_logits_bias"][0]))
    # The checkpoint has unused output slots above the phoneme alphabet.
    nodes.append(helper.make_node("Slice", [logits, zero, constant([50])], ["logits"]))
    inputs = [helper.make_tensor_value_info(name, TensorProto.INT64, [name + "_length"])
              for name in ("letters", "prefix")]
    output = helper.make_tensor_value_info("logits", TensorProto.FLOAT, [50])
    graph = helper.make_graph(nodes, "Mini English", inputs, [output], constants)
    model = helper.make_model(graph, opset_imports=[helper.make_opsetid("", 20)], ir_version=10)
    helper.set_model_props(model, {"kittencpp.g2p": "1"})
    checker.check_model(model, full_check=True)
    return model.SerializeToString(deterministic=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("checkpoint", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    data = export(args.checkpoint)
    with args.output.open("xb") as out:
        out.write(data)
