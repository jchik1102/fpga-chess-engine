# Chess engine on a DE10-Lite

A chess engine that runs on a Terasic DE10-Lite (MAX 10 `10M50DAF484C7G`, 50 MHz). The main search is C on the RV64IM processor of [riscv-soc](https://github.com/jchik1102/riscv-soc). A custom RTL unit, `chess_unit`, keeps the board, evaluates it with a small neural network, sorts the moves, and searches the last five plies and all captures. The PC only passes text over USB (the UCI protocol); it computes no moves.

**Strength, measured on the board: about 2789 Elo (95% interval 2734 to 2847)** from [175 games](results/board/rated_n96.log) at 60 s + 0.6 s against five engines, with their CCRL Blitz ratings held fixed. This is not a CCRL rating: it holds for these opponents, this time control and the PC they ran on.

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

The board played one game at a time. The opponents were chosen before the first game; the [games](results/board/rated_n96.pgn) had no illegal moves. One was lost on time, by Stash, which stopped answering for 32 seconds in a position that both engines scored as a draw; it counts as a win here. The match was planned for 126 games, which gave [2786 (2722 to 2855)](results/board/rated_n96_126.log), and then ran on with new openings.

| Opponent | CCRL Blitz | Won | Drawn | Lost | Score |
| --- | --- | --- | --- | --- | --- |
| Blunder 7.6.0 | 2618 | 22 | 4 | 10 | 67% |
| Weiss 0.9 | 2649 | 21 | 6 | 9 | 67% |
| Blunder 8.5.5 | 2662 | 20 | 4 | 12 | 61% |
| Stash 21.0 | 2713 | 18 | 7 | 10 | 61% |
| Weiss 0.10 | 2847 | 16 | 5 | 11 | 58% |

The version before, with a network of 64 values per side, was rated [about 2740 (2684 to 2795)](results/board/rated_v7.log) from 126 games against the same opponents with the same openings. The two intervals overlap, so these matches alone do not show that the new version is stronger; [4,000 games on the PC](results/pc/trials/net_wide96_all.log) do. The first version was rated [about 2500 (2421 to 2569)](results/board/rated.log) from 100 games against five other engines at the same time control.

### Playing at a chosen strength

The window always plays at full strength. Chess programs that use the engine over UCI can limit it with the standard options `UCI_LimitStrength` and `UCI_Elo`, from 100 to 2700. From 1050 up the engine searches a fixed number of positions. Below that it scores every move with a very shallow search, adds random noise and overlooks some mates.

The numbers are fitted like the rating above, against engines whose CCRL Blitz ratings were held fixed. They are not CCRL, chess.com or human ratings. **They were measured with the earlier network of 64 values per side** and have not been repeated with the present one, which is stronger, so the same setting may now play above its label. The rated engines played at 60 s + 0.6 s; this engine was limited by its level, not by the clock. Measured on the PC, on the build with the network, with the final settings.

| `UCI_Elo` | Measured, 95% interval | | `UCI_Elo` | Measured, 95% interval |
| --- | --- | --- | --- | --- |
| 100 | 164 ± 122 (estimate) | | 1500 | 1479 ± 70 |
| 300 | 329 ± 120 (estimate) | | 1600 | 1566 ± 64 |
| 400 | 443 ± 120 (estimate) | | 1700 | 1657 ± 68 |
| 500 | 527 ± 118 (estimate) | | 1900 | 1870 ± 63 |
| 700 | 719 ± 115 (estimate) | | 2000 | 2041 ± 63 |
| 800 | 816 ± 116 (estimate) | | 2100 | 2084 ± 62 |
| 900 | 893 ± 114 (estimate) | | 2300 | 2255 ± 63 |
| 1050 | 1027 ± 110 (estimate) | | 2400 | 2378 ± 64 |
| 1200 | 1250 ± 75 (estimate) | | 2500 | 2466 ± 63 |
| 1300 | **1240 ± 41, below its label** | | 2700 | 2714 ± 63 |

- **[1500 to 2700](results/pc/elo/slider.log)**: 120 games per level against Stash and Blunder versions. Three games were lost on time, all by Stash.
- **[1200, 1600, 2000 and 2400](results/pc/elo/levels.log)**: 120 games per level against two rated engines each; two games were lost on time, both by Stash. [400 and 800](results/pc/elo/levels_low_fit.log) played [their neighbouring levels](results/pc/elo/levels_low.log), 800 games each.
- **[1300](results/pc/elo/slider_1300.log)**: 400 games. It missed its target in two earlier checks, with 1,537 positions per move ([first](results/pc/elo/slider_first.log), which used an earlier table above 1050) and 1,764 ([second](results/pc/elo/slider.log)), and again in this one with the final 2,000. The two opponents disagree: the games against Stash 9 alone give about 1200, those against Blunder 4.0.0 about 1325.
- **[100 to 1050](results/pc/elo/low_fit.log)** are estimates. No rated opponent was weak enough, so these levels played [each other](results/pc/elo/slider_low.log), and only 1050 played a rated engine, in 60 games against Stash 9 (1268). An error there shifts all of them together, 400 and 800 included. Everything below 1268, the weakest rated opponent, is marked as an estimate.
- The intervals cover chance in the games only. Results differed between opponents by more than chance, so the real uncertainty is larger.
- The labels do not apply to the software-only build, which has another evaluation.
- Stockfish's own strength limit was tried as the yardstick and dropped, because it disagreed with the rated engines: with 25,000 positions per move it gave [about 2510](results/pc/elo/anchors.log) and they gave [2175](results/pc/elo/ccrl.log).

The settings came from matches at [fixed numbers of positions](results/pc/elo/ladder.log) and [fixed noise](results/pc/elo/noise.log).

### Board and FPGA

| | Software only | With `chess_unit` |
| --- | --- | --- |
| Logic elements, of 49,760 | 22,677 (46%) | 38,325 (77%) |
| M9K memory blocks, of 182 | 81 (45%) | 176 (97%) |
| Setup / hold slack at 50 MHz, worst corner | +0.531 / +0.148 ns | +0.976 / +0.128 ns |
| Positions searched per second, measured on the board | [11,396](results/board/test0.log) | [499,063](results/board/test96.log) |

Fits: [results/fit/chess.txt](results/fit/chess.txt), fitter seed 4. The two speeds are not a like-for-like speedup: the software-only build uses a hand-written evaluation and searches a different tree, and its board run is from the first version of the engine.

**Making it smaller.** The first version of this image used 37,109 logic elements and 176 memory blocks. These changes keep every move, score and node count:

| Change | Logic elements | M9K blocks |
| --- | --- | --- |
| First version | 37,109 | 176 |
| 2 performance counters instead of 16, USB buffers of 1 KB, hash entries of 48 bits | 34,285 | 173 |
| Output weights in unused rows of the main weight memory | 35,017 | 169 |
| Hash keys in the ninth bit of the weight memory | 35,045 | 166 |
| 48 KB of RAM for the CPU instead of 64 KB | 35,088 | 150 |

Fits: [results/fit/smaller.txt](results/fit/smaller.txt). The bench at depth 9 took 1,107 ms on the board; the first version took 1,124 ms.

**Using the room for a larger network.** The first three changes keep every move, score and node count. The last one changes the network and the search, so its bench searches a different tree.

| Change | Logic elements | M9K blocks | Multipliers, of 288 | Bench at depth 9 on the board |
| --- | --- | --- | --- | --- |
| Data cache in 2 memory blocks instead of 8 | 35,092 | 144 | 51 | 512,050 positions in 1,108 ms |
| Separate port of the CPU's RAM for fetching instructions | 35,027 | 144 | 51 | 512,050 in 1,048 ms |
| 32 network values per cycle instead of 16 | 35,294 | 144 | 99 | 512,050 in 1,008 ms |
| Network of 96 values per side instead of 64, 48 per cycle | 38,325 | 176 | 147 | 568,433 in 1,139 ms |

Fits and board runs: [results/fit/bigger.txt](results/fit/bigger.txt).

### Verification

The rules of the hardware search are written in C ([engine/model.c](engine/model.c)). The RTL has to give the same score **and the same node count**, so a difference anywhere in the tree shows up.

| Check | Result |
| --- | --- |
| [Random positions](results/unit/random.log), RTL against C (Verilator) | 30,000 searches (3.5 million nodes, 42 cycles per node), 30,000 child searches and 90,000 move lists equal; 24,000 more searches from endgames equal |
| [Whole engine with the RTL attached](results/unit/random.log) (Verilator) | Every request of the bench at depth 9 done by both and equal, with hash tables and history kept between requests |
| [Injected bugs](results/unit/mutants.log) | 84 of 84 caught by the random test |
| [Exchange rule](tests/exchange_check.c) | Equal to a full search of the recaptures on 1,012,278 captures |
| [Bus wrapper](results/formal/port.log) (SymbiYosys, k-induction, unbounded) | No response lost, repeated or invented; every write passed on once. `chess_unit` is abstracted, so this says nothing about the search |
| [Whole computer](results/sim/top96.log) (Vivado XSim, riscv-soc's strict SDRAM model) | Same answers as the PC, no SDRAM timing violations |
| [PC tests](results/pc/tests.log) | 123 passed: published perft counts, 2,000 random positions against python-chess, mates, UCI input, stopping, limited strength |
| [Limited strength on the simulated board](results/sim/level64.log) (Verilator) | Same move, score and node count as the PC in 3 of 3 positions at each of 1050, 1300 and 1700, with the earlier network; not run on the real board |
| [**On the board**](results/board/test96.log) | 300 of 300 random positions at depth 8, 8 of 8 bench positions at depth 9 and 6 of 6 perft counts equal the PC's |
| [Stack on the board](results/board/stack.log) | 12,264 of 15,240 bytes used after searches up to depth 38 and a game of 231 half-moves against itself. The firmware build works out the worst case from the call graph, 14,768 bytes, and fails if that does not fit |

There is no UVM and no functional-coverage closure in this project, and the search itself is tested, not proven.

### The network

768 inputs, 96 values per side, 8-bit weights, trained on 71.7 million positions of the [Lichess evaluation database](https://database.lichess.org/#evals) (CC0; the scores are Stockfish's). Matches on the PC, 95% margins:

| | Elo | Games |
| --- | --- | --- |
| First network against the hand-written evaluation, equal nodes | [+237 ± 25](results/pc/net1_nodes.log) | 1,000 |
| Second against first | [+99 ± 27](results/pc/net2_vs_net1.log) | 600 |
| Third against second | [+28 ± 18](results/pc/net3_vs_net2.log) | 1,200 |
| Fourth against third | [+38 ± 18](results/pc/power2_vs_net3.log) | 1,000 |
| Fifth, used now: 96 values per side instead of 64 | [+49 ± 13](results/pc/trials/net_wide96.log) and [+69 ± 13](results/pc/trials/net_wide96b.log), together [+59 ± 9](results/pc/trials/net_wide96_all.log) | 2,000 + 2,000 |

The fifth had the same data and the same 70 minutes of training as the fourth ([log](results/nn_wide96_training.log)). Its matches gave both sides the same number of positions. They do not count its cost on the board; the final image still searches more positions per second than the image with the fourth network did before the speed changes above.

## Design

**Split.** A chess engine spends nearly all its time in the last few plies of the search, so those are in RTL. The rest is C on the CPU: the main search, the large hash table in SDRAM, repetitions and time control. The CPU sends a whole search as one command, because asking for one evaluation or one move list at a time would leave the bus to set the speed.

**Five plies in hardware, not more.** At long thinking times six plies gained less than five, and seven showed no clear gain. The CPU orders moves better, and that counts for more as the search gets deeper.

**No move lists inside the unit.** `attack_probe.sv` finds every attacker of one square in a single step. The search walks through the victims from queen to pawn and through their attackers from the cheapest up. Its state fits in one wide word of block RAM, so a node can wait there while its child is searched.

**The network** keeps two sums of 96 values, one per side. A piece is added or removed in all of them in one cycle, and taking a move back applies the opposite update. Eight output rows are chosen by the number of pieces. The weights arrive over USB, so a new network needs no new FPGA image.

**Software on the board.** A 680-byte loader in the boot ROM receives the engine over USB. The search and its data fit in 48 KB of on-chip RAM; code and buffers that the search does not need are in SDRAM.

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
| Evaluation not trusted to cut a search when one side is 10 pawns ahead | [+3 ± 3](results/pc/trials/won1000.log) | 2,000 | kept, because the new network had hidden a mate in two |
| Hash table of 32 MB instead of 16 MB, at 2 s per move | [+1 ± 13](results/pc/trials/hash32.log) | 1,000 | no measurable gain, so it was not made larger than 32 MB |
| Counter moves | [+27 ± 22](results/pc/trials/cnt.log), then [+3 ± 16](results/pc/trials/cnt2.log) | 600, then 1,200 | thrown away |

The logs of all other matches are in [results/pc/trials](results/pc/trials). The last row shows why small matches mislead: it was the best of several ideas, and a second match did not confirm it.

**A bug the tests found late.** If the clock ran out while a move was with the hardware, the CPU could go on to make that move on its own board although it was illegal. The UCI tests caught it, but they had not been run since the change that caused it. `scripts/check.sh` now runs all PC checks together. No illegal move appeared in any match.

### Limits

- 176 of 182 memory blocks are used, so nothing larger fits without giving something up. 23% of the logic is free, but a second search unit would need its own copy of the network's memory.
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
quartus_sh -t fpga/chess.tcl 4 96         # FPGA image with a network of 96, fitter seed 4
python scripts/run_top_sim.py 96          # whole computer in XSim
python scripts/board_test.py 96           # program the board, load the engine, run the board test
python scripts/stack_test.py              # deep searches and a game on the board, then the stack used
python -m host.uci --chess 96             # the board as a UCI engine
python -m host.play                       # a chessboard window
python -m host.play --stockfish           # the same window, watching the board play full-strength Stockfish on the PC
```

`nn/train.py` trains a network and `nn/export.py` writes it to `engine/network.c`; `make` turns that into `build/nn/network.bin` for the board. `build/` is not committed. `scripts/match.sh`, `trial.sh` and `rate.sh` run matches with fastchess, which goes in `tools/`. `scripts/calibrate.py` measures the strength levels, and `scripts/board_level.py` compares them on the board with the PC.

`host/play.py` is for playing the engine, or for relaying its moves by hand to a game against a website's computer players. It is not connected to any site, and engine help in games against people is forbidden there. The engine's move slides across the board, keeps an arrow until the next move, and has its own sounds (made by `scripts/make_sounds.py`; the window has a volume slider, and the Sound box turns them off).

## Credits

- The CPU, caches, SDRAM controller and pin files are from riscv-soc.
- The USB link (`host/jtag_atlantic.py`), boot copy, build script and fit summary started as copies from another project of mine, [fpga-game-console](https://github.com/jchik1102/fpga-game-console).
- The hand-written evaluation uses the PeSTO values by Ronald Friederich, from the Chess Programming Wiki.
- Null move, late move reductions, NNUE-style evaluation and the other search methods are well known; the Chess Programming Wiki describes them.
- The chess pieces in the window were drawn for this project (`host/pieces/pieces.svg`).
- Matches use fastchess; opponents are Blunder, Stash and Weiss.
