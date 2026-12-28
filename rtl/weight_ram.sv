// A 1024-byte memory with one read/write port and one read port in a single M9K block.
module weight_ram (
  input logic clk, we,
  input logic [9:0] a, b,
  input logic [7:0] d,
  output logic [7:0] qa, qb
);
`ifdef ALTERA_RESERVED_QIS
  altsyncram #(.operation_mode("BIDIR_DUAL_PORT"), .ram_block_type("M9K"), .lpm_type("altsyncram"), .intended_device_family("MAX 10"),
    .width_a(8), .widthad_a(10), .numwords_a(1024), .width_byteena_a(1), .outdata_reg_a("UNREGISTERED"),
    .width_b(8), .widthad_b(10), .numwords_b(1024), .width_byteena_b(1), .outdata_reg_b("UNREGISTERED"),
    .address_reg_b("CLOCK0"), .indata_reg_b("CLOCK0"), .wrcontrol_wraddress_reg_b("CLOCK0"),
    .read_during_write_mode_mixed_ports("DONT_CARE"), .power_up_uninitialized("FALSE"))
  ram (.clock0(clk), .address_a(a), .data_a(d), .wren_a(we), .q_a(qa), .address_b(b), .data_b(8'd0), .wren_b(1'b0), .q_b(qb),
    .aclr0(1'b0), .aclr1(1'b0), .addressstall_a(1'b0), .addressstall_b(1'b0), .byteena_a(1'b1), .byteena_b(1'b1), .clock1(1'b1),
    .clocken0(1'b1), .clocken1(1'b1), .clocken2(1'b1), .clocken3(1'b1), .eccstatus(), .rden_a(1'b1), .rden_b(1'b1));
`else
  logic [7:0] data [0:1023];
  always_ff @(posedge clk) begin
    if (we) data[a] <= d;
    qa <= data[a];
    qb <= data[b];
  end
`endif
endmodule
