/* Original compact O32 clock service for revision-pinned resident padding.
 * v0 result, v1 and assembler temporary are caller-saved. Nonzero seeds
 * are mandatory once the existing input mailbox is active. */
.set noreorder
.set noat
.macro entry name,slot
.section .sl_clock_\name,"ax"
.globl sl_clock_\name
sl_clock_\name:
    lui $v1,%hi(sl_clock_state_\name)
    j sl_clock_common
    addiu $v1,$v1,%lo(sl_clock_state_\name)
.endm
entry random,0
entry accuracy,1
entry ai,2
.section .sl_clock_common,"ax"
.globl sl_clock_common
sl_clock_common:
    lw $v0,0($v1)
    beq $v0,$zero,sl_clock_inactive
    lw $at,4($v1)
    addiu $at,$at,1
    teqi $at,0
    j sl_clock_shift
    sw $at,4($v1)
.section .sl_clock_shift,"ax"
.globl sl_clock_shift
sl_clock_shift:
    sll $at,$v0,13
    j sl_clock_store
    xor $v0,$v0,$at
.section .sl_clock_store,"ax"
.globl sl_clock_store
sl_clock_store:
    srl $at,$v0,17
    j sl_clock_increment
    xor $v0,$v0,$at
.section .sl_clock_increment,"ax"
.globl sl_clock_increment
sl_clock_increment:
    sll $at,$v0,5
    j sl_clock_return
    xor $v0,$v0,$at
.section .sl_clock_return,"ax"
.globl sl_clock_return
sl_clock_return:
    jr $ra
    sw $v0,0($v1)
.section .sl_clock_inactive,"ax"
.globl sl_clock_inactive
sl_clock_inactive:
    lui $at,0x8000
    j sl_clock_inactive_finish
    lw $at,0x05b0($at)
.section .sl_clock_inactive_finish,"ax"
.globl sl_clock_inactive_finish
sl_clock_inactive_finish:
    beq $at,$zero,sl_original_count
    nop
    break 0
