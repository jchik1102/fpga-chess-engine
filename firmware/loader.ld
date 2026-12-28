/* Memory layout of the resident loader. */
ENTRY(_start)
SECTIONS {
  . = 0x8000f800;
  .text : { KEEP(*(.text.init)) . = ALIGN(8); loader_begin = .; KEEP(*(.text.resident)) *(.text .text.*) *(.rodata .rodata.* .srodata .srodata.*) . = ALIGN(8); loader_end = .; }
  ASSERT(loader_end <= 0x8000fe00, "Less than 512 bytes left for the loader's stack")
  /DISCARD/ : { *(.comment) *(.riscv.attributes) *(.note*) *(.eh_frame*) }
}
