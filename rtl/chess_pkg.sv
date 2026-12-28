// Shared types and constants of the chess hardware.
package chess_pkg;
  typedef logic [5:0] square_t;
  typedef logic [3:0] piece_t;
  typedef logic signed [15:0] score_t;
  localparam logic [2:0] PAWN = 1, KNIGHT = 2, BISHOP = 3, ROOK = 4, QUEEN = 5, KING = 6;
endpackage
