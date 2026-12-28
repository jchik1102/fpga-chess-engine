// Writes the network in the order in which the board loads it.
#include <stdio.h>
#include "../engine/nnue.h"
int main(void) {
    s8 rows[10][NN_N];
    for (int i = 0; i < NN_N; i++) for (int r = 0, left = network.bias[i]; r < 10; r++) {
        int part = left < -127 ? -127 : left > 127 ? 127 : left;
        rows[r][i] = (s8)part; left -= part;
        if (r == 9 && left) return 1;
    }
    fwrite(network.weight, 1, sizeof network.weight, stdout);
    fwrite(rows, 1, sizeof rows, stdout);
    fwrite(network.out_weight, 1, sizeof network.out_weight, stdout);
    for (int i = 0; i < 8; i++) { s64 b = network.out_bias[i]; fwrite(&b, 8, 1, stdout); }
    return 0;
}
