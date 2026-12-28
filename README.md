# Chess engine on a DE10-Lite

A chess engine that runs on a Terasic DE10-Lite (MAX 10 `10M50DAF484C7G`, 50 MHz). The main search is C on the RV64IM processor of [riscv-soc](https://github.com/jchik1102/riscv-soc). A custom RTL unit, `chess_unit`, keeps the board, evaluates it with a small neural network, sorts the moves, and searches the last five plies and all captures. The PC only passes text over USB (the UCI protocol); it computes no moves.

**Strength, measured on the board: about 2740 Elo (95% interval 2684 to 2795)** from [126 games](results/board/rated_v7.log) at 60 s + 0.6 s against five engines, with their CCRL Blitz ratings held fixed. This is not a CCRL rating: it holds for these opponents, this time control and the PC they ran on.

```
 PC                              DE10-Lite, 50 MHz
 UCI bridge (host/uci.py) <-USB-> RV64IM CPU, C: main search, hash table in SDRAM, time control
 chessboard (host/play.py)            | memory-mapped registers (rtl/tensor_port.sv)
                                  chess_unit, RTL:
                                      board, make/unmake    attack probe, one square per cycle
                                      neural network        exchange evaluation
                                      5-ply search with its own hash table, killers and history
                                      sorted move list for the CPU
```

## Results

### Rating

The board played one game at a time. The opponents were chosen before the first game; the [games](results/board/rated_v7.pgn) had no illegal moves and no losses on time.

| Opponent | CCRL Blitz | Won | Drawn | Lost | Score |
| --- | --- | --- | --- | --- | --- |
| Blunder 7.6.0 | 2618 | 12 | 4 | 10 | 54% |
| Weiss 0.9 | 2649 | 17 | 2 | 7 | 69% |
| Blunder 8.5.5 | 2662 | 11 | 5 | 10 | 52% |
| Stash 21.0 | 2713 | 11 | 4 | 9 | 54% |
| Weiss 0.10 | 2847 | 10 | 5 | 9 | 52% |

The first version was rated [about 2500 (2421 to 2569)](results/board/rated.log) from 100 games against five other engines at the same time control.

### Board and FPGA

| | Software only | With `chess_unit` |
| --- | --- | --- |
| Logic elements, of 49,760 | 22,677 (46%) | 37,109 (75%) |
| M9K memory blocks, of 182 | 81 (45%) | 176 (97%) |
| Setup / hold slack at 50 MHz, worst corner | +0.531 / +0.148 ns | +0.653 / +0.130 ns |
| Positions searched per second, measured on the board | [11,396](results/board/test0.log) | [455,560](results/board/test64.log) |

Fits: [results/fit/chess.txt](results/fit/chess.txt), fitter seed 4. The two speeds are not a like-for-like speedup: the software-only build uses a hand-written evaluation and searches a different tree, and its board run is from the first version of the engine.

### Verification

The rules of the hardware search are written in C ([engine/model.c](engine/model.c)). The RTL has to give the same score **and the same node count**, so a difference anywhere in the tree shows up.

| Check | Result |
| --- | --- |
| [Random positions](results/unit/random.log), RTL against C (Verilator) | 30,000 searches (3.1 million nodes, 46 cycles per node), 30,000 child searches and 90,000 move lists equal |
| [Whole engine with the RTL attached](results/unit/random.log) (Verilator) | Every request of the bench at depth 9 done by both and equal, with hash tables and history kept between requests |
| [Injected bugs](results/unit/mutants.log) | 81 of 81 caught by the random test |
| [Exchange rule](tests/exchange_check.c) | Equal to a full search of the recaptures on 1,012,278 captures |
| [Bus wrapper](results/formal/port.log) (SymbiYosys, k-induction, unbounded) | No response lost, repeated or invented; every write passed on once. `chess_unit` is abstracted, so this says nothing about the search |
| [Whole computer](results/sim/top64.log) (Vivado XSim, riscv-soc's strict SDRAM model) | Same answers as the PC, no SDRAM timing violations |
| [PC tests](results/pc/tests.log) | 95 passed: published perft counts, 2,000 random positions against python-chess, mates, UCI input, stopping |
| [**On the board**](results/board/test64.log) | 300 of 300 random positions at depth 8, 8 of 8 bench positions at depth 9 and 6 of 6 perft counts equal the PC's |

There is no UVM and no functional-coverage closure in this project, and the search itself is tested, not proven.

### The network

768 inputs, 64 values per side, 8-bit weights, trained on 71.7 million positions of the [Lichess evaluation database](https://database.lichess.org/#evals) (CC0; the scores are Stockfish's). Matches on the PC, 95% margins:

| | Elo | Games |
| --- | --- | --- |
| First network against the hand-written evaluation, equal nodes | [+237 ± 25](results/pc/net1_nodes.log) | 1,000 |
| Second against first | [+99 ± 27](results/pc/net2_vs_net1.log) | 600 |
| Third against second | [+28 ± 18](results/pc/net3_vs_net2.log) | 1,200 |
| Fourth, used now, against third | [+38 ± 18](results/pc/power2_vs_net3.log) | 1,000 |

## Design

**Split.** A chess engine spends nearly all its time in the last few plies of the search, so those are in RTL. The rest is C on the CPU: the main search, the large hash table in SDRAM, repetitions and time control. The CPU sends a whole search as one command, because asking for one evaluation or one move list at a time would leave the bus to set the speed.

**Five plies in hardware, not more.** At long thinking times six plies gained less than five, and seven showed no clear gain. The CPU orders moves better, and that counts for more as the search gets deeper.

**No move lists inside the unit.** `attack_probe.sv` finds every attacker of one square in a single step. The search walks through the victims from queen to pawn and through their attackers from the cheapest up. Its state fits in one wide word of block RAM, so a node can wait there while its child is searched.

**The network** keeps two sums of 64 values, one per side. A piece is added or removed in all of them in one cycle, and taking a move back applies the opposite update. Eight output rows are chosen by the number of pieces. The weights arrive over USB, so a new network needs no new FPGA image.

**Software on the board.** A 680-byte loader in the boot ROM receives the engine over USB. The search and its data fit in the 64 KB of on-chip RAM.

**Choosing changes.** A match on the board takes minutes per game, so ideas were tried on the PC with a virtual clock that counts the cycles the board would need. For the bench at depth 9 it estimated 83.0 million cycles and the board took 83.8 million. New hardware was first written in C with an estimated cost, and built only if it won its match.

### What was tried

Matches on the PC between versions of this engine, 95% margins. These gains do not add up to a rating.

| Idea | Elo | Games | |
| --- | --- | --- | --- |
| One command makes a move, searches it and takes it back | [+47 ± 18](results/pc/child_command.log) | 1,000 | kept |
| 5 plies in hardware with a hash table, killer moves, null moves and reductions | [+98 ± 25](results/pc/trials/long5.log) | 400 | kept |
| The same with 6 / 7 plies | [+61 ± 26](results/pc/trials/long6.log) / [+18 ± 26](results/pc/trials/long7.log) | 400 each | not used |
| Move history in hardware, the best four quiet moves first | [+49 ± 18](results/pc/trials/top4m.log) | 800 | kept |
| Sorted move list from the hardware | [+51 ± 13](results/pc/trials/gen2k.log) | 1,500 | kept |
| Captures that lose material left out, by playing out the exchange | [+12 ± 9](results/pc/trials/exq3k.log) | 3,000 | kept |
| Every capture of a defended piece left out | [-158 ± 21](results/pc/trials/guard.log) | 800 | thrown away |
| More of the clock per move | [+41 ± 20](results/pc/trials/long20.log) | 600 | kept |
| Hardware goes through a whole list of moves by itself | [-34 ± 19](results/pc/trials/list500.log) | 800 | thrown away |
| Network with mirrored king files | [+8 ± 20](results/pc/trials/net_mirror1.log) | 800 | thrown away |
| The same network trained for 200 minutes instead of 70 | [0 ± 14](results/pc/trials/net_long2.log) | 1,500 | thrown away |
| Counter moves | [+27 ± 22](results/pc/trials/cnt.log), then [+3 ± 16](results/pc/trials/cnt2.log) | 600, then 1,200 | thrown away |

The logs of all other matches are in [results/pc/trials](results/pc/trials). The last row shows why small matches mislead: it was the best of several ideas, and a second match did not confirm it.

**A bug the tests found late.** If the clock ran out while a move was with the hardware, the CPU could go on to make that move on its own board although it was illegal. The UCI tests caught it, but they had not been run since the change that caused it. `scripts/check.sh` now runs all PC checks together. No illegal move appeared in any match.

### Limits

- 176 of 182 memory blocks are used, so a larger network or hash table does not fit without giving something up.
- The hardware's hash table compares 16 bits of the key besides the 11 that choose the entry, so rare false matches are accepted, in the C reference as well.
- There are no endgame tables, no opening book and no thinking on the opponent's time.

## Building and running

Needed: Quartus Prime Lite 24.1, Vivado 2025.2 (XSim) and Python 3 on Windows; WSL Ubuntu with `riscv64-unknown-elf-gcc`, OSS CAD Suite and a Python environment with `chess`, `pytest`, `pytest-xdist` and `pytest-timeout` in `~/.venvs/chess`. **[riscv-soc](https://github.com/jchik1102/riscv-soc) must be checked out next to this repo** (`../riscv-soc`); its files are read, not changed.

```
# WSL
make                                      # the engine on the PC (build/chess-nn has the network) and the network file for the board
scripts/check.sh                          # all PC and Verilator checks
python3 scripts/run_mutants.py            # injected bugs
scripts/run_formal.sh                     # bus proof
python3 scripts/build_firmware.py         # loader and engine for the board (use ~/.venvs/chess/bin/python)

# Windows
quartus_sh -t fpga/chess.tcl 4 64         # FPGA image with a network of 64, fitter seed 4
python scripts/run_top_sim.py 64          # whole computer in XSim
python scripts/board_test.py 64           # program the board, load the engine, run the board test
python -m host.uci --chess 64             # the board as a UCI engine
python -m host.play                       # a chessboard window
```

`nn/train.py` trains a network and `nn/export.py` writes it to `engine/network.c`; `make` turns that into `build/nn/network.bin` for the board. `build/` is not committed. `scripts/match.sh`, `trial.sh` and `rate.sh` run matches with fastchess, which goes in `tools/`.

`host/play.py` is for playing the engine, or for relaying its moves by hand to a game against a website's computer players. It is not connected to any site, and engine help in games against people is forbidden there. The engine's move slides across the board, keeps an arrow until the next move, and has its own sounds (made by `scripts/make_sounds.py`; the window has a volume slider, and the Sound box turns them off).

## Credits

- The CPU, caches, SDRAM controller and pin files are from riscv-soc.
- The USB link (`host/jtag_atlantic.py`), boot copy, build script and fit summary started as copies from another project of mine, [fpga-game-console](https://github.com/jchik1102/fpga-game-console).
- The hand-written evaluation uses the PeSTO values by Ronald Friederich, from the Chess Programming Wiki.
- Null move, late move reductions, NNUE-style evaluation and the other search methods are well known; the Chess Programming Wiki describes them.
- The chess pieces in the window were drawn for this project (`host/pieces/pieces.svg`).
- Matches use fastchess; opponents are Blunder, Stash and Weiss.
