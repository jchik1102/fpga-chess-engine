"""Checks UCI behaviour, mates and stopping on the build with sanitizers."""
import random
import subprocess
import time
from pathlib import Path

import chess
import pytest

from test_perft import ask, random_positions

ROOT = Path(__file__).resolve().parent.parent


@pytest.fixture(params=["chess-san", "chess-nn-san"])
def san(request):
    return ROOT / "build" / request.param


def best(lines):
    return [x.split()[1] for x in lines if x.startswith("bestmove")]


def test_handshake(san):
    out = ask(["uci", "isready"], san)
    assert out[0].startswith("id name") and "uciok" in out and out[-1] == "readyok"


@pytest.mark.parametrize("fen,mate,depth", [
    ("6k1/5ppp/8/8/8/8/8/R3K3 w - - 0 1", 1, 7), ("7k/8/8/8/8/8/R7/1R4K1 w - - 0 1", 2, 7),
    ("kbK5/pp6/1P6/8/8/8/8/R7 w - - 0 1", 2, 12), ("8/8/8/8/8/5k2/7q/5K2 w - - 0 1", None, 7)])
def test_mates(san, fen, mate, depth):
    out = ask([f"position fen {fen}", f"go depth {depth}"], san)
    if mate:
        assert f"score mate {mate} " in [x for x in out if x.startswith("info depth")][-1]
    else:
        assert best(out)


def test_no_legal_move(san):
    assert best(ask(["position startpos moves f2f3 e7e5 g2g4 d8h4", "go depth 3"], san)) == ["0000"]


def test_repetition_is_seen(san):
    out = ask(["position fen 6k1/5ppp/8/8/8/7q/5P2/R5K1 b - - 0 1", "go depth 5",
               "position startpos moves g1f3 g8f6 f3g1 f6g8 g1f3 g8f6 f3g1", "go depth 1"], san)
    assert len(best(out)) == 2


@pytest.mark.parametrize("seed", range(8))
def test_legal_answers(san, seed):
    boards = random_positions(100 + seed, 60)
    out = best(ask([c for b in boards for c in (f"position fen {b.fen()}", "go nodes 1500")], san))
    assert len(out) == len(boards)
    for b, m in zip(boards, out):
        assert chess.Move.from_uci(m) in b.legal_moves, b.fen()


def test_node_limit_and_repeatability(san):
    runs = [ask(["bench 6"], san) for _ in range(2)]
    strip = [[x for x in r if not x.startswith("bench total")] + [x.split(" ms")[0].rsplit(" ", 1)[0] for x in r if x.startswith("bench total")] for r in runs]
    assert strip[0] == strip[1] and len(strip[0]) == 9


def test_stop_during_infinite(san):
    p = subprocess.Popen([str(san)], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
    p.stdin.write("position startpos\ngo infinite\nisready\n"); p.stdin.flush()
    time.sleep(.5)
    t = time.time()
    p.stdin.write("stop\nquit\n"); p.stdin.flush()
    out = p.communicate(timeout=10)[0].splitlines()
    assert time.time() - t < 2 and "readyok" in out and len(best(out)) == 1


@pytest.mark.parametrize("seed", range(6))
def test_garbage(san, seed):
    rng = random.Random(seed)
    words = ["position", "startpos", "fen", "moves", "go", "e2e4", "e7e8q", "depth", "2", "-5", "8/8/8/8/8/8/8/8", "w", "-", "KQkq",
             "nodes", "50", "k7/8/8/8/8/8/8/7K", "e6", "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR", "movetime", "isready", "x" * 9000,
             "QQQQQQQQ/QQQQQQQQ/QQ6/8/8/8/k7/7K", "0", "stop", "eval", "99999999999999999999"]
    lines = []
    for _ in range(300):
        n = rng.randrange(1, 9)
        line = " ".join(rng.choice(words) for _ in range(n))
        if "go" in line.split():
            line += " depth 2 nodes 200"
        lines.append(line)
    assert ask(lines + ["isready"], san)[-1] == "readyok"


def limits(san):
    line = next(x for x in ask(["uci"], san) if x.startswith("option name UCI_Elo"))
    words = line.split()
    return int(words[words.index("min") + 1]), int(words[words.index("max") + 1])


def limited(elo):
    return ["setoption name UCI_LimitStrength value true", f"setoption name UCI_Elo value {elo}"]


def test_strength_options(san):
    out = ask(["uci"], san)
    assert "option name UCI_LimitStrength type check default false" in out
    low, high = limits(san)
    assert low < high


@pytest.mark.parametrize("part", range(8))
def test_limited_answers_are_legal(san, part):
    low, high = limits(san)
    boards = random_positions(200 + part, 10)
    levels = [low + (high - low) * (part + 8 * i) // 63 for i in range(8)] + [-5, 99999]
    out = ask([c for elo, b in zip(levels, boards) for c in (*limited(elo), f"position fen {b.fen()}", "go movetime 20000")], san)
    moves = best(out)
    assert len(moves) == len(boards) == len([x for x in out if x.startswith("bestmove")])
    for b, m in zip(boards, moves):
        assert chess.Move.from_uci(m) in b.legal_moves, b.fen()


def test_limited_without_legal_moves(san):
    low, high = limits(san)
    for elo in (low, high):
        out = ask([*limited(elo), "position startpos moves f2f3 e7e5 g2g4 d8h4", "go movetime 1000",
                   "position fen 7k/5Q2/6K1/8/8/8/8/8 b - - 0 1", "go movetime 1000"], san)
        assert best(out) == ["0000", "0000"]


def test_lowest_level_varies_and_full_strength_returns(san):
    low, _ = limits(san)
    fen = "position fen 6k1/5ppp/8/8/8/8/8/R3K3 w - - 0 1"
    out = best(ask([*limited(low), *[fen, "go movetime 1000"] * 200, "setoption name UCI_LimitStrength value false", fen, "go depth 5"], san))
    assert len(set(out[:200])) > 8 and out[200] == "a1a8"


def test_bench_ignores_the_level(san):
    low, _ = limits(san)
    runs = [[x for x in ask([*setup, "bench 5"], san) if x.startswith("bench ") and "total" not in x] for setup in ([], limited(low))]
    assert runs[0] == runs[1] and len(runs[0]) == 8


@pytest.mark.parametrize("top", [False, True])
def test_quit_and_stop_while_limited(san, top):
    elo = limits(san)[top]
    p = subprocess.Popen([str(san)], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
    p.stdin.write("\n".join([*limited(elo), "position startpos", "go movetime 60000", "stop", "isready", "go infinite"]) + "\n"); p.stdin.flush()
    time.sleep(.5)
    t = time.time()
    p.stdin.write("stop\nquit\n"); p.stdin.flush()
    out = p.communicate(timeout=10)[0].splitlines()
    assert time.time() - t < 2 and "readyok" in out and len(best(out)) == 2
    assert all(chess.Move.from_uci(m) in chess.Board().legal_moves for m in best(out))
