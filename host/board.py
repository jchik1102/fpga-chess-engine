"""Loads the engine onto the real or simulated board and exchanges text with it."""
import os
import select
import subprocess
import time
import zlib
from pathlib import Path

from .firmware import packet

ROOT = Path(__file__).resolve().parent.parent
FIRMWARE = ROOT / "build/fw/engine.bin"
FIRMWARE_HW = ROOT / "build/fw/engine_hw.bin"
NETWORK = ROOT / "build/nn/network.bin"


class BoardError(RuntimeError):
    pass


class SimLink:
    nudge = 0

    def __init__(self, folder="sim0"):
        folder = ROOT / "build" / folder
        self.process = subprocess.Popen([str(folder / "Vboard_sim")], cwd=folder, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                        stderr=subprocess.DEVNULL, bufsize=0)

    def read(self):
        ready, _, _ = select.select([self.process.stdout], [], [], 0.002)
        if not ready:
            return b""
        data = os.read(self.process.stdout.fileno(), 65536)
        if not data:
            raise BoardError("the simulation ended")
        return data

    def write_all(self, data):
        self.process.stdin.write(data)

    def close(self):
        self.process.kill()
        self.process.wait()


class UsbLink:

    def __init__(self):
        from .jtag_atlantic import JtagAtlantic
        self.link = JtagAtlantic()
        self.nudged = 0.0

    def read(self):
        now = time.perf_counter()
        if now - self.nudged > 0.008:
            self.nudged = now
            self.link.write(b"\0")
        data = self.link.read()
        if not data:
            time.sleep(0.001)
        return data

    def write_all(self, data):
        self.link.write_all(data)

    def close(self):
        self.link.close()


class Board:
    def __init__(self, link, firmware=FIRMWARE, log=None, network=NETWORK):
        self.network = network
        self.link, self.buffer, self.log = link, b"", log
        self.unread = []
        self.load(Path(firmware).read_bytes())

    def close(self):
        self.link.close()

    def lines(self):
        if self.unread:
            kept, self.unread = self.unread, []
            return kept
        self.buffer += self.link.read()
        *whole, self.buffer = self.buffer.split(b"\n")
        text = [line.decode("ascii", "replace").strip("\r\0") for line in whole]
        if self.log:
            for line in text:
                self.log("< " + line)
        return text

    def send(self, line):
        if self.log:
            self.log("> " + line)
        self.link.write_all(line.encode("ascii", "replace") + b"\n")

    def wait(self, start, timeout):
        got, end = [], time.monotonic() + timeout
        while time.monotonic() < end:
            fresh = self.lines()
            for i, line in enumerate(fresh):
                got.append(line)
                if "TRAP" in line:
                    raise BoardError(f"the engine crashed: {line}")
                if line.startswith(start):
                    self.unread = fresh[i + 1:]
                    return got
        raise BoardError(f"no answer beginning with {start!r} in {timeout} s; got {got[-3:]}")

    def load(self, image):
        end = time.monotonic() + 20
        while True:
            self.link.write_all(b"\nstop\nquit\n\n")
            try:
                self.wait("LOADER", 1.5)
                break
            except BoardError:
                if time.monotonic() > end:
                    raise BoardError("the boot loader does not answer; is the FPGA programmed? KEY0 restarts it") from None
        quiet = time.monotonic()
        while time.monotonic() - quiet < 0.2:
            if self.lines():
                quiet = time.monotonic()
        self.link.write_all(packet(image))
        if self.wait(("LOADED", "BADLOAD"), 60)[-1] != "LOADED":
            raise BoardError("the engine arrived damaged")
        if self.wait(("READY", "NETWORK"), 10)[-1] == "NETWORK":
            data = Path(self.network).read_bytes()
            self.link.write_all(b"\xa5" + data + zlib.crc32(data).to_bytes(4, "little"))
            if self.wait("NETWORK_", 60)[-1] != "NETWORK_LOADED":
                raise BoardError("the network arrived damaged")
            self.wait("READY", 10)


def open_board(simulated=False, chess=0, log=None, firmware=None):
    return Board(SimLink(f"sim{chess}") if simulated else UsbLink(), firmware or (FIRMWARE_HW if chess else FIRMWARE), log)
