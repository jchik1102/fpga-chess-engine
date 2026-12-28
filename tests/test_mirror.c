// Checks that the network's running sums and mirrored views stay correct.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../engine/nnue.h"

void *plat_hash; u64 plat_hash_bytes;
u64 plat_ms(void) { return 0; }
int plat_getc(int wait) { (void)wait; return -2; }
void plat_write(const char *s) { (void)s; }
void *plat_resize_hash(u64 bytes) { (void)bytes; return 0; }

static int rebuilt_equal(void) {
    s16 was[2][NN_N];
    memcpy(was, accumulator, sizeof was);
    nnue_reset();
    for (int s = 0; s < 128; s++) if (!(s & 0x88) && pos.board[s]) nnue_add(pos.board[s], s);
    return !memcmp(was, accumulator, sizeof was);
}
static int score_of(int flip) {
    nnue_reset();
    for (int s = 0; s < 128; s++) if (!(s & 0x88) && pos.board[s]) nnue_add(pos.board[s], s ^ flip);
    return nnue_evaluate();
}
int main(void) {
    int positions = 0, bad = 0, images = 0;
    srand(1);
    board_init();
    for (int game = 0; game < 2000; game++) {
        set_fen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
        for (int ply = 0; ply < 120; ply++) {
            move_t list[256];
            struct undo u;
            int n = (int)(generate(list, GEN_ALL) - list), made = 0;
            for (int t = 0; t < 20 && n && !made; t++) {
                move_t m = list[rand() % n];
                if (!do_move(m, &u)) continue;
                undo_move(m, &u);
                bad += !rebuilt_equal();
                made = do_move(m, &u);
            }
            if (!made) break;
            positions++;
            bad += !rebuilt_equal();
            if (network.mirror) {
                int straight = score_of(0), image = score_of(7);
                images++;
                bad += straight != image;
                score_of(0);
            }
        }
    }
    printf("%s: %d positions, %d mirror images, %d wrong\n", bad ? "MIRROR_FAIL" : "MIRROR_PASS", positions, images, bad);
    return bad != 0;
}
