"""Checks move generation against published perft counts and python-chess."""
import random
import subprocess
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import chess
import pytest

ROOT = Path(__file__).resolve().parent.parent
ENGINE = ROOT / "build/chess"
PUBLISHED = [
    (chess.STARTING_FEN, [20, 400, 8902, 197281, 4865609, 119060324]),
    ("r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1", [48, 2039, 97862, 4085603, 193690690]),
    ("8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1", [14, 191, 2812, 43238, 674624, 11030083, 178633661]),
    ("r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1", [6, 264, 9467, 422333, 15833292]),
    ("rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8", [44, 1486, 62379, 2103487, 89941194]),
    ("r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10", [46, 2079, 89890, 3894594, 164075551]),
]


def ask(commands, engine=ENGINE):
    ends = {"go": ("bestmove", "perft"), "bench": ("bench total",), "isready": ("readyok",), "uci": ("uciok",)}
    p, out = subprocess.Popen([str(engine)], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True), []
    for c in commands:
        p.stdin.write(c + "\n")
        end = ends.get((c.split() or [""])[0])
        if end and len(c) < 8191:
            p.stdin.flush()
            while True:
                line = p.stdout.readline()
                assert line, f"engine ended at: {c[:100]}"
                out.append(line.rstrip("\n"))
                if line.startswith(end):
                    break
    p.stdin.write("quit\n")
    p.stdin.close()
    out += p.stdout.read().splitlines()
    assert p.wait() == 0
    return out


@pytest.mark.parametrize("fen,depth,count", [(f, d + 1, n) for f, c in PUBLISHED for d, n in enumerate(c)])
def test_published(fen, depth, count):
    out = ask([f"position fen {fen}", f"go perft {depth}"])
    assert [int(x.split()[1]) for x in out if x.startswith("perft")] == [count]


def count(board, depth):
    if depth == 1:
        return board.legal_moves.count()
    n = 0
    for m in list(board.legal_moves):
        board.push(m)
        n += count(board, depth - 1)
        board.pop()
    return n


def random_positions(seed, n):
    rng, out = random.Random(seed), []
    while len(out) < n:
        board = chess.Board()
        for _ in range(rng.randrange(10, 160)):
            moves = list(board.legal_moves)
            if not moves:
                break
            special = [m for m in moves if m.promotion or board.is_en_passant(m) or board.is_castling(m)]
            board.push(rng.choice(special if special and rng.random() < .3 else moves))
        if any(board.legal_moves):
            out.append(board.copy(stack=False))
    return out


@pytest.mark.parametrize("seed", range(16))
def test_random_against_python_chess(seed):
    boards = random_positions(seed, 125)
    commands = [c for b in boards for c in (f"position fen {b.fen()}", "go perft 2")]
    got = [int(x.split()[1]) for x in ask(commands, ROOT / "build/chess-san") if x.startswith("perft")]
    want = [count(b, 2) for b in boards]
    assert got == want
