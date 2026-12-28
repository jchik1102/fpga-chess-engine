# Builds the engine for the PC, with and without the network, sanitizers and the virtual clock.
CFLAGS = -std=gnu11 -O3 -march=native -Wall -Wextra -Werror
SRC = $(addprefix engine/,board.c model.c search.c uci.c pc.c)
NN = engine/nnue.c engine/network.c
all: build/chess build/chess-san build/chess-nn build/chess-nn-san build/nn/network.bin
build/chess: $(SRC) $(wildcard engine/*.h)
	@mkdir -p build
	gcc $(CFLAGS) -flto $(SRC) -o $@
build/chess-san: $(SRC) $(wildcard engine/*.h)
	@mkdir -p build
	gcc -std=gnu11 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -Wall -Wextra $(SRC) -o $@
build/chess-nn: $(SRC) $(NN) $(wildcard engine/*.h)
	gcc $(CFLAGS) -flto -DNNUE $(SRC) $(NN) -o $@
build/chess-nn-san: $(SRC) $(NN) $(wildcard engine/*.h)
	gcc -std=gnu11 -O1 -g -DNNUE -fsanitize=address,undefined -fno-sanitize-recover=all -Wall -Wextra $(SRC) $(NN) -o $@
build/virtual%: $(SRC) $(NN) $(wildcard engine/*.h)
	gcc $(CFLAGS) -flto -DNNUE -DVIRTUAL -DPOLL_NODES=64 -DLOW=$* $(SRC) $(NN) -o $@
build/nn/network.bin: engine/network.c nn/network_bin.c engine/nnue.h
	@mkdir -p build/nn
	gcc $(CFLAGS) nn/network_bin.c engine/network.c -o build/nn/network_bin && build/nn/network_bin > $@.new && mv $@.new $@
