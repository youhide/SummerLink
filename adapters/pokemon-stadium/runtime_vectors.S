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
.globl sl_runtime_outcome_vector
sl_runtime_outcome_vector:
    j sl_runtime_outcome_gate
    nop
.globl sl_runtime_end_vector
sl_runtime_end_vector:
    j sl_runtime_end_gate
    nop
.globl sl_runtime_action_vector
sl_runtime_action_vector:
    j sl_runtime_action_gate
    nop
.globl sl_runtime_collect0_vector
sl_runtime_collect0_vector:
    j sl_runtime_collect0_gate
    nop
.globl sl_runtime_collect1_vector
sl_runtime_collect1_vector:
    j sl_runtime_collect1_gate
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

/* Original render call remains intact. Derive active overlay base from its
 * actual relocated return address, then observe winner without mutation. */
.globl sl_runtime_outcome_gate
sl_runtime_outcome_gate:
    addiu $sp,$sp,-80
    .word 0xffbf0030 /* sd ra,48(sp) */
    jal sl_original_render_root
    nop
    .word 0xffa20038 /* sd v0,56(sp) */
    .word 0xffa30040 /* sd v1,64(sp) */
    .word 0xdfa40030 /* ld a0,48(sp) */
    jal sl_retail_capture_outcome
    addiu $a0,$a0,-0xf30
    .word 0xdfa20038 /* ld v0,56(sp) */
    .word 0xdfa30040 /* ld v1,64(sp) */
    .word 0xdfbf0030 /* ld ra,48(sp) */
    jr $ra
    addiu $sp,$sp,80

/* The resident game returns from its battle fragment before freeing it. */
.globl sl_runtime_end_gate
sl_runtime_end_gate:
    addiu $sp,$sp,-32
    .word 0xffa40010 /* sd a0,16(sp) */
    .word 0xffbf0018 /* sd ra,24(sp) */
    jal sl_retail_mark_end
    nop
    bltz $v0,sl_runtime_stop
    nop
    .word 0xdfa40010 /* ld a0,16(sp) */
    .word 0xdfbf0018 /* ld ra,24(sp) */
    j sl_original_pool_pop
    addiu $sp,$sp,32

/* Original local fragment callsites have known return offsets. */
sl_runtime_collect0_gate:
    ori $t0,$zero,0xf938
    j sl_retail_collect_proxy
    subu $a2,$ra,$t0
sl_runtime_collect1_gate:
    ori $t0,$zero,0xf994
    j sl_retail_collect_proxy
    subu $a2,$ra,$t0

/* Barrier is the first call after both original selections are ready,
 * immediately before the original action commit branches. */
sl_runtime_action_gate:
    addiu $sp,$sp,-32
    .word 0xffbf0018 /* sd ra,24(sp) */
    ori $t0,$zero,0xf9c0
    subu $a0,$ra,$t0
    jal sl_retail_commit_barrier
    nop
    bltz $v0,sl_runtime_stop
    nop
    .word 0xdfbf0018 /* ld ra,24(sp) */
    addiu $t9,$ra,-0x2cb4 /* original relocated countdown check */
    jalr $t9
    nop
    .word 0xdfbf0018 /* ld ra,24(sp) */
    jr $ra
    addiu $sp,$sp,32
