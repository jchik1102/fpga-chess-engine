// Platform layer for the board: JTAG UART, timer and the hash table in SDRAM.
#include "../engine/engine.h"
#include "platform.h"
#ifdef CHESS_HW
#include "../engine/hw.h"
#endif
#define UART ((volatile unsigned long *)PLATFORM_UART_BASE)
#define TIMER ((volatile unsigned long *)PLATFORM_TIMER_BASE)
#define COUNTERS ((volatile unsigned long *)PLATFORM_COUNTERS_BASE)
#define HASH_BYTES (32u << 20)

void *plat_hash = (void *)(PLATFORM_SDRAM_BASE + HASH_BYTES);
u64 plat_hash_bytes = 1 << 16;

u64 plat_ms(void) { return TIMER[2] / 50000; }
int plat_getc(int wait) {
    unsigned long v;
    do v = UART[1]; while (wait && !(v >> 8));
    return v >> 8 ? (int)(v & 255) : -1;
}
void plat_write(const char *s) {
    for (; *s; s++) {
        unsigned long t0 = TIMER[2];
        while (UART[2] & 1) if (TIMER[2] - t0 > 50000000) return;
        UART[0] = (unsigned char)*s;
    }
}
void *plat_resize_hash(u64 bytes) {
    if (bytes > HASH_BYTES) bytes = HASH_BYTES;
    plat_hash_bytes = bytes;
    return plat_hash;
}
void counters_report(void) {
    static const char *const names[] = {"cycles", "retired", "mem_wait", "arith_wait", "fetch_wait", "load_use", "redirect",
        "i_access", "i_miss", "i_uncached", "d_access", "d_miss", "d_uncached", "d_write", "branch", "mispredict"};
    COUNTERS[0] = 0;
    for (int i = 0; i < 16; i++) { say("counter "); say(names[i]); say(" "); say_number((s64)COUNTERS[i + 1]); say("\n"); }
}
void counters_start(void) {
    COUNTERS[0] = 0;
    for (int i = 0; i < 16; i++) COUNTERS[i + 1] = 0;
    COUNTERS[0] = 1;
}
static void hex(u64 v) { char t[17]; for (int i = 0; i < 16; i++) t[i] = "0123456789abcdef"[v >> (60 - 4 * i) & 15]; t[16] = 0; say(t); }
void board_trap(u64 cause, u64 pc, u64 address) {
    say("\ninfo string TRAP cause "); hex(cause); say(" pc "); hex(pc); say(" address "); hex(address); say("\n");
}
#if defined(CHESS_HW) && !defined(NETWORK_PRELOADED)
static void load_network(void) {
    static const struct { u32 at, words; } part[3] = {{0x10000 / 8, 778 * 8}, {0x20000 / 8, 8 * 16}, {0x28000 / 8, 8}};
    say("NETWORK\n");
    while (plat_getc(1) != 0xa5) {}
    u32 crc = ~0u, sent = 0;
    for (int p = 0; p < 3; p++)
        for (u32 i = 0; i < part[p].words; i++) {
            u64 v = 0;
            for (int k = 0; k < 8; k++) {
                u32 c = (u32)plat_getc(1);
                v |= (u64)c << 8 * k;
                crc ^= c;
                for (int b = 0; b < 8; b++) crc = crc >> 1 ^ (0xedb88320u & (0 - (crc & 1)));
            }
            HW[part[p].at + i] = v;
        }
    for (int k = 0; k < 4; k++) sent |= (u32)plat_getc(1) << 8 * k;
    say(sent == ~crc ? "NETWORK_LOADED\n" : "NETWORK_BAD\n");
}
#endif
void board_main(void) {
#if defined(CHESS_HW) && !defined(NETWORK_PRELOADED)
    load_network();
#endif
    board_init();
    tt_init(plat_hash, plat_hash_bytes);
    say("READY\n");
    uci_loop();
    say("BYE\n");
}
void *memcpy(void *to, const void *from, unsigned long n) { u8 *t = to; const u8 *f = from; while (n--) *t++ = *f++; return to; }
void *memset(void *to, int v, unsigned long n) { u8 *t = to; while (n--) *t++ = (u8)v; return to; }
