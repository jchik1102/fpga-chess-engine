// The main search: iterative deepening and principal variation search with a hash table.
#include "engine.h"
#ifdef CHESS_HW
#include "hw.h"
#endif

struct entry { u64 key; u16 move; s16 score, eval; u8 depth, flags; };
enum { UPPER = 1, LOWER = 2, EXACT = 3 };
#define NO_EVAL (-32768)
#ifndef POLL_NODES
#define POLL_NODES 1024
#endif

#ifndef LOW
#if defined(CHESS_HW) || defined(NNUE)
#define LOW 5
#else
#define LOW 0
#endif
#endif
#ifndef PRUNE_DEPTH
#define PRUNE_DEPTH 5
#endif
#ifndef FUTILE_STEP
#define FUTILE_STEP 90
#endif
#ifndef BETA_DEPTH
#define BETA_DEPTH 6
#endif
#ifndef BETA_STEP
#define BETA_STEP 80
#endif
#ifndef NULL_BASE
#define NULL_BASE 3
#endif
#ifndef LATE_FACTOR
#define LATE_FACTOR 14
#endif
#ifdef VIRTUAL
static u64 spent;
u64 virtual_cycles;
#define SPEND(cycles) (spent += (cycles))
#define USED (spent / 1000)
#ifndef COST_NODE
#define COST_NODE 50
#endif
#ifndef COST_LIST
#define COST_LIST 1000
#endif
#ifndef COST_LEAF
#define COST_LEAF 500
#endif
#ifndef COST_MOVE
#define COST_MOVE 650
#endif
#if LOW
extern u64 low_extra;
#else
static u64 low_extra;
#endif
static int counted(int v, u64 before) { SPEND(100 + COST_NODE * (nodes - before) + low_extra); low_extra = 0; return v; }
#define HW_CALL(call) ({ u64 before_ = nodes; int v_ = (call); counted(v_, before_); })
#else
#define SPEND(cycles)
#define USED nodes
#define HW_CALL(call) (call)
#endif

#ifdef VCLOCK
#define now_ms() (spent / 50000)
static s64 own_left;
#else
#define now_ms() plat_ms()
#endif
#ifndef DIVIDE
#define DIVIDE 20
#endif
#ifndef STEADY2
#define STEADY2 7
#endif
#ifndef STEADY4
#define STEADY4 5
#endif
#ifndef ENOUGH
#define ENOUGH 75
#endif
#define RARE(x) __builtin_expect(x, 0)
static struct entry *table;
static u64 table_mask;
static u8 age;
static move_t killer[MAX_PLY][2];
static u32 move_stack[MOVE_STACK];
static int stack_top;
static move_t root_move;
static u64 start_ms, soft_ms, hard_ms, node_limit, next_poll;
static int timed;
volatile int stop_search;
int root_score, root_depth, move_overhead = 30;

void tt_clear(void) {
    u64 *p = (u64 *)table, n = (table_mask + 1) * 2 * sizeof(struct entry) / 8;
    for (u64 i = 0; i < n; i++) p[i] = 0;
    age = 0;
#if LOW
    low_forget();
#endif
}
SLOW void tt_init(void *memory, u64 bytes) {
    table = memory;
    table_mask = bytes / (2 * sizeof(struct entry)) - 1;
    tt_clear();
}
SLOW void new_game(void) {
    tt_clear();
#ifdef VCLOCK
    own_left = VCLOCK;
#endif
    for (int c = 0; c < 2; c++) for (int t = 0; t < 8; t++) for (int s = 0; s < 64; s++) set_history(c, t, s, 0);
}

static inline __attribute__((always_inline)) struct entry *tt_find(u64 key, int *hit) {
    struct entry *e = table + (key & table_mask) * 2;
    if (e[0].key == key) { *hit = 1; return e; }
    if (e[1].key == key) { *hit = 1; return e + 1; }
    *hit = 0;
    int a = e[0].depth - ((e[0].flags >> 2) != age ? 64 : 0), b = e[1].depth - ((e[1].flags >> 2) != age ? 64 : 0);
    return a <= b ? e : e + 1;
}
static inline int to_table(int v, int ply) { return v > MATE_BOUND ? v + ply : v < -MATE_BOUND ? v - ply : v; }
static inline int from_table(int v, int ply) { return v > MATE_BOUND ? v - ply : v < -MATE_BOUND ? v + ply : v; }

static void poll(void) {
    next_poll = nodes + POLL_NODES;
    if (node_limit) {
        if (USED >= node_limit) stop_search = 1;
        else if (next_poll > node_limit) next_poll = node_limit;
    }
    if (timed && now_ms() - start_ms >= hard_ms) stop_search = 1;
    if (uci_poll()) stop_search = 1;
}

static int lg8(int x) { int f = 0; while (x >> (f + 1)) f++; return 8 * f + ((x - (1 << f)) * 8 >> f); }
static u8 lg8_table[64];
static int reduction_of(int depth, int count) {
    return (lg8_table[depth < 63 ? depth : 63] * lg8_table[count < 63 ? count : 63] * LATE_FACTOR / 64 + 40) >> 6;
}
#ifdef CHESS_HW
static u8 reductions[12][32];
#define REDUCTION(depth, count) ((depth) < 12 && (count) < 32 ? reductions[depth][count] : reduction_of(depth, count))
#else
#define REDUCTION(depth, count) reduction_of(depth, count)
#endif

static void reward(move_t m, int amount) {
    int type = pos.board[FROM(m)] & 7, to = m >> 6 & 63, h = history[pos.side][type][to], a = amount < 0 ? -amount : amount;
    set_history(pos.side, type, to, h + amount - (h * a >> 14));
}

#define NOT_HERE 32766
#if LOW
static int leaf(move_t m, int alpha, int depth, int ply) {
    int flags = FLAGS(m), quiet = !(flags & F_CAPTURE), hit;
    if (flags == F_CASTLE || flags == F_EP || flags & F_PROMO || pos.count[0] + pos.count[1] <= 4 || pos.fifty > 97) return NOT_HERE;
    SPEND(COST_LEAF);
    int fifty = quiet && (pos.board[FROM(m)] & 7) != PAWN ? pos.fifty + 1 : 0;
    if (flags == F_DOUBLE && pawn_defends((FROM(m) + TO(m)) >> 1, pos.side ^ 1)) return NOT_HERE;
    if (nodes >= next_poll) poll();
    if (stop_search) return 0;
    if (!depth) {
#ifdef CHESS_HW
        hw_child_start(m, alpha, 0);
        int repeated = fifty >= 4 && repeats(key_after(m), fifty), v = hw_child_result();
#else
        int repeated = fifty >= 4 && repeats(key_after(m), fifty), v = HW_CALL(child_search(m, alpha, 0));
#endif
        return v == ILLEGAL ? v : repeated ? 0 : from_table(v, ply);
    }
    u64 key = key_after_plain(FROM(m), TO(m));
    if (fifty >= 4 && repeats(key, fifty)) return 0;
    struct entry *e = tt_find(key, &hit);
    if (hit && e->depth >= depth) {
        int v = from_table(e->score, ply + 1), bound = e->flags & 3;
        if (bound == EXACT || (bound == LOWER && v > alpha) || (bound == UPPER && v <= alpha)) return v;
    }
    int v = HW_CALL(child_search(m, alpha, depth));
    if (v == ILLEGAL) return v;
    v = from_table(v, ply);
    if (!hit || depth >= e->depth || (e->flags >> 2) != age) {
        e->key = key; e->score = (s16)to_table(v, ply + 1); e->eval = NO_EVAL;
        if (!hit) e->move = 0;
        e->depth = (u8)depth; e->flags = (u8)((v > alpha ? LOWER : UPPER) | age << 2);
    }
    return v;
}
#endif

// Tries the move with the search hardware. NOT_HERE: the move is made and needs a search here.
static int try_move(move_t m, int alpha, int depth, int ply, int *made, struct undo *u) {
#if LOW
    if (!*made && depth <= LOW && alpha > -MATE_BOUND && alpha < MATE_BOUND) {
        int v = leaf(m, -alpha - 1, depth, ply);
        if (v == ILLEGAL) return v;
        if (v != NOT_HERE) return -v;
    }
#else
    (void)alpha; (void)depth; (void)ply;
#endif
    if (!*made) {
        SPEND(COST_MOVE);
        if (!do_move(m, u)) return ILLEGAL;
        *made = 1;
    }
    return NOT_HERE;
}

static int search(int alpha, int beta, int depth, int ply, int null_allowed) {
    int pv = beta - alpha > 1, root = ply == 0;
    SPEND(400);
    if (!root) {
        if (is_draw()) return 0;
        if (alpha < -MATE + ply) alpha = -MATE + ply;
        if (beta > MATE - ply - 1) beta = MATE - ply - 1;
        if (alpha >= beta) return alpha;
    }
    int check = in_check();
    if (check) depth++;
    if (ply >= MAX_PLY - 1 || stack_top > MOVE_STACK - 256) return evaluate();
    if (depth <= 0) return HW_CALL(quiesce(alpha, beta, QUIESCE_DEPTH));
    nodes++;
    if (nodes >= next_poll) poll();
    if (stop_search) return 0;

    int hit;
    struct entry *e = tt_find(pos.key, &hit);
    move_t hash_move = hit ? e->move : 0;
    if (hit && !pv && e->depth >= depth) {
        int v = from_table(e->score, ply), bound = e->flags & 3;
        if (bound == EXACT || (bound == LOWER && v >= beta) || (bound == UPPER && v <= alpha)) return v;
    }
    if (LOW && !pv && depth <= LOW && beta > -MATE_BOUND && alpha < MATE_BOUND) {
        int v = HW_CALL(low_search(alpha, depth, 0));
        v = from_table(v, ply);
        if (!hit || depth >= e->depth || (e->flags >> 2) != age) {
            e->key = pos.key; e->score = (s16)to_table(v, ply); e->eval = NO_EVAL;
            if (!hit) e->move = 0;
            e->depth = (u8)depth; e->flags = (u8)((v >= beta ? LOWER : UPPER) | age << 2);
        }
        return v;
    }
    int eval = check ? NO_EVAL : hit && e->eval != NO_EVAL ? e->eval : evaluate();
    struct undo u;

    if (!pv && !check) {
        if (depth <= BETA_DEPTH && eval - BETA_STEP * depth >= beta && beta < WON && beta > -WON && eval < MATE_BOUND) return eval;
        if (depth <= 2 && eval + 250 * depth <= alpha) {
            int v = HW_CALL(quiesce(alpha, beta, QUIESCE_DEPTH));
            if (v <= alpha) return v;
        }
        if (null_allowed && depth >= 3 && eval >= beta && beta > -MATE_BOUND) {
            int officers = 0;
            for (int i = 1; i < pos.count[pos.side]; i++) {
                int type = pos.board[pos.list[pos.side][i]] & 7;
                officers += type == PAWN ? 0 : type >= ROOK ? 2 : 1;
            }
            if (officers >= 2) {
                int r = NULL_BASE + (depth >> 2) + (eval - beta > 200);
                do_null(&u);
                int v = -search(-beta, -beta + 1, depth - r, ply + 1, 0);
                undo_null(&u);
                if (stop_search) return 0;
                if (v >= beta) return v > MATE_BOUND ? beta : v;
            }
        }
    }
    if (!hash_move && depth >= 5) depth--;

    int base = stack_top, best = -INFINITE_SCORE, legal = 0, quiets = 0, old_alpha = alpha;
    u32 *list = move_stack + base;
    move_t best_move = 0;
    int n = 0, complete = 0;
    if (hash_move) list[n++] = (u32)(32000 + 32768) << 16 | hash_move;
    for (int i = 0; ; i++) {
        if (i == n) {
            if (complete) break;
            SPEND(COST_LIST);
            complete = 1;
            n = (int)(list_moves(list + n, hash_move, killer[ply][0], killer[ply][1]) - list);
            if (i == n) break;
        }
#ifdef CHESS_HW
        u32 top = list[i];
        stack_top = base + n + (n & 1);
#else
        u32 *at = list + i, top = *at, *last = list + n;
        last[0] = last[1] = last[2] = 0;
        stack_top = base + n + 3;
        for (u32 *j = at + 1; j < last; j += 4) {
            u32 a = j[0], b = j[1], c = j[2], d = j[3];
            if (RARE(a > top)) { top = a; at = j; }
            if (RARE(b > top)) { top = b; at = j + 1; }
            if (RARE(c > top)) { top = c; at = j + 2; }
            if (RARE(d > top)) { top = d; at = j + 3; }
        }
        *at = list[i];
#endif
        move_t m = (move_t)top;
        int order = (int)(top >> 16) - 32768;
        int quiet = !IS_NOISY(m);
        if (!root && !pv && !check && quiet && best > -MATE_BOUND && order < 19000) {
            if (depth <= PRUNE_DEPTH && (quiets >= 4 + depth * depth || eval + 100 + FUTILE_STEP * depth <= alpha)) {
                int kept = i + 1;
                for (int j = i + 1; j < n; j++) if (IS_NOISY(list[j])) list[kept++] = list[j];
                n = kept;
                continue;
            }
        }
        int v, made = 0;
        if (pv && !legal) {
            SPEND(COST_MOVE);
            if (!do_move(m, &u)) continue;
            made = 1;
            v = -search(-beta, -alpha, depth - 1, ply + 1, 1);
        } else {
            int r = 0, count = legal + 1;
            if (depth >= 3 && count > 2 + pv && (quiet || order < 0)) {
                r = REDUCTION(depth, count);
                if (order >= 19000) r--;
                else if (quiet) r -= order > 6000 ? 1 : order < -6000 ? -1 : 0;
                if (pv) r--;
                if (check) r--;
                if (r > depth - 2) r = depth - 2;
                if (r < 0) r = 0;
            }
            v = try_move(m, alpha, depth - 1 - r, ply, &made, &u);
            if (v == ILLEGAL) continue;
            if (v == NOT_HERE) v = -search(-alpha - 1, -alpha, depth - 1 - r, ply + 1, 1);
            if (v > alpha && r && !stop_search) {
                v = try_move(m, alpha, depth - 1, ply, &made, &u);
                if (v == NOT_HERE) v = -search(-alpha - 1, -alpha, depth - 1, ply + 1, 1);
            }
            if (v > alpha && v < beta && !stop_search) {
                if (!made) {
                    SPEND(COST_MOVE); do_move(m, &u); made = 1;
                }
                v = -search(-beta, -alpha, depth - 1, ply + 1, 1);
            }
        }
        legal++;
        if (made) undo_move(m, &u);
        if (stop_search) { stack_top = base; return 0; }
        if (v > best) {
            best = v;
            if (v > alpha) {
                alpha = v; best_move = m;
                if (root) { root_move = m; root_score = v; }
                if (v >= beta) break;
            }
        }
        if (quiet) list[quiets++] = m;
    }
    stack_top = base;
    if (!legal) return check ? -MATE + ply : 0;
    if (best >= beta && !IS_NOISY(best_move)) {
        int bonus = depth > 12 ? 2400 : 16 * depth * depth + 8;
        if (killer[ply][0] != best_move) { killer[ply][1] = killer[ply][0]; killer[ply][0] = best_move; }
        reward(best_move, bonus);
        for (int i = 0; i < quiets && i < 32; i++) reward((move_t)list[i], -bonus);
    }
    e = tt_find(pos.key, &hit);
    int bound = best >= beta ? LOWER : best > old_alpha ? EXACT : UPPER;
    if (!hit || bound == EXACT || depth + 3 >= e->depth || (e->flags >> 2) != age) {
        e->key = pos.key; e->score = (s16)to_table(best, ply); e->eval = (s16)eval;
        if (best_move || !hit) e->move = best_move;
        e->depth = (u8)depth; e->flags = (u8)(bound | age << 2);
    }
    return best;
}

SLOW static void report(int depth, u64 ms) {
    char text[6];
    say("info depth "); say_number(depth);
    if (root_score > MATE_BOUND) { say(" score mate "); say_number((MATE - root_score + 1) / 2); }
    else if (root_score < -MATE_BOUND) { say(" score mate "); say_number(-(MATE + root_score) / 2); }
    else { say(" score cp "); say_number(root_score); }
    say(" nodes "); say_number((s64)nodes);
    say(" nps "); say_number((s64)(nodes * 1000 / (ms ? ms : 1)));
    say(" time "); say_number((s64)ms);
    put_move(root_move, text);
    say(" pv "); say(text); say("\n");
}

SLOW move_t think(const struct limits *l, int quiet) {
#ifdef VIRTUAL
    spent = 0;
#endif
    start_ms = now_ms();
#ifdef VCLOCK
    struct limits own = *l;
    own.nodes = 0; own.time[pos.side] = own_left; own.inc[pos.side] = VCLOCK / 100;
    l = &own;
#endif
    stop_search = 0; nodes = 0; next_poll = 0; stack_top = 0;
    node_limit = l->nodes; timed = 0;
    if (!lg8_table[1]) {
        for (int i = 1; i < 64; i++) lg8_table[i] = (u8)(lg8(i) + (i == 1));
#ifdef CHESS_HW
        for (int d = 1; d < 12; d++) for (int c = 1; c < 32; c++) reductions[d][c] = (u8)reduction_of(d, c);
#endif
    }
    for (int i = 0; i < MAX_PLY; i++) killer[i][0] = killer[i][1] = 0;
    for (int c = 0; c < 2; c++) for (int t = 0; t < 8; t++) for (int s = 0; s < 64; s++) set_history(c, t, s, history[c][t][s] / 4);
    age = (age + 1) & 63;
    if (l->movetime) {
        timed = 1;
        soft_ms = hard_ms = l->movetime > move_overhead ? (u64)(l->movetime - move_overhead) : 1;
    } else if (l->time[pos.side] && !l->infinite) {
        s64 left = l->time[pos.side] - move_overhead, inc = l->inc[pos.side];
        if (left < 2) left = 2;
        s64 soft = l->moves_to_go ? left / (l->moves_to_go + 1) + inc * 3 / 4 : left / DIVIDE + inc * 3 / 4;
        s64 hard = soft * 4, most = l->moves_to_go == 1 ? left * 3 / 4 : left / 3;
        if (hard > most) hard = most;
        if (soft > hard) soft = hard;
        timed = 1; soft_ms = (u64)(soft ? soft : 1); hard_ms = (u64)(hard ? hard : 1);
    }
    static move_t list[256] IN_SDRAM;
    move_t *end = generate(list, GEN_ALL);
    struct undo u;
    int legal = 0;
    root_move = 0; root_score = 0; root_depth = 0;
    for (move_t *m = list; m < end; m++) if (do_move(*m, &u)) { undo_move(*m, &u); if (!legal++) root_move = *m; }
    if (!legal) return 0;
    int most = l->depth && l->depth < MAX_PLY - 1 ? l->depth : MAX_PLY - 2;
    move_t best = root_move, last = 0;
    int score = 0, steady = 0;
    for (int depth = 1; depth <= most; depth++) {
        int window = 25, a = depth >= 5 ? score - window : -INFINITE_SCORE, b = depth >= 5 ? score + window : INFINITE_SCORE, v;
        for (;;) {
            if (a < -INFINITE_SCORE) a = -INFINITE_SCORE;
            if (b > INFINITE_SCORE) b = INFINITE_SCORE;
            v = search(a, b, depth, 0, 0);
            if (stop_search || (v > a && v < b)) break;
            window *= 3;
            if (v <= a) a = window > 700 ? -INFINITE_SCORE : v - window; else b = window > 700 ? INFINITE_SCORE : v + window;
        }
        if (stop_search) { if (root_move) best = root_move; break; }
        score = root_score = v; best = root_move; root_depth = depth;
        u64 ms = now_ms() - start_ms;
        if (!quiet) report(depth, ms);
        steady = best == last ? steady + 1 : 0;
        last = best;
        if (timed && !l->movetime) {
            u64 want = soft_ms * (steady >= 4 ? STEADY4 : steady >= 2 ? STEADY2 : 10) / 10;
            if (ms * 100 >= want * ENOUGH || (legal == 1 && depth >= 4)) break;
        }
        if (!l->infinite && (score > MATE - depth || score < -MATE + depth) && depth > 8) break;
    }
#ifdef VIRTUAL
    virtual_cycles += spent;
#endif
#ifdef VCLOCK
    own_left -= (s64)now_ms() + 5;
    if (own_left < 0) return 0;
    say("info string clock "); say_number(own_left); say("\n");
    own_left += VCLOCK / 100;
#endif
    while (l->infinite && !stop_search) if (uci_poll()) break;
    return best;
}
