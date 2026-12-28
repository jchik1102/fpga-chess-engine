"""Measures the engine's search time on the board."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from host.board import open_board

board, times = open_board(False, 64), {}
for depth in (1, int(sys.argv[1]) if len(sys.argv) > 1 else 9):
    runs = []
    for _ in range(3):
        board.send(f"bench {depth}")
        runs.append([x.split() for x in board.wait("bench total", 120) if x.startswith("bench total")][0])
    times[depth] = sorted(int(r[4]) for r in runs)[1]
    print(f"bench depth {depth}: {runs[0][2]} nodes, {times[depth]} ms (middle of three)")
board.send("quit")
print(f"search alone: {max(times.values()) - times[1]} ms")
