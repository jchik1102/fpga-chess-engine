"""Plays a short game by clicking in the chessboard window."""
import sys
import time
import tkinter as tk
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import chess

from host.play import SQUARE, PcEngine, Window

root = tk.Tk()
w = Window(root, PcEngine, 0.1)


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
    m = sorted(w.board.legal_moves, key=lambda m: m.uci())[0]
    click(m.from_square)
    click(m.to_square)
    assert len(w.board.move_stack) == before + 1
    until(lambda: not w.thinking)
    if w.board.is_game_over():
        break
    assert len(w.board.move_stack) == before + 2 and w.status.get().startswith("Play ")
moves = len(w.board.move_stack)
w.back()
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
w.engine.close()
print(f"PLAY_WINDOW_PASS {moves} half-moves")
