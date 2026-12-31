// Replaces riscv-soc's 16 performance counters with the two that the bench prints.
module perf_counters (
  input logic clk, rst,
  input logic acc, wr,
  input logic [7:0] offset,
  input logic [63:0] wdata,
  input logic [7:0] mask,
  output logic [63:0] rdata,
  output logic ok,
  input logic ev_retired, ev_mem_wait, ev_arith_wait, ev_fetch_wait, ev_load_use, ev_redirect,
  input logic ev_i_access, ev_i_miss, ev_i_uncached, ev_d_access, ev_d_miss, ev_d_uncached, ev_d_write,
  input logic ev_branch, ev_mispredict
);
  logic enable;
  logic [39:0] cycles, retired;
  assign ok = offset == 8'h00 || offset == 8'h08 || offset == 8'h10;
  assign rdata = offset == 8'h00 ? {63'b0, enable} : offset == 8'h08 ? 64'(cycles) : offset == 8'h10 ? 64'(retired) : 64'b0;
  // Writing 1 or 0 to the first register starts or stops the counters; writing any value to a counter clears it.
  always_ff @(posedge clk) begin
    if (rst) begin enable <= 1; cycles <= 0; retired <= 0; end
    else begin
      if (enable) begin cycles <= cycles + 40'd1; retired <= retired + 40'(ev_retired); end
      if (acc && wr && offset == 8'h00 && mask[0]) enable <= wdata[0];
      if (acc && wr && offset == 8'h08) cycles <= 0;
      if (acc && wr && offset == 8'h10) retired <= 0;
    end
  end
endmodule
