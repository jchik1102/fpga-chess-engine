// The evaluation network, updated piece by piece as moves are made.
module nnue #(
  parameter int N = 64,
  parameter int LANES = 16,
  parameter int ACC = 13
) (
  input logic clk, rst,
  input logic clear,
  input logic op_valid, op_remove, op_bias,
  input chess_pkg::piece_t op_piece,
  input chess_pkg::square_t op_square,
  input logic eval,
  input logic side,
  input logic [2:0] row,
  output logic idle,
  output logic done,
  output chess_pkg::score_t score,
  input logic load_weight, load_out, load_bias,
  input logic [15:0] load_address,
  input logic [63:0] load_data
);
  localparam int GROUPS = 2 * N / LANES;
  localparam int GW = $clog2(GROUPS);

  logic [9:0] address [0:1];
  logic v1, v2, r1, r2;
  logic signed [7:0] q [0:1][0:N-1];
  logic signed [ACC-1:0] acc [0:1][0:N-1];
  function automatic logic [9:0] input_of(input logic view, input chess_pkg::piece_t p, input chess_pkg::square_t s);
    logic [2:0] kind;
    kind = p[2:0] - 3'd1;
    return {4'(kind) + ((p[3] ^ view) ? 4'd6 : 4'd0), view ? s ^ 6'd56 : s};
  endfunction
  always_ff @(posedge clk) begin
    if (rst) begin v1 <= 0; v2 <= 0; end
    else begin v1 <= op_valid; v2 <= v1; end
    r1 <= op_remove; r2 <= r1;
    address[0] <= load_weight ? load_address[12:3] : op_bias ? {6'b110000, op_square[3:0]} : input_of(1'b0, op_piece, op_square);
    address[1] <= op_bias ? {6'b110000, op_square[3:0]} : input_of(1'b1, op_piece, op_square);
  end
  logic load_q;
  logic [2:0] load_group;
  logic [63:0] load_q_data;
  always_ff @(posedge clk) begin
    load_q <= load_weight && !rst; load_group <= load_address[2:0]; load_q_data <= load_data;
  end
  genvar i;
  generate for (i = 0; i < N; i = i + 1) begin : value
    logic [7:0] qa, qb;
    weight_ram weights(.clk(clk), .we(load_q && load_group == 3'(i / 8)), .a(address[0]), .b(address[1]),
      .d(load_q_data[8*(i % 8) +: 8]), .qa(qa), .qb(qb));
    assign q[0][i] = qa;
    assign q[1][i] = qb;
    always_ff @(posedge clk) begin
      if (clear) begin acc[0][i] <= 0; acc[1][i] <= 0; end
      else if (v2) begin
        acc[0][i] <= r2 ? acc[0][i] - ACC'(q[0][i]) : acc[0][i] + ACC'(q[0][i]);
        acc[1][i] <= r2 ? acc[1][i] - ACC'(q[1][i]) : acc[1][i] + ACC'(q[1][i]);
      end
    end
  end endgenerate

  logic waiting, running;
  logic [GW-1:0] group;
  logic [7:0] go;
  logic [7:0] last;
  logic [6:0] a0 [0:LANES-1], a [0:LANES-1];
  logic [13:0] squared [0:LANES-1];
  logic signed [7:0] w1 [0:LANES-1], w2 [0:LANES-1];
  logic signed [22:0] product [0:LANES-1];
  logic signed [24:0] part [0:3];
  logic signed [31:0] sum, out_bias [0:7];
  logic signed [31:0] scaled;
  localparam int OUT_WORDS = 8 * GROUPS;
  logic [$clog2(OUT_WORDS)-1:0] out_address;
  assign out_address = {row, group};
  assign idle = !v1 && !v2 && !op_valid && !waiting && !running && go == 0;

  always_ff @(posedge clk) begin
    done <= 0;
    go <= {go[6:0], running};
    last <= {last[6:0], running && group == GW'(GROUPS - 1)};
    if (rst) begin waiting <= 0; running <= 0; go <= 0; last <= 0; group <= 0; end
    else begin
      if (eval) waiting <= 1;
      if (waiting && !op_valid && !v1 && !v2) begin waiting <= 0; running <= 1; group <= 0; end
      if (running) begin
        group <= group + 1'b1;
        if (group == GW'(GROUPS - 1)) running <= 0;
      end
    end
    for (int k = 0; k < 4; k++) part[k] <= 25'(product[4*k]) + 25'(product[4*k+1]) + 25'(product[4*k+2]) + 25'(product[4*k+3]);
    if (waiting) sum <= out_bias[row];
    else if (go[4]) sum <= sum + 32'(part[0]) + 32'(part[1]) + 32'(part[2]) + 32'(part[3]);
    if (last[5]) scaled <= 32'(sum >>> 8) * 32'sd203;
    if (last[6]) begin
      done <= 1;
      score <= (scaled >>> 11) > 32'sd20000 ? 16'sd20000 : (scaled >>> 11) < -32'sd20000 ? -16'sd20000 : 16'(scaled >>> 11);
    end
    if (load_bias) out_bias[load_address[2:0]] <= load_data[31:0];
  end
  logic [63:0] out_q [0:LANES/8-1];
  generate for (i = 0; i < LANES / 8; i = i + 1) begin : out_ram
    (* ramstyle = "M9K" *) logic [63:0] out_weights [0:OUT_WORDS-1];
    always_ff @(posedge clk) begin
      if (load_out && load_address[0] == 1'(i)) out_weights[load_address[$clog2(OUT_WORDS):1]] <= load_data;
      out_q[i] <= out_weights[out_address];
    end
  end endgenerate
  generate for (i = 0; i < LANES; i = i + 1) begin : lane
    logic signed [ACC-1:0] value_now;
    logic [ACC-1:0] choice [0:N/LANES-1][0:1];
    genvar g;
    for (g = 0; g < N / LANES; g = g + 1) begin : pick
      assign choice[g][0] = acc[0][g * LANES + i];
      assign choice[g][1] = acc[1][g * LANES + i];
    end
    assign value_now = choice[group[GW-2:0]][group[GW-1] ^ side];
    always_ff @(posedge clk) begin
      w1[i] <= out_q[i / 8][8*(i % 8) +: 8];
      a0[i] <= value_now < 0 ? 7'd0 : value_now > 127 ? 7'd127 : value_now[6:0];
      a[i] <= a0[i];
      w2[i] <= w1[i];
      squared[i] <= 14'(a[i]) * 14'(a[i]);
      product[i] <= $signed({1'b0, squared[i]}) * w2[i];
    end
  end endgenerate
endmodule
