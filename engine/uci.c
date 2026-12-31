// The UCI text protocol, the same on the PC and on the board.
#include "engine.h"

#ifdef BOARD
#define LINE_BYTES 8192
static char line[LINE_BYTES] IN_SDRAM;
void counters_start(void);
void counters_report(void);
#else
#define LINE_BYTES 8192
static char line[LINE_BYTES];
static void counters_start(void) {}
static void counters_report(void) {}
#endif
static int line_n, quit;

void say(const char *s) { plat_write(s); }
void say_number(s64 v) {
    char d[24]; int i = 23; u64 u = v < 0 ? (u64)-v : (u64)v;
    d[i] = 0;
    do d[--i] = (char)('0' + u % 10); while (u /= 10);
    if (v < 0) d[--i] = '-';
    say(d + i);
}
void put_move(move_t m, char *o) {
    if (!m) { o[0] = o[1] = o[2] = o[3] = '0'; o[4] = 0; return; }
    *o++ = (char)('a' + (m & 7)); *o++ = (char)('1' + (m >> 3 & 7));
    *o++ = (char)('a' + (m >> 6 & 7)); *o++ = (char)('1' + (m >> 9 & 7));
    if (FLAGS(m) & F_PROMO) *o++ = "nbrq"[FLAGS(m) & 3];
    *o = 0;
}

static int take_line(int wait) {
    static int skipping;
    for (;;) {
        int c = plat_getc(wait);
        if (c == -2) { quit = 1; return 0; }
        if (c == -1) return 0;
        if (c == 0 || c == '\r') continue;
        if (c == '\n') {
            line[line_n] = 0; line_n = 0;
            if (skipping) { skipping = 0; say("info string line too long\n"); continue; }
            return 1;
        }
        if (line_n < (int)sizeof line - 1) line[line_n++] = (char)c; else skipping = 1;
    }
}

static const char *word(const char *p, const char *w) {
    while (*w) if (*p++ != *w++) return 0;
    if (*p && *p != ' ') return 0;
    while (*p == ' ') p++;
    return p;
}
static const char *next(const char *p) { while (*p && *p != ' ') p++; while (*p == ' ') p++; return p; }
static s64 value(const char *p) {
    int minus = *p == '-'; s64 v = 0;
    if (minus) p++;
    while (*p >= '0' && *p <= '9' && v < 1000000000000ll) v = v * 10 + *p++ - '0';
    return minus ? -v : v;
}

int uci_poll(void) {
    while (take_line(0)) {
        if (word(line, "stop")) return 1;
        if (word(line, "quit")) { quit = 1; return 1; }
        if (word(line, "isready")) say("readyok\n");
    }
    return quit;
}

static int play(const char *p) {
    static move_t list[256] IN_SDRAM;
    move_t *end = generate(list, GEN_ALL);
    char t[6];
    struct undo u;
    for (move_t *m = list; m < end; m++) {
        int i = 0;
        put_move(*m, t);
        while (t[i] && t[i] == p[i]) i++;
        if (!t[i] && (!p[i] || p[i] == ' ') && do_move(*m, &u)) return 1;
    }
    return 0;
}

static const char start_fen[] = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";

static void position(const char *p) {
    const char *q;
    int ok = 0;
    if ((q = word(p, "startpos"))) { ok = set_fen(start_fen); p = q; }
    else if ((q = word(p, "fen"))) { ok = set_fen(q); p = q; while (*p && !word(p, "moves")) p = next(p); }
    if (!ok) { say("info string bad position\n"); set_fen(start_fen); return; }
    if ((q = word(p, "moves"))) for (p = q; *p; p = next(p)) if (!play(p)) { say("info string illegal move\n"); return; }
}

// Limited strength. Upper levels search a fixed number of nodes. Lower levels score every move with a
// depth 1 search, add noise and overlook some mates. The tables are smooth fits to the matches in results/pc/elo.
struct level { int elo; u32 value; };
#ifdef CALIBRATE
#define RAW_OPTIONS "option name RawNodes type spin default 0 min 0 max 100000000\noption name RawNoise type spin default 0 min 0 max 1000000\n"
#else
#define RAW_OPTIONS
#endif
#define TEXT_(x) #x
#define TEXT(x) TEXT_(x)
#define ELO_SPLIT 1050
#define ELO_MIN 100
#define ELO_MAX 2700
static const struct level by_noise[] = {{ELO_MIN, 279}, {300, 197}, {500, 132}, {700, 77}, {900, 28}, {ELO_SPLIT, 1}};
static const struct level by_nodes[] = {{ELO_SPLIT, 700}, {1300, 2000}, {1500, 3464}, {1700, 6981}, {1900, 14495},
    {2100, 31128}, {2300, 69503}, {2500, 162426}, {ELO_MAX, 400788}};
static int limited, level_elo = ELO_MAX;
static u32 raw_nodes, raw_noise;

static u32 at_level(const struct level *t, int elo) {
    while (elo > t[1].elo) t++;
    return (u32)((int)t[0].value + ((int)t[1].value - (int)t[0].value) * (elo - t[0].elo) / (t[1].elo - t[0].elo));
}
static void set_level(void) {
    raw_nodes = level_elo >= ELO_SPLIT ? at_level(by_nodes, level_elo) : 0;
    raw_noise = level_elo >= ELO_SPLIT ? 0 : at_level(by_noise, level_elo);
}
static u32 dice(void) {
    static u64 x;
    if (!x) x = (plat_ms() + 1) * 0x9e3779b97f4a7c15ull ^ pos.key ^ (u64)(unsigned long)&x << 20;
    if (!x) x = 1;
    x ^= x << 13; x ^= x >> 7; x ^= x << 17;
    return (u32)(x >> 32);
}
static move_t weak_move(int noise) {
    static const struct limits shallow = {{0, 0}, {0, 0}, 0, 1, 0, 0, 0};
    static move_t list[256] IN_SDRAM;
    move_t *end = generate(list, GEN_ALL), best = 0;
    int most = 0, best_score = 0;
    u64 total = 0, t0 = plat_ms();
    struct undo u;
    char t[6];
    for (move_t *m = list; m < end; m++) {
        if (!do_move(*m, &u)) continue;
        int v = 0;
        stop_search = 0;
        if (!is_draw()) {
            if (think(&shallow, 1)) { v = -root_score; total += nodes; }
            else if (in_check()) v = MATE;
        }
        undo_move(*m, &u);
        if (stop_search && best) break;
        if ((v > MATE_BOUND || v < -MATE_BOUND) && (int)(dice() % 1000) < noise) v = 0;
        v = v > MATE_BOUND ? 3000 : v < -MATE_BOUND ? -3000 : v > 2500 ? 2500 : v < -2500 ? -2500 : v;
        int seen = v + (int)(dice() % (2 * (u32)noise + 1)) - noise;
        if (!best || seen > most) { best = *m; most = seen; best_score = v; }
        if (stop_search) break;
    }
    if (best) {
        put_move(best, t);
        say("info depth 1 score cp "); say_number(best_score); say(" nodes "); say_number((s64)total);
        say(" time "); say_number((s64)(plat_ms() - t0)); say(" pv "); say(t); say("\n");
    }
    return best;
}

static void go(const char *p) {
    struct limits l = {{0, 0}, {0, 0}, 0, 0, 0, 0, 0};
    const char *q;
    char t[6];
    for (; *p; p = next(p)) {
        if ((q = word(p, "wtime"))) l.time[0] = value(q) > 0 ? value(q) : 1;
        else if ((q = word(p, "btime"))) l.time[1] = value(q) > 0 ? value(q) : 1;
        else if ((q = word(p, "winc"))) l.inc[0] = value(q);
        else if ((q = word(p, "binc"))) l.inc[1] = value(q);
        else if ((q = word(p, "movestogo"))) l.moves_to_go = (int)value(q);
        else if ((q = word(p, "depth"))) l.depth = (int)value(q);
        else if ((q = word(p, "nodes"))) l.nodes = (u64)value(q);
        else if ((q = word(p, "movetime"))) l.movetime = value(q);
        else if (word(p, "infinite")) l.infinite = 1;
        else if ((q = word(p, "perft"))) { say("perft "); say_number((s64)perft((int)value(q))); say("\n"); return; }
    }
    int weak = limited && !l.infinite;
    if (weak && raw_nodes && (!l.nodes || l.nodes > raw_nodes)) l.nodes = raw_nodes;
    put_move(weak && !raw_nodes ? weak_move((int)raw_noise) : think(&l, 0), t);
    say("bestmove "); say(t); say("\n");
}

u64 bench(int depth, int quiet) {
    static const char *const fens[] = {
        start_fen,
        "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
        "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1",
        "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1",
        "rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8",
        "r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10",
        "8/8/4kpp1/3p1b2/p6P/2B5/6P1/6K1 b - - 0 47",
        "8/8/1p1r1k2/p1pPN1p1/P3KnP1/1P6/8/3R4 b - - 0 1"};
    struct limits l = {{0, 0}, {0, 0}, 0, depth, 0, 0, 0};
    u64 total = 0, t0 = plat_ms();
    char t[6];
    tt_init(plat_hash, 1 << 19);
    for (unsigned i = 0; i < sizeof fens / sizeof *fens; i++) {
        new_game();
        set_fen(fens[i]);
        put_move(think(&l, 1), t);
        total += nodes;
        if (!quiet) {
            say("bench "); say_number(i); say(" "); say(t); say(" "); say_number(root_score);
            say(" "); say_number((s64)nodes); say("\n");
        }
    }
    u64 ms = plat_ms() - t0;
#ifdef VIRTUAL
    extern u64 virtual_cycles;
    say("bench thousand cycles "); say_number((s64)(virtual_cycles / 1000)); say("\n");
#endif
    say("bench total "); say_number((s64)total); say(" nodes "); say_number((s64)ms); say(" ms\n");
    tt_init(plat_hash, plat_hash_bytes);
    return total;
}

void uci_loop(void) {
    const char *q;
    set_fen(start_fen);
    while (!quit) {
        if (!take_line(1)) continue;
        if (word(line, "uci")) say("id name fpga-chess-engine\nid author Jonathan Chik\n"
            "option name Hash type spin default 16 min 1 max 1024\noption name Move Overhead type spin default 30 min 0 max 5000\n"
            "option name UCI_LimitStrength type check default false\noption name UCI_Elo type spin default " TEXT(ELO_MAX) " min " TEXT(ELO_MIN) " max " TEXT(ELO_MAX) "\n" RAW_OPTIONS "uciok\n");
        else if (word(line, "isready")) say("readyok\n");
        else if (word(line, "ucinewgame")) new_game();
        else if ((q = word(line, "position"))) position(q);
        else if ((q = word(line, "go"))) go(q);
        else if ((q = word(line, "bench"))) { int d = *q ? (int)value(q) : 7; counters_start(); bench(d, 0); counters_report(); }
        else if ((q = word(line, "eval"))) { say("eval "); say_number(evaluate()); say("\n"); }
        else if ((q = word(line, "setoption name Hash value"))) {
            u64 bytes = 1 << 20, want = (u64)value(q) << 20;
            while (bytes * 2 <= want) bytes *= 2;
            if (plat_resize_hash(bytes)) tt_init(plat_hash, plat_hash_bytes);
        }
        else if ((q = word(line, "setoption name Move Overhead value"))) move_overhead = (int)value(q);
        else if ((q = word(line, "setoption name UCI_LimitStrength value"))) { limited = word(q, "true") != 0; set_level(); }
        else if ((q = word(line, "setoption name UCI_Elo value"))) {
            s64 v = value(q);
            level_elo = v < ELO_MIN ? ELO_MIN : v > ELO_MAX ? ELO_MAX : (int)v;
            set_level();
        }
#ifdef CALIBRATE
        else if ((q = word(line, "setoption name RawNodes value"))) { limited = 1; raw_nodes = (u32)value(q); }
        else if ((q = word(line, "setoption name RawNoise value"))) { limited = 1; raw_noise = (u32)value(q); raw_nodes = 0; }
#endif
        else if (word(line, "quit")) quit = 1;
    }
}
