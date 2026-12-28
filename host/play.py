"""A chessboard window for playing against the FPGA engine."""
import argparse
import subprocess
import threading
import tkinter as tk
from pathlib import Path
from queue import Empty, SimpleQueue

import chess

ROOT = Path(__file__).resolve().parent.parent
SQUARE = 64
LIGHT, DARK, PICKED, LAST, ANSWER = "#eeeed2", "#769656", "#f6f669", "#baca44", "#f0a050"


class PcEngine:

    def __init__(self):
        path = "/mnt/" + str(ROOT).replace("\\", "/").replace(":", "", 1)
        path = path[:5] + path[5].lower() + path[6:]
        self.p = subprocess.Popen(["wsl", "-d", "Ubuntu", "--", f"{path}/build/chess-nn"], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                  text=True, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))

    def send(self, line):
        self.p.stdin.write(line + "\n")
        self.p.stdin.flush()

    def wait(self, start, timeout):
        got = []
        for line in self.p.stdout:
            got.append(line.strip())
            if line.startswith(start):
                return got
        raise RuntimeError("the engine ended")

    def close(self):
        self.p.kill()


class Window:
    def __init__(self, root, connect, seconds=5.0):
        self.root, self.connect, self.engine = root, connect, None
        self.board, self.picked, self.answer, self.flipped = chess.Board(), None, None, False
        self.thinking, self.game = False, 0
        self.jobs, self.results = SimpleQueue(), SimpleQueue()
        root.title("FPGA chess engine")
        self.canvas = tk.Canvas(root, width=8 * SQUARE, height=8 * SQUARE, highlightthickness=0)
        self.canvas.grid(row=0, column=0, columnspan=6)
        self.canvas.bind("<Button-1>", self.click)
        self.status = tk.StringVar(value="Connecting to the engine...")
        tk.Label(root, textvariable=self.status, font=("Segoe UI", 13), anchor="w").grid(row=1, column=0, columnspan=6, sticky="we", padx=6, pady=4)
        for i, (text, action) in enumerate((("Engine is White", lambda: self.new(True)), ("Engine is Black", lambda: self.new(False)),
                                            ("Take back", self.back), ("Flip", self.flip))):
            tk.Button(root, text=text, command=action).grid(row=2, column=i, padx=3, pady=4)
        tk.Label(root, text="Seconds per move").grid(row=2, column=4)
        self.seconds = tk.StringVar(value=str(seconds))
        tk.Entry(root, textvariable=self.seconds, width=5).grid(row=2, column=5)
        tk.Label(root, text="Only for games against computer players.", fg="#666").grid(row=3, column=0, columnspan=6, sticky="w", padx=6)
        self.engine_side = None
        threading.Thread(target=self.work, daemon=True).start()
        self.draw()
        self.poll()

    def work(self):
        try:
            self.engine = self.connect()
            self.results.put(("ready", 0, None))
            while True:
                game, moves, ms = self.jobs.get()
                self.engine.send("position startpos" + (" moves " + " ".join(moves) if moves else ""))
                self.engine.send(f"go movetime {ms}")
                lines = self.engine.wait("bestmove", ms / 1000 + 20)
                info = [x for x in lines if x.startswith("info depth")]
                self.results.put(("move", game, (lines[-1].split()[1], info[-1] if info else "")))
        except Exception as e:
            self.results.put(("error", 0, str(e)))

    def poll(self):
        try:
            while True:
                kind, game, value = self.results.get_nowait()
                if kind == "ready":
                    self.status.set("Choose the engine's side.")
                elif kind == "error":
                    self.status.set("Engine: " + value[:90])
                elif game == self.game:
                    self.answered(*value)
        except Empty:
            pass
        self.root.after(30, self.poll)

    def new(self, white):
        self.board, self.engine_side, self.flipped = chess.Board(), white, not white
        self.changed()

    def back(self):
        if self.engine_side is None or not self.board.move_stack:
            return
        self.board.pop()
        while self.board.move_stack and self.board.turn == self.engine_side:
            self.board.pop()
        self.changed()

    def flip(self):
        self.flipped = not self.flipped
        self.draw()

    def changed(self):
        self.game += 1
        self.picked, self.answer, self.thinking = None, None, False
        if self.board.is_game_over(claim_draw=False):
            self.status.set("Game over: " + self.board.result())
        elif self.board.turn == self.engine_side:
            try:
                ms = max(50, int(float(self.seconds.get()) * 1000))
            except ValueError:
                ms = 5000
            self.thinking = True
            self.status.set("The engine is thinking...")
            self.jobs.put((self.game, [m.uci() for m in self.board.move_stack], ms))
        else:
            self.status.set("Enter the opponent's move.")
        self.draw()

    def answered(self, move, info):
        m = chess.Move.from_uci(move)
        name = self.board.san(m)
        self.board.push(m)
        words = info.split()
        detail = f"  (depth {words[2]}, score {words[4]} {words[5]})" if len(words) > 5 else ""
        self.changed()
        self.answer = m
        self.status.set(f"Play {name}{detail}. " + ("Then enter the opponent's move." if not self.board.is_game_over() else "Game over: " + self.board.result()))
        self.draw()

    def square_at(self, x, y):
        f, r = x // SQUARE, 7 - y // SQUARE
        return chess.square(7 - f, 7 - r) if self.flipped else chess.square(f, r)

    def click(self, event):
        if self.engine_side is None or self.thinking or self.board.turn == self.engine_side:
            return
        s = self.square_at(event.x, event.y)
        if self.picked is not None:
            options = [m for m in self.board.legal_moves if m.from_square == self.picked and m.to_square == s]
            if options:
                self.play(options)
                return
        piece = self.board.piece_at(s)
        self.picked = s if piece and piece.color == self.board.turn else None
        self.draw()

    def play(self, options):
        if len(options) == 1:
            self.board.push(options[0])
            self.changed()
            return
        menu = tk.Menu(self.root, tearoff=0)
        for m in sorted(options, key=lambda m: -m.promotion):
            menu.add_command(label=chess.piece_name(m.promotion), command=lambda m=m: self.play([m]))
        menu.tk_popup(self.root.winfo_pointerx(), self.root.winfo_pointery())

    def draw(self):
        c = self.canvas
        c.delete("all")
        last = self.board.move_stack[-1] if self.board.move_stack else None
        targets = [m.to_square for m in self.board.legal_moves if m.from_square == self.picked] if self.picked is not None else []
        for s in chess.SQUARES:
            f, r = chess.square_file(s), chess.square_rank(s)
            x, y = ((7 - f) if self.flipped else f) * SQUARE, (r if self.flipped else 7 - r) * SQUARE
            colour = LIGHT if (f + r) % 2 else DARK
            if last and s in (last.from_square, last.to_square):
                colour = ANSWER if last == self.answer else LAST
            if s == self.picked:
                colour = PICKED
            c.create_rectangle(x, y, x + SQUARE, y + SQUARE, fill=colour, width=0)
            piece = self.board.piece_at(s)
            if piece:
                c.create_text(x + SQUARE // 2, y + SQUARE // 2, text=chess.UNICODE_PIECE_SYMBOLS[piece.symbol().lower()], font=("Segoe UI Symbol", 36),
                              fill="white" if piece.color else "black")
            if s in targets:
                c.create_oval(x + 26, y + 26, x + 38, y + 38, fill="#444", width=0)
            if y == 7 * SQUARE:
                c.create_text(x + 57, y + 55, text="abcdefgh"[f], font=("Segoe UI", 9))
            if x == 0:
                c.create_text(6, y + 9, text=str(r + 1), font=("Segoe UI", 9))


def main():
    options = argparse.ArgumentParser()
    options.add_argument("--pc", action="store_true", help="the PC build instead of the FPGA")
    options.add_argument("--seconds", type=float, default=5)
    options.add_argument("--image", type=int, default=64, help="0 for the FPGA image without the chess hardware")
    a = options.parse_args()

    def connect():
        if a.pc:
            return PcEngine()
        from .board import open_board
        board = open_board(chess=a.image)
        board.send("setoption name Hash value 32")
        return board
    root = tk.Tk()
    root.resizable(False, False)
    window = Window(root, connect, a.seconds)
    root.mainloop()
    if window.engine:
        window.engine.close()


if __name__ == "__main__":
    main()
