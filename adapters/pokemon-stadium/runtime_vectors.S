.set noreorder
.set noat
.section .sl_vectors,"ax"
.globl sl_runtime_boot_vector
sl_runtime_boot_vector:
    j sl_retail_boot
    nop
.globl sl_runtime_poll_vector
sl_runtime_poll_vector:
    j sl_runtime_poll_gate
    nop
.text
.globl sl_runtime_poll_gate
sl_runtime_poll_gate:
    addiu $sp,$sp,-64
    .word 0xffa40010 /* sd a0,16(sp) */
    .word 0xffa50018 /* sd a1,24(sp) */
    .word 0xffa60020 /* sd a2,32(sp) */
    .word 0xffa70028 /* sd a3,40(sp) */
    .word 0xffbf0030 /* sd ra,48(sp) */
    lui $a0,0x800a
    jal sl_retail_poll
    ori $a0,$a0,0x7510
    bltz $v0,sl_runtime_stop
    nop
    .word 0xdfa40010 /* ld a0,16(sp) */
    .word 0xdfa50018 /* ld a1,24(sp) */
    .word 0xdfa60020 /* ld a2,32(sp) */
    .word 0xdfa70028 /* ld a3,40(sp) */
    .word 0xdfbf0030 /* ld ra,48(sp) */
    j sl_original_queue_release
    addiu $sp,$sp,64
.globl sl_runtime_stop
sl_runtime_stop:
    break 0
    nop
