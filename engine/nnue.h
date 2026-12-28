// Sizes, data layout and integer arithmetic of the evaluation network.
#ifndef NNUE_H
#define NNUE_H
#include "engine.h"
#ifndef NN_N
#define NN_N 64
#endif
#define NN_ROWS 8
struct network { s8 weight[768][NN_N]; s16 bias[NN_N]; s8 out_weight[NN_ROWS][2 * NN_N]; s32 out_bias[NN_ROWS]; int mirror; };
extern const struct network network;
extern s16 accumulator[2][NN_N];
void nnue_reset(void);
void nnue_add(int piece, int square);
void nnue_remove(int piece, int square);
int nnue_evaluate(void);
#endif
