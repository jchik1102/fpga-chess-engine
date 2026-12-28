// Sorts the moves of a position into the order in which the CPU searches them.
module move_list (
  input logic clk, rst,
  input logic start,
  input logic [15:0] start_hash, start_killer_a, start_killer_b,
  input logic move,
  input chess_pkg::square_t from, to,
  input chess_pkg::piece_t mover, taken,
  input logic promo, castle,
  input logic [1:0] promo_kind,
  input logic guarded,
  input logic last,
  input logic history_write,
  input logic [9:0] history_at,
  input logic [15:0] history_data,
  output logic pair_ready,
  output logic [63:0] pair,
  input logic next
);
  import chess_pkg::*;
  (* ramstyle = "M9K, no_rw_check" *) logic [15:0] history [0:1023];
  logic [15:0] history_q, hash, killer_a, killer_b;
  logic move_2, last_2, move_3, last_3, losing, captures;
  logic [15:0] word;
  logic [2:0] victim, piece;
  logic [31:0] item, item_3;
  wire passant = mover[2:0] == PAWN && from[2:0] != to[2:0] && taken == 0;
  wire leap = mover[2:0] == PAWN && from[3] == to[3];
  always_ff @(posedge clk) begin
    if (history_write) history[history_at] <= history_data;
    history_q <= history[{mover[3], mover[2:0], to}];
    if (start) begin hash <= start_hash; killer_a <= start_killer_a; killer_b <= start_killer_b; end
    move_2 <= move && !rst && !start; last_2 <= last && !rst && !start;
    word <= {promo ? {1'b1, taken != 0, promo_kind} : castle ? 4'd2 : passant ? 4'd5 : taken != 0 ? 4'd4 : leap ? 4'd1 : 4'd0, to, from};
    victim <= passant ? PAWN : taken[2:0]; piece <= mover[2:0];
    captures <= passant || taken != 0;
    losing <= guarded && !passant && mover[2:0] > taken[2:0];
    move_3 <= move_2 && word != hash && !rst && !start; last_3 <= last_2 && !rst && !start;
    item_3 <= item;
  end
  always_comb begin
    item[15:0] = word;
    if (word[15]) item[31:16] = word[13:12] == 2'd3 ? 16'd56768 : 16'd8768;
    else if (captures) item[31:16] = (losing ? 16'd12768 : 16'd52768) + {9'd0, victim, 4'd0} - {13'd0, piece};
    else if (word == killer_a) item[31:16] = 16'd51769;
    else if (word == killer_b) item[31:16] = 16'd51768;
    else item[31:16] = {!history_q[15], history_q[14:0]};
  end

  (* ramstyle = "M9K, no_rw_check" *) logic [31:0] rest [0:255];
  logic [31:0] rest_q, best, second, now, least;
  logic [7:0] stored, at, count;
  logic reading, read_valid, read_last;
  wire feed = move_3 || read_valid;
  wire over_best = now > best, over_second = now > second;
  assign now = read_valid ? rest_q : item_3;
  assign least = over_second ? second : now;
  wire put_back = feed && least != 0;
  assign pair = {second, best};
  always_ff @(posedge clk) begin
    if (put_back) rest[stored] <= least;
    rest_q <= rest[at];
    read_valid <= reading; read_last <= reading && at + 8'd1 == count;
    if (put_back) stored <= stored + 8'd1;
    if (feed) begin
      if (over_best) begin best <= now; second <= best; end
      else if (over_second) second <= now;
    end
    if (reading) begin at <= at + 8'd1; if (at + 8'd1 == count) reading <= 0; end
    if (last_3 || read_last) pair_ready <= 1;
    if (next && pair_ready) begin
      best <= 0; second <= 0; count <= stored; stored <= 0; at <= 0;
      pair_ready <= stored == 0; reading <= stored != 0;
    end
    if (start || rst) begin best <= 0; second <= 0; stored <= 0; reading <= 0; read_valid <= 0; read_last <= 0; pair_ready <= rst; end
  end
endmodule
