/* Original MIPS III counter replacement routines. Link only after allocating
 * sl_stadium_clock_state in a verified writable resident memory region.
 * Caller must establish the confirmed tick and session via stadium_clock.c.
 * No game instructions or ROM data are embedded. */
.set noreorder
.set noat
.text

.macro clock_hook name, slot
.globl \name
.ent \name
\name:
    addiu   $sp,$sp,-32
    /* O32 assemblers expand sd/ld to register-pair macros; encode the
       actual VR4300 64-bit single-register instructions explicitly. */
    .word   0xffa80000 /* sd t0,0(sp) */
    .word   0xffa90008 /* sd t1,8(sp) */
    .word   0xffaa0010 /* sd t2,16(sp) */
    lui     $t0,%hi(sl_stadium_clock_state)
    addiu   $t0,$t0,%lo(sl_stadium_clock_state)
    lbu     $t1,28($t0)
    beq     $t1,$zero,1f
    nop
    lbu     $t1,29($t0)
    bne     $t1,$zero,1f
    nop
    lw      $t1,12+4*\slot($t0)
    addiu   $t2,$zero,-1
    beq     $t1,$t2,1f
    nop
    addiu   $t1,$t1,1
    sw      $t1,12+4*\slot($t0)
    lw      $v0,4*\slot($t0)
    sll     $t1,$v0,13
    xor     $v0,$v0,$t1
    srl     $t1,$v0,17
    xor     $v0,$v0,$t1
    sll     $t1,$v0,5
    xor     $v0,$v0,$t1
    sw      $v0,4*\slot($t0)
    .word   0xdfa80000 /* ld t0,0(sp) */
    .word   0xdfa90008 /* ld t1,8(sp) */
    .word   0xdfaa0010 /* ld t2,16(sp) */
    jr      $ra
    addiu   $sp,$sp,32
1:
    addiu   $t1,$zero,1
    sb      $t1,29($t0)
    break   0
    nop
.end \name
.endm

clock_hook sl_stadium_battle_counter,0
clock_hook sl_stadium_accuracy_counter,1
clock_hook sl_stadium_ai_counter,2
