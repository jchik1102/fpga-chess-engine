// Finds every piece of one side that attacks a square, in one combinational step.
module attack_probe (
  input logic [63:0] is_pawn, is_knight, is_diagonal, is_straight, is_king,
  input logic [63:0] empty, black,
  input logic [5:0] target,
  input logic by,
  input logic [2:0] kind,
  output logic [63:0] reach,
  input logic [63:0] passant,
  output logic [63:0] strike,
  output logic [63:0] attackers,
  output logic pawn_guard
);
  logic [63:0] at, one_n, one_s, one_e, one_w, one_ne, one_nw, one_se, one_sw;
  logic [63:0] n, s, e, w, ne, nw, se, sw, jumps, ours, by_white, by_black;
  localparam logic [63:0] NOT_A = 64'hfefefefefefefefe, NOT_H = 64'h7f7f7f7f7f7f7f7f;
  localparam logic [63:0] NOT_AB = 64'hfcfcfcfcfcfcfcfc, NOT_GH = 64'h3f3f3f3f3f3f3f3f;
  assign at = 64'd1 << target;
  assign one_n = at << 8;             assign one_s = at >> 8;
  assign one_e = (at << 1) & NOT_A;   assign one_w = (at >> 1) & NOT_H;
  assign one_ne = (at << 9) & NOT_A;  assign one_nw = (at << 7) & NOT_H;
  assign one_se = (at >> 7) & NOT_A;  assign one_sw = (at >> 9) & NOT_H;

  always_comb begin
    n = one_n; s = one_s; e = one_e; w = one_w; ne = one_ne; nw = one_nw; se = one_se; sw = one_sw;
    for (int i = 0; i < 6; i++) begin
      n = n | ((n & empty) << 8);             s = s | ((s & empty) >> 8);
      e = e | (((e & empty) << 1) & NOT_A);   w = w | (((w & empty) >> 1) & NOT_H);
      ne = ne | (((ne & empty) << 9) & NOT_A); nw = nw | (((nw & empty) << 7) & NOT_H);
      se = se | (((se & empty) >> 7) & NOT_A); sw = sw | (((sw & empty) >> 9) & NOT_H);
    end
  end
  assign jumps = ((at << 17) & NOT_A) | ((at << 15) & NOT_H) | ((at << 10) & NOT_AB) | ((at << 6) & NOT_GH)
               | ((at >> 17) & NOT_H) | ((at >> 15) & NOT_A) | ((at >> 10) & NOT_GH) | ((at >> 6) & NOT_AB);
  assign ours = by ? black : ~black;
  assign by_white = (one_se | one_sw) & is_pawn & ~black;
  assign by_black = (one_ne | one_nw) & is_pawn & black;
  assign attackers = (by ? by_black : by_white)
    | (ours & ((jumps & is_knight) | ((ne | nw | se | sw) & is_diagonal) | ((n | s | e | w) & is_straight)
             | ((one_n | one_s | one_e | one_w | one_ne | one_nw | one_se | one_sw) & is_king)));
  logic [63:0] push;
  wire [63:0] enemy = by ? ~black & ~empty : black;
  always_comb begin
    push = by ? one_s : one_n;
    if (target[5:3] == (by ? 3'd6 : 3'd1)) push = push | (by ? (one_s & empty) >> 8 : (one_n & empty) << 8);
    if (target[5:3] == (by ? 3'd1 : 3'd6)) push = 0;
    case (kind)
      chess_pkg::PAWN: reach = push & empty;
      chess_pkg::KNIGHT: reach = jumps & empty;
      chess_pkg::BISHOP: reach = (ne | nw | se | sw) & empty;
      chess_pkg::ROOK: reach = (n | s | e | w) & empty;
      chess_pkg::QUEEN: reach = (n | s | e | w | ne | nw | se | sw) & empty;
      default: reach = (one_n | one_s | one_e | one_w | one_ne | one_nw | one_se | one_sw) & empty;
    endcase
  end
  always_comb begin
    case (kind)
      chess_pkg::PAWN: strike = (by ? one_se | one_sw : one_ne | one_nw) & (enemy | passant) & 64'h00ffffffffffff00;
      chess_pkg::KNIGHT: strike = jumps & enemy;
      chess_pkg::BISHOP: strike = (ne | nw | se | sw) & enemy;
      chess_pkg::ROOK: strike = (n | s | e | w) & enemy;
      chess_pkg::QUEEN: strike = (n | s | e | w | ne | nw | se | sw) & enemy;
      default: strike = (one_n | one_s | one_e | one_w | one_ne | one_nw | one_se | one_sw) & enemy;
    endcase
  end
  assign pawn_guard = |(by ? by_white : by_black);
endmodule
