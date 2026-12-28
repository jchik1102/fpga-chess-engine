#!/bin/bash
# Runs the formal proofs with SymbiYosys.
cd "$(dirname "$0")/.." || exit 1
source ~/oss-cad-suite/environment
mkdir -p build/formal_pkg results/formal
{ sed '/function automatic/,$d' ../riscv-soc/rtl/soc/soc_pkg.sv; echo endpackage; } > build/formal_pkg/soc_pkg.sv
sed -e 's/output soc_pkg::bus_rsp_t rsp$/output soc_pkg::bus_rsp_t rsp, output logic f_pending, f_waiting, f_take, f_ready, output logic [15:0] f_score, output logic [31:0] f_nodes, output logic [18:3] f_at, output logic [3:0] f_command, output logic f_next, f_list, f_wants_pair, output logic [63:0] f_pair/' \
    -e 's/^endmodule/  assign f_pending = pending; assign f_waiting = waiting; assign f_take = take; assign f_ready = ready; assign f_score = score; assign f_nodes = nodes; assign f_at = at; assign f_command = data[3:0]; assign f_next = answer \&\& wants_pair; assign f_list = take \&\& at[18:16] == 0 \&\& at[5]; assign f_pair = pair; assign f_wants_pair = wants_pair;\nendmodule/' \
    rtl/tensor_port.sv > build/formal_pkg/tensor_port.sv
sby -f --prefix build/formal_port formal/port.sby 2>&1 | grep -E "ERROR|DONE|summary|Assert|error|reached" > results/formal/port.log
grep -E "ERROR|DONE|Assert|reached" results/formal/port.log
