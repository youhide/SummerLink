/* Original emulator-only controller diagnostic tail wrapper.
 * Mailbox: token, two packed big-endian OSContPad words, last consumed token.
 * Both tokens zero: inert. Otherwise token must equal last+1 and be nonzero;
 * after copying both values, store token as last. Replayed, skipped or zero
 * tokens after activation trap. No game tick gate or physical transport. */
.set noreorder
.set noat
.text
.globl sl_stadium_override
.ent sl_stadium_override
sl_stadium_override:
    addiu   $sp,$sp,-32
    .word   0xffa80000 /* sd t0,0(sp) */
    .word   0xffa90008 /* sd t1,8(sp) */
    .word   0xffaa0010 /* sd t2,16(sp) */
    lui     $t0,%hi(sl_diagnostic_mailbox)
    lw      $t1,%lo(sl_diagnostic_mailbox)($t0)
    lw      $t2,%lo(sl_diagnostic_mailbox+12)($t0)
    beq     $t1,$zero,sl_diagnostic_inactive
    nop
    addiu   $t2,$t2,1
    bne     $t1,$t2,sl_diagnostic_trap
    lui     $t2,%hi(sl_controller_pads)
    lw      $t1,%lo(sl_diagnostic_mailbox+4)($t0)
    sw      $t1,%lo(sl_controller_pads)($t2)
    lw      $t1,%lo(sl_diagnostic_mailbox+8)($t0)
    swl     $t1,%lo(sl_controller_pads+6)($t2)
    swr     $t1,%lo(sl_controller_pads+9)($t2)
    lw      $t1,%lo(sl_diagnostic_mailbox)($t0)
    sw      $t1,%lo(sl_diagnostic_mailbox+12)($t0)
sl_diagnostic_restore:
    .word   0xdfa80000 /* ld t0,0(sp) */
    .word   0xdfa90008 /* ld t1,8(sp) */
    .word   0xdfaa0010 /* ld t2,16(sp) */
    j       sl_original_queue_release
    addiu   $sp,$sp,32
.end sl_stadium_override
.section .text.inactive,"ax"
.globl sl_diagnostic_inactive
.ent sl_diagnostic_inactive
sl_diagnostic_inactive:
    bne     $t2,$zero,sl_diagnostic_trap
    nop
    j       sl_diagnostic_restore
    nop
.end sl_diagnostic_inactive
.section .text.trap,"ax"
.globl sl_diagnostic_trap
.ent sl_diagnostic_trap
sl_diagnostic_trap:
    break   0
    nop
.end sl_diagnostic_trap
