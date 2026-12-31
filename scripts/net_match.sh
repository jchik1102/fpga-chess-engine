#!/bin/bash
# Plays a match between two networks in the same engine on the virtual clock. N is the size of the first network, NB of the other one.
cd "$(dirname "$0")/.." || exit 1
b() { gcc -std=gnu11 -O3 -march=native -flto "-DNN_N=$3" -DNNUE -DVIRTUAL -DPOLL_NODES=64 -Iengine engine/{board,model,search,uci,pc,nnue}.c "$2" -o "build/$1" || exit 1; }
b "net_$1" "$2" "${N:-96}"; b "net_$1_base" engine/network.c "${NB:-96}"
JOBS=${CORES:-24} scripts/match.sh "net_$1" "$3" "nodes=$4 tc=inf" "build/net_$1" "build/net_$1_base" > "build/match/net_$1.summary"
{ echo "engine: $(git rev-parse --short HEAD), openings seed ${SEED:-7} from number ${START:-1}, A: network $2, B: engine/network.c"; cat "build/match/net_$1.summary"; } > "results/pc/trials/net_$1.log"; rm -f "results/pc/net_$1.log"
grep -E "^Elo|^Games|illegal" "build/match/net_$1.summary"
