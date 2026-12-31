// Platform layer for the board: JTAG UART, timer and the hash table in SDRAM.
#include "../engine/engine.h"
#include "platform.h"
#ifdef CHESS_HW
#include "../engine/hw.h"
#include "../engine/nnue.h"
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
SLOW void *plat_resize_hash(u64 bytes) {
    if (bytes > HASH_BYTES) bytes = HASH_BYTES;
    plat_hash_bytes = bytes;
    return plat_hash;
}
SLOW void counters_report(void) {
    static const char *const names[] = {"cycles", "retired"};
    extern u64 __bss_end[], __stack_top[];
    const u64 *used = __bss_end;
    COUNTERS[0] = 0;
    while (used < __stack_top && *used == 0x5a5a5a5a5a5a5a5aull) used++;
    say("stack used "); say_number((s64)((__stack_top - used) * 8)); say(" of "); say_number((s64)((__stack_top - __bss_end) * 8)); say("\n");
    for (int i = 0; i < 2; i++) { say("counter "); say(names[i]); say(" "); say_number((s64)COUNTERS[i + 1]); say("\n"); }
}
SLOW void counters_start(void) {
    COUNTERS[0] = 0;
    for (int i = 0; i < 2; i++) COUNTERS[i + 1] = 0;
    COUNTERS[0] = 1;
}
static void hex(u64 v) { char t[17]; for (int i = 0; i < 16; i++) t[i] = "0123456789abcdef"[v >> (60 - 4 * i) & 15]; t[16] = 0; say(t); }
SLOW void board_trap(u64 cause, u64 pc, u64 address) {
    say("\ninfo string TRAP cause "); hex(cause); say(" pc "); hex(pc); say(" address "); hex(address); say("\n");
}
#if defined(CHESS_HW) && !defined(NETWORK_PRELOADED)
SLOW static void load_network(void) {
    enum { WORDS = NN_N / 8 };
    static const u32 rows[3] = {778, 16, 1}, words[3] = {WORDS, WORDS, 8};
    say("NETWORK\n");
    while (plat_getc(1) != 0xa5) {}
    u32 crc = ~0u, sent = 0;
    for (int p = 0; p < 3; p++)
        for (u32 row = 0; row < rows[p]; row++) for (u32 i = 0; i < words[p]; i++) {
            u64 v = 0;
            for (int k = 0; k < 8; k++) {
                u32 c = (u32)plat_getc(1);
                v |= (u64)c << 8 * k;
                crc ^= c;
                for (int b = 0; b < 8; b++) crc = crc >> 1 ^ (0xedb88320u & (0 - (crc & 1)));
            }
            if (!p && !i && row < 768) {
                u32 kind = row / 64;
                HW[0x40000 / 8] = zob_piece[kind % 6][SQ88(row & 63) | (kind >= 6) << 3];
            }
            HW[(p == 2 ? 0x28000 : p ? 0x20000 + row * 128 : (i < 8 ? 0x10000 : 0x50000) + row * 64) / 8 + (p ? i : i % 8)] = v;
        }
    for (int k = 0; k < 4; k++) sent |= (u32)plat_getc(1) << 8 * k;
    say(sent == ~crc ? "NETWORK_LOADED\n" : "NETWORK_BAD\n");
}
#endif
SLOW void board_main(void) {
    board_init();
#if defined(CHESS_HW) && !defined(NETWORK_PRELOADED)
    load_network();
#endif
    tt_init(plat_hash, plat_hash_bytes);
    say("READY\n");
    uci_loop();
    say("BYE\n");
}
void *memcpy(void *to, const void *from, unsigned long n) { u8 *t = to; const u8 *f = from; while (n--) *t++ = *f++; return to; }
void *memset(void *to, int v, unsigned long n) { u8 *t = to; while (n--) *t++ = (u8)v; return to; }
