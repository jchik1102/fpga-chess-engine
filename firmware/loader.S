/* Startup code that moves the loader to the end of RAM and starts it. */
.option norvc
.option norelax
.section .text.init
.globl _start
_start:
    la t0, loader_begin
    ld t1, final_begin
    ld t2, final_end
1:  ld t4, 0(t0)
    sd t4, 0(t1)
    addi t0, t0, 8
    addi t1, t1, 8
    bltu t1, t2, 1b
    fence.i
    ld t0, final_begin
    jr t0
.balign 8
final_begin: .dword loader_begin
final_end:   .dword loader_end
.section .text.resident
.globl resident
resident:
    li sp, 0x80000000 + RAM_BYTES
    call loader
    fence.i
    li t0, 0x80000000
    jr t0
