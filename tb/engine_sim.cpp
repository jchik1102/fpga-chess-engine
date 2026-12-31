// Runs the whole engine on the PC and checks each hardware request against the C code.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <random>
#include "Vchess_unit.h"
#include "verilated.h"
extern "C" {
#include "../engine/nnue.h"
int model_quiesce(int, int, int);
int soft_attacked(int, int);
void *plat_hash; u64 plat_hash_bytes;
u64 plat_ms(void) { return 0; }
int plat_getc(int) { return -1; }
void plat_write(const char *s) { fputs(s, stdout); }
void *plat_resize_hash(u64) { return plat_hash; }
void hw_reset(void); void hw_put(int, int); int hw_attacked(int, int); int hw_evaluate(void); int hw_quiesce(int, int, int); int hw_low_search(int, int, int);
int both_child(move_t, int, int); void both_history(int, int, int, int); void both_forget(void); u32 *both_list(u32 *, move_t, move_t, move_t);
}
static Vchess_unit *top;
static unsigned long long cycles, busy, evals, probes, searches, searched, children, lists;
static bool quiet_hw = true;
static void step() { top->clk = 0; top->eval(); top->clk = 1; top->eval(); cycles++; top->clk = 0; top->eval(); }
static void fail(const char *what, int a, int b) {
    printf("ENGINE_SIM_FAIL %s: model %d, hardware %d; %llu searches before\n", what, a, b, searches);
    for (int r = 7; r >= 0; r--) { for (int f = 0; f < 8; f++) putchar(".PNBRQK??pnbrqk?"[pos.board[r * 16 + f]]); putchar('\n'); }
    exit(1);
}
static void wait_ready() { for (int i = 0; !top->ready; i++) { if (i > 100) fail("not ready", 0, 0); step(); } }
static void load(int kind, unsigned address, u64 data) {
    top->load_weight = kind == 0; top->load_out = kind == 1; top->load_bias = kind == 2; top->load_key = kind == 3;
    top->load_address = address; top->load_data = data; step();
    top->load_weight = top->load_out = top->load_bias = top->load_key = 0;
}
void hw_reset(void) { if (quiet_hw) return; wait_ready(); top->clear = 1; step(); top->clear = 0; }
void hw_put(int piece, int s) {
    if (quiet_hw) return;
    wait_ready(); top->set = 1; top->square = SQ64(s); top->piece = piece; step(); top->set = 0;
}
static void finish() { for (long i = 0; !top->search_done; i++) { if (i > 50000000) fail("no end", 0, 0); step(); } }
int hw_attacked(int s, int by) {
    int want = soft_attacked(s, by);
    if (quiet_hw) return want;
    wait_ready(); top->probe = 1; top->square = SQ64(s); step(); top->probe = 0;
    for (int i = 0; !top->probe_done; i++) { if (i > 10) fail("probe does not end", 0, 0); step(); }
    int got = by ? top->probe_black : top->probe_white;
    if (got != want) fail("attacked", want, got);
    probes++;
    return want;
}
int hw_evaluate(void) {
    int want = nnue_evaluate();
    if (quiet_hw) return want;
    wait_ready(); top->eval_only = 1; top->start_side = pos.side; step(); top->eval_only = 0; finish();
    if ((s16)top->score != want) fail("evaluation", want, (s16)top->score);
    evals++;
    return want;
}
static int compare(int alpha, int beta, int depth, int deep) {
    u64 n = nodes;
    quiet_hw = true;
    int want = deep ? low_search(alpha, deep, 0) : model_quiesce(alpha, beta, depth);
    quiet_hw = false;
    unsigned long long t = cycles;
    wait_ready();
    top->go = 1; top->start_side = pos.side; top->start_ep_valid = pos.ep != 0; top->start_ep = SQ64(pos.ep);
    top->start_alpha = (u16)alpha; top->start_beta = (u16)beta; top->start_depth = depth; top->start_deep = deep; step(); top->go = 0; finish();
    if ((s16)top->score != want || top->nodes != nodes - n) {
        printf("window %d %d depth %d deep %d side %d ep %d stand %d, nodes %llu and %u\n", alpha, beta, depth, deep, pos.side, pos.ep, nnue_evaluate(), nodes - n, top->nodes);
        fail("search", want, (s16)top->score);
    }
    searches++; searched += top->nodes; busy += cycles - t;
    return want;
}
int hw_quiesce(int alpha, int beta, int depth) { return compare(alpha, beta, depth, 0); }
int hw_low_search(int alpha, int depth, int) { return compare(alpha, alpha + 1, 0, depth); }
int both_child(move_t m, int alpha, int depth) {
    u64 n = nodes;
    quiet_hw = true;
    int want = child_search(m, alpha, depth), f = FLAGS(m);
    quiet_hw = false;
    wait_ready();
    top->child = 1; top->start_side = pos.side; top->start_alpha = (u16)alpha; top->start_deep = depth;
    top->child_from = m & 63; top->child_to = m >> 6 & 63; top->child_ep = f == F_EP; top->child_promo = (f & F_PROMO) != 0;
    step(); top->child = 0; finish();
    int got = top->child_illegal ? ILLEGAL : (s16)top->score;
    if (got != want || (want != ILLEGAL && top->nodes != nodes - n)) {
        printf("move %04x alpha %d deep %d, nodes %llu and %u\n", m, alpha, depth, nodes - n, top->nodes);
        fail("child search", want, got);
    }
    children++;
    return want;
}
void both_history(int side, int type, int square, int value) {
    set_history(side, type, square, value);
    wait_ready(); top->history_set = 1; top->history_set_at = side << 9 | type << 6 | square; top->history_set_data = (u16)value; step(); top->history_set = 0;
}
void both_forget(void) {
    low_forget();
    wait_ready(); top->forget = 1; step(); top->forget = 0; step();
    for (int i = 0; !top->ready; i++) { if (i > 3000) fail("forget does not end", 0, 0); step(); }
}
u32 *both_list(u32 *item, move_t hash_move, move_t killer_a, move_t killer_b) {
    static u32 want[260];
    u32 *end = list_moves(item, hash_move, killer_a, killer_b), *last = std::copy(item, end, want);
    std::sort(want, last, std::greater<u32>());
    last[0] = last[1] = 0;
    int sides = castling();
    wait_ready();
    top->start_side = pos.side; top->start_ep_valid = pos.ep != 0; top->start_ep = SQ64(pos.ep); top->list_castle = sides;
    top->list_hash = hash_move; top->list_killer_a = killer_a; top->list_killer_b = killer_b;
    top->list = 1; step(); top->list = 0;
    for (u32 *w = want; ; w += 2) {
        for (int i = 0; !(top->ready && top->pair_ready); i++) { if (i > 3000) fail("list does not end", 0, 0); step(); }
        if ((u32)top->pair != w[0]) fail("list", (int)w[0], (int)(u32)top->pair);
        if ((u32)(top->pair >> 32) != w[1]) fail("list", (int)w[1], (int)(top->pair >> 32));
        top->next = 1; step(); top->next = 0;
        if (!w[0] || !w[1]) break;
    }
    lists++;
    return end;
}
int main(int argc, char **argv) {
    top = new Vchess_unit;
    top->rst = 1; for (int i = 0; i < 4; i++) step(); top->rst = 0; step();
    board_init();
    FILE *f = fopen("build/nn/network.bin", "rb");
    u64 word;
    for (int i = 0; f && fread(&word, 8, 1, f) == 1; i++) {
        const int words = NN_N / 8, r = i / words, out = i - 778 * words;
        if (i % words == 0 && r < 768) load(3, 0, zob_piece[r / 64 % 6][SQ88(r & 63) | (r / 64 >= 6) << 3]);
        if (out < 0) load(0, r * 16 + i % words, word); else if (out < 16 * words) load(1, out / words * 16 + out % words, word); else load(2, out - 16 * words, word);
    }
    plat_hash_bytes = 512 << 10; plat_hash = aligned_alloc(64, plat_hash_bytes);
    tt_init(plat_hash, plat_hash_bytes);
    quiet_hw = false;
    bench(argc > 1 ? atoi(argv[1]) : 3, 0);
    printf("ENGINE_SIM_PASS %llu searches (%llu nodes, %.1f cycles per node), %llu evaluations, %llu probes, %llu child searches, %llu lists of moves equal\n", searches, searched, (double)busy / searched, evals, probes, children, lists);
}
