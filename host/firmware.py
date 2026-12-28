"""Packs a program in the format the boot loader expects."""
import zlib


def packet(image: bytes) -> bytes:
    return b"CHESSFW1" + len(image).to_bytes(4, "little") + zlib.crc32(image).to_bytes(4, "little") + image
