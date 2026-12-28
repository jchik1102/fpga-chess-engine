"""Trains the evaluation network."""
import argparse
import time
from pathlib import Path

import numpy as np
import torch

options = argparse.ArgumentParser()
options.add_argument("data")
options.add_argument("--minutes", type=float, default=20)
options.add_argument("--n", type=int, default=64)
options.add_argument("--batch", type=int, default=16384)
options.add_argument("--limit", type=int, default=0)
options.add_argument("--mirror", action="store_true", help="each side's view is mirrored so that its own king is on files e to h")
options.add_argument("--power", type=float, default=2.5, help="of the error in the loss")
options.add_argument("--curve", type=float, default=400, help="centipawns: the loss compares sigmoid(score / curve)")
options.add_argument("--out", required=True)
a = options.parse_args()
torch.manual_seed(1)
gpu = torch.device("cuda")
RECORD = np.dtype([("occupied", "<u8"), ("piece", "u1", 16), ("cp", "<i2"), ("side", "u1"), ("zero", "u1", 5)])
data = np.fromfile(Path(a.data).expanduser(), RECORD, count=a.limit or -1)
rng = np.random.default_rng(1)
VALID = 1 << 19
held, data = data[-VALID:], data[:-VALID]
print(f"{len(data)} training positions, {VALID} held back", flush=True)


def load(block):
    raw = torch.from_numpy(np.ascontiguousarray(block).view(np.uint8).reshape(-1, 32).copy()).pin_memory().to(gpu, non_blocking=True)
    bits = (raw[:, :8, None] >> torch.arange(8, device=gpu)) & 1
    occupied = bits.reshape(-1, 64).bool()
    order = occupied.cumsum(1) - 1
    nibble = torch.stack((raw[:, 8:24] & 15, raw[:, 8:24] >> 4), 2).reshape(-1, 32).long()
    piece = nibble.gather(1, order.clamp(0, 31))
    square = torch.arange(64, device=gpu).expand_as(piece)
    side = raw[:, 26].long()[:, None]
    colour, kind = piece >> 3, piece & 7

    def inputs(view):
        own = colour ^ view
        seen = square ^ (56 * view)
        if a.mirror:
            king = (seen * (occupied & (own == 0) & (kind == 5))).sum(1, keepdim=True)
            seen = seen ^ (7 * ((king & 7) < 4).long())
        x = own * 384 + kind * 64 + seen
        x = torch.where(occupied, x, 768)
        return x.sort(1).values[:, :32]
    cp = raw[:, 24:26].contiguous().view(torch.int16).squeeze(1).float()
    count = occupied.sum(1)
    return inputs(side), inputs(1 - side), (count - 1) >> 2, cp / 400


class Net(torch.nn.Module):
    def __init__(self, n):
        super().__init__()
        self.table = torch.nn.Embedding(769, n, padding_idx=768)
        torch.nn.init.uniform_(self.table.weight, -0.08, 0.08)
        with torch.no_grad():
            self.table.weight[768] = 0
        self.bias = torch.nn.Parameter(torch.full((n,), 0.25))
        self.out = torch.nn.Linear(2 * n, 8)
        torch.nn.init.uniform_(self.out.weight, -0.1, 0.1)
        torch.nn.init.zeros_(self.out.bias)

    def forward(self, own, other, row):
        x = torch.cat((self.table(own).sum(1), self.table(other).sum(1)), 1) + torch.cat((self.bias, self.bias))
        return self.out(x.clamp(0, 1) ** 2).gather(1, row[:, None]).squeeze(1)


net = Net(a.n).to(gpu)
best = torch.optim.AdamW(net.parameters(), lr=1e-3, weight_decay=0)
start, step, shown, running = time.time(), 0, 0, []
total = a.minutes * 60


def loss_of(block, power=a.power, curve=a.curve):
    own, other, row, want = load(block)
    return ((torch.sigmoid(net(own, other, row) * (400 / curve)) - torch.sigmoid(want * (400 / curve))).abs() ** power).mean()


def validate():
    with torch.no_grad():
        return sum(loss_of(held[i:i + 65536], 2.5, 400).item() for i in range(0, VALID, 65536)) / (VALID / 65536)


done, epoch = False, 0
while not done:
    for block in rng.permutation(len(data) // a.batch):
        passed = (time.time() - start) / total
        if passed >= 1:
            done = True
            break
        for g in best.param_groups:
            g["lr"] = 1e-3 * (0.5 * (1 + np.cos(np.pi * passed)) * 0.98 + 0.02)
        loss = loss_of(data[block * a.batch:(block + 1) * a.batch])
        best.zero_grad(set_to_none=True)
        loss.backward()
        best.step()
        with torch.no_grad():
            net.table.weight.clamp_(-0.99, 0.99)
            net.out.weight.clamp_(-1.98, 1.98)
        step += 1
        running.append(loss.detach())
        if time.time() - start > shown * total / 20:
            shown += 1
            print(f"{time.time() - start:6.0f} s, epoch {epoch}, {step * a.batch / 1e6:7.1f} M positions, loss {torch.stack(running).mean().item():.6f}, held back {validate():.6f}", flush=True)
            running = []
    epoch += 1
Path(a.out).parent.mkdir(parents=True, exist_ok=True)
torch.save({"net": net.state_dict(), "n": a.n, "mirror": a.mirror, "positions": step * a.batch}, a.out)
print(f"TRAINED {step * a.batch / 1e6:.0f} M positions, held back {validate():.6f}")
