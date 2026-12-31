"""Plays a short game by clicking in the chessboard window."""
import array
import io
import sys
import tempfile
import time
import tkinter as tk
import wave
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import chess
import chess.pgn

from host.play import ROOT, SQUARE, PcEngine, Window, scaled, stockfish

root = tk.Tk()
sent = []


class Recorded(PcEngine):
    def send(self, line):
        sent.append(line)
        super().send(line)


w = Window(root, Recorded, 0.1)
sounds = []
w.sound = sounds.append


def until(condition, seconds=20):
    end = time.time() + seconds
    while not condition():
        assert time.time() < end, w.status.get()
        root.update()
        time.sleep(0.01)


def click(square):
    f, r = chess.square_file(square), chess.square_rank(square)
    e = tk.Event()
    e.x, e.y = (((7 - f) if w.flipped else f) + 0.5) * SQUARE, ((r if w.flipped else 7 - r) + 0.5) * SQUARE
    e.x, e.y = int(e.x), int(e.y)
    w.click(e)


until(lambda: "Choose" in w.status.get())
w.new(False)
for n in range(1, 16):
    before = len(w.board.move_stack)
    sounds.clear()
    m = sorted(w.board.legal_moves, key=lambda m: m.uci())[0]
    click(m.from_square)
    click(m.to_square)
    assert len(w.board.move_stack) == before + 1
    until(lambda: not w.thinking)
    if w.board.is_game_over():
        break
    assert len(w.board.move_stack) == before + 2 and w.status.get().startswith("Play ")
    assert len(sounds) == 2 and not sounds[0].startswith("engine_") and (sounds[1].startswith("engine_") or w.board.is_game_over()), sounds
    assert w.canvas.find_withtag("arrow") and w.sliding
moves = len(w.board.move_stack)
until(lambda: not w.sliding)
sounds.clear()
w.back()
assert not sounds and not w.canvas.find_withtag("arrow")
until(lambda: not w.thinking)
assert w.board.turn == chess.WHITE and len(w.board.move_stack) == (moves - 2 if moves % 2 == 0 else moves - 1)
w.new(True)
w.new(False)
until(lambda: w.engine is not None)
time.sleep(1)
root.update()
assert not w.board.move_stack
w.new(True)
until(lambda: not w.thinking)
assert len(w.board.move_stack) == 1


def after(fen, move, engine_side):
    w.board, w.engine_side = chess.Board(fen), engine_side
    sounds.clear()
    if engine_side == w.board.turn:
        w.answered(move, "")
    else:
        w.play([chess.Move.from_uci(move)])
    w.game += 1
    w.thinking = False
    return sounds[:]


KINGS = "4k3/8/8/8/8/8/8/R3K2R w KQ - 0 1"
assert after(KINGS, "a1a7", True) == ["engine_move"]
assert after(KINGS, "a1a8", True) == ["engine_check"]
assert after(KINGS, "a1a8", False) == ["check"]
assert after("4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 2", "e5d6", True) == ["engine_capture"]
assert after("4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 2", "e5d6", False) == ["capture"]
assert after("6k1/5ppp/8/8/8/8/8/R3K3 w - - 0 1", "a1a8", True) == ["end"]
for flipped in (False, True):
    w.flipped = flipped
    for move, king, rook in (("e1g1", chess.G1, chess.F1), ("e1c1", chess.C1, chess.D1)):
        after(KINGS, move, True)
        assert w.canvas.coords(f"piece{rook}") != list(w.corner(rook))
        until(lambda: not w.sliding)
        for s in (king, rook):
            assert w.canvas.coords(f"piece{s}") == [float(v) for v in w.corner(s)]
after(KINGS, "a1a7", True)
click(chess.E8)
assert not w.sliding and w.picked == chess.E8
for name in ("move", "capture", "check", "engine_move", "engine_capture", "engine_check", "end"):
    assert (ROOT / "host" / "sounds" / f"{name}.wav").is_file()
    peaks = []
    for percent in (100, 50, 0):
        with wave.open(io.BytesIO(scaled(name, percent))) as f:
            peaks.append(max(map(abs, array.array("h", f.readframes(f.getnframes())))))
    assert peaks[0] > 8000 and abs(peaks[1] - peaks[0] / 4) <= 1 and peaks[2] == 0, peaks


assert "ucinewgame" in sent and "go movetime 100" in sent and not [x for x in sent if x.startswith("setoption")]
w.engine.close()
root.withdraw()

root, heard = tk.Tk(), []


def recorded_stockfish():
    engine = stockfish()
    send = engine.send
    engine.send = lambda line: (heard.append(line), send(line))
    return engine


w = Window(root, Recorded, 0.05, recorded_stockfish, "test engine")
w.sound = sounds.append
w.slide = lambda slides: None
with tempfile.TemporaryDirectory() as folder:
    w.games = Path(folder)
    until(lambda: "Choose" in w.status.get())
    sent.clear()
    seen = set()
    w.new(True)
    while len(w.board.move_stack) < 6:
        root.update()
        w.click(type("At", (), {"x": SQUARE // 2, "y": 6 * SQUARE + SQUARE // 2}))
        assert w.picked is None
        seen.add(w.status.get().split(" played")[0])
    assert {"The engine", "Stockfish"} <= seen, seen
    until(lambda: w.result() and not w.thinking, 120)
    saved = list(w.games.glob("*.pgn"))
    assert len(saved) == 1 and "Game over" in w.status.get()
    game = chess.pgn.read_game(io.StringIO(saved[0].read_text()))
    assert (game.headers["White"], game.headers["Black"], game.headers["Result"]) == ("test engine", "Stockfish", w.result())
    assert list(game.mainline_moves()) == w.board.move_stack
    assert not [x for x in heard + sent if "UCI_" in x]
    assert "go movetime 50" in heard and "go movetime 50" in sent
    match = len(w.board.move_stack)
    w.new(False)
    until(lambda: len(w.board.move_stack) >= 2)
    assert w.status.get()
    w.board = chess.Board()
    for m in ("g1f3", "g8f6", "f3g1", "f6g8") * 2:
        assert w.result() is None
        w.board.push_uci(m)
    assert w.result() == "1/2-1/2"
w.engine.close()
w.opponent.close()
print(f"PLAY_WINDOW_PASS {moves} half-moves, {match} against Stockfish")
