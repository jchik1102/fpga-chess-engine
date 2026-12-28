"""Builds the boot loader and the board's engine."""
import json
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


def build(name, script, *args):
    elf, objects = OUT / f"{name}.elf", []
    options = [a for a in args if isinstance(a, str)]
    for source in (a for a in args if isinstance(a, Path)):
        objects.append(OUT / f"{source.parent.name}_{source.name}.o" if source.name != "uci.c" else OUT / "uci.o")
        subprocess.run([TOOL + "gcc", *FLAGS, *(o for o in options if not o.startswith("-Wl")), "-c", str(source), "-o", str(objects[-1])], check=True)
    subprocess.run([TOOL + "gcc", *FLAGS, *options, "-T", str(ROOT / "firmware" / script), *map(str, objects), "-o", str(elf)], check=True)
    tool("objcopy", "-O", "binary", elf, OUT / f"{name}.bin")
    (OUT / f"{name}.dis").write_text(tool("objdump", "-d", elf))
    symbols = {line.split()[2]: int(line.split()[0], 16) for line in tool("nm", elf).splitlines() if len(line.split()) == 3}
    (OUT / f"{name}.json").write_text(json.dumps(symbols, indent=1))
    return (OUT / f"{name}.bin").read_bytes(), symbols


data, at = build("loader", "loader.ld", "-Os", ROOT / "firmware/loader.S", ROOT / "firmware/loader.c")
if len(data) > 8 * ROM_WORDS:
    raise SystemExit("the loader does not fit the boot ROM")
padded = data + bytes(8 * ROM_WORDS - len(data))
(OUT / "loader_words.hex").write_text("".join(f"{int.from_bytes(padded[i:i + 8], 'little'):016x}\n" for i in range(0, len(padded), 8)))
print(f"loader: {len(data)} bytes")

engine = [ROOT / "engine" / f"{n}.c" for n in ("board", "model", "search", "uci")]
for name, extra in (("engine", ()), ("engine_hw", ("-DCHESS_HW",)), ("engine_xsim", ("-DCHESS_HW", "-DNETWORK_PRELOADED"))):
    data, table = build(name, "engine.ld", "-O2", "-DBOARD", "-DPOLL_NODES=32", *extra, "-fno-strict-aliasing", f"-Wl,--defsym=__loader={at['resident']:#x}",
                        "-Wl,--defsym=STACK_BYTES=17500", ROOT / "firmware/start.S", ROOT / "firmware/board.c", *engine)
    free = table["__stack_top"] - table["__bss_end"]
    if len(data) > 0xf800:
        raise SystemExit("the engine does not fit below the loader")
    print(f"{name}: {len(data)} bytes, data {table['__bss_end'] - table['__bss_start']}, stack {free}")
print("FIRMWARE_BUILT")
