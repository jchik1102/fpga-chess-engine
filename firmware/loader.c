// Receives a program over the JTAG UART, checks its CRC and starts it.
#include "platform.h"
#define UART ((volatile unsigned long *)PLATFORM_UART_BASE)
#define LIMIT (RAM_BYTES - 0x800u)

static unsigned get(void) {
    unsigned long v;
    while (!((v = UART[1]) >> 8)) ;
    return v & 255;
}
static void put(const char *s) {
    for (; *s; s++) { while (UART[2] & 1) ; UART[0] = (unsigned char)*s; }
}
static unsigned word(void) { unsigned v = 0; for (int i = 0; i < 4; i++) v |= get() << 8 * i; return v; }

void loader(void) {
    for (;;) {
        unsigned long last = 0;
        while (last != 0x4348455353465731UL) {
            unsigned c = get();
            last = last << 8 | c;
            if (c == '\n') put("LOADER\n");
        }
        unsigned size = word(), want = word(), crc = ~0u;
        if (size && size <= LIMIT) {
            for (unsigned i = 0; i < size; i++) {
                unsigned c = get();
                *(volatile unsigned char *)(PLATFORM_RAM_BASE + i) = (unsigned char)c;
                crc ^= c;
                for (int k = 0; k < 8; k++) crc = crc >> 1 ^ (crc & 1 ? 0xedb88320u : 0);
            }
            if (~crc == want) { put("LOADED\n"); return; }
        }
        put("BADLOAD\n");
    }
}
