// Converts rows of the Lichess evaluation database into training records.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../engine/engine.h"

void *plat_hash; u64 plat_hash_bytes;
u64 plat_ms(void) { return 0; }
int plat_getc(int wait) { (void)wait; return -2; }
void plat_write(const char *s) { (void)s; }
void *plat_resize_hash(u64 b) { (void)b; return 0; }

struct record { u64 occupied; u8 piece[16]; s16 cp; u8 side, zero[5]; };

int main(void) {
    static char row[4096], out[1 << 20], fen[128];
    unsigned long long seen = 0, bad = 0, checks = 0, noisy = 0, mates = 0, big = 0, kept = 0;
    int best_depth = -1, cp = 0, is_mate = 0;
    char move[6] = "";
    setvbuf(stdout, out, _IOFBF, sizeof out);
    board_init();
    for (;;) {
        char *more = fgets(row, sizeof row, stdin), *line = 0, *depth = 0, *score = 0;
        if (more) {
            if ((line = strchr(row, '|'))) *line++ = 0;
            if (line && (depth = strchr(line, '|'))) *depth++ = 0;
            if (depth && (score = strchr(depth, '|'))) *score++ = 0;
            if (!score || strlen(row) >= sizeof fen) { bad++; continue; }
            if (!strcmp(row, fen)) {
                if (atoi(depth) > best_depth) goto take;
                continue;
            }
        }
        if (!fen[0]) { if (!more) break; goto next; }
        seen++;
        if (!set_fen(fen)) { bad++; goto next; }
        if (is_mate) { mates++; goto next; }
        if (abs(cp) > 3000) { big++; goto next; }
        if (in_check()) { checks++; goto next; }
        int from = move[0] - 'a' + (move[1] - '1') * 16, to = move[2] - 'a' + (move[3] - '1') * 16;
        if ((from | to) & ~0x77) { bad++; goto next; }
        int own = pos.board[to] && pos.board[to] >> 3 == pos.side;
        if ((pos.board[to] && !own) || move[4] == 'q' || move[4] == 'n' || move[4] == 'r' || move[4] == 'b' ||
            ((pos.board[from] & 7) == PAWN && (from & 7) != (to & 7))) { noisy++; goto next; }
        struct record r;
        memset(&r, 0, sizeof r);
        int k = 0;
        for (int s = 0; s < 64; s++) {
            int p = pos.board[SQ88(s)];
            if (!p) continue;
            r.occupied |= 1ull << s;
            r.piece[k >> 1] |= (u8)(((p & 7) - 1) | (p & 8)) << (k & 1 ? 4 : 0);
            k++;
        }
        r.cp = (s16)(pos.side ? -cp : cp);
        r.side = pos.side;
        fwrite(&r, sizeof r, 1, stdout);
        kept++;
next:
        if (!more) break;
        strcpy(fen, row);
take:
        best_depth = atoi(depth);
        is_mate = *score < '-';
        cp = is_mate ? 0 : atoi(score);
        snprintf(move, sizeof move, "%.5s", line);
    }
    fprintf(stderr, "positions %llu, kept %llu, noisy %llu, in check %llu, mates %llu, over 30 pawns %llu, unusable %llu\n", seen, kept, noisy, checks, mates, big, bad);
}
