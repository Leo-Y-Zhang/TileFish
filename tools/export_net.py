# SPDX-License-Identifier: GPL-3.0-or-later
"""Writes a network trained by tools/train.py as a file the engine loads (`nn load FILE`).

    python3 tools/export_net.py --model run1/model.pt --record run1/train.json --out run1/net.nn

The file is one header line in ASCII and then the weights as 32-bit floats, lowest byte first,
with nothing in between:

    tilefish-nn v1 tokens=lines layers=6 width=256 heads=8 ff=4 lexicon=ENABLE sha256=(of model.pt)

A net trained with --view after also has view=after there: it judges positions right after a move.
With --base static it has base=static too: the engine adds the static evaluation to its output.

    tile_scale [3], state_scale [6]                  what the raw inputs are divided by
    squares.weight [width, 85], squares.bias [width]     (tokens=squares)
      or lines.weight [width, 885], lines.bias [width]   (tokens=lines)
    tiles.weight [width, 3], tiles.bias [width]
    state.weight [width, 6], state.bias [width]
    summary [width]
    place [tokens, width]                            254 tokens (squares) or 59 (lines)
    then for each layer:
      norm1.weight [width], norm1.bias [width]
      self_attn.in_proj_weight [3 * width, width]    the queries, then the keys, then the values
      self_attn.in_proj_bias [3 * width]
      self_attn.out_proj.weight [width, width], self_attn.out_proj.bias [width]
      norm2.weight [width], norm2.bias [width]
      linear1.weight [ff * width, width], linear1.bias [ff * width]
      linear2.weight [width, ff * width], linear2.bias [width]
    norm.weight [width], norm.bias [width]
    wdl.weight [3, width], wdl.bias [3]              loss, draw, win
    spread.weight [1, width], spread.bias [1]        in hundreds of points

A small net (tokens=fast, always with view=after and base=static) has `second` and `last` in place of
layers, heads and ff, and after the two scales:

    squares [8, 795, width]                          a line's kind; its 15 squares' 53 inputs (class FastNet)
    line_bias [8, width]
    tiles.weight [8 * width, 87]
    join.weight [second, width], join.bias [second]
    end.weight [last, second + 87], end.bias [last]
    wdl.weight [3, last], wdl.bias [3], spread.weight [1, last], spread.bias [1]

The names are those of the state dict in model.pt; a matrix is [outputs, inputs], row by row.
The reader is NeuralNet::parse in tilefish.cpp: a change to the order or to the network needs a
new version there and here.  The shapes come from the run's record (train.json), and weights
that do not have them are refused.
"""
import argparse
import json
import os
import sys

# tools/ holds a profile.py, which would hide the standard library's module of that name (see train.py).
_HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:] = [p for p in sys.path if os.path.abspath(p or os.curdir) != _HERE] + [_HERE]

import torch  # noqa: E402

import train  # noqa: E402

MAGIC = "tilefish-nn v1"
LAYER_PARTS = ("norm1.", "self_attn.in_proj_", "self_attn.out_proj.", "norm2.", "linear1.", "linear2.")


def tensor_names(tokens, layers):
    """The state dict's tensors in the order of the file."""
    def pairs(stems):
        return [stem + kind for stem in stems for kind in ("weight", "bias")]
    if tokens == "fast":
        return ["tile_scale", "state_scale", "squares", "line_bias", "tiles.weight"] + pairs(["join.", "end.", "wdl.", "spread."])
    parts = [tokens + ".", "tiles.", "state."]
    inside = [f"encoder.layers.{i}.{part}" for i in range(layers) for part in LAYER_PARTS]
    return ["tile_scale", "state_scale"] + pairs(parts) + ["summary", "place"] + pairs(inside + ["norm.", "wdl.", "spread."])


def export(model, record, out):
    with open(record, encoding="utf-8") as f:
        config = json.load(f)["config"]
    shape, lexicon = train.net_args(config), config["lexicon"]
    if len(lexicon.split()) != 1:
        raise SystemExit(f"export_net: the word list's name must be one word, not '{lexicon}'")
    net = train.make(shape)
    try:
        net.load_state_dict(torch.load(model, map_location="cpu", weights_only=True))
    except RuntimeError as e:  # load_state_dict lists every tensor that is missing, unknown or of another shape
        raise SystemExit(f"export_net: {model} is not the network that {record} describes\n{e}")
    weights, names = net.state_dict(), tensor_names(shape["tokens"], shape["layers"])
    if sorted(names) != sorted(weights):
        raise SystemExit(f"export_net: {MAGIC} has no place for {sorted(set(weights) ^ set(names))}")
    fields = [f"{k}={shape[k]}" for k in ("tokens", "layers", "width", "heads", "ff")]
    if shape["tokens"] == "fast":
        fields = [fields[0], fields[2], f"second={net.join.out_features}", f"last={net.end.out_features}"]
    view = [f"{k}={config[k]}" for k, plain in (("view", "move"), ("base", "none")) if config.get(k, plain) != plain]
    head = " ".join([MAGIC, *fields, f"lexicon={lexicon}", *view, f"sha256={train.sha256(model)}"])
    with open(out, "wb") as f:
        f.write(head.encode("ascii") + b"\n")
        for name in names:
            f.write(weights[name].numpy().astype("<f4").tobytes())
    return head


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    p.add_argument("--model", required=True, help="the network's weights (model.pt)")
    p.add_argument("--record", required=True, help="the training run's own record (train.json)")
    p.add_argument("--out", required=True, help="the file to write (NET.nn)")
    args = p.parse_args(argv)
    return export(args.model, args.record, args.out)


if __name__ == "__main__":
    print(main())
