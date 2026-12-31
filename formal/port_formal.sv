// Formal properties of the bus wrapper with an arbitrary chess unit behind it.
module chess_unit #(parameter int N = 96) (
  input logic clk, rst, output logic ready,
  input logic set, clear, go, child, eval_only, probe, forget, list, input logic [5:0] square, input logic [3:0] piece,
  input logic start_side, start_ep_valid, input logic [5:0] start_ep, input logic signed [15:0] start_alpha, start_beta,
  input logic [3:0] start_depth, input logic [2:0] start_deep,
  input logic [5:0] child_from, child_to, input logic child_promo, child_ep, output logic child_illegal,
  output logic search_done, output logic signed [15:0] score, output logic [31:0] nodes,
  input logic [1:0] list_castle, input logic [15:0] list_hash, list_killer_a, list_killer_b, input logic history_set, input logic [9:0] history_set_at,
  input logic [15:0] history_set_data, output logic pair_ready, output logic [63:0] pair, input logic next,
  output logic probe_done, probe_white, probe_black, input logic load_key, load_weight, load_out, load_bias,
  input logic [15:0] load_address, input logic [63:0] load_data);
  (* anyseq *) logic free;
  (* anyseq *) logic [31:0] any_nodes;
  (* anyseq *) logic [15:0] any_score;
  logic busy;
  (* anyseq *) logic sorted;
  (* anyseq *) logic [63:0] any_pair;
  always_ff @(posedge clk) begin
    if (rst || list || next) pair_ready <= 0;
    else if (sorted && !pair_ready) begin pair_ready <= 1; pair <= any_pair; end
    if (!rst && next) assert (pair_ready && !busy);
    if (!rst) assert (!(next && (command || history_set)));
  end
  assign ready = !busy;
  assign search_done = 0; assign probe_done = 0; assign probe_white = nodes[0]; assign probe_black = nodes[1]; assign child_illegal = nodes[2];
  wire command = set || clear || go || child || eval_only || probe || forget || list;
  always_ff @(posedge clk) begin
    if (rst) busy <= 0;
    else if (command) busy <= 1;
    else if (free) busy <= 0;
    if (busy) begin nodes <= any_nodes; score <= any_score; end
    if (!rst) assert (!(command && busy));
    if (!rst) assert (32'(set) + 32'(clear) + 32'(go) + 32'(child) + 32'(eval_only) + 32'(probe) + 32'(forget) + 32'(list) + 32'(history_set) + 32'(load_key) + 32'(load_weight) + 32'(load_out) + 32'(load_bias) <= 1);
  end
endmodule

module port_formal (input logic clk, input logic req_valid, rsp_ready, input soc_pkg::bus_req_t req);
  logic rst = 1, req_ready, rsp_valid;
  soc_pkg::bus_rsp_t rsp;
  always_ff @(posedge clk) rst <= 0;
  logic f_pending, f_waiting, f_take, f_ready;
  logic [15:0] f_score;
  logic [31:0] f_nodes;
  logic [18:3] f_at;
  logic [3:0] f_command;
  logic f_next, f_list, f_wants_pair;
  logic [63:0] f_pair;
  tensor_port dut(.*);

  logic past = 0;
  always_ff @(posedge clk) begin
    past <= 1;
    if (past && $past(req_valid && !req_ready && !rst)) assume (req_valid && $stable(req));
    if (req.write && req.addr[18:16] == 0 && req.addr[5:3] == 1) assume (req.wdata[3:0] == 1 || req.wdata[3:0] == 2 || req.wdata[3:0] == 4 || req.wdata[3:0] == 8);
  end

  logic [1:0] open = 0;
  logic owed = 0;
  logic good_write, issued, bad, is_read0, is_read2;
  logic took = 0;
  logic [63:0] taken_pair;
  assign good_write = req.write && req.mask == 8'hff && req.addr[2:0] == 0;
  assign issued = f_take;
  always_ff @(posedge clk) if (rst) begin open <= 0; owed <= 0; bad <= 0; is_read0 <= 0; is_read2 <= 0; took <= 0; end
  else begin
    open <= open + 2'(req_valid && req_ready) - 2'(rsp_valid && rsp_ready);
    if (req_valid && req_ready) begin owed <= good_write; bad <= req.mask != 8'hff || req.addr[2:0] != 0; is_read0 <= !req.write && req.addr[18:3] == 0; is_read2 <= !req.write && req.addr[18:3] == 2; end
    else if (issued) owed <= 0;
    assert (open <= 1);
    assert (!(req_ready && open != 0));
    assert ((open == 1) == (rsp_valid || f_waiting));
    assert (!(rsp_valid && f_waiting));
    assert (f_pending == owed);
    if (issued) assert (owed);
    if (is_read0 || is_read2 || bad) assert (!owed);
    if (f_waiting) assert (rsp.error == bad);
    if (f_pending && f_at[18:16] == 0 && f_at[5:3] == 1) assert (f_command == 1 || f_command == 2 || f_command == 4 || f_command == 8);
    if (rsp_valid) assert (rsp.error == bad);
    if (rsp_valid && is_read0 && !bad) assert (f_ready && rsp.rdata[15:0] == f_score && rsp.rdata[63:32] == f_nodes);
    if (f_waiting) assert ((is_read0 || is_read2) && !bad && !f_pending);
    if (f_next) begin took <= 1; taken_pair <= f_pair; end else if (req_valid && req_ready) took <= 0;
    if (f_next) assert (f_waiting && is_read2 && !took);
    assert (!(is_read0 && is_read2));
    if (f_waiting) assert (!took && f_wants_pair == is_read2);
    if (rsp_valid) assert (took == (is_read2 && !bad));
    if (rsp_valid && is_read2 && !bad) assert (rsp.rdata == taken_pair);
    if (f_list) assert (f_take && f_at[18:16] == 0 && f_at[5]);
    cover (rsp_valid && is_read2 && !bad && $past(f_waiting, 4));
    if (past && $past(rsp_valid && !rsp_ready && !rst)) assert (rsp_valid && $stable(rsp));
    cover (rsp_valid && is_read0 && !bad && $past(f_waiting, 4));
  end
endmodule
