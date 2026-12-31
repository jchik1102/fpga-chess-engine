"""Simulates the whole chess computer in XSim with a strict SDRAM model."""
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

SOC, OUT = ROOT.parent / "riscv-soc", ROOT / f"build/xsim_top_{os.getpid()}"
VIVADO = Path(r"C:\AMDDesignTools\2025.2\Vivado\bin")
RTL = """soc/platform_pkg soc/soc_pkg core/core_pkg core/decoder core/alu core/load_store core/regfile core/mul_iter
core/div_iter core/muldiv_unit core/csr_file core/core_multicycle core/core_pipeline soc/bus_arbiter soc/bus_decoder
soc/mmio_bus peripherals/uart peripherals/jtag_uart_mmio peripherals/timer peripherals/perf_counters peripherals/irq_ctrl
memory/cache memory/cache_regs soc/burst_arbiter memory/onchip_ram memory/sdram_ctrl memory/boot_rom soc/cpu_soc""".split()


def source(name):
    own = ROOT / f"rtl/soc/{name.split('/')[-1]}.sv"
    return own if chess and own.exists() else SOC / f"rtl/{name}.sv"


def run(name, *args):
    done = subprocess.run([str(VIVADO / f"{name}.bat"), *map(str, args)], cwd=OUT, capture_output=True, text=True)
    if done.returncode:
        sys.exit(f"{name} failed\n" + "\n".join(x for x in done.stdout.splitlines() if re.search("ERROR|Fatal", x)))


os.environ["XILINX_VIVADO"] = str(VIVADO.parent)
OUT.mkdir(parents=True)
chess = int(sys.argv[1]) if len(sys.argv) > 1 else 0
if chess:
    data = (ROOT / "build/nn/network.bin").read_bytes()
    keys = [int(x, 16) for x in (ROOT / "tb/zobrist.hex").read_text().split()] + [0] * 26
    assert len(data) == 794 * chess + 64
    for i in range(chess):
        (OUT / f"weight{i}.hex").write_text("\n".join(f"{data[r * chess + i] | (keys[r] >> i & 1) << 8:03x}" for r in range(794)) + "\n")
    words = [int.from_bytes(data[i:i + 8], "little") for i in range(794 * chess, len(data), 8)]
    (OUT / "bias.hex").write_text("\n".join(f"{w & 0xffffffff:08x}" for w in words) + "\n")
image = (ROOT / f"build/fw/engine{'_xsim' if chess else ''}.bin").read_bytes().ljust(32768, b"\0")
(OUT / "engine_words.hex").write_text("".join(f"{int.from_bytes(image[i:i + 8], 'little'):016x}\n" for i in range(0, len(image), 8)))
commands = f"position startpos moves e2e4\ngo depth {4 if chess else 2}\n"
script = [0x100, *b"uci\n", *commands.encode()]
(OUT / "pc.hex").write_text("\n".join(f"{b:x}" for b in script) + "\n")
(OUT / "top.f").write_text(f"-generic_top CHESS={chess}\n")
run("xvlog", "--sv", *(source(n) for n in RTL), SOC / "tb/unit/sdram_model.sv", SOC / "tb/core/sdram_pll_sim.sv",
    *([ROOT / "rtl/chess_pkg.sv", *(p for p in sorted((ROOT / "rtl").glob("*.sv")) if p.name not in ("chess_pkg.sv", "chess_soc.sv", "chess_top.sv"))] if chess else []),
    ROOT / "rtl/chess_soc.sv", ROOT / "rtl/chess_top.sv", ROOT / "tb/chess_top_tb.sv")
run("xelab", "chess_top_tb", "-s", "top", "-O3", "-f", "top.f", "--timescale", "1ns/1ps")
run("xsim", "top", "-runall", "-onerror", "quit", "-log", "top.log")
log = (OUT / "top.log").read_text()
found = re.search("CHESS_TOP_TB_PASS.*", log)
text = (OUT / "board.txt").read_text()
ok = bool(found) and "uciok" in text and "bestmove" in text and "TRAP" not in text and not re.search(r"(?m)^\s*(Fatal|Error):", log)
engine = ROOT / f"build/chess{'-nn' if chess else ''}"
path = f"/mnt/{str(engine)[0].lower()}{str(engine)[2:]}".replace("\\", "/")
player = subprocess.Popen(["wsl", "-d", "Ubuntu", "--", path], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
player.stdin.write(commands)
player.stdin.flush()
pc = ""
while "bestmove" not in pc:
    line = player.stdout.readline()
    if not line:
        sys.exit("the PC build ended")
    pc += line
player.kill()


def answers(lines):
    return [x.split(" nps ")[0] for x in lines.splitlines() if x.startswith(("info depth", "bestmove"))]


same = answers(text) == answers(pc) and len(answers(pc)) > 1
ok = ok and same
report = text + (found[0] if found else "\n".join(log.splitlines()[-5:])) + f"\nanswers {'equal' if same else 'DIFFERENT FROM'} the PC's\nTOP_SIM_{'PASS' if ok else 'FAIL'}\n"
(ROOT / f"results/sim/top{chess or ''}.log").write_text(report, newline="\n")
print(report)
if ok:
    shutil.rmtree(OUT, ignore_errors=True)
sys.exit(not ok)
