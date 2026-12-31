// riscv-soc's JTAG UART with buffers of 1,024 bytes instead of 2,048.
module jtag_uart_mmio #(
  parameter int FIFO_LOG2 = 10
) (
  input logic clk, rst,
  input logic acc, wr,
  input logic [7:0] offset,
  input logic [63:0] wdata,
  input logic [7:0] mask,
  output logic [63:0] rdata,
  output logic ok,
  output logic irq
);
  logic [7:0] tx_buf [0:7];
  logic [7:0] rx_buf [0:7];
  logic [2:0] tx_head, tx_tail, rx_head, rx_tail;
  logic [3:0] tx_count, rx_count;
  logic [1:0] ctrl;
  logic dropped, tx_full, tx_idle, rx_valid, push_tx, pop_tx, push_rx, pop_rx;

  logic av_address, av_read, av_write, av_waitrequest;
  logic [31:0] av_writedata, av_readdata;
  logic [15:0] credit;
  logic rx_turn;
  typedef enum logic [1:0] {B_IDLE, B_WRITE, B_SPACE, B_READ} bus_t;
  bus_t bus;

  assign tx_full = tx_count == 4'd8;
  assign tx_idle = tx_count == 4'd0;
  assign rx_valid = rx_count != 4'd0;
  assign irq = (ctrl[0] && rx_valid) || (ctrl[1] && tx_idle);
  assign push_tx = acc && wr && offset == 8'h00 && mask[0] && !tx_full;
  assign pop_rx = acc && !wr && offset == 8'h08 && rx_valid;
  assign pop_tx = bus == B_WRITE && !av_waitrequest;
  assign push_rx = bus == B_READ && !av_waitrequest && av_readdata[15];

  always_comb begin
    ok = 1; rdata = 0;
    case (offset)
      8'h00: rdata = 0;
      8'h08: rdata = rx_valid ? {55'b0, 1'b1, rx_buf[rx_head]} : 64'b0;
      8'h10: rdata = {58'b0, dropped, 2'b00, rx_valid, tx_idle, tx_full};
      8'h18: rdata = {62'b0, ctrl};
      8'h20: rdata = 0;
      default: ok = 0;
    endcase
  end

  assign av_address = bus == B_SPACE;
  assign av_write = bus == B_WRITE;
  assign av_read = bus == B_SPACE || bus == B_READ;
  assign av_writedata = {24'b0, tx_buf[tx_head]};

  always_ff @(posedge clk) begin
    if (rst) begin
      tx_head <= 0; tx_tail <= 0; rx_head <= 0; rx_tail <= 0; tx_count <= 0; rx_count <= 0;
      ctrl <= 0; dropped <= 0; credit <= 0; rx_turn <= 0; bus <= B_IDLE;
    end else begin
      if (acc && wr && mask[0]) begin
        if (offset == 8'h00 && tx_full) dropped <= 1;
        if (offset == 8'h10 && wdata[5]) dropped <= 0;
        if (offset == 8'h18) ctrl <= wdata[1:0];
      end
      if (push_tx) begin tx_buf[tx_tail] <= wdata[7:0]; tx_tail <= tx_tail + 3'd1; end
      if (pop_tx) tx_head <= tx_head + 3'd1;
      tx_count <= tx_count + 4'(push_tx) - 4'(pop_tx);
      if (push_rx) begin rx_buf[rx_tail] <= av_readdata[7:0]; rx_tail <= rx_tail + 3'd1; end
      if (pop_rx) rx_head <= rx_head + 3'd1;
      rx_count <= rx_count + 4'(push_rx) - 4'(pop_rx);
      case (bus)
        B_IDLE:
          if (!tx_idle && !(rx_turn && rx_count != 4'd8)) begin
            bus <= credit != 0 ? B_WRITE : B_SPACE; rx_turn <= 1;
          end else if (rx_count != 4'd8) begin
            bus <= B_READ; rx_turn <= 0;
          end
        B_WRITE: if (!av_waitrequest) begin credit <= credit - 16'd1; bus <= B_IDLE; end
        B_SPACE: if (!av_waitrequest) begin credit <= av_readdata[31:16]; bus <= B_IDLE; end
        default: if (!av_waitrequest) bus <= B_IDLE;
      endcase
    end
  end

`ifdef ALTERA_RESERVED_QIS
  altera_avalon_jtag_uart #(
    .writeBufferDepth(1 << FIFO_LOG2), .readBufferDepth(1 << FIFO_LOG2),
    .HEX_WRITE_DEPTH_STR(1 << FIFO_LOG2), .HEX_READ_DEPTH_STR(1 << FIFO_LOG2),
    .WR_WIDTHU(FIFO_LOG2), .RD_WIDTHU(FIFO_LOG2)
  ) link(.clk(clk), .rst_n(!rst), .av_chipselect(av_read || av_write), .av_address(av_address),
    .av_read_n(!av_read), .av_write_n(!av_write), .av_writedata(av_writedata),
    .av_readdata(av_readdata), .av_waitrequest(av_waitrequest), .av_irq());
`else
  jtag_uart_sim #(.FIFO_LOG2(FIFO_LOG2)) link(.clk(clk), .rst(rst), .av_address(av_address),
    .av_read(av_read), .av_write(av_write), .av_writedata(av_writedata),
    .av_readdata(av_readdata), .av_waitrequest(av_waitrequest));
`endif
endmodule

module jtag_uart_sim #(parameter int FIFO_LOG2 = 10) (
  input logic clk, rst,
  input logic av_address, av_read, av_write,
  input logic [31:0] av_writedata,
  output logic [31:0] av_readdata,
  output logic av_waitrequest
);
  localparam int DEPTH = 1 << FIFO_LOG2;
  logic [7:0] wmem [0:DEPTH-1];
  logic [7:0] rmem [0:DEPTH-1];
  logic [FIFO_LOG2-1:0] whead, wtail, rhead, rtail;
  logic [FIFO_LOG2:0] wcount, rcount;
  logic fifo_wr, read_0, rvalid, request, pop, host_push, host_pop;
  logic [7:0] q;
  logic [31:0] dropped;

  logic host_wr = 0, host_rd = 0;
  logic [7:0] host_wdata = 0;
  logic host_full, host_empty;
  logic [7:0] host_rdata;
  assign host_full = rcount == (FIFO_LOG2+1)'(DEPTH);
  assign host_empty = wcount == 0;
  assign host_rdata = wmem[whead];
  assign host_push = host_wr && !host_full;
  assign host_pop = host_rd && !host_empty;

  assign request = (av_read || av_write) && av_waitrequest;
  assign pop = request && av_read && !av_address && rcount != 0;
  assign av_readdata = read_0 ? {16'b0, rvalid, 7'b0, q} : {16'(DEPTH) - 16'(wcount), 16'b0};
  always_ff @(posedge clk) begin
    if (rst) begin
      whead <= 0; wtail <= 0; rhead <= 0; rtail <= 0; wcount <= 0; rcount <= 0; dropped <= 0;
      fifo_wr <= 0; read_0 <= 0; rvalid <= 0; q <= 0; av_waitrequest <= 1;
    end else begin
      av_waitrequest <= !request;
      read_0 <= request && av_read && !av_address;
      fifo_wr <= request && av_write && !av_address && wcount != (FIFO_LOG2+1)'(DEPTH);
      if (request && av_write && !av_address && wcount == (FIFO_LOG2+1)'(DEPTH)) dropped <= dropped + 1;
      if (request && av_read && !av_address) rvalid <= rcount != 0;
      if (pop) begin q <= rmem[rhead]; rhead <= rhead + 1'b1; end
      if (host_push) begin rmem[rtail] <= host_wdata; rtail <= rtail + 1'b1; end
      rcount <= rcount + (FIFO_LOG2+1)'(host_push) - (FIFO_LOG2+1)'(pop);
      if (fifo_wr) begin wmem[wtail] <= av_writedata[7:0]; wtail <= wtail + 1'b1; end
      if (host_pop) whead <= whead + 1'b1;
      wcount <= wcount + (FIFO_LOG2+1)'(fifo_wr) - (FIFO_LOG2+1)'(host_pop);
    end
  end
endmodule
