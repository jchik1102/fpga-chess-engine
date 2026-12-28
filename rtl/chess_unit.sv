// The chess hardware: board, evaluation network and a search of the last plies.
`ifndef ZOBRIST_FILE
`define ZOBRIST_FILE "zobrist.hex"
`endif
`ifndef TAG_MASK
`define TAG_MASK 16'hffff
`endif
module chess_unit #(
  parameter int N = 64,
  parameter int BIAS_ROWS = 10,
  parameter int DEPTH_BITS = 4,
  parameter int PLY_BITS = 5
) (
  input logic clk, rst,
  output logic ready,
  input logic set, clear, go, child, eval_only, probe, forget, list,
  input chess_pkg::square_t square,
  input chess_pkg::piece_t piece,
  input logic start_side, start_ep_valid,
  input chess_pkg::square_t start_ep,
  input chess_pkg::score_t start_alpha, start_beta,
  input logic [DEPTH_BITS-1:0] start_depth,
  input logic [2:0] start_deep,
  input chess_pkg::square_t child_from, child_to,
  input logic child_promo, child_ep,
  output logic search_done,
  output logic child_illegal,
  output chess_pkg::score_t score,
  output logic [31:0] nodes,
  output logic probe_done, probe_white, probe_black,
  input logic [1:0] list_castle,
  input logic [15:0] list_hash, list_killer_a, list_killer_b,
  input logic history_set,
  input logic [9:0] history_set_at,
  input logic [15:0] history_set_data,
  output logic pair_ready,
  output logic [63:0] pair,
  input logic next,
  input logic load_weight, load_out, load_bias,
  input logic [15:0] load_address,
  input logic [63:0] load_data
);
  import chess_pkg::*;

  logic [3:0] board [0:63];
  logic [63:0] is_pawn, is_knight, is_bishop, is_rook, is_queen, is_king, empty, black;
  logic clear_board;
  logic wr_a, wr_b;
  square_t sq_a, sq_b;
  piece_t pc_a, pc_b;
  square_t king_at [0:1];
  logic [5:0] pieces;
  genvar i;
  generate for (i = 0; i < 64; i = i + 1) begin : cell_of
    assign empty[i] = board[i] == 0;
    assign black[i] = board[i][3];
    assign is_pawn[i] = board[i][2:0] == PAWN;
    assign is_knight[i] = board[i][2:0] == KNIGHT;
    assign is_bishop[i] = board[i][2:0] == BISHOP;
    assign is_rook[i] = board[i][2:0] == ROOK;
    assign is_queen[i] = board[i][2:0] == QUEEN;
    assign is_king[i] = board[i][2:0] == KING;
    always_ff @(posedge clk) begin
      if (rst || clear_board) board[i] <= 0;
      else if (wr_b && sq_b == 6'(i)) board[i] <= pc_b;
      else if (wr_a && sq_a == 6'(i)) board[i] <= pc_a;
    end
  end endgenerate
  always_ff @(posedge clk) begin
    if (wr_a && pc_a[2:0] == KING) king_at[pc_a[3]] <= sq_a;
    if (wr_b && pc_b[2:0] == KING) king_at[pc_b[3]] <= sq_b;
  end

  logic [2:0] kind;
  square_t target;
  logic by, guard_now, guard;
  logic [63:0] attackers_now, attackers, reach_now, reach, strike_now, strike, passant;
  logic [63:0] gone;
  attack_probe rays(.is_pawn(is_pawn & ~gone), .is_knight(is_knight & ~gone), .is_diagonal((is_bishop | is_queen) & ~gone), .is_straight((is_rook | is_queen) & ~gone),
    .is_king(is_king & ~gone), .empty(empty | gone), .black(black), .target(target), .by(by), .kind(kind), .reach(reach_now), .passant(passant), .strike(strike_now), .attackers(attackers_now), .pawn_guard(guard_now));
  always_ff @(posedge clk) begin attackers <= attackers_now; reach <= reach_now; strike <= strike_now; guard <= guard_now; end

  logic nn_clear, op_valid, op_remove, op_bias, nn_eval, nn_done, nn_idle;
  piece_t op_piece;
  square_t op_square;
  score_t nn_score;
  logic side;
  logic [2:0] nn_row;
  assign nn_row = 3'((pieces - 6'd1) >> 2);
  nnue #(.N(N)) network(.clk(clk), .rst(rst), .clear(nn_clear), .op_valid(op_valid), .op_remove(op_remove), .op_bias(op_bias),
    .op_piece(op_piece), .op_square(op_square), .eval(nn_eval), .side(side), .row(nn_row), .idle(nn_idle), .done(nn_done), .score(nn_score),
    .load_weight(load_weight), .load_out(load_out), .load_bias(load_bias), .load_address(load_address), .load_data(load_data));

  typedef enum logic [5:0] {
    S_IDLE, S_SET1, S_SET2, S_CLEAR, S_WIPE, S_PROBE1, S_PROBE2, S_PROBE3,
    S_ENTER, S_KING1, S_KING2, S_STAND, S_JUDGE, S_PROMO, S_VICTIM, S_LOOK, S_LOOK2, S_ATTACKER, S_PIECE, S_REACH, S_QUIET, S_FINISH, S_STORE,
    S_NULL, S_NULLED, S_SCAN, S_TOP, S_TRY1, S_TRY2, S_TRY3, S_TRY5, S_FORGET, S_MAKE1, S_MAKE2, S_MAKE3, S_LEGAL,
    S_RETURN, S_POP, S_UNMAKE1, S_UNMAKE2, S_UNMAKE3, S_COMPARE, S_LIST_PROMO, S_LIST_CASTLE,
    S_SWAP1, S_SWAP2, S_SWAP3, S_SWAPPED
  } state_t;
  state_t state;
  score_t alpha, beta, best, stand, value;
  logic [DEPTH_BITS-1:0] left;
  logic [PLY_BITS-1:0] ply;
  logic low;
  logic [3:0] deep;
  logic check, futile, quiet;
  logic [2:0] tried;
  logic [11:0] first;
  typedef enum logic [1:0] {SCAN, FIRST, KILLER, TOP} stage_t;
  stage_t stage;
  logic after_null;
  logic late, again;
  logic good_enough, winning;
  logic [11:0] good_move, killer;
  logic [26:0] pieces_key, node_key;
  logic sifting;
  logic [0:3][11:0] tops;
  logic [2:0] top_at;
  logic [2:0] victim;
  square_t aim, from, to;
  logic aim_valid, from_valid;
  logic [4:0] promo;
  piece_t taken, mover;
  logic is_promo, is_ep, illegal;
  logic ep_valid;
  square_t ep;
  wire us = side;
  wire [63:0] ours = us ? black : ~black & ~empty;
  wire [63:0] theirs = us ? ~black & ~empty : black;
  logic listing;
  logic [1:0] castles;
  assign passant = listing && ep_valid ? 64'd1 << ep : 64'd0;
  square_t ep_victim;
  piece_t after;
  assign ep_victim = us ? to + 6'd8 : to - 6'd8;
  assign after = is_promo ? {us, QUEEN} : mover;

  function automatic score_t value_of(input logic [2:0] t);
    case (t)
      KNIGHT: return 16'sd320;
      BISHOP: return 16'sd330;
      ROOK: return 16'sd500;
      QUEEN: return 16'sd950;
      default: return 16'sd100;
    endcase
  endfunction
  function automatic logic [2:0] worth(input logic [2:0] t);
    case (t)
      PAWN: return 3'd1;
      KNIGHT, BISHOP: return 3'd2;
      ROOK: return 3'd3;
      QUEEN: return 3'd4;
      default: return 3'd5;
    endcase
  endfunction
  function automatic logic [63:0] above(input square_t s);
    return ~64'd1 << s;
  endfunction
  logic signed [14:0] balance, balance_next;
  logic [2:0] swap_kind, swap_least;
  logic swap_king;
  function automatic logic signed [14:0] price(input logic [2:0] t);
    case (t)
      PAWN: return 15'sd100;
      KNIGHT, BISHOP: return 15'sd300;
      ROOK: return 15'sd500;
      QUEEN: return 15'sd900;
      default: return 15'sd10000;
    endcase
  endfunction
  always_comb begin
    swap_least = |(attackers & is_pawn) ? PAWN : |(attackers & is_knight) ? KNIGHT : |(attackers & is_bishop) ? BISHOP
               : |(attackers & is_rook) ? ROOK : |(attackers & is_queen) ? QUEEN : KING;
    balance_next = by == us ? balance - price(swap_least) : balance + price(swap_least);
  end
  wire swap_now = !low && victim != 0 && worth(kind) > worth(victim);
  wire swap_over = swap_king || attackers == 0 || (by == us ? balance_next >= 0 : balance_next < 0);
  wire swap_loses = swap_king ? (attackers != 0) == (by != us) : attackers == 0 ? by == us : by != us;
  wire hopeless = 18'(stand) + 18'(value_of(victim)) + 18'sd200 <= 18'(alpha);

  logic [7:0] seventh, eighth_theirs, eighth_empty;
  assign seventh = us ? is_pawn[15:8] & black[15:8] : is_pawn[55:48] & ~black[55:48];
  assign eighth_theirs = us ? theirs[7:0] : theirs[63:56];
  assign eighth_empty = us ? empty[7:0] : empty[63:56];
  logic [23:0] promo_moves;
  logic promo_any;
  logic [4:0] promo_next;
  always_comb begin
    for (int f = 0; f < 8; f++) begin
      promo_moves[3*f] = seventh[f] && f > 0 && eighth_theirs[(f + 7) % 8];
      promo_moves[3*f+1] = seventh[f] && eighth_empty[f];
      promo_moves[3*f+2] = seventh[f] && f < 7 && eighth_theirs[(f + 1) % 8];
    end
    promo_any = 0; promo_next = 0;
    for (int k = 23; k >= 0; k--) if (promo_moves[k] && 5'(k) >= promo) begin promo_any = 1; promo_next = 5'(k); end
  end
  logic [2:0] promo_file, promo_to;
  logic [1:0] promo_dir;
  always_comb begin
    promo_file = 0; promo_dir = 0;
    for (int f = 0; f < 8; f++) for (int d = 0; d < 3; d++) if (promo_next == 5'(3 * f + d)) begin promo_file = 3'(f); promo_dir = 2'(d); end
    promo_to = promo_file + 3'(promo_dir) - 3'd1;
  end

  logic [63:0] type_now, scan;
  logic scan_any;
  square_t scan_at;
  always_comb begin
    case (state == S_VICTIM ? victim : state == S_SWAP3 ? swap_kind : kind)
      PAWN: type_now = is_pawn;
      KNIGHT: type_now = is_knight;
      BISHOP: type_now = is_bishop;
      ROOK: type_now = is_rook;
      QUEEN: type_now = is_queen;
      KING: type_now = is_king;
      default: type_now = 0;
    endcase
    if (state == S_PIECE) scan = ours & type_now & (aim_valid ? above(aim) : ~64'd0);
    else if (state == S_QUIET) scan = (reach | (listing ? strike : 64'd0)) & (from_valid ? above(to) : ~64'd0);
    else if (state == S_VICTIM) scan = theirs & type_now & (aim_valid ? above(aim) : ~64'd0);
    else if (state == S_SWAP3) scan = attackers & type_now;
    else scan = attackers & type_now & (from_valid ? above(from) : ~64'd0);
  end
  lowest_bit finder(.bits(scan), .any(scan_any), .index(scan_at));
  logic [6:1] kinds;
  logic [2:0] next_kind;
  logic kind_any;
  wire on_last_rank = aim[5:3] == (us ? 3'd0 : 3'd7);
  always_comb begin
    kinds[PAWN] = |(attackers & is_pawn) && !on_last_rank;
    kinds[KNIGHT] = |(attackers & is_knight);
    kinds[BISHOP] = |(attackers & is_bishop);
    kinds[ROOK] = |(attackers & is_rook);
    kinds[QUEEN] = |(attackers & is_queen);
    kinds[KING] = |(attackers & is_king);
    if (victim == 0) kinds[KING:KNIGHT] = 0;
    else if (guard && low && !check) for (int k = 2; k <= 6; k++) if (worth(3'(k)) > worth(victim)) kinds[k] = 0;
    kind_any = 0; next_kind = 0;
    for (int k = 6; k >= 1; k--) if (kinds[k] && 3'(k) >= kind) begin kind_any = 1; next_kind = 3'(k); end
  end

  typedef struct packed {
    score_t alpha, beta, best, stand;
    logic [2:0] victim;
    square_t aim, from, to;
    logic [2:0] kind;
    logic [4:0] promo;
    piece_t taken, mover;
    logic is_promo, is_ep, low, check, futile, quiet;
    logic [3:0] deep;
    logic [2:0] tried;
    logic [11:0] first;
    stage_t stage;
    logic is_null, late, again;
    logic [26:0] node_key;
    logic [0:3][11:0] tops;
    logic [2:0] top_at;
  } frame_t;
  (* ramstyle = "M9K" *) frame_t stack [0:(1 << PLY_BITS) - 1];
  wire illegal_now = |attackers;
  frame_t frame, saved;
  logic push;
  wire null_now = !check && deep >= 4'd2 && ply != 0 && !after_null && winning && (ours & (is_knight | is_bishop | is_rook | is_queen)) != 0;
  wire late_now = quiet && !again && !check && deep >= 4'd2 && tried == 3'd4;
  wire [2:0] tried_now = tried + 3'(!again && tried != 3'd4);
  assign frame = {alpha, beta, best, stand, victim, aim, from, to, kind, promo, taken, mover, is_promo, is_ep, low, check, futile, quiet, deep,
                  state == S_NULL ? tried : tried_now, first, stage, state == S_NULL, late_now, again, node_key, tops, top_at};
  assign push = (state == S_LEGAL && !illegal_now) || (state == S_NULL && null_now);
  always_ff @(posedge clk) begin
    if (push) stack[ply] <= frame;
    saved <= stack[ply - 1'b1];
  end

  assign ready = state == S_IDLE;
  assign score = value;
  logic [3:0] bias_row;
  logic only_eval, single;
  piece_t old_piece;

  localparam logic [26:0] SIDE_KEY = 27'h596f0cc;
  (* ramstyle = "M9K" *) logic [26:0] key_of [0:767];
  initial $readmemh(`ZOBRIST_FILE, key_of);
  logic [26:0] key_q;
  logic [9:0] key_at;
  logic key_1, key_2;
  wire unmaking = state == S_UNMAKE1 || state == S_UNMAKE2 || state == S_UNMAKE3;
  wire [2:0] op_kind = op_piece[2:0] - 3'd1;
  always_ff @(posedge clk) begin
    key_at <= {4'(op_kind) + (op_piece[3] ? 4'd6 : 4'd0), op_square};
    key_1 <= op_valid && !op_bias && !unmaking && !rst;
    key_q <= key_of[key_at]; key_2 <= key_1 && !rst;
    if (state == S_WIPE) pieces_key <= 0;
    else if (state == S_UNMAKE3) pieces_key <= node_key;
    else if (key_2) pieces_key <= pieces_key ^ key_q;
  end

  typedef struct packed { logic [15:0] tag; score_t score; logic [3:0] deep; logic lower; logic [11:0] move; } entry_t;
  (* ramstyle = "M9K, no_rw_check" *) entry_t entries [0:2047];
  (* ramstyle = "M9K, no_rw_check" *) logic [11:0] killers [0:(1 << PLY_BITS) - 1];
  entry_t found;
  logic [10:0] sweep;
  wire [26:0] key_now = pieces_key ^ (side ? SIDE_KEY : 27'd0);
  wire [26:0] key_then = node_key ^ (side ? SIDE_KEY : 27'd0);
  wire storable = value > -16'sd31744 && value < 16'sd31744;
  wire store = state == S_STORE && ply != 0 && storable;
  wire cut_now = state == S_COMPARE && !(single && ply == 0) && !illegal && !late && -value > best && -value > alpha && -value >= beta;
  always_ff @(posedge clk) begin
    if (store || state == S_FORGET) entries[state == S_FORGET ? sweep : key_then[10:0]] <= state == S_FORGET ? '0 : {key_then[26:11] & `TAG_MASK, value, deep, good_enough, good_move};
    found <= entries[key_now[10:0]];
    if (state == S_FORGET || (cut_now && low && taken == 0 && !is_promo)) killers[state == S_FORGET ? sweep[PLY_BITS-1:0] : ply] <= state == S_FORGET ? 12'd0 : {to, from};
    killer <= killers[ply];
  end
  (* ramstyle = "M9K, no_rw_check" *) logic signed [8:0] history [0:1023];
  logic signed [8:0] history_q, history_was, history_new;
  logic [9:0] history_at;
  logic history_write, history_up;
  logic [1:0] history_deep;
  wire judged = state == S_COMPARE && low && !illegal && taken == 0 && !is_promo && !(single && ply == 0) && !(late && -value >= beta);
  always_comb begin
    logic [8:0] room;
    room = history_up ? 9'(10'sd255 - 10'(history_was)) : 9'(10'(history_was) + 10'sd256);
    case (history_deep)
      2'd1: room = history_up ? room >> 3 : room >> 5;
      2'd2: room = history_up ? room >> 2 : room >> 4;
      default: room = history_up ? room >> 1 : room >> 3;
    endcase
    history_new = history_up ? history_was + room : history_was - room;
  end
  always_ff @(posedge clk) begin
    history_q <= history[{us, sifting ? kind : mover[2:0], to}];
    history_write <= judged && !rst;
    history_was <= history_q; history_up <= -value >= beta; history_deep <= deep > 4'd3 ? 2'd3 : deep[1:0]; history_at <= {us, mover[2:0], to};
    if (history_write || state == S_FORGET) history[state == S_FORGET ? sweep[9:0] : history_at] <= state == S_FORGET ? 9'sd0 : history_new;
  end
  logic sift_1, sift_2;
  logic [11:0] sift_move;
  logic [0:3] top_valid;
  logic signed [8:0] top_history [0:3];
  logic [0:3] behind;
  always_comb for (int k = 0; k < 4; k++) behind[k] = !top_valid[k] || history_q > top_history[k];
  always_ff @(posedge clk) begin
    sift_1 <= state == S_QUIET && sifting && scan_any && !rst;
    sift_2 <= sift_1 && {to, from} != first && {to, from} != killer && !rst;
    sift_move <= {to, from};
    if (state == S_SCAN) top_valid <= 0;
    else if (sift_2) for (int k = 0; k < 4; k++) if (behind[k]) begin
      top_valid[k] <= k == 0 || !behind[(k + 3) % 4] || top_valid[(k + 3) % 4];
      top_history[k] <= k == 0 || !behind[(k + 3) % 4] ? history_q : top_history[(k + 3) % 4];
    end
  end

  logic list_move, list_last, list_promo, list_castling;
  logic [1:0] list_kind, promo_kind;
  wire [63:0] their_pawns = is_pawn & theirs;
  wire [63:0] pawn_attacks = us ? ((their_pawns << 9) & 64'hfefefefefefefefe) | ((their_pawns << 7) & 64'h7f7f7f7f7f7f7f7f)
                                : ((their_pawns >> 7) & 64'hfefefefefefefefe) | ((their_pawns >> 9) & 64'h7f7f7f7f7f7f7f7f);
  move_list sorter(.clk(clk), .rst(rst), .start(state == S_IDLE && list), .start_hash(list_hash), .start_killer_a(list_killer_a), .start_killer_b(list_killer_b),
    .move(list_move), .from(from), .to(to), .mover(mover), .taken(board[to]), .promo(list_promo), .castle(list_castling), .promo_kind(list_kind),
    .guarded(pawn_attacks[to]), .last(list_last), .history_write(history_set), .history_at(history_set_at), .history_data(history_set_data),
    .pair_ready(pair_ready), .pair(pair), .next(next));
  always_ff @(posedge clk) begin
    list_move <= !rst && listing && ((state == S_QUIET && scan_any) || (state == S_LIST_PROMO && promo_any) || (state == S_LIST_CASTLE && castles != 0));
    list_last <= !rst && state == S_LIST_CASTLE && castles == 0;
    list_promo <= state == S_LIST_PROMO; list_castling <= state == S_LIST_CASTLE; list_kind <= promo_kind;
  end

  wire [3:0] deep_now = deep + 4'(|attackers && ply != 0 && ply < 6);
  wire hit = ply != 0 && found.deep != 0 && found.tag == (key_then[26:11] & `TAG_MASK);
  wire known = hit && deep_now != 0 && found.deep >= deep_now && (found.lower ? found.score >= beta : found.score <= alpha);

  wire candidate_ok = mover != 0 && mover[3] == us && !(mover[2:0] == PAWN && (to[5:3] == 3'd0 || to[5:3] == 3'd7))
    && (taken != 0 ? taken[3] != us && attackers[from] && stage == FIRST && !(guard && !check && worth(mover[2:0]) > worth(taken[2:0]))
                   : reach[to] && !futile);
  logic in_tops;
  always_comb begin in_tops = 0; for (int k = 0; k < 4; k++) if ({to, from} == tops[k]) in_tops = 1; end
  wire twice = stage == SCAN && low && !is_promo && !again && ({to, from} == first || (quiet && ({to, from} == killer || in_tops))) && !(single && ply == 0);

  always_comb begin
    wr_a = 0; wr_b = 0; sq_a = from; sq_b = to; pc_a = 0; pc_b = 0;
    op_valid = 0; op_remove = 0; op_bias = 0; op_piece = mover; op_square = from;
    nn_clear = 0; nn_eval = 0; clear_board = 0;
    case (state)
      S_WIPE: begin nn_clear = 1; clear_board = 1; end
      S_CLEAR: begin op_valid = 1; op_bias = 1; op_square = {2'b0, bias_row}; end
      S_SET1: begin
        op_valid = old_piece != 0; op_remove = 1; op_piece = old_piece; op_square = to;
        wr_b = 1; pc_b = mover;
      end
      S_SET2: begin op_valid = mover != 0; op_piece = mover; op_square = to; end
      S_MAKE1: begin
        wr_a = !twice; wr_b = !twice; pc_b = after;
        op_valid = !twice; op_remove = 1; op_piece = mover; op_square = from;
      end
      S_MAKE2: begin
        wr_a = is_ep; sq_a = ep_victim;
        op_valid = 1; op_piece = after; op_square = to;
      end
      S_MAKE3: begin op_valid = taken != 0; op_remove = 1; op_piece = taken; op_square = is_ep ? ep_victim : to; end
      S_UNMAKE1: begin
        wr_a = 1; pc_a = mover; wr_b = 1; pc_b = is_ep ? 4'd0 : taken;
        op_valid = 1; op_piece = mover; op_square = from;
      end
      S_UNMAKE2: begin
        wr_a = is_ep; sq_a = ep_victim; pc_a = taken;
        op_valid = 1; op_remove = 1; op_piece = after; op_square = to;
      end
      S_UNMAKE3: begin op_valid = taken != 0; op_piece = taken; op_square = is_ep ? ep_victim : to; end
      S_ENTER: nn_eval = !low;
      S_KING2: nn_eval = !known;
      default: ;
    endcase
  end

  always_ff @(posedge clk) begin
    search_done <= 0; probe_done <= 0;
    case (state)
      S_IDLE: if (ready) begin
        to <= square; mover <= piece; old_piece <= board[square]; bias_row <= 0;
        listing <= list;
        if (clear) begin state <= S_WIPE; pieces <= 0; end
        else if (list) begin
          side <= start_side; ep_valid <= start_ep_valid; ep <= start_ep; castles <= list_castle;
          kind <= KNIGHT; aim_valid <= 0; promo <= 0; promo_kind <= 2'd3; state <= S_PIECE;
        end
        else if (forget) begin sweep <= 0; state <= S_FORGET; end
        else if (set) state <= S_SET1;
        else if (probe) begin target <= square; by <= 0; state <= S_PROBE1; end
        else if (child) begin
          side <= start_side; ep_valid <= 0; alpha <= ~start_alpha; beta <= -start_alpha;
          from <= child_from; to <= child_to; mover <= board[child_from]; taken <= child_ep ? {!start_side, PAWN} : board[child_to]; is_promo <= child_promo; is_ep <= child_ep;
          low <= 1; deep <= 4'(start_deep) + 4'd1; ply <= 0; nodes <= 0; only_eval <= 0; single <= 1;
          quiet <= 0; again <= 0; tried <= 0; first <= 0; stage <= SCAN; check <= 0; after_null <= 0;
          state <= S_MAKE1;
        end
        else if (go || eval_only) begin
          single <= 0;
          side <= start_side; ep_valid <= start_ep_valid; ep <= start_ep;
          alpha <= start_alpha; beta <= start_beta; left <= start_depth; low <= start_deep != 0 && !eval_only; deep <= 4'(start_deep); ply <= 0; nodes <= 0; after_null <= 0;
          only_eval <= eval_only;
          state <= S_ENTER;
        end
      end
      S_WIPE: if (nn_idle) state <= S_CLEAR;
      S_CLEAR: begin
        bias_row <= bias_row + 4'd1;
        if (bias_row == 4'(BIAS_ROWS - 1)) state <= S_IDLE;
      end
      S_FORGET: begin sweep <= sweep + 11'd1; if (&sweep) state <= S_IDLE; end
      S_SET1: begin pieces <= pieces - 6'(old_piece != 0) + 6'(mover != 0); state <= S_SET2; end
      S_SET2: state <= S_IDLE;
      S_PROBE1: begin by <= 1; state <= S_PROBE2; end
      S_PROBE2: begin probe_white <= |attackers; state <= S_PROBE3; end
      S_PROBE3: begin probe_black <= |attackers; probe_done <= 1; state <= S_IDLE; end

      S_ENTER: begin 
        nodes <= nodes + 32'(!only_eval); check <= 0; futile <= 0; tried <= 0; quiet <= 0; again <= 0; late <= 0; first <= 0; stage <= SCAN;
        target <= king_at[side]; by <= !side;
        state <= low ? S_KING1 : S_STAND;
      end
      S_KING1: begin node_key <= pieces_key; state <= S_KING2; end
      S_KING2: begin
        check <= |attackers;
        deep <= deep_now;
        if (deep_now == 0) begin low <= 0; left <= 4'd12; end
        else if (hit) first <= found.move;
        if (known) value <= found.score;
        state <= known ? S_RETURN : S_STAND;
      end
      S_STAND: begin node_key <= pieces_key; if (nn_done) begin
        stand <= nn_score; best <= nn_score; value <= nn_score;
        if (!low && nn_score > alpha) alpha <= nn_score;
        victim <= 3'd7; promo <= 0;
        if (low) state <= S_JUDGE;
        else if (only_eval || nn_score >= beta || left == 0) state <= S_RETURN;
        else state <= seventh != 0 ? S_PROMO : S_VICTIM;
        if (seventh == 0) begin victim <= QUEEN; aim_valid <= 0; end
      end end
      S_JUDGE: begin
        state <= S_NULL;
        winning <= stand >= beta;
        best <= -16'sd32001;
        if (!check) begin
          if (18'(stand) - $signed(18'd80 * 18'(deep)) >= 18'(beta)) state <= S_RETURN;
          else if (18'(stand) + $signed(18'd250 * 18'(deep)) <= 18'(alpha)) begin low <= 0; left <= 4'd12; best <= stand; state <= seventh != 0 ? S_PROMO : S_VICTIM; end
          else if (18'(stand) + 18'sd100 + $signed(18'd90 * 18'(deep)) <= 18'(alpha)) begin futile <= 1; best <= stand; end
        end
      end
      S_NULL:
        if (null_now) begin
          side <= !side; ply <= ply + 1'b1; deep <= deep > 4'd3 ? deep - 4'd3 : 4'd0; after_null <= 1;
          alpha <= -beta; beta <= -alpha;
          state <= S_ENTER;
        end else begin
          stage <= FIRST; {to, from} <= first;
          state <= first != 0 ? S_TRY1 : S_SCAN;
        end
      S_NULLED: begin
        stage <= FIRST; {to, from} <= first;
        state <= first != 0 ? S_TRY1 : S_SCAN;
        if (-value >= beta) begin value <= value < -16'sd31744 ? beta : -value; state <= S_RETURN; end
      end

      S_TRY1: begin mover <= board[from]; taken <= board[to]; is_promo <= 0; is_ep <= 0; again <= 0; state <= stage == TOP ? S_MAKE1 : S_TRY2; end
      S_TRY2: begin target <= taken != 0 ? to : from; by <= us; kind <= mover[2:0]; state <= S_TRY3; end
      S_TRY3: state <= S_TRY5;
      S_TRY5: state <= candidate_ok ? S_MAKE1 : S_SCAN;
      S_SCAN: begin
        stage <= SCAN; aim_valid <= 0; promo <= 0;
        sifting <= 0; tops <= '0; top_at <= 0;
        if (stage == KILLER) begin quiet <= 1; kind <= KNIGHT; sifting <= 1; state <= S_PIECE; end
        else if (stage == TOP) begin tops <= tops; top_at <= top_at; stage <= TOP; state <= S_TOP; end
        else begin victim <= seventh != 0 ? 3'd7 : QUEEN; state <= seventh != 0 ? S_PROMO : S_VICTIM; end
      end
      S_PROMO: begin
        again <= 0;
        if (promo_any) begin
          from <= {us ? 3'd1 : 3'd6, promo_file}; to <= {us ? 3'd0 : 3'd7, promo_to};
          mover <= {us, PAWN}; is_promo <= 1; is_ep <= 0; promo <= promo_next + 5'd1;
          taken <= board[{us ? 3'd0 : 3'd7, promo_to}];
          state <= S_MAKE1;
        end else begin victim <= QUEEN; aim_valid <= 0; state <= S_VICTIM; end
      end
      S_VICTIM: begin
        from_valid <= 0; kind <= PAWN;
        by <= us;
        if (hopeless && !low) begin value <= best; state <= S_RETURN; end
        else if (victim == 0) begin
          if (ep_valid && ply == 0 && !aim_valid) begin aim <= ep; target <= ep; aim_valid <= 1; state <= S_LOOK; end
          else if (low && !futile) begin
            stage <= KILLER; {to, from} <= killer;
            state <= killer != 0 && killer != first ? S_TRY1 : S_SCAN;
          end
          else state <= S_FINISH;
        end else if (scan_any) begin aim <= scan_at; target <= scan_at; aim_valid <= 1; state <= S_LOOK; end
        else begin victim <= victim - 3'd1; aim_valid <= 0; end
      end
      S_LOOK: state <= S_LOOK2;
      S_LOOK2: begin
        if (kind_any) begin
          if (next_kind != kind) from_valid <= 0;
          kind <= next_kind; state <= S_ATTACKER;
        end else state <= S_VICTIM;
      end
      S_ATTACKER: begin
        again <= 0;
        if (scan_any) begin
          if (hopeless && !low) begin value <= best; state <= S_RETURN; end
          else begin
            from <= scan_at; to <= aim; from_valid <= 1; mover <= {us, kind}; is_promo <= 0; is_ep <= victim == 0;
            taken <= {!us, victim == 0 ? PAWN : victim};
            if (swap_now) begin
              gone <= 64'd1 << scan_at; by <= !us; balance <= price(victim) - price(kind); swap_king <= 0;
              state <= S_SWAP1;
            end else state <= S_MAKE1;
          end
        end else if (kind == KING) state <= S_VICTIM;
        else begin kind <= kind + 3'd1; from_valid <= 0; state <= S_LOOK2; end
      end

      S_SWAP1: state <= S_SWAP2;
      S_SWAP2: begin
        swap_kind <= swap_least; swap_king <= swap_least == KING; balance <= balance_next;
        state <= S_SWAP3;
        if (swap_over) begin
          gone <= 0; by <= us;
          state <= swap_loses ? S_SWAPPED : S_MAKE1;
        end
      end
      S_SWAP3: begin gone[scan_at] <= 1; by <= !by; state <= S_SWAP1; end
      S_SWAPPED: state <= S_ATTACKER;
      S_TOP:
        if (!sift_1 && !sift_2) begin
          sifting <= 0;
          stage <= TOP; {to, from} <= tops[top_at[1:0]]; top_at <= top_at + 3'd1;
          if (top_at == 3'd4 || tops[top_at[1:0]] == 0) begin top_at <= 3'd4; stage <= SCAN; aim_valid <= 0; kind <= KNIGHT; state <= S_PIECE; end
          else state <= S_TRY1;
        end

      S_PIECE: begin
        by <= us; from_valid <= 0; aim_valid <= scan_any;
        aim <= scan_at; target <= scan_at;
        if (scan_any) state <= S_REACH;
        else case (kind)
          QUEEN: kind <= PAWN;
          PAWN: kind <= KING;
          KING: state <= listing ? S_LIST_PROMO : sifting ? S_TOP : S_FINISH;
          default: kind <= kind + 3'd1;
        endcase
      end
      S_REACH: state <= S_QUIET;
      S_QUIET:
        if (scan_any) begin
          again <= 0;
          from <= aim; to <= scan_at; from_valid <= 1; mover <= {us, kind}; taken <= 0; is_promo <= 0; is_ep <= 0;
          if (!sifting && !listing) state <= S_MAKE1;
        end else state <= S_PIECE;
      S_LIST_PROMO:
        if (promo_any) begin
          from <= {us ? 3'd1 : 3'd6, promo_file}; to <= {us ? 3'd0 : 3'd7, promo_to}; mover <= {us, PAWN};
          promo_kind <= promo_kind - 2'd1;
          if (promo_kind == 0) promo <= promo_next + 5'd1;
        end else state <= S_LIST_CASTLE;
      S_LIST_CASTLE: begin
        from <= {us ? 3'd7 : 3'd0, 3'd4}; to <= {us ? 3'd7 : 3'd0, castles[0] ? 3'd6 : 3'd2}; mover <= {us, KING};
        castles <= castles[0] ? castles & 2'b10 : 2'b00;
        if (castles == 0) state <= S_IDLE;
      end
      S_FINISH: begin
        value <= !low || tried != 0 || futile ? best : check ? 16'(-18'sd32000 + $signed(18'(ply))) : 16'sd0;
        good_enough <= 0; good_move <= 0;
        state <= low && (tried != 0 || futile) ? S_STORE : S_RETURN;
      end
      S_STORE: state <= S_RETURN;

      S_MAKE1:
        if (twice) state <= quiet ? S_QUIET : S_ATTACKER;
        else begin pieces <= pieces - 6'(taken != 0); state <= S_MAKE2; end
      S_MAKE2: begin
        target <= king_at[us]; by <= !us; state <= S_MAKE3;
        if (single && ply == 0) node_key <= pieces_key;
      end
      S_MAKE3: state <= S_LEGAL;
      S_LEGAL:
        if (illegal_now) begin illegal <= 1; late <= 0; state <= S_UNMAKE1; end
        else begin
          illegal <= 0;
          side <= !side; ply <= ply + 1'b1; left <= left - 1'b1; deep <= deep - 4'd1 - 4'(late_now); after_null <= 0;
          alpha <= -beta; beta <= -alpha;
          state <= S_ENTER;
        end

      S_RETURN:
        if (ply == 0) begin search_done <= 1; state <= S_IDLE; end
        else state <= S_POP;
      S_POP: begin
        alpha <= saved.alpha; beta <= saved.beta; best <= saved.best; stand <= saved.stand;
        victim <= saved.victim; aim <= saved.aim; from <= saved.from; to <= saved.to; kind <= saved.kind; promo <= saved.promo;
        taken <= saved.taken; mover <= saved.mover; low <= saved.low; check <= saved.check; futile <= saved.futile; quiet <= saved.quiet; deep <= saved.deep; is_promo <= saved.is_promo; is_ep <= saved.is_ep;
        side <= !side; ply <= ply - 1'b1; left <= left + 1'b1;
        tried <= saved.tried; first <= saved.first; stage <= saved.stage; late <= saved.late; again <= saved.again; node_key <= saved.node_key; tops <= saved.tops; top_at <= saved.top_at;
        illegal <= 0; aim_valid <= 1; from_valid <= 1;
        state <= saved.is_null ? S_NULLED : S_UNMAKE1;
      end
      S_UNMAKE1: begin pieces <= pieces + 6'(taken != 0); state <= S_UNMAKE2; end
      S_UNMAKE2: begin target <= aim; by <= us; state <= S_UNMAKE3; end
      S_UNMAKE3: state <= S_COMPARE;
      S_COMPARE: begin
        state <= is_promo ? S_PROMO : stage != SCAN ? S_SCAN : quiet ? S_QUIET : S_ATTACKER;
        good_enough <= 1; good_move <= is_promo ? 12'd0 : {to, from};
        if (single && ply == 0) begin child_illegal <= illegal; search_done <= 1; state <= S_IDLE; end
        else if (late) begin if (-value >= beta) begin again <= 1; late <= 0; state <= S_MAKE1; end else if (-value > best) best <= -value; end
        else if (!illegal && -value > best) begin
          best <= -value;
          if (-value > alpha) begin
            alpha <= -value;
            if (-value >= beta) begin value <= -value; state <= low ? S_STORE : S_RETURN; end
          end
        end
      end
      default: state <= S_IDLE;
    endcase
    if (sift_2) for (int k = 0; k < 4; k++) if (behind[k]) tops[k] <= k == 0 || !behind[(k + 3) % 4] ? sift_move : tops[(k + 3) % 4];
    if (rst) begin state <= S_IDLE; sifting <= 0; listing <= 0; gone <= 0; end
  end
endmodule
