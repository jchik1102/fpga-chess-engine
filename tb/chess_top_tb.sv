// XSim testbench of the chess computer's top level with an SDRAM model.
`timescale 1ns/1ps
module chess_top_tb #(parameter int CHESS = 0);
  logic clk = 0;
  always #10 clk = ~clk;
  logic [1:0] KEY = 2'b11;
  logic [9:0] SW = 0, LEDR;
  logic [7:0] HEX0, HEX1, HEX2, HEX3, HEX4, HEX5;
  logic [12:0] DRAM_ADDR;
  logic [1:0] DRAM_BA;
  logic DRAM_CAS_N, DRAM_RAS_N, DRAM_WE_N, DRAM_CS_N, DRAM_CKE, DRAM_CLK, DRAM_LDQM, DRAM_UDQM;
  wire [15:0] DRAM_DQ;
  chess_top #(.IMAGE_FILE("engine_words.hex"), .IMAGE_WORDS(4096), .CHESS(CHESS)) dut(.MAX10_CLK1_50(clk), .*);
  sdram_model sdram(.clk(DRAM_CLK), .cke(DRAM_CKE), .cs_n(DRAM_CS_N), .ras_n(DRAM_RAS_N), .cas_n(DRAM_CAS_N),
    .we_n(DRAM_WE_N), .ba(DRAM_BA), .a(DRAM_ADDR), .dqm({DRAM_UDQM, DRAM_LDQM}), .dq(DRAM_DQ));
  genvar i;
  generate if (CHESS != 0) begin : net
    for (i = 0; i < CHESS; i = i + 1) begin : w
      initial $readmemh($sformatf("weight%0d.hex", i), dut.computer.soc.pipeline.tensor.port.unit.network.value[i].weights.data);
    end
    for (i = 0; i < 2; i = i + 1) begin : o
      initial $readmemh($sformatf("out%0d.hex", i), dut.computer.soc.pipeline.tensor.port.unit.network.out_ram[i].out_weights);
    end
    initial $readmemh("bias.hex", dut.computer.soc.pipeline.tensor.port.unit.network.out_bias);
  end endgenerate
  int script, value, out;
  string line = "";
  bit ready = 0, done = 0;
  always @(negedge dut.clk) begin
    dut.computer.soc.pipeline.jtag_serial.port.link.host_rd = 0;
    if (!dut.computer.cpu_rst && !dut.computer.soc.pipeline.jtag_serial.port.link.host_empty) begin
      automatic byte c = dut.computer.soc.pipeline.jtag_serial.port.link.host_rdata;
      dut.computer.soc.pipeline.jtag_serial.port.link.host_rd = 1;
      if (c == "\n") begin
        $fdisplay(out, "%s", line);
        if (line == "READY") ready = 1;
        if (line.len() > 8 && line.substr(0, 7) == "bestmove") done = 1;
        line = "";
      end else line = {line, string'(c)};
    end
    if (dut.computer.halted) $fatal(1, "CPU halted");
  end
  initial begin
    out = $fopen("board.txt", "w");
    script = $fopen("pc.hex", "r");
    if (script == 0) $fatal(1, "pc.hex missing");
    wait (dut.computer.cpu_rst === 1'b0);
    while ($fscanf(script, "%h", value) == 1) begin
      if (value == 'h100) wait (ready);
      else begin
        @(negedge dut.clk);
        while (dut.computer.soc.pipeline.jtag_serial.port.link.host_full) @(negedge dut.clk);
        dut.computer.soc.pipeline.jtag_serial.port.link.host_wr = 1;
        dut.computer.soc.pipeline.jtag_serial.port.link.host_wdata = 8'(value);
        @(negedge dut.clk) dut.computer.soc.pipeline.jtag_serial.port.link.host_wr = 0;
      end
    end
    fork
      wait (done);
      begin repeat (3000000) @(negedge dut.clk); $fatal(1, "No answer"); end
    join_any
    disable fork;
    if (sdram.errors) $fatal(1, "SDRAM model reported %0d errors", sdram.errors);
    if (sdram.n_read == 0 || sdram.n_write == 0) $fatal(1, "SDRAM unused");
    if (dut.computer.soc.pipeline.jtag_serial.port.link.dropped != 0) $fatal(1, "Bytes written to a full JTAG FIFO");
    $display("CHESS_TOP_TB_PASS cycles=%0d sdram reads=%0d writes=%0d", $time / 20, sdram.n_read, sdram.n_write);
    $fclose(out);
    $finish;
  end
endmodule
