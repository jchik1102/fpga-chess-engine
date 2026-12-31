"""Checks limited strength on the real or simulated board against the PC build.

Levels that limit the search must give the PC's move, score and node count; levels with noise must give legal moves.
"""
import argparse
import random
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
from host.board import open_board

options = argparse.ArgumentParser()
options.add_argument("--sim", action="store_true")
options.add_argument("--chess", type=int, default=96)
options.add_argument("--positions", type=int, default=12)
options.add_argument("--exact", type=int, nargs="+", default=[1050, 1500, 1900, 2700])
options.add_argument("--noisy", type=int, nargs="+", default=[100, 500, 1000])
options.add_argument("--out")
a = options.parse_args()

path = ROOT / "build/chess-nn"
call = ["wsl", "-d", "Ubuntu", "--", f"/mnt/{str(path)[0].lower()}{str(path)[2:]}".replace("\\", "/")] if sys.platform == "win32" else [str(path)]
pc = subprocess.Popen(call, stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)


def ask_pc(commands, end):
    pc.stdin.write("\n".join(commands) + "\n")
    pc.stdin.flush()
    lines = []
    while not lines or not lines[-1].startswith(end):
        line = pc.stdout.readline()
        assert line, "the PC build ended"
        lines.append(line.strip())
    return lines


def result(lines):
    info = [x.split(" nps ")[0].split(" time ")[0] for x in lines if x.startswith("info depth")]
    return (info[-1] if info else "", lines[-1])


board = open_board(a.sim, a.chess)
for line in ("setoption name Hash value 1", "setoption name UCI_LimitStrength value true"):
    board.send(line)
    ask_pc([line, "isready"], "readyok")
fens = [" ".join(x.split(";")[0].split()[:4]) + " 0 1" for x in (ROOT / "build/openings.epd").read_text().splitlines() if x]
fens, lines, failures = random.Random(5).sample(fens, a.positions), [f"{'simulated board (Verilator)' if a.sim else 'DE10-Lite'}, image {a.chess}, {a.positions} positions per level"], 0
for elo in a.exact + a.noisy:
    good = 0
    for fen in fens:
        commands = [f"setoption name UCI_Elo value {elo}", "ucinewgame", f"position fen {fen}", "go movetime 3600000"]
        for line in commands:
            board.send(line)
        mine = result(board.wait("bestmove", 3600))
        if elo in a.exact:
            want = result(ask_pc(commands, "bestmove"))
            ok = mine == want
        else:
            want = "a legal move"
            ok = "info string illegal move" not in ask_pc([f"position fen {fen} moves {mine[1].split()[1]}", "isready"], "readyok")
        good += ok
        if not ok:
            lines.append(f"DIFFERENT {elo} {fen}: {mine}, wanted {want}")
    failures += good != len(fens)
    lines.append(f"Elo {elo}: {good} of {len(fens)} " + ("equal the PC's (move, score and node count)" if elo in a.exact else "legal"))
    print(lines[-1], flush=True)
board.send("quit")
board.wait("BYE", 10)
board.close()
pc.kill()
lines.append("BOARD_LEVEL_FAIL" if failures else "BOARD_LEVEL_PASS")
print(lines[-1])
if a.out:
    Path(a.out).write_text("\n".join(lines) + "\n", newline="\n")
sys.exit(failures != 0)
