// A simple SDRAM model for long Verilator runs.
module fast_sdram (
  input logic clk, cs_n, ras_n, cas_n, we_n,
  input logic [1:0] ba, dqm,
  input logic [12:0] a,
  input logic [15:0] dq_i,
  output logic [15:0] dq_o
);
  logic [15:0] mem [0:(1 << 25) - 1];
  logic [12:0] row [0:3];
  logic [24:0] at;
  logic [2:0] rd_left, wr_left;
  logic [15:0] pipe [0:1];
  wire start = !cs_n && ras_n && !cas_n;
  wire [24:0] now = start ? {ba, row[ba], a[9:0]} : {at[24:2], at[1:0] + 2'd1};
  wire reading = start ? we_n : rd_left != 0, writing = start ? !we_n : wr_left != 0;
  initial begin rd_left = 0; wr_left = 0; end
  always_ff @(posedge clk) begin
    if (!cs_n && !ras_n && cas_n && we_n) row[ba] <= a;
    at <= now;
    if (start) begin rd_left <= we_n ? 3 : 0; wr_left <= we_n ? 0 : 3; end
    else begin if (rd_left != 0) rd_left <= rd_left - 1; if (wr_left != 0) wr_left <= wr_left - 1; end
    if (writing) begin
      if (!dqm[0]) mem[now][7:0] <= dq_i[7:0];
      if (!dqm[1]) mem[now][15:8] <= dq_i[15:8];
    end
    pipe[0] <= reading ? mem[now] : 16'hdead;
    pipe[1] <= pipe[0];
  end
  assign dq_o = pipe[1];
endmodule
