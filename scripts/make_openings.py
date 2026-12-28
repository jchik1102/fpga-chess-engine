"""Makes balanced random opening positions for matches."""
import random
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import chess
import chess.engine

ROOT = Path(__file__).resolve().parent.parent
SF = str(ROOT / "tools/stockfish/stockfish/stockfish-linux-x86-64-universal")


def work(seed):
    rng, out = random.Random(seed), []
    with chess.engine.SimpleEngine.popen_uci(SF) as sf:
        while len(out) < 250:
            b = chess.Board()
            for _ in range(8):
                moves = list(b.legal_moves)
                if not moves:
                    break
                b.push(rng.choice(moves))
            if b.is_game_over():
                continue
            s = sf.analyse(b, chess.engine.Limit(nodes=4000))["score"].white().score(mate_score=9999)
            if abs(s) <= 60:
                out.append(b.fen())
    return out


with ThreadPoolExecutor(16) as pool:
    fens = sorted({f for part in pool.map(work, range(16)) for f in part})
(ROOT / "build/openings.epd").write_text("\n".join(fens) + "\n")
print(len(fens), "openings")
