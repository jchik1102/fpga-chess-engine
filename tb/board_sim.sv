// The whole chess computer for Verilator, with the PC's end of the UART brought out.
module board_sim #(parameter int CHESS = 0) (
  input logic clk, pll_locked,
  input logic [1:0] KEY,
  input logic host_wr, host_rd,
  input logic [7:0] host_wdata,
  output logic host_full, host_empty,
  output logic [7:0] host_rdata,
  output logic halted, ready,
  output logic retired,
  output logic [31:0] retired_pc
);
  logic [9:0] LEDR;
  logic [12:0] DRAM_ADDR;
  logic [1:0] DRAM_BA;
  logic DRAM_CAS_N, DRAM_RAS_N, DRAM_WE_N, DRAM_CS_N, DRAM_CKE, DRAM_LDQM, DRAM_UDQM, dq_oe;
  logic [15:0] dq_o, dq_i;
  chess_soc #(.CHESS(CHESS)) computer(.*);
  fast_sdram memory(.clk(clk), .cs_n(DRAM_CS_N), .ras_n(DRAM_RAS_N), .cas_n(DRAM_CAS_N), .we_n(DRAM_WE_N), .ba(DRAM_BA),
    .dqm({DRAM_UDQM, DRAM_LDQM}), .a(DRAM_ADDR), .dq_i(dq_o), .dq_o(dq_i));
  always_comb begin
    computer.soc.pipeline.jtag_serial.port.link.host_wr = host_wr;
    computer.soc.pipeline.jtag_serial.port.link.host_rd = host_rd;
    computer.soc.pipeline.jtag_serial.port.link.host_wdata = host_wdata;
    host_full = computer.soc.pipeline.jtag_serial.port.link.host_full;
    host_empty = computer.soc.pipeline.jtag_serial.port.link.host_empty;
    host_rdata = computer.soc.pipeline.jtag_serial.port.link.host_rdata;
    halted = LEDR[9];
    ready = !computer.cpu_rst;
    retired = computer.trace_valid;
    retired_pc = computer.trace.pc[31:0];
  end
endmodule
