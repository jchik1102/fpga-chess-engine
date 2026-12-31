"""Builds the boot loader and the board's engine."""
import json
import re
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "build/fw"
TOOL = "riscv64-unknown-elf-"
ROM_WORDS = 256
FLAGS = ["-march=rv64im_zicsr_zifencei", "-mabi=lp64", "-mcmodel=medany", "-Wall", "-Wextra", "-Werror", "-ffreestanding", "-fno-builtin", "-ffunction-sections", "-Wl,--gc-sections",
         "-fno-tree-loop-distribute-patterns", "-nostdlib", "-nostartfiles", "-Wl,--no-relax", "-Wl,--no-warn-rwx-segments",
         f"-I{ROOT.parent / 'riscv-soc/sw'}"]
OUT.mkdir(parents=True, exist_ok=True)


def tool(name, *args):
    return subprocess.run([TOOL + name, *map(str, args)], check=True, capture_output=True, text=True).stdout


def check_stack(name, elf, objects):
    """Adds up the frames on the deepest path of calls, with MAX_PLY nested searches, and compares the sum with the free RAM."""
    frames, calls, now = {}, {}, None
    for path in (o.with_suffix(".su") for o in objects):
        for line in path.read_text().splitlines() if path.exists() else ():
            where, size, kind = line.split("\t")
            assert kind == "static" or kind == "dynamic,bounded", line
            frames[where.split(":")[-1]] = int(size)
    for line in tool("objdump", "-d", elf).splitlines():
        if label := re.match(r"[0-9a-f]+ <([^>]+)>:", line):
            now = label[1]
            calls[now] = set()
        elif jump := re.search(r"\t(?:jalr|jal|j|jr|call|tail)\t.*<([^>+]+)>", line):
            calls[now].add(jump[1])
        elif re.search(r"\tjalr\t(?!.*<)", line):
            raise SystemExit(f"{name}: a call through a pointer in {now}, so the stack cannot be checked")
    plies = int(re.search(r"#define MAX_PLY (\d+)", (ROOT / "engine/engine.h").read_text())[1])

    def frame(f):
        return frames.get(f.split(".")[0], 0)

    def deepest(f, path=()):
        below = [deepest(c, (*path, f)) for c in calls.get(f, ()) if c != f and c in calls and c not in path]
        bytes_, way = max(below, default=(0, ()))
        return bytes_ + frame(f) * (plies if f == "search" else 1), (f, *way)

    need, way = deepest("board_main")
    table = {line.split()[2]: int(line.split()[0], 16) for line in tool("nm", elf).splitlines() if len(line.split()) == 3}
    free = table["__stack_top"] - table["__bss_end"]
    print(f"{name}: the stack needs at most {need} bytes of {free} ({plies} nested searches; {' > '.join(way)})")
    if need > free:
        raise SystemExit("not enough RAM left for the stack")


def build(name, script, *args):
    elf, objects = OUT / f"{name}.elf", []
    options = [a for a in args if isinstance(a, str)]
    for source in (a for a in args if isinstance(a, Path)):
        objects.append(OUT / f"{source.parent.name}_{source.name}.o" if source.name != "uci.c" else OUT / "uci.o")
        subprocess.run([TOOL + "gcc", *FLAGS, *(o for o in options if not o.startswith("-Wl")), "-fstack-usage", "-c", str(source), "-o", str(objects[-1])], check=True)
    subprocess.run([TOOL + "gcc", *FLAGS, *options, "-T", str(ROOT / "firmware" / script), *map(str, objects), "-o", str(elf)], check=True)
    if any(o.suffix == ".o" and "engine" in o.name for o in objects):
        check_stack(name, elf, objects)
    tool("objcopy", "-O", "binary", elf, OUT / f"{name}.bin")
    (OUT / f"{name}.dis").write_text(tool("objdump", "-d", elf))
    symbols = {line.split()[2]: int(line.split()[0], 16) for line in tool("nm", elf).splitlines() if len(line.split()) == 3}
    (OUT / f"{name}.json").write_text(json.dumps(symbols, indent=1))
    return (OUT / f"{name}.bin").read_bytes(), symbols



def ram(size):
    return f"-DRAM_BYTES={size:#x}", f"-Wl,--defsym=RAM_BYTES={size:#x}"


# The image with the chess hardware has 48 KB of RAM, the one without has 64 KB. The loader takes the last 2 KB.
SMALL, LARGE = 0xc000, 0x10000
resident = {}
for name, size, words in (("loader", LARGE, "loader_words.hex"), ("loader_hw", SMALL, "loader_words_hw.hex")):
    data, at = build(name, "loader.ld", "-Os", *ram(size), ROOT / "firmware/loader.S", ROOT / "firmware/loader.c")
    if len(data) > 8 * ROM_WORDS:
        raise SystemExit("the loader does not fit the boot ROM")
    padded = data + bytes(8 * ROM_WORDS - len(data))
    (OUT / words).write_text("".join(f"{int.from_bytes(padded[i:i + 8], 'little'):016x}\n" for i in range(0, len(padded), 8)))
    resident[size] = at["resident"]
    print(f"{name}: {len(data)} bytes")

engine = [ROOT / "engine" / f"{n}.c" for n in ("board", "model", "search", "uci")]
for name, size, extra in (("engine", LARGE, ()), ("engine_hw", SMALL, ("-DCHESS_HW",)), ("engine_xsim", SMALL, ("-DCHESS_HW", "-DNETWORK_PRELOADED"))):
    data, table = build(name, "engine.ld", "-O2", "-DBOARD", "-DPOLL_NODES=32", *ram(size), *extra, "-fno-strict-aliasing", f"-Wl,--defsym=__loader={resident[size]:#x}",
                        ROOT / "firmware/start.S", ROOT / "firmware/board.c", *engine)
    free = table["__stack_top"] - table["__bss_end"]
    if len(data) > size - 0x800:
        raise SystemExit("the engine does not fit below the loader")
    print(f"{name}: {len(data)} bytes, data {table['__bss_end'] - table['__bss_start']}, stack {free}")
print("FIRMWARE_BUILT")
