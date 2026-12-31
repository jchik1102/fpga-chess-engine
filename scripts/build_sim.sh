#!/bin/bash
# Builds the Verilator simulation of the whole chess computer.
set -e
cd "$(dirname "$0")/.."
chess=${1:-0}; S=../riscv-soc/rtl
[ -f ~/oss-cad-suite/environment ] && source ~/oss-cad-suite/environment
mkdir -p build/sim$chess
SOC="soc/platform_pkg soc/soc_pkg core/core_pkg core/decoder core/alu core/load_store core/regfile core/mul_iter core/div_iter core/muldiv_unit core/csr_file
core/core_multicycle core/core_pipeline soc/bus_arbiter soc/bus_decoder soc/mmio_bus peripherals/uart peripherals/jtag_uart_mmio peripherals/timer
peripherals/perf_counters peripherals/irq_ctrl memory/cache memory/cache_regs soc/burst_arbiter memory/onchip_ram memory/sdram_ctrl memory/boot_rom soc/cpu_soc"
# rtl/soc has smaller versions of some files, for the image with the chess hardware
files=(); for f in $SOC; do own=rtl/soc/${f##*/}.sv; if [ "$chess" != 0 ] && [ -f "$own" ]; then files+=("$own"); else files+=("$S/$f.sv"); fi; done
if [ "$chess" != 0 ]; then files+=(rtl/chess_pkg.sv $(ls rtl/*.sv | grep -vE 'chess_(pkg|soc|top)')); fi
verilator --cc --exe --build -j 12 -O3 -Wno-fatal -Wno-lint -Wno-style --top-module board_sim -GCHESS=$chess \
  -CFLAGS "-O2" --Mdir build/sim$chess "${files[@]}" rtl/chess_soc.sv tb/fast_sdram.sv tb/board_sim.sv tb/board_sim.cpp ${SIM_ARGS:-} > build/sim$chess/build.log 2>&1 || { grep -E '%Error|error:' build/sim$chess/build.log | head -20; exit 1; }
if [ "$chess" != 0 ]; then cp build/fw/loader_words_hw.hex build/sim$chess/loader_words.hex; else cp build/fw/loader_words.hex build/sim$chess/; fi
echo "SIM_BUILT $chess"
