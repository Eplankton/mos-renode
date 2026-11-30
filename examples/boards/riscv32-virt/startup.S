/*
 * Minimal machine-mode startup for Renode's RISC-V32 Virtual (2 harts).
 *
 * The image is loaded straight into RAM, so .data needs no copy.
 *
 * Every hart gets its interrupt stack, __stack_top - hartid * __stack_size,
 * also put in `mscratch` (the SMP trap entry switches to it).
 *
 * Hart 0 clears .bss, runs the C++ constructors and calls main(). The other
 * harts wait with interrupts masked until the kernel sets their bit in
 * `mos_hart_release` and raises their machine software interrupt
 * (Arch::start_cpu), then enter mos_secondary_entry(). In a single-core
 * build that symbol does not exist and they stay parked.
 *
 * Traps before the scheduler starts land in `early_trap` (a stop);
 * Arch::sched_init() installs the kernel trap vector.
 */

#define CLINT_BASE 0x02000000

    .section .init, "ax", @progbits
    .globl _start
    .type  _start, @function
_start:
    .option push
    .option norelax
    la      gp, __global_pointer$
    .option pop

    csrw    mie, zero
    csrci   mstatus, 8
    la      t0, early_trap
    csrw    mtvec, t0

    /* Interrupt stack of this hart */
    csrr    a0, mhartid
    lui     t1, %hi(__stack_size)
    addi    t1, t1, %lo(__stack_size)
    mul     t1, t1, a0
    la      sp, __stack_top
    sub     sp, sp, t1
    csrw    mscratch, sp

    bnez    a0, secondary

    /* Clear .bss */
    la      a0, __bss_start
    la      a1, __bss_end
3:  bgeu    a0, a1, 4f
    sw      zero, 0(a0)
    addi    a0, a0, 4
    j       3b

4:  call    __libc_init_array

    /* Like PRIMASK=0 after a Cortex-M reset: globally enabled, but no source
     * is enabled in `mie` until Arch::sched_init(), so nothing is taken yet. */
    csrsi   mstatus, 8
    call    main
5:  wfi
    j       5b

    /* a0 = hartid. WFI wakes on the pending software interrupt even with
     * mstatus.MIE clear, so nothing is taken here. */
secondary:
    li      t0, 8                   /* mie.MSIE */
    csrw    mie, t0
    li      t3, 1
    sll     t3, t3, a0              /* This hart's release bit */
6:  wfi
    lw      t0, mos_hart_release
    and     t0, t0, t3
    beqz    t0, 6b

    li      t0, CLINT_BASE          /* Acknowledge: msip[hartid] = 0 */
    slli    t1, a0, 2
    add     t0, t0, t1
    sw      zero, 0(t0)
    csrw    mie, zero

    .weak   mos_secondary_entry
    la      t0, mos_secondary_entry
    beqz    t0, 7f
    jr      t0
7:  wfi
    j       7b
    .size  _start, . - _start

    .balign 4
early_trap:
    wfi
    j       early_trap

    /* Set by the kernel (Arch::start_cpu): bit n releases hart n */
    .data
    .balign 4
    .globl  mos_hart_release
mos_hart_release:
    .word   0

    /* Called by __libc_init_array / exit; the init_array does the work. */
    .text
    .globl _init
    .globl _fini
_init:
_fini:
    ret
