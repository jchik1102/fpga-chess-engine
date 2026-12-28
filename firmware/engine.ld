/* Memory layout of the engine in on-chip RAM and SDRAM. */
MEMORY { RAM (rwx) : ORIGIN = 0x80000000, LENGTH = 0xf800
         COLD (rw) : ORIGIN = 0x90000000, LENGTH = 0x100000 }
ENTRY(_start)
SECTIONS {
  .text : { KEEP(*(.text.init)) *(EXCLUDE_FILE(*uci.o) .text EXCLUDE_FILE(*uci.o) .text.*) } > RAM
  .rodata : { *(EXCLUDE_FILE(*uci.o) .rodata EXCLUDE_FILE(*uci.o) .rodata.* EXCLUDE_FILE(*uci.o) .rodata.* .srodata) } > RAM
  .data : ALIGN(8) { *(.data .data.* .sdata .sdata.*) . = ALIGN(8); } > RAM
  .uci : ALIGN(8) { __uci_start = .; *uci.o(.text .text.* .rodata .rodata.* .srodata .srodata.*) . = ALIGN(8); __uci_end = .; } > COLD AT > RAM
  __uci_load = LOADADDR(.uci);
  .bss __uci_load (NOLOAD) : ALIGN(8) { __bss_start = .; *(.sbss .sbss.* .bss .bss.*) *(COMMON) . = ALIGN(8); __bss_end = .; } > RAM
  .cold (NOLOAD) : { *(.cold) } > COLD
  __stack_top = ORIGIN(RAM) + LENGTH(RAM);
  ASSERT(__bss_end <= __stack_top - STACK_BYTES, "Not enough RAM left for the stack")
  /DISCARD/ : { *(.comment) *(.riscv.attributes) *(.note*) *(.eh_frame*) }
}
