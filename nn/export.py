"""Rounds a trained network to integers and writes it for the C code and the board."""
import sys
from pathlib import Path

import numpy as np
import torch

ROOT = Path(__file__).resolve().parent.parent
c_file, bin_file = ROOT / "engine/network.c", ROOT / "build/nn/network.bin"
if len(sys.argv) > 3:
    folder = Path(sys.argv[3])
    folder.mkdir(parents=True, exist_ok=True)
    c_file, bin_file = folder / "network.c", folder / "network.bin"
saved = torch.load(sys.argv[1], map_location="cpu")
net = {k: v.double().numpy() for k, v in saved["net"].items()}
n = saved["n"]
mirror = bool(saved.get("mirror"))
weight = np.rint(net["table.weight"][:768] * 127).astype(int)
bias = np.rint(net["bias"] * 127).astype(int)
out = np.rint(net["out.weight"] * 64).astype(int)
out_bias = np.rint(net["out.bias"] * 127 * 127 * 64).astype(int)
assert abs(weight).max() <= 127 and abs(out).max() <= 127 and abs(bias).max() < 32768

reach = (np.abs(bias) + np.sort(np.abs(weight), 0)[-32:].sum(0)).max()
bits = 14 if n > 64 else 13
assert reach < 1 << bits - 1, f"too large for the {bits}-bit accumulators in rtl/nnue.sv"


def rows(a, per=24):
    flat = [str(v) for v in a.reshape(-1)]
    return ",\n".join(",".join(flat[i:i + per]) for i in range(0, len(flat), per))


text = f"""// Weights of the evaluation network, written by nn/export.py and trained on the Lichess evaluation database (CC0, https://database.lichess.org/#evals).
#include "nnue.h"
const struct network network = {{
.weight = {{{", ".join("{" + ",".join(map(str, r)) + "}" for r in weight).replace("}, {", "}," + chr(10) + "{")}}},
.bias = {{{rows(bias)}}},
.out_weight = {{{",".join("{" + rows(r) + "}" for r in out)}}},
.out_bias = {{{rows(out_bias)}}},
.mirror = {int(mirror)}}};
"""
c_file.write_text(text)
assert n % 8 == 0 and abs(bias).max() <= 1270
left, extra = bias.copy(), []
for _ in range(10):
    extra.append(np.clip(left, -127, 127))
    left = left - extra[-1]
bin_file.write_bytes(np.concatenate((weight, np.array(extra))).astype("<i1").tobytes()
                                            + out.astype("<i1").tobytes() + out_bias.astype("<i8").tobytes())

RECORD = np.dtype([("occupied", "<u8"), ("piece", "u1", 16), ("cp", "<i2"), ("side", "u1"), ("zero", "u1", 5)])
held = np.fromfile(Path(sys.argv[2]).expanduser(), RECORD, offset=(Path(sys.argv[2]).expanduser().stat().st_size // 32 - 4000) * 32)
exact, rounded, want = [], [], []
for r in held:
    squares = [s for s in range(64) if int(r["occupied"]) >> s & 1]
    pieces = [int(r["piece"][i >> 1]) >> 4 * (i & 1) & 15 for i in range(len(squares))]
    row = (len(squares) - 1) >> 2
    side, f, q = int(r["side"]), [], []
    for view in (side, 1 - side):
        king = next(s for s, p in zip(squares, pieces) if p == view * 8 + 5)
        flip = 7 if mirror and king & 7 < 4 else 0
        x = [((p >> 3) ^ view) * 384 + (p & 7) * 64 + (s ^ 56 * view ^ flip) for s, p in zip(squares, pieces)]
        f.append(np.clip(net["table.weight"][x].sum(0) + net["bias"], 0, 1) ** 2)
        q.append(np.clip(weight[x].sum(0) + bias, 0, 127) ** 2)
    exact.append(400 * (np.concatenate(f) @ net["out.weight"][row] + net["out.bias"][row]))
    total = int(np.concatenate(q) @ out[row] + out_bias[row])
    rounded.append((total >> 8) * 203 >> 11)
    want.append(int(r["cp"]))
exact, rounded, want = map(np.array, (exact, rounded, want))
near = abs(want) < 600
print(f"EXPORTED n={n}, accumulator within {reach}; integer against floating point on {len(held)} positions: "
      f"mean difference {abs(exact - rounded).mean():.1f} centipawns, worst {abs(exact - rounded).max():.0f}; "
      f"error against Stockfish where it says less than 6 pawns: {abs(rounded - want)[near].mean():.0f} on average")
