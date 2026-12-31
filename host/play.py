"""A chessboard window for playing against the FPGA engine."""
import argparse
import array
import ctypes
import io
import math
import subprocess
import threading
import tkinter as tk
import wave
import winsound
from datetime import datetime
from pathlib import Path
from queue import Empty, SimpleQueue
from tkinter import ttk

import chess
import chess.pgn

ROOT = Path(__file__).resolve().parent.parent
SQUARE = 80
DARK, LIGHT = "#739552", "#ebecd0"
DARK_LIT, LIGHT_LIT = "#b9ca43", "#f5f682"
ARROW = "#f08a00"
SLIDE_STEPS, SLIDE_MS = 16, 15
VOLUME = 35


def darker(colour):
    return "#" + "".join(f"{int(int(colour[i:i + 2], 16) * 0.82):02x}" for i in (1, 3, 5))


def scaled(name, percent):
    with wave.open(str(ROOT / "host" / "sounds" / f"{name}.wav"), "rb") as f:
        shape, samples = f.getparams(), array.array("h", f.readframes(f.getnframes()))
    gain = (percent / 100) ** 2
    out = io.BytesIO()
    with wave.open(out, "wb") as f:
        f.setparams(shape)
        f.writeframes(array.array("h", (int(x * gain) for x in samples)).tobytes())
    return out.getvalue()


class PcEngine:

    def __init__(self, program="build/chess-nn"):
        path = "/mnt/" + str(ROOT).replace("\\", "/").replace(":", "", 1)
        path = path[:5] + path[5].lower() + path[6:]
        self.p = subprocess.Popen(["wsl", "-d", "Ubuntu", "--", f"{path}/{program}"], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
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


def stockfish():
    found = sorted((ROOT / "tools/stockfish/stockfish").glob("stockfish-linux*"))
    if not found:
        raise RuntimeError("Stockfish is not in tools/stockfish")
    engine = PcEngine(found[0].relative_to(ROOT).as_posix())
    engine.send("setoption name Threads value 1")
    engine.send("setoption name Hash value 256")
    return engine


class Window:
    def __init__(self, root, connect, seconds=5.0, rival=None, name="fpga-chess-engine"):
        """With a rival (a function that starts Stockfish), the two engines play each other."""
        self.root, self.name, self.rival, self.engine, self.opponent = root, name, rival, None, None
        self.games = ROOT / "build" / "games"
        self.board, self.picked, self.answer, self.flipped = chess.Board(), None, None, False
        self.thinking, self.game, self.match = False, 0, 0
        self.jobs, self.rival_jobs, self.results = SimpleQueue(), SimpleQueue(), SimpleQueue()
        self.pieces = {c + p: tk.PhotoImage(master=root, file=ROOT / "host" / "pieces" / f"{c}{p}.png") for c in "wb" for p in "KQRBNP"}
        self.sliding = None
        root.title("FPGA chess engine")
        self.canvas = tk.Canvas(root, width=8 * SQUARE, height=8 * SQUARE, highlightthickness=0)
        self.canvas.grid(row=0, column=0, columnspan=7)
        self.canvas.bind("<Button-1>", self.click)
        self.status = tk.StringVar(value="Connecting to the engine...")
        tk.Label(root, textvariable=self.status, font=("Segoe UI", 13), anchor="w").grid(row=1, column=0, columnspan=7, sticky="we", padx=6, pady=4)
        for i, (text, action) in enumerate((("Engine is White", lambda: self.new(True)), ("Engine is Black", lambda: self.new(False)),
                                            ("Take back", self.back), ("Flip", self.flip))):
            tk.Button(root, text=text, command=action).grid(row=2, column=i, padx=3, pady=4)
        tk.Label(root, text="Seconds per move").grid(row=2, column=4)
        self.seconds = tk.StringVar(value=str(seconds))
        self.seconds_entry = tk.Entry(root, textvariable=self.seconds, width=5)
        self.seconds_entry.grid(row=2, column=5)
        self.sound_on = tk.BooleanVar(master=root, value=True)
        tk.Checkbutton(root, text="Sound", variable=self.sound_on).grid(row=2, column=6)
        tk.Label(root, text="Playing Stockfish." if rival else "Only for games against computer players.", fg="#666").grid(row=3, column=0, columnspan=4, sticky="w", padx=6)
        tk.Label(root, text="Volume").grid(row=3, column=4, sticky="e")
        self.volume = tk.DoubleVar(master=root, value=VOLUME)
        self.slider = ttk.Scale(root, from_=0, to=100, variable=self.volume, length=130)
        self.slider.grid(row=3, column=5, columnspan=2, padx=6, pady=6)
        self.slider.bind("<ButtonRelease-1>", lambda event: self.sound("engine_move"))
        self.playing = None
        self.engine_side = None
        threading.Thread(target=self.work, args=("engine", connect, self.jobs), daemon=True).start()
        if rival:
            threading.Thread(target=self.work, args=("opponent", rival, self.rival_jobs), daemon=True).start()
        self.draw()
        self.poll()

    def work(self, who, connect, jobs):
        try:
            engine = connect()
            setattr(self, who, engine)
            self.results.put(("ready", 0, None))
            before = 0
            while True:
                game, moves, ms, match = jobs.get()
                if match != before:
                    engine.send("ucinewgame")
                before = match
                engine.send("position startpos" + (" moves " + " ".join(moves) if moves else ""))
                engine.send(f"go movetime {ms}")
                lines = engine.wait("bestmove", ms / 1000 + 20)
                info = [x for x in lines if x.startswith("info depth") and " score " in x]
                self.results.put(("move", game, (lines[-1].split()[1], info[-1] if info else "")))
        except Exception as e:
            self.results.put(("error", 0, f"{'Stockfish' if who == 'opponent' else 'Engine'}: {e}"))

    def poll(self):
        try:
            while True:
                kind, game, value = self.results.get_nowait()
                if kind == "ready":
                    if self.engine and (self.opponent or not self.rival) and self.engine_side is None:
                        self.status.set("Choose the engine's side.")
                elif kind == "error":
                    self.status.set(value[:98])
                elif game == self.game:
                    self.answered(*value)
        except Empty:
            pass
        self.root.after(30, self.poll)

    def new(self, white):
        self.match += 1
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

    def result(self):
        """The result, or None while the game goes on. Draws that a player would have to claim end only a game against Stockfish."""
        if self.board.is_game_over():
            return self.board.result()
        return "1/2-1/2" if self.rival and (self.board.is_repetition(3) or self.board.is_fifty_moves()) else None

    def save(self):
        game, now = chess.pgn.Game.from_board(self.board), datetime.now()
        names = (self.name, "Stockfish") if self.engine_side else ("Stockfish", self.name)
        game.headers.update(Event="Chess window", Site="?", Date=now.strftime("%Y.%m.%d"), White=names[0], Black=names[1], Result=self.result(),
                            SecondsPerMove=self.seconds.get())
        self.games.mkdir(parents=True, exist_ok=True)
        (self.games / f"{now:%Y%m%d_%H%M%S_%f}.pgn").write_text(f"{game}\n", encoding="utf-8")

    def changed(self):
        self.game += 1
        self.picked, self.answer, self.thinking = None, None, False
        mine = self.board.turn == self.engine_side
        if self.result():
            self.status.set("Game over: " + self.result())
            if self.rival:
                self.save()
        elif mine or self.rival:
            try:
                ms = max(50, int(float(self.seconds.get()) * 1000))
            except ValueError:
                ms = 5000
            self.thinking = True
            self.status.set("The engine is thinking..." if mine else "Stockfish is thinking...")
            (self.jobs if mine else self.rival_jobs).put((self.game, [m.uci() for m in self.board.move_stack], ms, self.match))
        else:
            self.status.set("Enter the opponent's move.")
        self.draw()

    def sound(self, name):
        if not self.sound_on.get() or self.volume.get() < 1:
            return True
        data = scaled(name, self.volume.get())
        started = ctypes.windll.winmm.PlaySoundW(ctypes.c_char_p(data), None, winsound.SND_MEMORY | winsound.SND_ASYNC | winsound.SND_NODEFAULT)
        self.playing = data
        return bool(started)

    def push(self, m):
        by = "engine_" if self.board.turn == self.engine_side else ""
        capture = self.board.is_capture(m)
        self.board.push(m)
        if self.result():
            self.sound("end")
        else:
            self.sound(by + ("check" if self.board.is_check() else "capture" if capture else "move"))

    def answered(self, move, info):
        m = chess.Move.from_uci(move)
        name, mine = self.board.san(m), self.board.turn == self.engine_side
        slides = [(m.from_square, m.to_square)]
        if self.board.is_castling(m):
            rank, short = m.from_square & 56, m.to_square > m.from_square
            slides.append((rank + (7 if short else 0), rank + (5 if short else 3)))
        self.push(m)
        words = info.split()
        at = words.index("score") if "score" in words else 0
        detail = f"  (depth {words[2]}, score {words[at + 1]} {words[at + 2]})" if at else ""
        self.changed()
        self.answer = m
        after = "" if self.rival else "Then enter the opponent's move."
        self.status.set(f"{('The engine played' if mine else 'Stockfish played') if self.rival else 'Play'} {name}{detail}. " + ("Game over: " + self.result() if self.result() else after))
        self.draw()
        self.slide(slides)

    def square_at(self, x, y):
        f, r = x // SQUARE, 7 - y // SQUARE
        return chess.square(7 - f, 7 - r) if self.flipped else chess.square(f, r)

    def click(self, event):
        if self.rival or self.engine_side is None or self.thinking or self.board.turn == self.engine_side:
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
            self.push(options[0])
            self.changed()
            return
        menu = tk.Menu(self.root, tearoff=0)
        for m in sorted(options, key=lambda m: -m.promotion):
            menu.add_command(label=chess.piece_name(m.promotion), command=lambda m=m: self.play([m]))
        menu.tk_popup(self.root.winfo_pointerx(), self.root.winfo_pointery())

    def corner(self, s):
        f, r = chess.square_file(s), chess.square_rank(s)
        return ((7 - f) if self.flipped else f) * SQUARE, (r if self.flipped else 7 - r) * SQUARE

    def slide(self, slides, step=0):
        left = 1 - step / SLIDE_STEPS
        left *= left
        for a, b in slides:
            (ax, ay), (bx, by) = self.corner(a), self.corner(b)
            self.canvas.coords(f"piece{b}", bx + (ax - bx) * left, by + (ay - by) * left)
            self.canvas.tag_raise(f"piece{b}")
        self.sliding = self.root.after(SLIDE_MS, self.slide, slides, step + 1) if step < SLIDE_STEPS else None

    def arrow(self, m):
        (ax, ay), (bx, by) = self.corner(m.from_square), self.corner(m.to_square)
        half, length = SQUARE / 2, math.hypot(bx - ax, by - ay)
        short = 0.34 * SQUARE / length
        self.canvas.create_line(ax + half, ay + half, bx + half - (bx - ax) * short, by + half - (by - ay) * short,
                                fill=ARROW, width=12, arrow=tk.LAST, arrowshape=(26, 26, 13), tags="arrow")

    def draw(self):
        if self.sliding:
            self.root.after_cancel(self.sliding)
            self.sliding = None
        c = self.canvas
        c.delete("all")
        last = self.board.move_stack[-1] if self.board.move_stack else None
        lit = {self.picked} | ({last.from_square, last.to_square} if last else set())
        targets = {m.to_square for m in self.board.legal_moves if m.from_square == self.picked} if self.picked is not None else set()
        for s in chess.SQUARES:
            f, r = chess.square_file(s), chess.square_rank(s)
            x, y = self.corner(s)
            light = (f + r) % 2
            colour = ((DARK_LIT, LIGHT_LIT) if s in lit else (DARK, LIGHT))[light]
            c.create_rectangle(x, y, x + SQUARE, y + SQUARE, fill=colour, width=0)
            if s in targets:
                if self.board.piece_at(s):
                    c.create_oval(x + 4, y + 4, x + SQUARE - 4, y + SQUARE - 4, outline=darker(colour), width=7)
                else:
                    c.create_oval(x + SQUARE // 3, y + SQUARE // 3, x + SQUARE - SQUARE // 3, y + SQUARE - SQUARE // 3, fill=darker(colour), width=0)
            label = (LIGHT, DARK)[light]
            if y == 7 * SQUARE:
                c.create_text(x + SQUARE - 4, y + SQUARE - 2, text="abcdefgh"[f], anchor="se", fill=label, font=("Segoe UI", 11, "bold"))
            if x == 0:
                c.create_text(4, y + 1, text=str(r + 1), anchor="nw", fill=label, font=("Segoe UI", 11, "bold"))
        if last and last == self.answer:
            self.arrow(last)
        for s, piece in self.board.piece_map().items():
            c.create_image(*self.corner(s), image=self.pieces["bw"[piece.color] + piece.symbol().upper()], anchor="nw", tags=f"piece{s}")


def main():
    options = argparse.ArgumentParser()
    options.add_argument("--pc", action="store_true", help="the PC build instead of the FPGA")
    options.add_argument("--seconds", type=float, default=5)
    options.add_argument("--image", type=int, default=96, help="0 for the FPGA image without the chess hardware")
    options.add_argument("--stockfish", action="store_true", help="play full-strength Stockfish on the PC, to watch")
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
    window = Window(root, connect, a.seconds, stockfish if a.stockfish else None, "fpga-chess-engine " + ("(PC)" if a.pc else "(DE10-Lite)"))
    root.mainloop()
    for engine in (window.engine, window.opponent):
        if engine:
            engine.close()


if __name__ == "__main__":
    main()
