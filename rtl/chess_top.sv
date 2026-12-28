// Top level of the chess computer on the DE10-Lite.
module chess_top #(
  parameter IMAGE_FILE = "loader_words.hex",
  parameter int IMAGE_WORDS = 256,
  parameter int CHESS = 0,
  parameter SDRAM_PHASE_PS = "-3000"
) (
  input logic MAX10_CLK1_50,
  input logic [1:0] KEY,
  input logic [9:0] SW,
  output logic [9:0] LEDR,
  output logic [7:0] HEX0, HEX1, HEX2, HEX3, HEX4, HEX5,
  output logic [12:0] DRAM_ADDR,
  output logic [1:0] DRAM_BA,
  output logic DRAM_CAS_N, DRAM_RAS_N, DRAM_WE_N, DRAM_CS_N, DRAM_CKE, DRAM_CLK, DRAM_LDQM, DRAM_UDQM,
  inout wire [15:0] DRAM_DQ
);
  logic clk, pll_locked, dq_oe;
  logic [15:0] dq_o;
  sdram_pll #(.SDRAM_PHASE_PS(SDRAM_PHASE_PS)) pll(.inclk(MAX10_CLK1_50), .c0(clk), .c1(DRAM_CLK), .locked(pll_locked));
  chess_soc #(.IMAGE_FILE(IMAGE_FILE), .IMAGE_WORDS(IMAGE_WORDS), .CHESS(CHESS)) computer(.dq_i(DRAM_DQ), .*);
  assign DRAM_DQ = dq_oe ? dq_o : 16'bz;
  assign {HEX0, HEX1, HEX2, HEX3, HEX4, HEX5} = '1;
endmodule
