// Platform layer for the PC: console input and output, memory and the clock.
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "engine.h"

void *plat_hash; u64 plat_hash_bytes;
u64 plat_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (u64)t.tv_sec * 1000 + (u64)t.tv_nsec / 1000000;
}
static int no_input;
int plat_getc(int wait) {
    if (no_input) return -1;
    static unsigned char buffer[4096];
    static int at, n;
    if (at == n) {
        struct pollfd p = {0, POLLIN, 0};
        if (!wait && poll(&p, 1, 0) <= 0) return -1;
        n = (int)read(0, buffer, sizeof buffer); at = 0;
        if (n <= 0) { n = 0; return -2; }
    }
    return buffer[at++];
}
void plat_write(const char *s) { fputs(s, stdout); if (strchr(s, '\n')) fflush(stdout); }
void *plat_resize_hash(u64 bytes) {
    void *p = aligned_alloc(64, bytes);
    if (!p) return 0;
    free(plat_hash);
    plat_hash = p; plat_hash_bytes = bytes;
    return p;
}
#ifndef NO_MAIN
int main(int argc, char **argv) {
    board_init();
    if (!plat_resize_hash(16 << 20)) return 1;
    tt_init(plat_hash, plat_hash_bytes);
    if (argc > 1 && !strcmp(argv[1], "bench")) { no_input = 1; bench(argc > 2 ? atoi(argv[2]) : 7, 0); return 0; }
    uci_loop();
    return 0;
}
#endif
