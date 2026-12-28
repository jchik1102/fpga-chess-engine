// The evaluation network in C, the reference for rtl/nnue.sv.
#include "nnue.h"

s16 accumulator[2][NN_N];
#ifndef NN_SCALE
#define NN_SCALE 203
#endif
static u8 seen[64];
static int flip[2];

static inline const s8 *weights(int view, int piece, int square88) {
    int s = SQ64(square88);
    return network.weight[((piece >> 3) ^ view) * 384 + ((piece & 7) - 1) * 64 + ((view ? s ^ 56 : s) ^ flip[view])];
}
void nnue_reset(void) {
    for (int v = 0; v < 2; v++) for (int i = 0; i < NN_N; i++) accumulator[v][i] = network.bias[i];
    for (int s = 0; s < 64; s++) seen[s] = 0;
    flip[0] = flip[1] = 0;
}
static void rebuild(int v) {
    for (int i = 0; i < NN_N; i++) accumulator[v][i] = network.bias[i];
    for (int s = 0; s < 64; s++) if (seen[s]) {
        const s8 *w = weights(v, seen[s], SQ88(s));
        for (int i = 0; i < NN_N; i++) accumulator[v][i] = (s16)(accumulator[v][i] + w[i]);
    }
}
void nnue_add(int piece, int square) {
    int own = piece >> 3, half = (square & 7) < 4 ? 7 : 0;
    if (network.mirror && (piece & 7) == KING && flip[own] != half) {
        flip[own] = half;
        rebuild(own);
    }
    seen[SQ64(square)] = (u8)piece;
    for (int v = 0; v < 2; v++) {
        const s8 *w = weights(v, piece, square);
        for (int i = 0; i < NN_N; i++) accumulator[v][i] = (s16)(accumulator[v][i] + w[i]);
    }
}
void nnue_remove(int piece, int square) {
    seen[SQ64(square)] = 0;
    for (int v = 0; v < 2; v++) {
        const s8 *w = weights(v, piece, square);
        for (int i = 0; i < NN_N; i++) accumulator[v][i] = (s16)(accumulator[v][i] - w[i]);
    }
}
int nnue_evaluate(void) {
    int row = (pos.count[0] + pos.count[1] - 1) >> 2;
    s32 sum = network.out_bias[row];
    for (int half = 0; half < 2; half++) {
        const s16 *x = accumulator[half ? pos.side ^ 1 : pos.side];
        const s8 *w = network.out_weight[row] + half * NN_N;
        for (int i = 0; i < NN_N; i++) {
            int a = x[i] < 0 ? 0 : x[i] > 127 ? 127 : x[i];
            sum += a * a * w[i];
        }
    }
    int v = (int)(((sum >> 8) * NN_SCALE) >> 11);
    return v > 20000 ? 20000 : v < -20000 ? -20000 : v;
}
