// Chess rules: positions, move generation, making and taking back moves, and attack tests.
#include "engine.h"
#ifndef CHESS_HW
#include "psq.h"
#endif
#if defined(CHESS_HW)
#include "hw.h"
#define nnue_reset() hw_reset()
#define nnue_add(piece, square) hw_put(piece, square)
#define nnue_remove(piece, square) hw_put(0, square)
#elif defined(HW_COMPARE)
#include "nnue.h"
void hw_reset(void); void hw_put(int, int); int hw_attacked(int, int); int hw_evaluate(void);
#define nnue_reset() (nnue_reset(), hw_reset())
#define nnue_add(piece, square) (nnue_add(piece, square), hw_put(piece, square))
#define nnue_remove(piece, square) (nnue_remove(piece, square), hw_put(0, square))
#elif defined(NNUE)
#include "nnue.h"
#else
#define nnue_reset()
#define nnue_add(piece, square)
#define nnue_remove(piece, square)
#endif

struct position pos;
PSQ(static s32 psq[6][128];)
u64 zob_piece[6][128], zob_castle[16], zob_ep[8], zob_side;
u8 castle_mask[128];
static u64 key_history[256];
static u32 history_n;
static const u8 phase_of[7] = {0, 0, 1, 1, 2, 4, 0};
static const s8 knight_step[8] = {33, 31, 18, 14, -33, -31, -18, -14};
static const s8 king_step[8] = {1, -1, 16, -16, 15, 17, -15, -17};

SLOW void board_init(void) {
    u64 x = 0x9e3779b97f4a7c15ull;
#define NEXT() (x ^= x << 13, x ^= x >> 7, x ^= x << 17, x * 0x2545f4914f6cdd1dull)
    for (int t = 0; t < 6; t++)
        for (int s = 0; s < 64; s++) {
            int w = SQ88(s), b = SQ88(s) | 8;
            PSQ(psq[t][w] = (s32)((u32)(mg_value[t] + mg_table[t][s ^ 56]) << 16) + eg_value[t] + eg_table[t][s ^ 56];
                psq[t][b] = -((s32)((u32)(mg_value[t] + mg_table[t][s]) << 16) + eg_value[t] + eg_table[t][s]);)
            zob_piece[t][w] = NEXT();
            zob_piece[t][b] = NEXT();
        }
    for (int i = 0; i < 16; i++) zob_castle[i] = NEXT();
    for (int i = 0; i < 8; i++) zob_ep[i] = NEXT();
    zob_side = NEXT();
    for (int i = 0; i < 128; i++) castle_mask[i] = 15;
    castle_mask[0x00] = 13; castle_mask[0x07] = 14; castle_mask[0x04] = 12;
    castle_mask[0x70] = 7; castle_mask[0x77] = 11; castle_mask[0x74] = 3;
}

#define INDEX(p, s) ((s) | ((p) & 8))
static inline void put_piece(int p, int s) {
    int c = p >> 3, n = pos.count[c]++;
    pos.board[s] = (u8)p; pos.slot[s] = (u8)n; pos.list[c][n] = (u8)s;
    PSQ(pos.psq += psq[(p & 7) - 1][INDEX(p, s)];)
    pos.key ^= zob_piece[(p & 7) - 1][INDEX(p, s)];
    nnue_add(p, s);
}
static inline void remove_piece(int s) {
    int p = pos.board[s], c = p >> 3, n = pos.slot[s], last = pos.list[c][--pos.count[c]];
    pos.list[c][n] = (u8)last; pos.slot[last] = (u8)n;
    pos.board[s] = 0;
    PSQ(pos.psq -= psq[(p & 7) - 1][INDEX(p, s)];)
    pos.key ^= zob_piece[(p & 7) - 1][INDEX(p, s)];
    nnue_remove(p, s);
}
static inline void restore_piece(int p, int s, int n) {
    int c = p >> 3, end = pos.count[c]++, other = pos.list[c][n];
    pos.list[c][end] = (u8)other; pos.slot[other] = (u8)end;
    pos.board[s] = (u8)p; pos.slot[s] = (u8)n; pos.list[c][n] = (u8)s;
    PSQ(pos.psq += psq[(p & 7) - 1][INDEX(p, s)];)
    pos.key ^= zob_piece[(p & 7) - 1][INDEX(p, s)];
    nnue_add(p, s);
}
static inline void change_piece(int s, int to) {
    int p = pos.board[s];
    pos.board[s] = (u8)to;
    PSQ(pos.psq += psq[(to & 7) - 1][INDEX(to, s)] - psq[(p & 7) - 1][INDEX(p, s)];)
    pos.key ^= zob_piece[(to & 7) - 1][INDEX(to, s)] ^ zob_piece[(p & 7) - 1][INDEX(p, s)];
    nnue_remove(p, s);
    nnue_add(to, s);
}
static inline void move_piece(int from, int to) {
    int p = pos.board[from], n = pos.slot[from], t = (p & 7) - 1;
    pos.board[from] = 0; pos.board[to] = (u8)p;
    pos.slot[to] = (u8)n; pos.list[p >> 3][n] = (u8)to;
    PSQ(pos.psq += psq[t][INDEX(p, to)] - psq[t][INDEX(p, from)];)
    pos.key ^= zob_piece[t][INDEX(p, to)] ^ zob_piece[t][INDEX(p, from)];
    nnue_remove(p, from);
    nnue_add(p, to);
}

#ifdef CHESS_HW
int attacked(int s, int by) { return hw_attacked(s, by); }
#else
#ifdef HW_COMPARE
int attacked(int s, int by) { return hw_attacked(s, by); }
#define attacked soft_attacked
#endif
int attacked(int s, int by) {
    const u8 *b = pos.board;
    int c = by << 3, pawn = by == WHITE ? -16 : 16, a;
    a = s + pawn - 1; if (!(a & 0x88) && b[a] == (PAWN | c)) return 1;
    a = s + pawn + 1; if (!(a & 0x88) && b[a] == (PAWN | c)) return 1;
    for (int i = 0; i < 8; i++) {
        a = s + knight_step[i];
        if (!(a & 0x88) && b[a] == (KNIGHT | c)) return 1;
    }
    for (int i = 0; i < 8; i++) {
        int d = king_step[i], slider = (i < 4 ? ROOK : BISHOP) | c;
        a = s + d;
        if (a & 0x88) continue;
        if (b[a] == (KING | c)) return 1;
        for (; !(a & 0x88); a += d) {
            int p = b[a];
            if (!p) continue;
            if (p == slider || p == (QUEEN | c)) return 1;
            break;
        }
    }
    return 0;
}
#undef attacked
#endif
int in_check(void) { return attacked(pos.list[pos.side][0], pos.side ^ 1); }

int pawn_defends(int s, int by) {
    int a = s + (by == WHITE ? -16 : 16), p = PAWN | by << 3;
    return (!((a - 1) & 0x88) && pos.board[a - 1] == p) || (!((a + 1) & 0x88) && pos.board[a + 1] == p);
}

int do_move(move_t m, struct undo *u) {
    int from = FROM(m), to = TO(m), flags = FLAGS(m), us = pos.side, them = us ^ 1;
    int piece = pos.board[from], up = us == WHITE ? 16 : -16;
    u->key = pos.key; PSQ(u->psq = pos.psq; u->phase = pos.phase;)
    u->castle = pos.castle; u->ep = pos.ep; u->fifty = pos.fifty; u->captured = 0;
    key_history[history_n++ & 255] = pos.key;
    pos.fifty++;
    if (pos.ep) { pos.key ^= zob_ep[pos.ep & 7]; pos.ep = 0; }
    if (flags & F_CAPTURE) {
        int at = flags == F_EP ? to - up : to;
        u->captured = pos.board[at]; u->slot = pos.slot[at];
        PSQ(pos.phase -= phase_of[u->captured & 7];)
        remove_piece(at);
        pos.fifty = 0;
    }
    move_piece(from, to);
    if ((piece & 7) == PAWN) {
        pos.fifty = 0;
        if (flags & F_PROMO) {
            int type = KNIGHT + (flags & 3);
            change_piece(to, type | us << 3);
            PSQ(pos.phase += phase_of[type];)
        } else if (flags == F_DOUBLE) {
            int pawn = PAWN | them << 3;
            if ((!((to - 1) & 0x88) && pos.board[to - 1] == pawn) || (!((to + 1) & 0x88) && pos.board[to + 1] == pawn)) {
                pos.ep = (u8)(to - up);
                pos.key ^= zob_ep[to & 7];
            }
        }
    } else if (flags == F_CASTLE) {
        if ((to & 7) == 6) move_piece(to + 1, to - 1); else move_piece(to - 2, to + 1);
    }
    int castle = pos.castle & castle_mask[from] & castle_mask[to];
    if (castle != pos.castle) { pos.key ^= zob_castle[pos.castle] ^ zob_castle[castle]; pos.castle = (u8)castle; }
    pos.side = (u8)them;
    pos.key ^= zob_side;
    if (attacked(pos.list[us][0], them)) { undo_move(m, u); return 0; }
    return 1;
}

void undo_move(move_t m, const struct undo *u) {
    int from = FROM(m), to = TO(m), flags = FLAGS(m), us = pos.side ^ 1;
    pos.side = (u8)us;
    if (flags & F_PROMO) change_piece(to, PAWN | us << 3);
    else if (flags == F_CASTLE) {
        if ((to & 7) == 6) move_piece(to - 1, to + 1); else move_piece(to + 1, to - 2);
    }
    move_piece(to, from);
    if (u->captured) restore_piece(u->captured, flags == F_EP ? to - (us == WHITE ? 16 : -16) : to, u->slot);
    pos.key = u->key; PSQ(pos.psq = u->psq; pos.phase = u->phase;)
    pos.castle = u->castle; pos.ep = u->ep; pos.fifty = u->fifty;
    history_n--;
}

__attribute__((cold)) void do_null(struct undo *u) {
    u->key = pos.key; u->ep = pos.ep; u->fifty = pos.fifty;
    key_history[history_n++ & 255] = pos.key;
    if (pos.ep) { pos.key ^= zob_ep[pos.ep & 7]; pos.ep = 0; }
    pos.fifty = 0;
    pos.key ^= zob_side;
    pos.side ^= 1;
}
__attribute__((cold)) void undo_null(const struct undo *u) {
    pos.key = u->key; pos.ep = u->ep; pos.fifty = u->fifty;
    pos.side ^= 1;
    history_n--;
}

static inline move_t *promotions(move_t *out, int from, int to, int capture, int kinds) {
    if (kinds & GEN_NOISY) *out++ = MOVE(from, to, F_PROMO | capture | 3);
    if (kinds & (capture ? GEN_NOISY : GEN_QUIET))
        for (int i = 2; i >= 0; i--) *out++ = MOVE(from, to, F_PROMO | capture | i);
    return out;
}

__attribute__((cold)) int castling(void) {
    const u8 *b = pos.board;
    int us = pos.side, sides = us == WHITE ? pos.castle & 3 : pos.castle >> 2, k = us == WHITE ? 4 : 0x74;
    if (b[k + 1] || b[k + 2]) sides &= 2;
    if (b[k - 1] || b[k - 2] || b[k - 3]) sides &= 1;
    if (!sides || attacked(k, us ^ 1)) return 0;
    if (sides & 1 && attacked(k + 1, us ^ 1)) sides &= 2;
    if (sides & 2 && attacked(k - 1, us ^ 1)) sides &= 1;
    return sides;
}

#ifdef CHESS_HW
SLOW
#endif
move_t *generate(move_t *out, int kinds) {
    const u8 *b = pos.board;
    int us = pos.side, up = us == WHITE ? 16 : -16, last = us == WHITE ? 0x70 : 0, home = us == WHITE ? 0x10 : 0x60;
    for (int n = 0; n < pos.count[us]; n++) {
        int from = pos.list[us][n], type = b[from] & 7, to;
        if (type == PAWN) {
            to = from + up;
            for (int side = -1; side <= 1; side += 2) {
                int t = to + side;
                if (t & 0x88) continue;
                if (b[t] && b[t] >> 3 != us) {
                    if ((t & 0x70) == last) out = promotions(out, from, t, F_CAPTURE, kinds);
                    else if (kinds & GEN_NOISY) *out++ = MOVE(from, t, F_CAPTURE);
                } else if (pos.ep && t == pos.ep && kinds & GEN_NOISY) *out++ = MOVE(from, t, F_EP);
            }
            if (!b[to]) {
                if ((to & 0x70) == last) out = promotions(out, from, to, 0, kinds);
                else if (kinds & GEN_QUIET) {
                    *out++ = MOVE(from, to, F_QUIET);
                    if ((from & 0x70) == home && !b[to + up]) *out++ = MOVE(from, to + up, F_DOUBLE);
                }
            }
            continue;
        }
        const s8 *step = type == KNIGHT ? knight_step : king_step;
        int first = type == BISHOP ? 4 : 0, end = type == ROOK ? 4 : 8, slides = type != KNIGHT && type != KING;
        for (int i = first; i < end; i++) {
            int d = step[i];
            for (to = from + d; !(to & 0x88); to += d) {
                int p = b[to];
                if (p) {
                    if (p >> 3 != us && kinds & GEN_NOISY) *out++ = MOVE(from, to, F_CAPTURE);
                    break;
                }
                if (kinds & GEN_QUIET) *out++ = MOVE(from, to, F_QUIET);
                if (!slides) break;
            }
        }
    }
    if (kinds & GEN_QUIET) {
        int sides = castling(), k = us == WHITE ? 4 : 0x74;
        if (sides & 1) *out++ = MOVE(k, k + 2, F_CASTLE);
        if (sides & 2) *out++ = MOVE(k, k - 2, F_CASTLE);
    }
    return out;
}

u64 key_after(move_t m) {
    int from = FROM(m), to = TO(m), us = pos.side, p = pos.board[from], taken = pos.board[to], t = (p & 7) - 1;
    u64 key = pos.key ^ zob_side ^ zob_piece[t][INDEX(p, from)] ^ zob_piece[t][INDEX(p, to)];
    if (taken) key ^= zob_piece[(taken & 7) - 1][INDEX(taken, to)];
    if (pos.ep) key ^= zob_ep[pos.ep & 7];
    if (FLAGS(m) == F_DOUBLE && pawn_defends((from + to) >> 1, us ^ 1)) key ^= zob_ep[to & 7];
    int castle = pos.castle & castle_mask[from] & castle_mask[to];
    if (castle != pos.castle) key ^= zob_castle[pos.castle] ^ zob_castle[castle];
    return key;
}
void drop_ep(void) { if (pos.ep) { pos.key ^= zob_ep[pos.ep & 7]; pos.ep = 0; } }
u64 key_of_pieces(void) { return pos.key ^ zob_castle[pos.castle] ^ (pos.ep ? zob_ep[pos.ep & 7] : 0); }
int repeats(u64 key, int fifty) {
    if (fifty >= 100) return 1;
    u32 n = history_n + 1, limit = (u32)fifty < n ? (u32)fifty : n;
    for (u32 i = 4; i <= limit; i += 2) if (key_history[(n - i) & 255] == key) return 1;
    return 0;
}
int is_draw(void) {
    if (pos.fifty >= 100) return 1;
    u32 limit = pos.fifty < history_n ? pos.fifty : history_n;
    for (u32 i = 4; i <= limit; i += 2) if (key_history[(history_n - i) & 255] == pos.key) return 1;
    if (pos.count[0] + pos.count[1] <= 3) {
        if (pos.count[0] + pos.count[1] == 2) return 1;
        int c = pos.count[1] == 2, t = pos.board[pos.list[c][1]] & 7;
        return t == KNIGHT || t == BISHOP;
    }
    return 0;
}
void history_reset(void) { history_n = 0; }

SLOW u64 compute_key(void) {
    u64 k = zob_castle[pos.castle];
    for (int s = 0; s < 128; s++) if (!(s & 0x88) && pos.board[s]) k ^= zob_piece[(pos.board[s] & 7) - 1][INDEX(pos.board[s], s)];
    if (pos.ep) k ^= zob_ep[pos.ep & 7];
    return pos.side ? k ^ zob_side : k;
}

static int number(const char **f) {
    int v = 0;
    while (**f == ' ') ++*f;
    while (**f >= '0' && **f <= '9') { v = v * 10 + *(*f)++ - '0'; if (v > 9999) v = 9999; }
    return v;
}

SLOW int set_fen(const char *f) {
    static const char names[] = " PNBRQK";
    u8 king[2] = {255, 255};
    int phase = 0;
    u8 *raw = (u8 *)&pos;
    for (u32 i = 0; i < sizeof pos; i++) raw[i] = 0;
    history_reset();
    nnue_reset();
    for (int pass = 0; pass < 2; pass++) {
        int rank = 7, file = 0;
        const char *p = f;
        for (; *p && *p != ' '; p++) {
            if (*p == '/') { if (file != 8 || --rank < 0) return 0; file = 0; continue; }
            if (*p >= '1' && *p <= '8') { file += *p - '0'; if (file > 8) return 0; continue; }
            int c = *p >= 'a', type = 0;
            for (int t = 1; t < 7; t++) if (names[t] == (c ? *p - 32 : *p)) type = t;
            if (!type || file > 7) return 0;
            int s = rank * 16 + file++;
            if ((type == KING) != (pass == 0)) continue;
            if (type == KING) { if (king[c] != 255) return 0; king[c] = (u8)s; }
            if (type == PAWN && (rank == 0 || rank == 7)) return 0;
            if (pos.count[c] == 16) return 0;
            put_piece(type | c << 3, s);
            phase += phase_of[type];
        }
        if (rank || file != 8 || king[0] == 255 || king[1] == 255) return 0;
        if (pass) f = p;
    }
    if (phase > 24 * 3) return 0;
    PSQ(pos.phase = (u16)phase;)
    while (*f == ' ') f++;
    if (*f != 'w' && *f != 'b') return 0;
    pos.side = *f++ == 'b';
    while (*f == ' ') f++;
    for (; *f && *f != ' '; f++) {
        if (*f == 'K' && pos.board[4] == KING && pos.board[7] == ROOK) pos.castle |= 1;
        if (*f == 'Q' && pos.board[4] == KING && pos.board[0] == ROOK) pos.castle |= 2;
        if (*f == 'k' && pos.board[0x74] == (KING | 8) && pos.board[0x77] == (ROOK | 8)) pos.castle |= 4;
        if (*f == 'q' && pos.board[0x74] == (KING | 8) && pos.board[0x70] == (ROOK | 8)) pos.castle |= 8;
    }
    while (*f == ' ') f++;
    if (*f >= 'a' && *f <= 'h' && f[1] == (pos.side ? '3' : '6')) {
        int t = (f[1] - '1') * 16 + *f - 'a', back = pos.side ? 16 : -16;
        if (!pos.board[t] && pos.board[t + back] == (PAWN | (pos.side ^ 1) << 3) && pawn_defends(t, pos.side)) pos.ep = (u8)t;
        f += 2;
    } else if (*f) f++;
    pos.fifty = (u8)number(&f);
    if (pos.fifty > 100) pos.fifty = 100;
    if (attacked(pos.list[pos.side ^ 1][0], pos.side)) return 0;
    pos.key = compute_key();
    return 1;
}

int evaluate(void) {
#if defined(CHESS_HW) || defined(HW_COMPARE)
    return hw_evaluate();
#elif defined(NNUE)
    return nnue_evaluate();
#else
    static const u16 share[25] = {0, 11, 21, 32, 43, 53, 64, 75, 85, 96, 107, 117, 128, 139, 149, 160, 171, 181, 192, 203,
                                  213, 224, 235, 245, 256};
    int eg = (s16)pos.psq, mg = (s16)((u32)(pos.psq + 0x8000) >> 16);
    int s = share[pos.phase > 24 ? 24 : pos.phase];
    int v = (mg * s + eg * (256 - s)) >> 8;
    return (pos.side ? -v : v) + 10;
#endif
}

SLOW u64 perft(int depth) {
    move_t list[256], *end = generate(list, GEN_ALL);
    struct undo u;
    u64 n = 0;
    for (move_t *m = list; m < end; m++)
        if (do_move(*m, &u)) { n += depth > 1 ? perft(depth - 1) : 1; undo_move(*m, &u); }
    return n;
}
