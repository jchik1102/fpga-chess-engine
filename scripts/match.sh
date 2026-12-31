#!/bin/bash
# Plays a match between two engines from balanced openings.
cd "$(dirname "$0")/.." || exit 1
name=$1 games=$2 limit=$3 a=$4 b=$5; shift 5
mkdir -p build/match
tools/fastchess/fastchess -engine cmd="$a" name=A -engine cmd="$b" name=B -each proto=uci $limit \
  -openings file=build/openings.epd format=epd order=random "start=${START:-1}" -srand "${SEED:-7}" -games 2 -rounds $((games / 2)) -repeat \
  -concurrency "${JOBS:-20}" -recover -ratinginterval 200 -pgnout file="build/match/$name.pgn" "$@" > "build/match/$name.txt" 2>&1
{ echo "A: $a"; echo "B: $b"; echo "limit: $limit, games: $games"
  grep -A12 '^Results of' "build/match/$name.txt" | tail -9
  echo "illegal moves: $(grep -ciE 'illegal move' "build/match/$name.txt"), time losses: $(grep -ciE 'loses on time' "build/match/$name.txt"), disconnects or stalls: $(grep -ciE 'disconnect|stall' "build/match/$name.txt")"
} | tee "results/pc/$name.log"
