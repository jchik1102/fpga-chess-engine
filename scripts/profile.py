"""Measures the cycles spent in each function on the simulated board."""
import json
import os
import sys
from bisect import bisect_right
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
from host.board import open_board

chess, depth = int(sys.argv[1]) if len(sys.argv) > 1 else 96, int(sys.argv[2]) if len(sys.argv) > 2 else 4
out = ROOT / f"build/profile{chess}.txt"
os.environ["PROFILE"] = str(out)
board = open_board(True, chess)
board.send(f"bench {depth}")
nodes = int([x for x in board.wait("bench total", 600) if x.startswith("bench total")][0].split()[2])
board.wait("counter retired", 60)
board.send("quit")
board.wait("BYE", 10)
board.link.process.wait(20)
symbols = json.loads((ROOT / f"build/fw/engine{'_hw' if chess else ''}.json").read_text())
at = sorted((v, k) for k, v in symbols.items() if 0x80000000 <= v < symbols["__stack_top"] or 0x90000000 <= v < 0x90010000)
starts = [v for v, _ in at]
cycles, calls, lines = {}, {}, []
for line in out.read_text().splitlines():
    pc, spent, count = line.split()
    pc = int(pc, 16)
    name = at[bisect_right(starts, pc) - 1][1] if starts[0] <= pc else "?"
    cycles[name] = cycles.get(name, 0) + int(spent)
    lines.append((int(spent), int(count), pc, name))
    if pc in starts:
        calls[name] = int(count)
OUTSIDE = ("board_main", "new_game", "tt_init", "tt_clear", "board_init", "load_network", "uci_loop", "bench", "say", "say_number", "report", "put_move",
           "set_fen", "compute_key", "history_reset", "memset", "memcpy", "counters_report", "counters_start", "hex", "board_trap", "?", "_start", "__loader")
def k_out(name):
    return name in OUTSIDE or name.startswith(("plat_", "__", "trap", "loader"))


total = sum(v for k, v in cycles.items() if not k_out(k))


print(f"{'with' if chess else 'without'} the chess hardware, bench depth {depth}: {nodes} nodes, search {total} cycles, {total / nodes:.0f} per node, {50e6 * nodes / total:.0f} nodes per second at 50 MHz")
for name, v in sorted(cycles.items(), key=lambda x: -x[1])[:14]:
    print(f"  {name:20} {v:10} cycles {"  -  " if k_out(name) else f"{100 * v / total:5.1f}%"}  calls {calls.get(name, 0):8}  {v / max(calls.get(name, 1), 1):8.0f} each")
print("slowest instructions: " + ", ".join(f"{pc:x} {name} {s / n:.0f}x{n}" for s, n, pc, name in sorted(lines, reverse=True)[:12]))
