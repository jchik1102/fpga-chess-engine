// The chess computer without its PLL: CPU, caches, SDRAM controller, JTAG UART and chess hardware.
module chess_soc #(
  parameter IMAGE_FILE = "loader_words.hex",
  parameter int IMAGE_WORDS = 256,
  parameter int CHESS = 0
) (
  input logic clk, pll_locked,
  input logic [1:0] KEY,
  output logic [9:0] LEDR,
  output logic [12:0] DRAM_ADDR,
  output logic [1:0] DRAM_BA,
  output logic DRAM_CAS_N, DRAM_RAS_N, DRAM_WE_N, DRAM_CS_N, DRAM_CKE, DRAM_LDQM, DRAM_UDQM,
  output logic [15:0] dq_o,
  output logic dq_oe,
  input logic [15:0] dq_i
);
  import soc_pkg::*;
  // With the chess hardware the RAM is the smaller one in rtl/soc.
  localparam int RAM_WORDS = CHESS != 0 ? 6144 : int'(platform_pkg::RAM_BYTES / 8);

  logic [1:0] key_sync [0:1];
  logic [1:0] lock_sync = 0;
  logic [7:0] por_count = 0;
  logic sdram_rst, system_rst;
  always_ff @(posedge clk) begin
    key_sync[0] <= KEY; key_sync[1] <= key_sync[0];
    lock_sync <= {lock_sync[0], pll_locked};
    if (!lock_sync[1]) por_count <= 0;
    else if (por_count != 8'hff) por_count <= por_count + 8'd1;
  end
  assign sdram_rst = por_count != 8'hff;
  assign system_rst = sdram_rst || !key_sync[1][0];

  logic [13:0] load_index;
  logic [12:0] load_word;
  logic [63:0] rom_q;
  logic load_we, load_from_rom, cpu_rst;
  boot_rom #(.WORDS(IMAGE_WORDS), .INIT_FILE(IMAGE_FILE)) image_rom(.clk(clk),
    .addr(load_index[$clog2(IMAGE_WORDS)-1:0]), .q(rom_q));
  always_ff @(posedge clk) begin
    load_from_rom <= load_index < 14'(IMAGE_WORDS);
    if (system_rst) begin
      load_index <= 0; load_we <= 0; load_word <= 0;
    end else begin
      load_we <= load_index < 14'(RAM_WORDS);
      load_word <= load_index[12:0];
      if (load_index <= 14'(RAM_WORDS)) load_index <= load_index + 14'd1;
    end
  end
  assign cpu_rst = system_rst || load_index <= 14'(RAM_WORDS);

  retire_t trace;
  logic trace_valid, halted, req_valid, req_ready, rsp_valid, rsp_ready, init_done;
  bus2_req_t req;
  bus2_rsp_t rsp;
  cpu_soc #(.PIPELINE(1), .SDRAM(1), .CACHE(1), .JTAG_UART(1), .TENSOR_N(CHESS)) soc(.clk(clk), .rst(cpu_rst),
    .loader_we(load_we), .loader_word(load_word), .loader_data(load_from_rom ? rom_q : 64'b0),
    .trace_valid(trace_valid), .trace(trace), .halted(halted),
    .event_retired(), .event_mem_wait(), .event_arith_wait(), .event_fetch_wait(), .event_load_use(), .event_redirect(),
    .uart_tx(), .uart_rx(1'b1), .cache_enable_init(2'b11),
    .sdram_req_valid(req_valid), .sdram_req_ready(req_ready), .sdram_req(req),
    .sdram_rsp_valid(rsp_valid), .sdram_rsp_ready(rsp_ready), .sdram_rsp(rsp));
  sdram_ctrl ctrl(.clk(clk), .rst(sdram_rst), .bus_rst(cpu_rst),
    .req_valid(req_valid), .req_ready(req_ready), .req(req), .rsp_valid(rsp_valid), .rsp_ready(rsp_ready),
    .rsp(rsp), .init_done(init_done),
    .sdram_cke(DRAM_CKE), .sdram_cs_n(DRAM_CS_N), .sdram_ras_n(DRAM_RAS_N), .sdram_cas_n(DRAM_CAS_N),
    .sdram_we_n(DRAM_WE_N), .sdram_ba(DRAM_BA), .sdram_a(DRAM_ADDR), .sdram_dqm({DRAM_UDQM, DRAM_LDQM}),
    .sdram_dq_o(dq_o), .sdram_dq_oe(dq_oe), .sdram_dq_i(dq_i), .extra_wait(2'b00), .extra_capture(1'b0));

  logic [25:0] heartbeat = 0;
  always_ff @(posedge clk) begin
    heartbeat <= heartbeat + 26'd1;
    LEDR <= {halted, 6'b0, !cpu_rst, init_done, heartbeat[25]};
  end
endmodule
