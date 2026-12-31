# Quartus build of the chess computer for the DE10-Lite.
package require ::quartus::project
package require ::quartus::flow
set root [file normalize [file join [file dirname [info script]] ..]]
set soc [file normalize [file join $root .. riscv-soc]]
set seed [lindex $quartus(args) 0]
if {$seed eq ""} {set seed 4}
set chess [lindex $quartus(args) 1]
if {$chess eq ""} {set chess 0}
set name chess${chess}_s$seed
set out [file join $root build $name]
file mkdir $out
file copy -force [file join $root build fw [expr {$chess ? "loader_words_hw.hex" : "loader_words.hex"}]] [file join $out loader_words.hex]
cd $out
project_new $name -overwrite
set_global_assignment -name FAMILY "MAX 10"
set_global_assignment -name DEVICE 10M50DAF484C7G
set_global_assignment -name VERILOG_MACRO "SYNTHESIS=1"
set_global_assignment -name TOP_LEVEL_ENTITY chess_top
set_global_assignment -name PROJECT_OUTPUT_DIRECTORY output_files
set_global_assignment -name NUM_PARALLEL_PROCESSORS 4
set_global_assignment -name INTERNAL_FLASH_UPDATE_MODE "SINGLE IMAGE WITH ERAM"
set_global_assignment -name STRATIX_DEVICE_IO_STANDARD "3.3-V LVTTL"
set_global_assignment -name RESERVE_ALL_UNUSED_PINS "AS INPUT TRI-STATED"
set_global_assignment -name SEED $seed
foreach source {soc/platform_pkg soc/soc_pkg core/core_pkg core/decoder core/alu core/load_store core/regfile core/mul_iter
                core/div_iter core/muldiv_unit core/csr_file core/core_multicycle core/core_pipeline soc/bus_arbiter
                soc/bus_decoder soc/mmio_bus peripherals/uart peripherals/jtag_uart_mmio peripherals/timer
                peripherals/perf_counters peripherals/irq_ctrl memory/cache memory/cache_regs soc/burst_arbiter
                memory/onchip_ram memory/sdram_ctrl memory/boot_rom soc/cpu_soc} {
    set own [file join $root rtl soc [file tail $source].sv]
    set_global_assignment -name SYSTEMVERILOG_FILE [expr {$chess && [file exists $own] ? $own : [file join $soc rtl $source.sv]}]
}
set_global_assignment -name SYSTEMVERILOG_FILE [file join $soc fpga de10_lite sdram_pll.sv]
set ip [file normalize [file join $quartus(quartus_rootpath) .. ip altera sopc_builder_ip altera_avalon_jtag_uart]]
foreach source {altera_avalon_jtag_uart altera_avalon_jtag_uart_scfifo_r altera_avalon_jtag_uart_scfifo_w} {
    set_global_assignment -name SYSTEMVERILOG_FILE [file join $ip $source.sv]
}
if {$chess} {
    set_global_assignment -name SYSTEMVERILOG_FILE [file join $root rtl chess_pkg.sv]
    foreach path [lsort [glob [file join $root rtl *.sv]]] {
        if {[lsearch {chess_pkg.sv chess_soc.sv chess_top.sv} [file tail $path]] < 0} {set_global_assignment -name SYSTEMVERILOG_FILE $path}
    }
    set_parameter -name CHESS $chess
}
set_global_assignment -name SYSTEMVERILOG_FILE [file join $root rtl chess_soc.sv]
set_global_assignment -name SYSTEMVERILOG_FILE [file join $root rtl chess_top.sv]
set_global_assignment -name SDC_FILE [file join $soc fpga de10_lite de10_lite.sdc]
set_parameter -name IMAGE_FILE "\"[file join $out loader_words.hex]\""
source [file join $soc fpga de10_lite de10_lite_pins.tcl]
export_assignments
execute_flow -compile
project_close
puts "CHESS_BUILD_DONE: $name"
