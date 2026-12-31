// Compares the chess hardware with the C reference on random positions.
#include <cstdio>
#include <cstdlib>
#include <random>
#include <algorithm>
#include <functional>
#include "Vchess_unit.h"
#include "verilated.h"
extern "C" {
#include "../engine/nnue.h"
void *plat_hash; u64 plat_hash_bytes;
u64 plat_ms(void) { return 0; }
int plat_getc(int) { return -2; }
void plat_write(const char *) {}
void *plat_resize_hash(u64) { return 0; }
}
static Vchess_unit *top;
static unsigned long long cycles;
static void step() { top->clk = 0; top->eval(); top->clk = 1; top->eval(); cycles++; top->clk = 0; top->eval(); }
static void fail(const char *what) { printf("UNIT_FAIL %s at cycle %llu\n", what, cycles); exit(1); }
static void wait_ready() { for (int i = 0; !top->ready; i++) { if (i > 100) fail("not ready"); step(); } }
static void set(int sq, int piece) {
    wait_ready();
    top->set = 1; top->square = sq; top->piece = piece; step(); top->set = 0; step();
}
static void load(int kind, unsigned address, u64 data) {
    top->load_weight = kind == 0; top->load_out = kind == 1; top->load_bias = kind == 2; top->load_key = kind == 3;
    top->load_address = address; top->load_data = data; step();
    top->load_weight = top->load_out = top->load_bias = top->load_key = 0; step();
}
static u64 eight(const s8 *p) { u64 v = 0; for (int i = 0; i < 8; i++) v |= (u64)(u8)p[i] << 8 * i; return v; }
static void load_network() {
    for (int r = 0; r < 768; r++) {
        load(3, 0, zob_piece[r / 64 % 6][SQ88(r & 63) | (r / 64 >= 6) << 3]);
        for (int g = 0; g < NN_N / 8; g++) load(0, r * 16 + g, eight(network.weight[r] + 8 * g));
    }
    for (int r = 0; r < 10; r++) {
        s8 row[NN_N];
        for (int i = 0; i < NN_N; i++) {
            int left = network.bias[i];
            for (int k = 0; k <= r; k++) { int part = left > 127 ? 127 : left < -127 ? -127 : left; row[i] = (s8)part; left -= part; }
        }
        for (int g = 0; g < NN_N / 8; g++) load(0, (768 + r) * 16 + g, eight(row + 8 * g));
    }
    for (int r = 0; r < NN_ROWS; r++) for (int g = 0; g < 2 * NN_N / 8; g++) load(1, (2 * r + g / (NN_N / 8)) * 16 + g % (NN_N / 8), eight(network.out_weight[r] + 8 * g));
    for (int r = 0; r < NN_ROWS; r++) load(2, r, (u32)network.out_bias[r]);
}
static int hw_board[64];
static void sync(bool all) {
    if (all) { wait_ready(); top->clear = 1; step(); top->clear = 0; step(); for (int &p : hw_board) p = 0; }
    for (int s = 0; s < 64; s++) if (hw_board[s] != pos.board[SQ88(s)]) set(s, hw_board[s] = pos.board[SQ88(s)]);
}
static void start(bool eval_only, int alpha, int beta, int depth, int deep = 0) {
    wait_ready();
    top->go = !eval_only; top->eval_only = eval_only;
    top->start_side = pos.side; top->start_ep_valid = pos.ep != 0; top->start_ep = SQ64(pos.ep);
    top->start_alpha = (u16)alpha; top->start_beta = (u16)beta; top->start_depth = depth; top->start_deep = deep;
    step(); top->go = top->eval_only = 0;
    for (long i = 0; !top->search_done; i++) { if (i > 50000000) fail("search does not end"); step(); }
}
static int start_child(move_t m, int alpha, int deep) {
    int f = FLAGS(m);
    wait_ready();
    top->child = 1; top->start_side = pos.side; top->start_alpha = (u16)alpha; top->start_deep = deep;
    top->child_from = m & 63; top->child_to = m >> 6 & 63; top->child_ep = f == F_EP; top->child_promo = (f & F_PROMO) != 0;
    step(); top->child = 0;
    for (long i = 0; !top->search_done; i++) { if (i > 50000000) fail("child search does not end"); step(); }
    return top->child_illegal ? ILLEGAL : (s16)top->score;
}
static unsigned long long lists, listed, list_cycles, list_castles, list_promos, list_eps, list_bad, longest;
static void check_list(std::mt19937 &rng) {
    for (int k = rng() % 40; k; k--) {
        int side = rng() % 2, type = 1 + rng() % 6, square = rng() % 64, value = (int)(rng() % 32769) - 16384;
        set_history(side, type, square, value);
        wait_ready();
        top->history_set = 1; top->history_set_at = side << 9 | type << 6 | square; top->history_set_data = (u16)value; step(); top->history_set = 0;
    }
    move_t all[256], *end = generate(all, GEN_ALL);
    int n = (int)(end - all);
    move_t hash = n && rng() % 2 ? all[rng() % n] : 0, killers[2] = {0, 0};
    for (move_t &k : killers) for (int t = 0; n && t < 5 && !k; t++) { move_t m = all[rng() % n]; if (!IS_NOISY(m) || rng() % 8 == 0) k = m; }
    static u32 want[260];
    u32 *last = list_moves(want, hash, killers[0], killers[1]);
    std::sort(want, last, std::greater<u32>());
    last[0] = last[1] = 0;
    wait_ready();
    top->start_side = pos.side; top->start_ep_valid = pos.ep != 0; top->start_ep = SQ64(pos.ep); top->list_castle = castling();
    top->list_hash = hash; top->list_killer_a = killers[0]; top->list_killer_b = killers[1];
    unsigned long long from = cycles;
    top->list = 1; step(); top->list = 0; top->start_side = !pos.side; top->list_hash = top->list_killer_a = 0;
    for (u32 *item = want; ; item += 2) {
        for (int i = 0; !(top->ready && top->pair_ready); i++) { if (i > 3000) fail("list does not end"); step(); }
        for (int k = rng() % 3 ? 0 : rng() % 20; k; k--) step();
        if ((u32)top->pair != item[0] || (u32)(top->pair >> 32) != item[1]) {
            printf("move %d of %d: model %08x %08x, hardware %08x %08x, hash %04x killers %04x %04x\n", (int)(item - want), (int)(last - want), item[0], item[1],
                   (u32)top->pair, (u32)(top->pair >> 32), hash, killers[0], killers[1]);
            for (int r = 7; r >= 0; r--) { for (int f = 0; f < 8; f++) putchar(".PNBRQK??pnbrqk?"[pos.board[r * 16 + f]]); putchar('\n'); }
            fail("list");
        }
        if (!item[0] || !item[1]) break;
        top->next = 1; step(); top->next = 0;
    }
    if (rng() % 2) { top->next = 1; step(); top->next = 0; }
    lists++; listed += last - want; list_cycles += cycles - from;
    if ((unsigned long long)(last - want) > longest) longest = last - want;
    for (u32 *i = want; i < last; i++) { int f = FLAGS(*i & 0xffff); list_castles += f == F_CASTLE; list_promos += f >= F_PROMO; list_eps += f == F_EP; list_bad += *i >> 16 < 13000 && f == F_CAPTURE; }
}
int main(int argc, char **argv) {
    unsigned seed = argc > 1 ? atoi(argv[1]) : 1;
    long searches = argc > 2 ? atol(argv[2]) : 1000, done = 0;
    bool verbose = argc > 3 && strcmp(argv[3], "endgames");
    std::mt19937 rng(seed);
    top = new Vchess_unit;
    top->rst = 1; for (int i = 0; i < 4; i++) step(); top->rst = 0; step();
    board_init();
    load_network();
    wait_ready(); top->forget = 1; step(); top->forget = 0; step();
    for (int i = 0; !top->ready; i++) { if (i > 3000) fail("forget does not end"); step(); }
    unsigned long long total_nodes = 0, busy = 0, probes = 0, eps = 0, promos = 0, mids = 0, evals = 0, lows = 0, low_nodes = 0, mated = 0, sparse_games = 0, checked = 0, deepest = 0, children = 0, illegals = 0, child_mates = 0, child_ep = 0, child_promo = 0;
    while (done < searches) {
        static const bool only = argc > 3 && !strcmp(argv[3], "endgames");
        bool sparse = only || rng() % 3 == 0, corner = sparse && rng() % 2;
        if (!sparse) set_fen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
        else {
            char fen[100];
            do {
                char on[64] = {0};
                int extra = 1 + rng() % 4, at = 0;
                if (corner) {
                    int file = rng() % 8, near = file < 2 ? 2 : file > 5 ? 5 : file;
                    on[56 + file] = 'k'; on[40 + near] = 'K';
                    extra = 1 + rng() % 2;
                } else on[rng() % 64] = 'K';
                for (int k; !corner; ) if (!on[k = rng() % 64]) { on[k] = 'k'; break; }
                while (extra) { int k = rng() % 64; if (!on[k]) { on[k] = corner ? "QR"[rng() % 2] : "QRPPNBqrppnb"[rng() % (rng() % 2 ? 6 : 12)]; extra--; } }
                for (int r = 7; r >= 0; r--) {
                    for (int f = 0; f < 8; f++) fen[at++] = on[r * 8 + f] ? on[r * 8 + f] : '1';
                    fen[at++] = r ? '/' : ' ';
                }
                snprintf(fen + at, 12, "%c - - 0 1", rng() % 2 ? 'w' : 'b');
            } while (!set_fen(fen));
            sparse_games++;
        }
        sync(done == 0 || rng() % 4 == 0);
        int plies = corner ? 4 : sparse ? 12 : 20 + rng() % 180;
        for (int ply = 0; ply < plies && done < searches; ply++) {
            move_t list[256], *end = generate(list, GEN_ALL), legal[256], special[256];
            struct undo u;
            int n = 0, k = 0;
            for (move_t *m = list; m < end; m++) if (do_move(*m, &u)) {
                undo_move(*m, &u); legal[n++] = *m;
                if ((*m & 0x8000) || FLAGS(*m) == F_EP || FLAGS(*m) == F_DOUBLE || FLAGS(*m) == F_CASTLE) special[k++] = *m;
            }
            if (!n || pos.fifty > 90) break;
            do_move(k && rng() % 3 == 0 ? special[rng() % k] : legal[rng() % n], &u);
            if (rng() % 3 && !pos.ep) continue;
            sync(false);
            start(true, 0, 0, 0);
            if ((s16)top->score != evaluate()) { printf("eval %d, model %d\n", (s16)top->score, evaluate()); fail("evaluation"); }
            evals++;
            int s = rng() % 64;
            wait_ready(); top->probe = 1; top->square = s; step(); top->probe = 0;
            for (int i = 0; !top->probe_done; i++) { if (i > 10) fail("probe does not end"); step(); }
            if (top->probe_white != attacked(SQ88(s), 0) || top->probe_black != attacked(SQ88(s), 1)) fail("probe");
            probes++;
            for (int k = 0; k < 3; k++) check_list(rng);
            int alpha, beta, depth = rng() % 4 ? 12 : rng() % 13, e = evaluate();
            switch (rng() % 4) {
                case 0: alpha = -32001; beta = 32001; break;
                case 1: alpha = e - 100 + (int)(rng() % 400); beta = alpha + 1; break;
                case 2: alpha = e - (int)(rng() % 300); beta = e + 1 + (int)(rng() % 600); break;
                default: alpha = (int)(rng() % 2000) - 1000; beta = alpha + 1 + (int)(rng() % 50);
            }
            nodes = 0;
            int deep = rng() % 8; if (deep > 4 && rng() % 8) deep -= 4;
            if (sparse && rng() % 2) deep = 5 + rng() % 3;
            if (deep) { if (alpha < -31000) alpha = e - 60; beta = alpha + 1; }
            int want = deep ? low_search(alpha, deep, 0) : quiesce(alpha, beta, depth);
            if (deep) { lows++; low_nodes += nodes; mated += want < -31000 || want > 31000; checked += in_check(); }
            unsigned long long t0 = cycles;
            start(false, alpha, beta, depth, deep);
            busy += cycles - t0;
            if (verbose) printf("window %d %d depth %d: model %d in %llu, hardware %d in %u\n", alpha, beta, depth, want, nodes, (s16)top->score, top->nodes);
            if ((s16)top->score != want || top->nodes != nodes) {
                printf("seed %u search %ld window %d %d depth %d deep %d side %d ep %d: model %d in %llu nodes, hardware %d in %u\n", seed, done, alpha, beta, depth, deep,
                       pos.side, pos.ep, want, nodes, (s16)top->score, top->nodes);
                for (int r = 7; r >= 0; r--) { for (int f = 0; f < 8; f++) putchar(".PNBRQK??pnbrqk?"[pos.board[r * 16 + f]]); putchar('\n'); }
                fail("search");
            }
            start(true, 0, 0, 0);
            if ((s16)top->score != evaluate()) fail("state after the search");
            total_nodes += nodes; done++;
            move_t child = 0;
            end = generate(list, GEN_ALL);
            for (int tries = 0; tries < 20 && !child && end > list; tries++) {
                move_t m = list[rng() % (end - list)];
                if (FLAGS(m) != F_CASTLE && !((FLAGS(m) & F_PROMO) && (FLAGS(m) & 3) != 3) && (tries > 14 || rng() % 2 || FLAGS(m) & F_PROMO || FLAGS(m) == F_EP)) child = m;
            }
            if (child) {
                int d = rng() % 8 >> (rng() % 8 ? 1 : 0), a = rng() % 2 ? -e - 100 + (int)(rng() % 200) : (int)(rng() % 2000) - 1000;
                nodes = 0;
                int model = child_search(child, a, d), hard = start_child(child, a, d);
                if (hard != model || top->nodes != nodes) {
                    printf("seed %u move %d%d-%d%d flags %d alpha %d deep %d: model %d in %llu, hardware %d in %u\n", seed, child & 7, child >> 3 & 7, child >> 6 & 7, child >> 9 & 7, FLAGS(child), a, d, model, nodes, hard, top->nodes);
                    fail("child search");
                }
                start(true, 0, 0, 0);
                if ((s16)top->score != evaluate()) fail("state after the child search");
                children++; illegals += model == ILLEGAL; child_mates += model != ILLEGAL && (model < -31000 || model > 31000);
                child_ep += FLAGS(child) == F_EP; child_promo += (FLAGS(child) & F_PROMO) != 0;
            }
            if (nodes > deepest) deepest = nodes;
            eps += pos.ep != 0;
            for (int f = 0; f < 8; f++) if (pos.board[(pos.side ? 0x10 : 0x60) + f] == (PAWN | pos.side << 3)) { promos++; break; }
            mids += pos.count[0] + pos.count[1] > 12;
        }
    }
    printf("UNIT_PASS seed %u: %ld searches equal, %llu nodes (largest %llu), %.1f cycles per node; %llu evaluations, %llu probes; "
           "%llu full-width searches (%llu nodes, %llu mates, %llu from a check); %llu with en passant, %llu with a pawn about to promote, %llu with more than 12 pieces; %llu games from sparse positions; %llu child searches (%llu illegal, %llu mates, %llu en passant, %llu promotions); "
           "%llu lists (%llu moves, longest %llu, %.0f cycles each; %llu castling, %llu promotions, %llu en passant, %llu bad captures)\n",
           seed, done, total_nodes, deepest, (double)busy / total_nodes, evals, probes, lows, low_nodes, mated, checked, eps, promos, mids, sparse_games, children, illegals, child_mates, child_ep, child_promo,
           lists, listed, longest, (double)list_cycles / lists, list_castles, list_promos, list_eps, list_bad);
}
