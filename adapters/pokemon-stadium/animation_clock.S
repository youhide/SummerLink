/* Original fourth-domain dispatch. Cosmetic animation randomness must not
 * consume any battle/accuracy/AI generator state. */
.set noreorder
.set noat
.section .sl_animation,"ax"
.globl sl_animation_clock
sl_animation_clock:
    lui $v1,%hi(sl_animation_state)
    j sl_clock_common
    addiu $v1,$v1,%lo(sl_animation_state)
