#!/bin/bash
# Plays the board against rated engines to measure its strength.
cd "$(dirname "$0")/.." || exit 1
name=$1 games=$2 tc=$3; shift 3
S=$(find tools/stockfish -type f -name 'stockfish*' -perm -u+x | head -1)
opponents=()
for e in "$@"; do
  if [ -x "$e" ]; then opponents+=(-engine "cmd=$e" "name=$(basename "$e")" option.Hash=32); continue; fi
  opponents+=(-engine "cmd=$S" "name=Stockfish-$e" option.UCI_LimitStrength=true "option.UCI_Elo=$e" option.Threads=1 option.Hash=16)
done
mkdir -p results/board
tools/fastchess/fastchess -engine cmd=scripts/board_uci.sh name=DE10-Lite "${opponents[@]}" -each proto=uci "tc=$tc" \
  -tournament gauntlet -seeds 1 -openings file=build/openings.epd format=epd order=random "start=${START:-1}" -srand "${SEED:-11}" -games 2 -rounds $((games / 2)) -repeat \
  -concurrency 1 -recover -ratinginterval 2 -pgnout "file=results/board/$name.pgn" > "build/match/$name.txt" 2>&1
grep -E "illegal|loses on time|disconnect|stall" "build/match/$name.txt" | head
tail -20 "build/match/$name.txt"
