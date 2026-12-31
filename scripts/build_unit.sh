#!/bin/bash
# Builds the Verilator comparison of the chess hardware with the C reference.
set -e
cd "$(dirname "$0")/.."
out=build/${1:-unit}; rtl=${2:-rtl}
source ~/oss-cad-suite/environment
mkdir -p $out
# SHAPE sets parameters of the hardware, for example SHAPE=-GLANES=32
[ -n "$COLLIDE" ] && { C_TAG=-DLOW_TAG_MASK=3; V_TAG="+define+TAG_MASK=16'h3"; }
for f in board model nnue network; do gcc -O2 -march=native -DNNUE $C_TAG -c engine/$f.c -o $out/$f.o & done; wait
verilator --cc --exe --build -j 8 -O3 -Wno-fatal -Wno-lint -Wno-style --top-module chess_unit $SHAPE $V_TAG -CFLAGS "-O2 -I$PWD/engine" --Mdir $out \
  $rtl/chess_pkg.sv $rtl/attack_probe.sv $rtl/lowest_bit.sv $rtl/weight_ram.sv $rtl/nnue.sv $rtl/move_list.sv $rtl/chess_unit.sv tb/unit_sim.cpp \
  $PWD/$out/{board,model,nnue,network}.o -o unit_sim > $out/build.log 2>&1 || { grep -E '%Error|error:|undefined' $out/build.log | head -20; exit 1; }
[ -n "$UNIT_ONLY" ] && exit 0
mkdir -p $out/engine
D="-O2 -march=native -DNNUE -DHW_COMPARE"
for f in board nnue network uci; do gcc $D -c engine/$f.c -o $out/engine/$f.o & done
gcc $D -Dquiesce=model_quiesce -c engine/model.c -o $out/engine/model.o &
gcc $D -Dquiesce=hw_quiesce -Dlow_search=hw_low_search -Dchild_search=both_child -Dset_history=both_history -Dlow_forget=both_forget -Dlist_moves=both_list -c engine/search.c -o $out/engine/search.o & wait
verilator --cc --exe --build -j 8 -O3 -Wno-fatal -Wno-lint -Wno-style --top-module chess_unit $SHAPE -CFLAGS "-O2 -I$PWD/engine" --Mdir $out/engine \
  $rtl/chess_pkg.sv $rtl/attack_probe.sv $rtl/lowest_bit.sv $rtl/weight_ram.sv $rtl/nnue.sv $rtl/move_list.sv $rtl/chess_unit.sv tb/engine_sim.cpp \
  $PWD/$out/engine/{board,model,nnue,network,uci,search}.o -o engine_sim > $out/engine/build.log 2>&1 || { grep -E '%Error|error:|undefined' $out/engine/build.log | head -20; exit 1; }
