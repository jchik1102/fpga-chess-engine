"""Full test of one FPGA image on the DE10-Lite against the PC build."""
import argparse
import random
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
from host.board import open_board

PERFT = [("startpos", [20, 400, 8902, 197281]),
         ("fen r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1", [48, 2039, 97862]),
         ("fen 8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1", [14, 191, 2812, 43238]),
         ("fen r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1", [6, 264, 9467]),
         ("fen rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8", [44, 1486, 62379]),
         ("fen r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10", [46, 2079, 89890])]
options = argparse.ArgumentParser()
options.add_argument("image", type=int, choices=(0, 32, 64))
options.add_argument("--sim", action="store_true")
options.add_argument("--quick", action="store_true")
options.add_argument("--sof", help="default: the image named in fpga/images.txt")
options.add_argument("--positions", type=int, default=300)
a = options.parse_args()
out = ROOT / ("build" if a.sim else "results/board") / f"test{a.image}.log"
out.parent.mkdir(parents=True, exist_ok=True)
log = open(out, "w", newline="\n")


def say(*words):
    print(*words, flush=True)
    print(*words, file=log, flush=True)


def pc(commands):
    path = ROOT / "build" / ("chess-nn" if a.image else "chess")
    if sys.platform == "win32":
        drive = str(path)[0].lower()
        call = ["wsl", "-d", "Ubuntu", "--", f"/mnt/{drive}{str(path)[2:]}".replace("\\", "/")]
    else:
        call = [str(path)]
    p = subprocess.Popen(call, stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
    answers = []
    for command, end in commands:
        p.stdin.write(command + "\n")
        p.stdin.flush()
        if end:
            lines = []
            while not lines or not lines[-1].startswith(end):
                line = p.stdout.readline()
                assert line, "the PC build ended"
                lines.append(line.strip())
            answers.append(lines)
    p.kill()
    return answers


def result(lines):
    info = [x.split(" nps ")[0] for x in lines if x.startswith("info depth")]
    return (info[-1] if info else "", lines[-1])


started = time.time()
say(f"{'simulated board' if a.sim else 'DE10-Lite'}, image {a.image}, {time.strftime('%Y-%m-%d %H:%M')}")
if not a.sim:
    names = dict(x.split() for x in (ROOT / "fpga/images.txt").read_text().splitlines() if x and x[0] != "#")
    sof = Path(a.sof) if a.sof else ROOT / "build" / names[str(a.image)] / "output_files" / f"{names[str(a.image)]}.sof"
    say("programming", sof.name)
    p = subprocess.run([r"C:\intelFPGA_lite\24.1std\quartus\bin64\quartus_pgm.exe", "-m", "jtag", "-o", f"p;{sof}"], capture_output=True, text=True)
    if p.returncode:
        say(p.stdout[-600:])
        sys.exit("BOARD_TEST_FAIL: programming")
    time.sleep(1)
failures = 0
board = open_board(a.sim, a.image)
say("engine loaded" + (", network loaded" if a.image else ""))

depth = 3 if a.quick else 9 if a.image else 7
want = [x for x in pc([(f"bench {depth}", "bench total")])[0]]
board.send(f"bench {depth}")
got = board.wait("counter mispredict", 3600)
mine = [x for x in got if x.startswith("bench ")]
good = [x == y for x, y in zip(mine[:8], want[:8])]
nodes, ms = int(mine[-1].split()[2]), int(mine[-1].split()[4])
say("\n".join(mine))
say(f"bench depth {depth}: {sum(good)} of 8 positions equal the PC's; {nodes} nodes in {ms} ms, {nodes * 1000 // max(ms, 1)} per second")
failures += sum(good) != 8

for where, counts in PERFT:
    board.send("position " + where)
    n = 2 if a.quick else len(counts)
    board.send(f"go perft {n}")
    lines = board.wait("perft", 1200)
    ok = str(counts[n - 1]) in lines[-1].split()
    say(f"perft {n} {'equal' if ok else 'WRONG'}: {lines[-1]}, published {counts[n - 1]}")
    failures += not ok

rng = random.Random(2026)
openings = [x.split(";")[0].strip() for x in (ROOT / "build/openings.epd").read_text().splitlines() if x]
chosen, depth = rng.sample(openings, 6 if a.quick else a.positions), 4 if a.quick else 8 if a.image else 5
commands = [c for f in chosen for c in (("ucinewgame", None), (f"position fen {' '.join(f.split()[:4])} 0 1", None), (f"go depth {depth}", "bestmove"))]
board.send("setoption name Hash value 1")
wanted, same = [result(x) for x in pc([("setoption name Hash value 1", None)] + commands)], 0
for i, f in enumerate(chosen):
    for command, end in commands[3 * i:3 * i + 3]:
        board.send(command)
    mine = result(board.wait("bestmove", 600))
    if mine == wanted[i]:
        same += 1
    else:
        say("DIFFERENT", f, mine, wanted[i])
say(f"random positions to depth {depth}: {same} of {len(chosen)} equal the PC's (move, score and node count)")
failures += same != len(chosen)
board.send("quit")
board.wait("BYE", 10)
board.close()
say(f"{time.time() - started:.0f} s")
say("BOARD_TEST_PASS" if not failures else f"BOARD_TEST_FAIL: {failures} parts")
sys.exit(failures != 0)
