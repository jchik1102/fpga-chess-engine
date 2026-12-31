// Connects the chess hardware to the CPU's bus.
module tensor_port #(parameter int N = 96) (
  input logic clk, rst,
  input logic req_valid,
  output logic req_ready,
  input soc_pkg::bus_req_t req,
  output logic rsp_valid,
  input logic rsp_ready,
  output soc_pkg::bus_rsp_t rsp
);
  logic pending;
  logic waiting;
  logic wants_pair;
  logic [18:3] at;
  logic [63:0] data;
  logic ready, search_done, probe_done, white, black, illegal;
  chess_pkg::score_t score;
  logic [31:0] nodes;
  logic pair_ready;
  logic [63:0] pair;
  // Weights: rows of 64 bytes at 1 << 16, and what a wider network has beyond them at 5 << 16.
  wire [15:0] load_address = at[17] ? {4'b0, at[14:3]} : {2'b0, at[15:6], at[18], at[5:3]};
  wire good = req.mask == 8'hff && req.addr[2:0] == 0;
  wire take = pending && ready;
  wire low = at[18:16] == 0 && !at[5];
  wire answer = waiting && ready && (pair_ready || !wants_pair);
  assign req_ready = !rst && !pending && !waiting && !rsp_valid;
  chess_unit #(.N(N)) unit(.clk(clk), .rst(rst), .ready(ready),
    .set(take && low && at[4:3] == 0), .clear(take && low && at[4:3] == 1 && data[0]),
    .eval_only(take && low && at[4:3] == 1 && data[1]), .probe(take && low && at[4:3] == 1 && data[2]), .forget(take && low && at[4:3] == 1 && data[3]), .go(take && low && at[4:3] == 2), .child(take && low && at[4:3] == 3),
    .child_from(data[21:16]), .child_to(data[27:22]), .child_ep(data[31:28] == 4'd5), .child_promo(data[31]), .child_illegal(illegal),
    .list(take && at[18:16] == 0 && at[5]), .list_hash(data[15:0]), .list_killer_a(data[31:16]), .list_killer_b(data[47:32]), .list_castle(data[57:56]),
    .history_set(take && at[18:16] == 3), .history_set_at(at[12:3]), .history_set_data(data[15:0]),
    .pair_ready(pair_ready), .pair(pair), .next(answer && wants_pair),
    .square(at[3] ? data[21:16] : data[5:0]), .piece(data[11:8]),
    .start_side(at[5] ? data[48] : at[4] ? data[40] : data[8]), .start_ep_valid(at[5] ? data[49] : data[41]), .start_ep(at[5] ? data[55:50] : data[53:48]),
    .start_alpha(data[15:0]), .start_beta(data[31:16]), .start_depth(data[35:32]), .start_deep(data[38:36]),
    .search_done(search_done), .score(score), .nodes(nodes), .probe_done(probe_done), .probe_white(white), .probe_black(black),
    .load_key(take && at[18:16] == 4), .load_weight(take && (at[18:16] == 1 || at[18:16] == 5)), .load_out(take && at[18:15] == 4), .load_bias(take && at[18:15] == 5),
    .load_address(load_address), .load_data(data));
  always_ff @(posedge clk) begin
    if (rst) begin pending <= 0; waiting <= 0; rsp_valid <= 0; rsp <= '0; end
    else begin
      if (take) pending <= 0;
      if (rsp_valid && rsp_ready) rsp_valid <= 0;
      if (req_valid && req_ready) begin
        at <= req.addr[18:3]; data <= req.wdata;
        rsp.error <= !good; rsp.rdata <= 0;
        if (good && req.write) pending <= 1;
        wants_pair <= req.addr[4];
        if (good && !req.write && (req.addr[18:3] == 0 || req.addr[18:3] == 2)) waiting <= 1;
        else rsp_valid <= 1;
        if (good && !req.write && req.addr[18:3] == 1) rsp.rdata <= {63'b0, !ready};
      end
      if (answer) begin
        waiting <= 0; rsp_valid <= 1;
        rsp.rdata <= wants_pair ? pair : {nodes, 13'b0, illegal, black, white, score};
      end
    end
  end
endmodule
