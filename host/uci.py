"""UCI bridge that lets chess programs use the board as an engine."""
import argparse
import sys
import threading
from queue import Empty, SimpleQueue

from .board import open_board


def main():
    options = argparse.ArgumentParser()
    options.add_argument("--sim", action="store_true", help="use the simulated board")
    options.add_argument("--chess", type=int, default=0, help="which simulation: 1 with the chess hardware")
    options.add_argument("--hash", type=int, default=32)
    options.add_argument("--overhead", type=int, default=60, help="ms kept back per move for the USB link")
    options.add_argument("--log")
    a = options.parse_args()
    sys.stdout.reconfigure(newline="\n")
    log = open(a.log, "a", buffering=1) if a.log else None
    board = open_board(a.sim, a.chess, (lambda s: print(s, file=log)) if log else None)
    if not a.sim:
        board.send(f"setoption name Hash value {a.hash}")
    board.send(f"setoption name Move Overhead value {a.overhead}")
    commands = SimpleQueue()

    def listen():
        for line in sys.stdin:
            commands.put(line.strip())
        commands.put("quit")

    threading.Thread(target=listen, daemon=True).start()
    while True:
        try:
            line = commands.get_nowait()
        except Empty:
            pass
        else:
            board.send(line)
            if line == "quit":
                break
        for line in board.lines():
            print(line, flush=True)
    board.close()


if __name__ == "__main__":
    main()
