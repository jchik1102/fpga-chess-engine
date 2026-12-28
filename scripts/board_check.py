"""Compares the engine's moves, scores and node counts on the board with the PC build."""
import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
from host.board import open_board

options = argparse.ArgumentParser()
options.add_argument("--sim", action="store_true")
options.add_argument("--chess", type=int, default=0)
options.add_argument("--depth", type=int, default=4)
options.add_argument("--pc", required=True, help="output of build/chess bench <depth>")
options.add_argument("--out")
a = options.parse_args()
board = open_board(a.sim, a.chess)
board.send(f"bench {a.depth}")
got = board.wait("counter mispredict", 3600)
board.send("quit")
board.wait("BYE", 10)
board.close()
want = [x for x in Path(a.pc).read_text().splitlines() if x.startswith("bench ") and "total" not in x]
mine = [x for x in got if x.startswith("bench ") and "total" not in x]
counters = {x.split()[1]: int(x.split()[2]) for x in got if x.startswith("counter")}
total = sum(int(x.split()[4]) for x in mine)
lines = [f"{'simulated board (Verilator)' if a.sim else 'DE10-Lite'}, bench depth {a.depth}", *got]
cycles = counters["cycles"]
lines += [f"cycles per node {cycles / total:.0f}, nodes per second at 50 MHz {50e6 * total / cycles:.0f}, CPI {cycles / counters['retired']:.2f}",
          "(cycles include clearing the hash table for each position)",
          f"BOARD_CHECK_{'PASS' if mine == want and len(want) == 8 else 'FAIL'}: {sum(x == y for x, y in zip(mine, want))} of {len(want)} positions equal the PC's"]
print("\n".join(lines))
if a.out:
    Path(a.out).write_text("\n".join(lines) + "\n", newline="\n")
sys.exit("PASS" not in lines[-1])
