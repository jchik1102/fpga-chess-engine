/* Memory layout of the resident loader. */
ENTRY(_start)
SECTIONS {
  . = 0x80000000 + RAM_BYTES - 0x800;
  .text : { KEEP(*(.text.init)) . = ALIGN(8); loader_begin = .; KEEP(*(.text.resident)) *(.text .text.*) *(.rodata .rodata.* .srodata .srodata.*) . = ALIGN(8); loader_end = .; }
  ASSERT(loader_end <= 0x80000000 + RAM_BYTES - 0x200, "Less than 512 bytes left for the loader's stack")
  /DISCARD/ : { *(.comment) *(.riscv.attributes) *(.note*) *(.eh_frame*) }
}
