"""Measures limited-strength settings: plays pairs of engines at the same time and fits one rating scale to all games.

calibrate.py play NAME GAMES A:B ...   plays GAMES games per pair, writes results/pc/elo/NAME.log and fits it
calibrate.py fit LOG ...               fits several logs together
An interrupted run continues from its finished games when the same command is given again (SEED picks the openings, CORES the load).
Rated opponents go in ~/chessengines/bin. The raw settings need a build that offers them:
gcc -std=gnu11 -O3 -march=native -flto -DNNUE -DCALIBRATE engine/{board,model,search,uci,pc,nnue,network}.c -o build/chess-raw
Engines: e1500 (UCI_Elo), n2000 (raw node budget), z300 (raw noise), sf1500 (Stockfish at UCI_Elo), slow1500 (the same with five times the time), weiss-0.9 and so on.
"""
import math
import os
import re
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from rating import PUBLISHED

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "results/pc/elo"
CORES = int(os.environ.get("CORES", 24))
SEED = int(os.environ.get("SEED", 7))
CHUNK = 4
CLOCK, SLOW_CLOCK = "tc=2+0.02", "tc=10+0.1"


def engine(name):
    kind = re.fullmatch(r"(sf|slow|e|n|z)(\d+)", name)
    if not kind:
        return [f"cmd={Path.home() / 'chessengines/bin' / name}", f"name={name}", *(["option.Hash=32"] if name != "blunder-4.0.0" else []), "tc=60+0.6"]
    kind, value = kind.groups()
    if kind in ("sf", "slow"):
        cmd = next((ROOT / "tools/stockfish/stockfish").glob("stockfish-linux*"))
        return [f"cmd={cmd}", f"name={name}", "option.UCI_LimitStrength=true", f"option.UCI_Elo={value}", "option.Threads=1", "option.Hash=16", CLOCK if kind == "sf" else SLOW_CLOCK]
    if kind == "e":
        return [f"cmd={ROOT / 'build/chess-nn'}", f"name={name}", "option.Hash=32", "option.UCI_LimitStrength=true", f"option.UCI_Elo={value}", "st=60"]
    return [f"cmd={ROOT / 'build/chess-raw'}", f"name={name}", "option.Hash=32", f"option.{'RawNodes' if kind == 'n' else 'RawNoise'}={value}", "st=60"]


def play(label, pair, part, games):
    """Plays a few games of one pair, or returns their result if an earlier, interrupted run finished them."""
    a, b = pair.split(":")
    done = ROOT / "build/match" / f"elo_{label}_{a}_{b}_{SEED}_{part}_{games}.done"
    if done.exists():
        return tuple(map(int, done.read_text().split()))
    out = ROOT / "build/match" / f"elo_{label}_{a}_{b}_{SEED}_{part}"
    pgn, notes = Path(f"{out}.pgn"), Path(f"{out}.txt")
    pgn.unlink(missing_ok=True)
    text = subprocess.run([ROOT / "tools/fastchess/fastchess", "-engine", *engine(a), "-engine", *engine(b), "-each", "proto=uci",
                           "-openings", f"file={ROOT / 'build/openings.epd'}", "format=epd", "order=random", "-srand", str(1000 * SEED + part), "-games", "2",
                           "-rounds", str(games // 2), "-repeat", "-concurrency", "1", "-recover", "-ratinginterval", "0",
                           "-config", f"outname={out}.json", "-pgnout", f"file={pgn}"], capture_output=True, text=True, cwd=ROOT / "build").stdout
    notes.write_text(text)
    if "have option" in text:
        raise RuntimeError(f"{pair}: an engine does not know its options")
    won, lost, drawn = 0, 0, 0
    for g in re.split(r"(?=\[Event )", pgn.read_text(errors="replace")):
        tag = dict(re.findall(r'\[(\w+) "([^"]*)"\]', g))
        result = tag.get("Result")
        if result == "1/2-1/2":
            drawn += 1
        elif result in ("1-0", "0-1"):
            mine = (tag["White"] == a) == (result == "1-0")
            won, lost = won + mine, lost + (not mine)
    faults = len(re.findall(r"illegal move|loses on time|disconnect|stall", text, re.I))
    if won + lost + drawn != games:
        raise RuntimeError(f"{pair}: unfinished games")
    done.write_text(f"{won} {lost} {drawn} {faults}")
    return won, lost, drawn, faults


def anchor(name):
    return int(name[2:]) if re.fullmatch(r"sf\d+", name) else PUBLISHED.get(name)


def fit(lines):
    """Maximum likelihood with the anchors fixed; the errors come from the inverse of the information matrix."""
    pairs = [(m[1], m[2], int(m[3]) + int(m[5]) / 2, int(m[3]) + int(m[4]) + int(m[5]))
             for m in (re.match(r"(\S+) (\S+) \+(\d+) -(\d+) =(\d+) faults", x) for x in lines) if m]
    free = sorted({n for p in pairs for n in p[:2] if anchor(n) is None})
    at = {n: i for i, n in enumerate(free)}
    r, k, size = [1500.0] * len(free), math.log(10) / 400, len(free)

    def rating(n):
        return r[at[n]] if n in at else anchor(n)
    inverse = []
    for _ in range(400):
        slope, info = [0.0] * size, [[1e-9 * (i == j) for j in range(size)] for i in range(size)]
        for a, b, points, games in pairs:
            want = 1 / (1 + 10 ** ((rating(b) - rating(a)) / 400))
            weight = max(games * want * (1 - want), 1e-6) * k * k
            for n, sign in ((a, 1), (b, -1)):
                if n in at:
                    slope[at[n]] += sign * k * (points - games * want)
                    info[at[n]][at[n]] += weight
            if a in at and b in at:
                info[at[a]][at[b]] -= weight
                info[at[b]][at[a]] -= weight
        rows = [info[i] + [float(i == j) for j in range(size)] for i in range(size)]
        for i in range(size):
            top = max(range(i, size), key=lambda j: abs(rows[j][i]))
            rows[i], rows[top] = rows[top], rows[i]
            rows[i] = [x / rows[i][i] for x in rows[i]]
            for j in range(size):
                if j != i:
                    f = rows[j][i]
                    rows[j] = [x - f * y for x, y in zip(rows[j], rows[i])]
        inverse = [row[size:] for row in rows]
        steps = [sum(x * y for x, y in zip(row, slope)) for row in inverse]
        r = [x + max(-100, min(100, s)) for x, s in zip(r, steps)]
        if max(map(abs, steps), default=0) < 0.01:
            break
    return [f"rating {n} {rating(n):.0f} +- {1.96 * math.sqrt(inverse[at[n]][at[n]]):.0f}" for n in sorted(free, key=rating)]


def main():
    if sys.argv[1] == "fit":
        print("\n".join(fit([x for f in sys.argv[2:] for x in Path(f).read_text().splitlines()])))
        return
    label, games, pairs = sys.argv[2], int(sys.argv[3]), sys.argv[4:]
    log = OUT / f"{label}.log"
    if log.exists():
        raise SystemExit(f"{log} exists")
    OUT.mkdir(parents=True, exist_ok=True)
    (ROOT / "build/match").mkdir(parents=True, exist_ok=True)
    parts = [(part, min(CHUNK, games - at)) for part, at in enumerate(range(0, games, CHUNK))]
    with ThreadPoolExecutor(CORES) as pool:
        waiting = {p: [] for p in pairs}
        for part, size in parts:
            for p in pairs:
                waiting[p].append(pool.submit(play, label, p, part, size))
        totals = {p: [sum(x) for x in zip(*(f.result() for f in waiting[p]))] for p in pairs}
    lines = [f"{p.replace(':', ' ')} +{w} -{l} ={d} faults {f}" for p, (w, l, d, f) in totals.items()]
    commit = subprocess.run(["git", "describe", "--always", "--dirty"], capture_output=True, text=True, cwd=ROOT).stdout.strip()
    head = f"engine {commit}, {games} games per pair, openings seed {SEED}, Stockfish at {CLOCK} (slow: {SLOW_CLOCK}), other engines at 60+0.6"
    log.write_text("\n".join([head, *lines, *fit(lines)]) + "\n")
    print(log.read_text())


if __name__ == "__main__":
    main()
