// Types and functions shared by the PC build and the board build of the engine.
#ifndef ENGINE_H
#define ENGINE_H
typedef unsigned char u8; typedef signed char s8;
typedef unsigned short u16; typedef signed short s16;
typedef unsigned int u32; typedef signed int s32;
typedef unsigned long long u64; typedef signed long long s64;

#define SQ64(s) (((s) + ((s) & 7)) >> 1)
#define SQ88(s) ((s) + ((s) & 56))
enum { PAWN = 1, KNIGHT, BISHOP, ROOK, QUEEN, KING };
enum { WHITE = 0, BLACK = 1 };

typedef u16 move_t;
enum { F_QUIET = 0, F_DOUBLE = 1, F_CASTLE = 2, F_CAPTURE = 4, F_EP = 5, F_PROMO = 8 };
#define MOVE(f, t, k) ((move_t)(SQ64(f) | SQ64(t) << 6 | (k) << 12))
#define FROM(m) SQ88((m) & 63)
#define TO(m) SQ88((m) >> 6 & 63)
#define FLAGS(m) ((m) >> 12)
#define IS_NOISY(m) (((m) & 0x4000) || ((m) & 0xb000) == 0xb000)

#define MAX_PLY 48
#define MOVE_STACK 1744
#define INFINITE_SCORE 32001
#define MATE 32000
#define MATE_BOUND (MATE - 256)
// When one side is this far ahead, a position is not left just because the evaluation looks good enough: that hid short mates.
#ifndef WON
#define WON 1000
#endif

// On the board, code that does not run during a search and large buffers are kept in SDRAM. SDRAM buffers are not cleared at the start.
#ifdef BOARD
#define SLOW __attribute__((cold, noinline, section(".slow")))
#define IN_SDRAM __attribute__((section(".cold")))
#else
#define SLOW __attribute__((cold))
#define IN_SDRAM
#endif
// The scores of the hand-written evaluation, which the chess hardware does not use.
#ifdef CHESS_HW
#define PSQ(...)
#else
#define PSQ(...) __VA_ARGS__
#endif

struct undo { u64 key; PSQ(s32 psq; u16 phase;) u8 castle, ep, fifty, captured, slot; };
struct position {
    u8 board[128];
    u8 slot[128];
    u8 list[2][16];
    u8 count[2];
    u8 side, castle, ep, fifty;
    PSQ(u16 phase; s32 psq;)
    u64 key;
};
extern struct position pos;

void board_init(void);
int set_fen(const char *fen);
int attacked(int square, int by);
int in_check(void);
int do_move(move_t m, struct undo *u);
void undo_move(move_t m, const struct undo *u);
void do_null(struct undo *u);
void undo_null(const struct undo *u);
enum { GEN_NOISY = 1, GEN_QUIET = 2, GEN_ALL = 3 };
move_t *generate(move_t *out, int kinds);
u64 key_after(move_t m);
extern u64 zob_piece[6][128], zob_castle[16], zob_ep[8], zob_side;
extern u8 castle_mask[128];
static inline u64 key_after_plain(int from, int to) {
    int p = pos.board[from], taken = pos.board[to];
    const u64 *own = zob_piece[(p & 7) - 1] + (p & 8);
    u64 key = pos.key ^ zob_side ^ own[from] ^ own[to];
    if (taken) key ^= zob_piece[(taken & 7) - 1][to + (taken & 8)];
    if (__builtin_expect(pos.ep, 0)) key ^= zob_ep[pos.ep & 7];
    if (pos.castle) key ^= zob_castle[pos.castle] ^ zob_castle[pos.castle & castle_mask[from] & castle_mask[to]];
    return key;
}
void drop_ep(void);
u64 key_of_pieces(void);
int repeats(u64 key, int fifty);
int is_draw(void);
void history_reset(void);
int castling(void);
u64 compute_key(void);
u64 perft(int depth);
int evaluate(void);
int pawn_defends(int square, int by);

extern const s16 piece_value[7];
extern u64 nodes;
int quiesce(int alpha, int beta, int depth);
extern s16 history[2][8][64];
void set_history(int side, int type, int square, int value);
u32 *list_moves(u32 *item, move_t hash_move, move_t killer_a, move_t killer_b);
#define QUIESCE_DEPTH 12
int low_search(int alpha, int depth, int ply);
void low_forget(void);
#define ILLEGAL 32767
int child_search(move_t m, int alpha, int depth);

struct limits { s64 time[2], inc[2]; int moves_to_go, depth; s64 movetime; u64 nodes; int infinite; };
extern int move_overhead;
extern volatile int stop_search;
void tt_init(void *memory, u64 bytes);
void tt_clear(void);
void new_game(void);
move_t think(const struct limits *l, int quiet);
extern int root_score, root_depth;

void uci_loop(void);
int uci_poll(void);
u64 bench(int depth, int quiet);
void put_move(move_t m, char *out);
void say(const char *s);
void say_number(s64 v);

u64 plat_ms(void);
int plat_getc(int wait);
void plat_write(const char *s);
extern void *plat_hash; extern u64 plat_hash_bytes;
void *plat_resize_hash(u64 bytes);
#endif
