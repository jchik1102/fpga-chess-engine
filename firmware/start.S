/* Startup code of the engine on the board. */
.option norvc
.option norelax
.section .text.init
.globl _start
_start:
    la sp, __stack_top
    la t0, __uci_load
    la t1, __uci_start
    la t2, __uci_end
3:  bgeu t1, t2, 4f
    ld t3, 0(t0)
    sd t3, 0(t1)
    addi t0, t0, 8
    addi t1, t1, 8
    j 3b
4:  fence.i
    la t0, __bss_start
    la t1, __bss_end
1:  bgeu t0, t1, 2f
    sd zero, 0(t0)
    addi t0, t0, 8
    j 1b
2:  la t1, __stack_top              # fill the stack, so that its use can be measured
    li t2, 0x5a5a5a5a5a5a5a5a
5:  bgeu t0, t1, 6f
    sd t2, 0(t0)
    addi t0, t0, 8
    j 5b
6:  la t0, trap_entry
    csrw mtvec, t0
    call board_main
.globl leave
leave:
    la t0, __loader
    jr t0
.balign 4
trap_entry:
    la sp, __stack_top
    csrr a0, mcause
    csrr a1, mepc
    csrr a2, mtval
    call board_trap
    j leave
