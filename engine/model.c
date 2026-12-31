// C reference for the hardware search: the last plies, captures and move ordering, with equal scores and node counts.
#include "engine.h"

#ifndef DELTA
#define DELTA 200
#endif
#ifndef EXCHANGE
#define EXCHANGE 3
#endif
const s16 piece_value[7] = {0, 100, 320, 330, 500, 950, 20000};
u64 nodes;
s16 history[2][8][64];

#ifdef CHESS_HW
#include "hw.h"
int quiesce(int alpha, int beta, int depth) { return hw_quiesce(alpha, beta, depth); }
int low_search(int alpha, int depth, int ply) { (void)ply; return hw_low_search(alpha, depth); }
void low_forget(void) { hw_forget(); }
int child_search(move_t m, int alpha, int depth) { hw_child_start(m, alpha, depth); return hw_child_result(); }
void set_history(int side, int type, int square, int value) { history[side][type][square] = (s16)value; hw_history(side, type, square, value); }
u32 *list_moves(u32 *item, move_t hash_move, move_t killer_a, move_t killer_b) { return hw_list(item, hash_move, killer_a, killer_b); }
#else
void set_history(int side, int type, int square, int value) { history[side][type][square] = (s16)value; }
u32 *list_moves(u32 *item, move_t hash_move, move_t killer_a, move_t killer_b) {
    static move_t m[256];
    const move_t *end = generate(m, GEN_ALL);
    const s16 (*quiet)[64] = (const s16 (*)[64])history[pos.side];
    int them = pos.side ^ 1;
    for (const move_t *next = m; next < end; next++) {
        move_t move = *next;
        int flags = FLAGS(move), mover = pos.board[FROM(move)] & 7, to = TO(move), score;
        if (move == hash_move) continue;
        if (flags & F_PROMO) score = (flags & 3) == 3 ? 24000 : -24000;
        else if (flags & F_CAPTURE) {
            int victim = flags == F_EP ? PAWN : pos.board[to] & 7;
            int base = piece_value[mover] > piece_value[victim] && pawn_defends(to, them) ? -20000 : 20000;
            score = base + victim * 16 - mover;
        } else if (move == killer_a) score = 19001;
        else if (move == killer_b) score = 19000;
        else score = quiet[mover][move >> 6 & 63];
        *item++ = (u32)(score + 32768) << 16 | move;
    }
    return item;
}

static const u8 worth[7] = {0, 1, 2, 2, 3, 4, 5};
extern u64 low_extra;
#ifdef BOARD
#define COMPACT __attribute__((optimize("Os"), noinline))
#else
#define COMPACT
#endif
static COMPACT int least_attacker(const u8 *b, int s, int by) {
    static const s8 step[8] = {1, -1, 16, -16, 15, 17, -15, -17}, jump[8] = {14, 31, 33, 18, -14, -31, -33, -18};
    int c = by << 3, pawn = by == WHITE ? -16 : 16, best = 99, at = -1;
#define SEEN(a, t) do { if ((t) < best || ((t) == best && (a) < at)) { best = (t); at = (a); } } while (0)
    for (int side = -1; side <= 1; side += 2) { int a = s + pawn + side; if (!(a & 0x88) && b[a] == (PAWN | c)) SEEN(a, PAWN); }
    for (int i = 0; i < 8; i++) { int a = s + jump[i]; if (!(a & 0x88) && b[a] == (KNIGHT | c)) SEEN(a, KNIGHT); }
    for (int i = 0; i < 8; i++) {
        int first = 1;
        for (int a = s + step[i]; !(a & 0x88); a += step[i], first = 0) {
            int p = b[a], t = p & 7;
            if (!p) continue;
            if (p >> 3 == by && (t == QUEEN || t == (i < 4 ? ROOK : BISHOP) || (first && t == KING))) SEEN(a, t);
            break;
        }
    }
    return at;
}
COMPACT int capture_loses(move_t m) {
    static const s16 price[7] = {0, 100, 300, 300, 500, 900, 10000};
    static u8 b[128];
    for (int i = 0; i < 128; i += 8) *(u64 *)(b + i) = *(const u64 *)(pos.board + i);
    int from = FROM(m), to = TO(m), side = pos.side, balance = price[b[to] & 7] - price[b[from] & 7], who = side ^ 1;
    if (balance >= 0) return 0;
    b[to] = b[from]; b[from] = 0;
    for (;;) {
#ifdef VIRTUAL
        low_extra += EXCHANGE;
#endif
        int a = least_attacker(b, to, who);
        if (a < 0) return who == side;
        int p = b[a] & 7;
        b[to] = b[a]; b[a] = 0;
        if (p == KING && least_attacker(b, to, who ^ 1) >= 0) return who == side;
        balance = who == side ? balance - price[p] : balance + price[p];
        if (who == side ? balance >= 0 : balance < 0) return who != side;
        who ^= 1;
    }
}

static inline u32 noisy_key(move_t m) {
    int flags = FLAGS(m), mover = pos.board[FROM(m)] & 7;
    u32 from = 63 - (m & 63u), to = 63 - (m >> 6 & 63u);
    if (flags & F_PROMO) return 7u << 19 | from << 13 | to << 7 | (u32)flags;
    int victim = flags == F_EP ? 0 : pos.board[TO(m)] & 7;
    return (u32)victim << 19 | to << 13 | (7u - (u32)mover) << 10 | from << 4 | (u32)flags;
}
static inline move_t move_of(u32 key) {
    if (key >> 19 == 7) return (move_t)((63 - (key >> 13 & 63)) | (63 - (key >> 7 & 63)) << 6 | (key & 15) << 12);
    return (move_t)((63 - (key >> 4 & 63)) | (63 - (key >> 13 & 63)) << 6 | (key & 15) << 12);
}

static u32 waiting[896];
static int waiting_top;

int quiesce(int alpha, int beta, int depth) {
    static move_t list[128];
    move_t *end, *m;
    u32 *order = waiting + waiting_top, best_order;
    struct undo u;
    nodes++;
    int stand = evaluate(), best = stand;
    if (stand >= beta || depth == 0 || waiting_top > 896 - 128) return stand;
    if (stand > alpha) alpha = stand;
    end = generate(list, GEN_NOISY);
    int n = 0;
    for (m = list; m < end; m++) {
        int flags = FLAGS(*m);
        if (flags & F_PROMO) { if ((flags & 3) != 3) continue; }
        else if (flags != F_EP) {
            int to = TO(*m);
            if (worth[pos.board[FROM(*m)] & 7] > worth[pos.board[to] & 7] && capture_loses(*m)) continue;
        }
        order[n++] = noisy_key(*m);
    }
    int base = waiting_top;
    while (n) {
        int at = 0;
        best_order = order[0];
        for (int i = 1; i < n; i++) if (order[i] > best_order) { best_order = order[i]; at = i; }
        order[at] = order[--n];
        int victim = (int)(best_order >> 19);
        if (victim != 7 && stand + piece_value[victim ? victim : PAWN] + DELTA <= alpha) break;
        move_t move = move_of(best_order);
        if (!do_move(move, &u)) continue;
        waiting_top = base + n;
        int v = -quiesce(-beta, -alpha, depth - 1);
        undo_move(move, &u);
        if (v > best) {
            best = v;
            if (v > alpha) { alpha = v; if (v >= beta) break; }
        }
    }
    waiting_top = base;
    return best;
}

#ifndef BOARD
#ifndef LOW_CHECKS
#define LOW_CHECKS 6
#endif
#ifndef LOW_BETA
#define LOW_BETA 80
#endif
#ifndef LOW_RAZOR
#define LOW_RAZOR 250
#endif
#ifndef LOW_FUTILE
#define LOW_FUTILE 90
#endif
#ifndef LOW_NULL
#define LOW_NULL 2
#endif
#ifndef LOW_LATE
#define LOW_LATE 5
#endif
#define LOW_TABLE 11
#define FROM_TO 4095
#ifndef LOW_TAG_MASK
#define LOW_TAG_MASK 0xffff
#endif
static const u8 quiet_rank[7] = {0, 2, 6, 5, 4, 3, 1};
static struct { u16 tag; s16 score; u8 depth, lower; u16 move; } low_table[1 << LOW_TABLE];
static u16 low_killer[32];
static s16 low_history[2][8][64];
#ifndef LOW_TOP
#define LOW_TOP 4
#endif
#define KILLER_BIT (1u << 29)
#ifdef VIRTUAL
u64 low_extra;
#endif
void low_forget(void) {
    for (int i = 0; i < 1 << LOW_TABLE; i++) low_table[i].depth = 0;
    for (int i = 0; i < 32; i++) low_killer[i] = 0;
    for (int c = 0; c < 2; c++) for (int t = 0; t < 8; t++) for (int i = 0; i < 64; i++) low_history[c][t][i] = 0;
}

static int low_node(int alpha, int depth, int ply, int after_null) {
    int beta = alpha + 1, check = in_check();
    if (check && ply && ply < LOW_CHECKS) depth++;
    if (depth <= 0) return quiesce(alpha, beta, QUIESCE_DEPTH);
    u64 key = key_of_pieces();
    u32 slot = key & ((1u << LOW_TABLE) - 1);
    u16 tag = (u16)(key >> LOW_TABLE & LOW_TAG_MASK), first = 0;
    if (ply && low_table[slot].depth && low_table[slot].tag == tag) {
        int v = low_table[slot].score;
        if (low_table[slot].depth >= depth && (low_table[slot].lower ? v >= beta : v <= alpha)) { nodes++; return v; }
        first = low_table[slot].move;
    }
    int stand = evaluate();
    if (!check) {
        if (stand - LOW_BETA * depth >= beta && beta < WON && beta > -WON) { nodes++; return stand; }
        if (stand + LOW_RAZOR * depth <= alpha) return quiesce(alpha, beta, QUIESCE_DEPTH);
    }
    nodes++;
    struct undo u;
    if (!check && depth >= LOW_NULL && stand >= beta && ply && !after_null) {
        int officers = 0;
        for (int i = 1; i < pos.count[pos.side]; i++) officers |= (pos.board[pos.list[pos.side][i]] & 7) != PAWN;
        if (officers) {
            do_null(&u);
            int v = -low_node(-beta, depth - 3, ply + 1, 1);
            undo_null(&u);
            if (v >= beta) return v > MATE_BOUND ? beta : v;
        }
    }
    int futile = !check && stand + 100 + LOW_FUTILE * depth <= alpha, best = futile ? stand : -INFINITE_SCORE, legal = 0, n = 0;
    move_t list[256], *end = generate(list, futile ? GEN_NOISY : GEN_ALL), best_move = 0;
    u32 order[256];
    for (move_t *m = list; m < end; m++) {
        int flags = FLAGS(*m), mover = pos.board[FROM(*m)] & 7, to = TO(*m), rank = quiet_rank[mover];
        if ((flags & F_PROMO && (flags & 3) != 3) || flags == F_CASTLE) continue;
        u32 item;
        if (IS_NOISY(*m)) {
            if (!check && flags == F_CAPTURE && worth[mover] > worth[pos.board[to] & 7] && pawn_defends(to, pos.side ^ 1)) continue;
            item = 1u << 31 | noisy_key(*m);
        } else {
            item = (u32)rank << 16 | (63 - (*m & 63u)) << 10 | (63 - (*m >> 6 & 63u)) << 4 | (u32)flags;
            if ((*m & FROM_TO) == low_killer[ply]) item |= KILLER_BIT;
        }
        if (first && (*m & FROM_TO) == first && !(flags & F_PROMO)) item |= 1u << 30;
        order[n++] = item;
    }
    int chosen = 0;
    while (n) {
        int at = 0;
        for (int i = 1; i < n; i++) {
            u32 a = order[i], b = order[at];
            if ((a >> 30 & 1) != (b >> 30 & 1) ? a >> 30 & 1 : a > b) at = i;
        }
        if (!chosen && !(order[at] >> 29)) {
            chosen = 1;
#ifdef VIRTUAL
            if (LOW_TOP) low_extra += (u64)(12 + 3 * pos.count[pos.side] + n);
#endif
            for (int k = LOW_TOP; k; k--) {
                int top = -1, most = 0;
                for (int i = 0; i < n; i++) {
                    if (order[i] >> 25) continue;
                    int h = low_history[pos.side][pos.board[SQ88(63 - (order[i] >> 10 & 63))] & 7][63 - (order[i] >> 4 & 63)];
                    if (top < 0 || h > most || (h == most && order[i] > order[top])) { most = h; top = i; }
                }
                if (top < 0) break;
                order[top] |= (u32)k << 25;
            }
            continue;
        }
        u32 item = order[at] & ~(1u << 30);
        order[at] = order[--n];
        int noisy = item >> 31;
        move_t m = noisy ? move_of(item & 0x7fffffff) : (move_t)((63 - (item >> 10 & 63)) | (63 - (item >> 4 & 63)) << 6 | (item & 15) << 12);
        if (!do_move(m, &u)) continue;
        drop_ep();
        legal++;
        int v = beta;
#ifndef LOW_LATER
#define LOW_LATER 999
#endif
#ifndef LOW_SPARE
#define LOW_SPARE 0
#endif
        if (!noisy && !check && depth >= 2 && legal >= LOW_LATE && !(item & KILLER_BIT) && !(LOW_SPARE && item >> 25 & 7))
            v = -low_node(-beta, depth - 2 - (depth >= 4 && legal >= LOW_LATER), ply + 1, 0);
        if (v >= beta) v = -low_node(-beta, depth - 1, ply + 1, 0);
        undo_move(m, &u);
        if (!noisy) {
            s16 *h = &low_history[pos.side][pos.board[FROM(m)] & 7][m >> 6 & 63];
            int d = depth > 3 ? 3 : depth;
            if (v >= beta) *h = (s16)(*h + ((255 - *h) >> (4 - d)));
            else *h = (s16)(*h - ((*h + 256) >> (6 - d)));
        }
        if (v > best) best = v;
        if (v >= beta) {
            if (!(FLAGS(m) & F_PROMO)) best_move = m & FROM_TO;
            if (!noisy) low_killer[ply] = m & FROM_TO;
            break;
        }
    }
    if (!legal && !futile) return check ? -MATE + ply : 0;
    if (ply && best < MATE_BOUND && best > -MATE_BOUND) {
        low_table[slot].tag = tag; low_table[slot].score = (s16)best; low_table[slot].depth = (u8)(depth > 7 ? 7 : depth);
        low_table[slot].lower = best >= beta; low_table[slot].move = best_move;
    }
    return best;
}
int low_search(int alpha, int depth, int ply) { return low_node(alpha, depth, ply, 0); }
int child_search(move_t m, int alpha, int depth) {
    struct undo u;
    if (!do_move(m, &u)) return ILLEGAL;
    drop_ep();
    int v = low_search(alpha, depth, 1);
    undo_move(m, &u);
    return v;
}
#endif
#endif
