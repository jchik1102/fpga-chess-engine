"""Searches as deep as possible on the board, plays a game against itself, and reads how much of the stack was used."""
import argparse
import sys
import time
from pathlib import Path

import chess

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
from host.board import open_board

options = argparse.ArgumentParser()
options.add_argument("--sim", action="store_true")
options.add_argument("--quick", action="store_true")
a = options.parse_args()
DEEP = ["4k3/8/p1p1p1p1/P1P1P1P1/8/8/8/4K3 w - - 0 1", "8/k7/3p4/p2P1p2/P2P1P2/8/8/K7 w - - 0 1", "8/8/4k3/8/8/4K3/4P3/8 w - - 0 1",
        "k7/8/8/8/8/8/6p1/K5Q1 b - - 0 1", "6k1/5ppp/8/8/8/8/q4PPP/3Q2K1 w - - 0 1", "7k/6pp/8/6Q1/8/1q6/PP6/K7 w - - 0 1",
        "r1b1k2r/ppppqppp/2n5/8/1b1Pn3/2N1PN2/PP1BBPPP/R2QK2R w KQkq - 0 1"]
lines = [f"{'simulated board' if a.sim else 'DE10-Lite'}, {time.strftime('%Y-%m-%d %H:%M')}"]
board = open_board(a.sim, 96)
deepest = 0


def ask(position, go):
    board.send(position)
    board.send(go)
    got = board.wait("bestmove", 600)
    info = [x.split() for x in got if x.startswith("info depth")]
    return got[-1].split()[1], int(info[-1][2]) if info else 0


for fen in DEEP[:2] if a.quick else DEEP:
    board.send("ucinewgame")
    move, depth = ask(f"position fen {fen}", "go depth 10" if a.quick else "go movetime 12000")
    deepest = max(deepest, depth)
    lines.append(f"depth {depth:2}  {move:6} {fen}")
    assert chess.Move.from_uci(move) in chess.Board(fen).legal_moves
game = chess.Board()
board.send("ucinewgame")
while not game.is_game_over(claim_draw=True) and len(game.move_stack) < (4 if a.quick else 300):
    moves = " ".join(m.uci() for m in game.move_stack)
    move, depth = ask("position startpos" + (f" moves {moves}" if moves else ""), "go depth 3" if a.quick else "go movetime 300")
    deepest = max(deepest, depth)
    game.push_uci(move)
lines.append(f"game against itself: {len(game.move_stack)} half-moves, all legal, result {game.result(claim_draw=True)}")
board.send("bench 1")
got = board.wait("counter retired", 600)
used, size = next((int(x.split()[2]), int(x.split()[4])) for x in got if x.startswith("stack used"))
board.send("quit")
board.wait("BYE", 10)
board.close()
lines += [f"deepest search {deepest}; stack used {used} of {size} bytes since the start", f"STACK_TEST_{'PASS' if used < size else 'FAIL'}"]
print("\n".join(lines))
if not a.sim:
    (ROOT / "results/board/stack.log").write_text("\n".join(lines) + "\n", newline="\n")
sys.exit(used >= size)
