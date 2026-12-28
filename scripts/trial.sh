#!/bin/bash
# Plays variants of the engine against the current one on the virtual clock.
cd "$(dirname "$0")/.." || exit 1
games=$1 budget=$2; shift 2
for v in "$@"; do [ -e "results/pc/trials/${v%%=*}.log" ] && { echo "the name ${v%%=*} was used before"; exit 1; }; done
export SEED=${SEED:-7}
commit=$(git rev-parse --short HEAD)$(git diff --quiet HEAD -- engine || echo " with changes")
b() { gcc -std=gnu11 -O3 -march=native -flto -DNNUE -DVIRTUAL -DPOLL_NODES=64 $2 engine/{board,model,search,uci,pc,nnue,network}.c -o "build/t_$1"; }
b base "$BASE" &
for v in "$@"; do b "${v%%=*}" "$BASE ${v#*=}" & done; wait
jobs=$((${CORES:-24} / $#)); [ $jobs -lt 1 ] && jobs=1
for v in "$@"; do JOBS=$jobs scripts/match.sh "t_${v%%=*}" "$games" "nodes=$budget tc=inf" "build/t_${v%%=*}" build/t_base > "build/t_${v%%=*}.out" & done; wait
for v in "$@"; do n=${v%%=*}; cp "build/t_$n.out" "build/match/t_$n.summary"
  { echo "engine: $commit, openings seed $SEED, all with: $BASE, A with: ${v#*=}"; cat "build/t_$n.out"; } > "results/pc/trials/$n.log"
  echo "$v: $(grep -E '^Elo' "build/t_$n.out" | cut -d, -f1) $(grep -E '^Games' "build/t_$n.out") $(grep illegal "build/t_$n.out")"; rm -f "results/pc/t_$n.log"; done
