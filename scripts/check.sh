#!/bin/bash
# Runs every check that needs neither the board nor Vivado.
cd "$(dirname "$0")/.." || exit 1
mkdir -p build/check; rm -f build/check/*
make -j4 > build/check/make 2>&1 || { tail -5 build/check/make; echo CHECK_FAIL; exit 1; }
scripts/build_unit.sh unit > build/check/build_unit 2>&1 || { tail -5 build/check/build_unit; echo CHECK_FAIL; exit 1; }
py=~/.venvs/chess/bin/python; names=(); pids=()
run() { names+=("$1"); ("${@:2}" > "build/check/$1" 2>&1) & pids+=($!); }
run uci $py -m pytest -q -p no:cacheprovider tests/test_uci.py
run perft $py -m pytest -q -p no:cacheprovider tests/test_perft.py
run unit_71 build/unit/unit_sim 71 500
run unit_72 build/unit/unit_sim 72 500
run endgames build/unit/unit_sim 73 3000 endgames
run engine build/unit/engine/engine_sim 7
bad=0
for i in "${!pids[@]}"; do wait "${pids[$i]}" || { bad=1; echo "${names[$i]} FAILED"; }; echo "${names[$i]}: $(tail -1 "build/check/${names[$i]}" | cut -c1-120)"; done
[ $bad = 0 ] && echo CHECK_PASS || { echo CHECK_FAIL; exit 1; }
