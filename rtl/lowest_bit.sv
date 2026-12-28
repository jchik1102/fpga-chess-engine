// Finds the lowest set bit of a 64-bit word.
module lowest_bit (
  input logic [63:0] bits,
  output logic any,
  output logic [5:0] index
);
  logic [7:0] row_any, row;
  function automatic logic [2:0] first(input logic [7:0] b);
    casez (b)
      8'b???????1: return 3'd0;
      8'b??????10: return 3'd1;
      8'b?????100: return 3'd2;
      8'b????1000: return 3'd3;
      8'b???10000: return 3'd4;
      8'b??100000: return 3'd5;
      8'b?1000000: return 3'd6;
      default: return 3'd7;
    endcase
  endfunction
  always_comb begin
    for (int i = 0; i < 8; i++) row_any[i] = |bits[8*i +: 8];
    any = |row_any;
    index[5:3] = first(row_any);
    row = bits[{index[5:3], 3'b000} +: 8];
    index[2:0] = first(row);
  end
endmodule
