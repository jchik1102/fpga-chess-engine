// Register access to the chess hardware from C.
#ifndef HW_H
#define HW_H
#include "engine.h"
#define HW ((volatile u64 *)0x10100000ul)
static inline void hw_reset(void) { HW[1] = 1; }
static inline void hw_forget(void) { HW[1] = 8; }
static inline void hw_put(int piece, int square88) { HW[0] = (u64)(SQ64(square88) | piece << 8); }
static inline int hw_attacked(int square88, int by) {
    HW[1] = (u64)(4 | SQ64(square88) << 16);
    return HW[0] >> (16 + by) & 1;
}
static inline int hw_evaluate(void) { HW[1] = (u64)(2 | pos.side << 8); return (s16)HW[0]; }
static inline int hw_low_search(int alpha, int depth) {
    HW[2] = (u64)(u16)alpha | (u64)(u16)(alpha + 1) << 16 | (u64)depth << 36 | (u64)pos.side << 40 | (u64)(pos.ep != 0) << 41 | (u64)SQ64(pos.ep) << 48;
    u64 r = HW[0];
    nodes += r >> 32;
    return (s16)r;
}
static inline void hw_child_start(move_t m, int alpha, int depth) {
    HW[3] = (u64)(u16)alpha | (u64)m << 16 | (u64)(u32)(depth | pos.side << 4) << 36;
}
static inline int hw_child_result(void) {
    u64 r = HW[0];
    nodes += r >> 32;
    return r >> 18 & 1 ? ILLEGAL : (s16)r;
}
static inline void hw_history(int side, int type, int square, int value) { HW[0x30000 / 8 + (side << 9 | type << 6 | square)] = (u64)(u16)value; }
static inline u32 *hw_list(u32 *item, move_t hash_move, move_t killer_a, move_t killer_b) {
    u64 sides = pos.castle ? (u64)castling() : 0;
    HW[4] = hash_move | (u64)killer_a << 16 | (u64)killer_b << 32 | (u64)pos.side << 48 | (u64)(pos.ep != 0) << 49 | (u64)SQ64(pos.ep) << 50 | sides << 56;
    for (;;) {
        u64 two = HW[2];
        item[0] = (u32)two; item[1] = (u32)(two >> 32);
        if (!item[0]) return item;
        if (!item[1]) return item + 1;
        item += 2;
    }
}
static inline int hw_quiesce(int alpha, int beta, int depth) {
    HW[2] = (u64)(u16)alpha | (u64)(u16)beta << 16 | (u64)depth << 32 | (u64)pos.side << 40 | (u64)(pos.ep != 0) << 41 | (u64)SQ64(pos.ep) << 48;
    u64 r = HW[0];
    nodes += r >> 32;
    return (s16)r;
}
#endif
