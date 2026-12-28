"""Synthesizes the chessboard window's sounds into host/sounds/."""
import math
import random
import struct
import wave
from pathlib import Path

RATE = 44100
OUT = Path(__file__).resolve().parent.parent / "host" / "sounds"


def knock(at, pitch, volume):
    noise = random.Random(1)
    modes = ((1, 1.0, 45), (2.3, 0.5, 70), (4.1, 0.25, 110))
    return at, 0.15, lambda t: volume * (sum(a * math.exp(-d * t) * math.sin(2 * math.pi * pitch * m * t) for m, a, d in modes)
                                         + 0.5 * math.exp(-400 * t) * noise.uniform(-1, 1))


def bell(at, pitch, volume, length=0.45):
    return at, length, lambda t: volume * min(1, t / 0.004) * math.exp(-9 * t) * (math.sin(2 * math.pi * pitch * t) + 0.2 * math.sin(4 * math.pi * pitch * t))


MOVE = [knock(0, 330, 0.5)]
CAPTURE = [knock(0, 420, 0.55), knock(0.055, 260, 0.6)]
CHECK = [knock(0, 330, 0.5), bell(0.05, 988, 0.22), bell(0.15, 988, 0.22)]
ENGINE = [bell(0.03, 659, 0.22)]
SOUNDS = {
    "move": MOVE, "capture": CAPTURE, "check": CHECK,
    "engine_move": MOVE + ENGINE, "engine_capture": CAPTURE + ENGINE, "engine_check": CHECK + ENGINE,
    "end": [bell(0, 523, 0.25), bell(0.14, 659, 0.25), bell(0.28, 784, 0.25, 0.8)],
}


def main():
    OUT.mkdir(exist_ok=True)
    for name, parts in SOUNDS.items():
        samples = [0.0] * int(RATE * max(at + length for at, length, _ in parts))
        for at, length, wave_at in parts:
            first = int(at * RATE)
            count = min(int(length * RATE), len(samples) - first)
            for i in range(count):
                samples[first + i] += wave_at(i / RATE) * min(1, (count - i) / 400)
        peak = max(1, max(map(abs, samples)) / 0.95)
        with wave.open(str(OUT / f"{name}.wav"), "wb") as f:
            f.setparams((1, 2, RATE, 0, "NONE", ""))
            f.writeframes(b"".join(struct.pack("<h", int(32767 * x / peak)) for x in samples))


if __name__ == "__main__":
    main()
