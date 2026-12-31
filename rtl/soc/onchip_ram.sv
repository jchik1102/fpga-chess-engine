// riscv-soc's on-chip RAM with 48 KB instead of 64 KB and a second port, which only reads, for fetching instructions.
module ram_bytes #(parameter int BITS = 12) (
  input logic clk, we,
  input logic [BITS-1:0] a, b,
  input logic [7:0] d,
  output logic [7:0] qa, qb
);
`ifdef ALTERA_RESERVED_QIS
  altsyncram #(.operation_mode("BIDIR_DUAL_PORT"), .ram_block_type("M9K"), .lpm_type("altsyncram"), .intended_device_family("MAX 10"),
    .width_a(8), .widthad_a(BITS), .numwords_a(1 << BITS), .width_byteena_a(1), .outdata_reg_a("UNREGISTERED"),
    .width_b(8), .widthad_b(BITS), .numwords_b(1 << BITS), .width_byteena_b(1), .outdata_reg_b("UNREGISTERED"),
    .address_reg_b("CLOCK0"), .indata_reg_b("CLOCK0"), .wrcontrol_wraddress_reg_b("CLOCK0"),
    .read_during_write_mode_mixed_ports("DONT_CARE"), .power_up_uninitialized("FALSE"))
  ram (.clock0(clk), .address_a(a), .data_a(d), .wren_a(we), .q_a(qa), .address_b(b), .data_b(8'd0), .wren_b(1'b0), .q_b(qb),
    .aclr0(1'b0), .aclr1(1'b0), .addressstall_a(1'b0), .addressstall_b(1'b0), .byteena_a(1'b1), .byteena_b(1'b1), .clock1(1'b1),
    .clocken0(1'b1), .clocken1(1'b1), .clocken2(1'b1), .clocken3(1'b1), .eccstatus(), .rden_a(1'b1), .rden_b(1'b1));
`else
  logic [7:0] data [0:(1<<BITS)-1];
  always_ff @(posedge clk) begin
    if (we) data[a] <= d;
    qa <= data[a];
    // The block gives no defined value when the other port writes the same word, so the simulation gives a wrong one.
    qb <= we && a == b ? 8'hff : data[b];
  end
`endif
endmodule

module onchip_ram #(
  parameter logic [63:0] BASE = platform_pkg::RAM_BASE,
  parameter int BYTES = 49152  // fixed by the two memories below
) (
  input logic clk, rst,
  input logic req_valid,
  output logic req_ready,
  input soc_pkg::bus_req_t req,
  output logic rsp_valid,
  input logic rsp_ready,
  output soc_pkg::bus_rsp_t rsp,
  input logic fetch_req_valid,
  output logic fetch_req_ready,
  input soc_pkg::bus_req_t fetch_req,
  output logic fetch_rsp_valid,
  input logic fetch_rsp_ready,
  output soc_pkg::bus_rsp_t fetch_rsp,
  input logic loader_we,
  input logic [$clog2(BYTES/8)-1:0] loader_word,
  input logic [63:0] loader_data
);
  localparam int WORD_BITS = $clog2(BYTES/8);
  logic [63:0] read_data;
  logic [7:0] read_mask;
  logic accepted, valid_address;
  logic [WORD_BITS-1:0] word_address, port_address, held_word;
  logic write_enable;
  logic [63:0] write_data;
  logic [7:0] write_mask;
  assign accepted = req_valid && req_ready;
  assign valid_address = req.addr >= BASE && req.addr <= BASE + BYTES - 8 && req.addr[2:0] == 0;
  assign word_address = WORD_BITS'((req.addr - BASE) >> 3);
  assign port_address = rst ? loader_word : (rsp_valid ? held_word : word_address);
  assign write_enable = rst ? loader_we : accepted && valid_address && req.write;
  assign write_data = rst ? loader_data : req.wdata;
  assign write_mask = rst ? 8'hff : req.mask;
  assign req_ready = !rst && !rsp_valid;
  logic fetch_accepted, fetch_valid_address;
  logic [WORD_BITS-1:0] fetch_address, fetch_held;
  assign fetch_req_ready = !rst && !fetch_rsp_valid;
  assign fetch_accepted = fetch_req_valid && fetch_req_ready;
  assign fetch_valid_address = fetch_req.addr >= BASE && fetch_req.addr <= BASE + BYTES - 8 && fetch_req.addr[2:0] == 0;
  assign fetch_address = fetch_rsp_valid ? fetch_held : WORD_BITS'((fetch_req.addr - BASE) >> 3);
  always_ff @(posedge clk) begin
    if (rst) begin fetch_rsp_valid <= 0; fetch_rsp.error <= 0; fetch_held <= 0; end
    else if (fetch_accepted) begin fetch_rsp_valid <= 1; fetch_held <= fetch_address; fetch_rsp.error <= !fetch_valid_address; end
    else if (fetch_rsp_ready) fetch_rsp_valid <= 0;
  end
  // Two memories per byte, of 4,096 and 2,048 words, because the size of a memory block is a power of two.
  logic high, fetch_high;
  always_ff @(posedge clk) begin high <= port_address[WORD_BITS-1]; fetch_high <= fetch_address[WORD_BITS-1]; end
  genvar lane;
  generate for (lane = 0; lane < 8; lane = lane + 1) begin : lanes
    logic [7:0] low_q, high_q, fetch_low_q, fetch_high_q;
    wire we = write_enable && write_mask[lane];
    ram_bytes #(.BITS(12)) low_data(.clk(clk), .we(we && !port_address[WORD_BITS-1]), .a(port_address[11:0]), .b(fetch_address[11:0]),
      .d(write_data[lane*8 +: 8]), .qa(low_q), .qb(fetch_low_q));
    ram_bytes #(.BITS(11)) high_data(.clk(clk), .we(we && port_address[WORD_BITS-1]), .a(port_address[10:0]), .b(fetch_address[10:0]),
      .d(write_data[lane*8 +: 8]), .qa(high_q), .qb(fetch_high_q));
    assign read_data[lane*8 +: 8] = high ? high_q : low_q;
    assign rsp.rdata[lane*8 +: 8] = read_mask[lane] ? read_data[lane*8 +: 8] : 8'b0;
    assign fetch_rsp.rdata[lane*8 +: 8] = fetch_rsp.error ? 8'b0 : fetch_high ? fetch_high_q : fetch_low_q;
  end endgenerate
  always_ff @(posedge clk) begin
    if (rst) begin
      rsp_valid <= 0;
      rsp.error <= 0;
      read_mask <= 0;
      held_word <= 0;
    end else begin
      if (rsp_valid && rsp_ready) rsp_valid <= 0;
      if (accepted) begin
        held_word <= word_address;
        rsp_valid <= 1;
        rsp.error <= !valid_address;
        read_mask <= valid_address && !req.write ? req.mask : 8'b0;
      end
    end
  end
endmodule
