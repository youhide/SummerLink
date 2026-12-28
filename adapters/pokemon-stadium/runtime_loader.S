/* Original diagnostic loader. Called once at the cartridge ROM device's
 * initialization boundary, before its subsequent normal DMA. The local ROM
 * generator reserves the last 64 KiB of the 4 MiB main pool. */
.set noreorder
.set noat
.macro block name
.section .sl_loader_\name,"ax"
.globl sl_loader_\name
sl_loader_\name:
.endm
block entry
    addiu $sp,$sp,-24
    j sl_loader_init
    sw $ra,20($sp)
block init
    lui $ra,%hi(sl_loader_rom)
    j sl_rom_init
    addiu $ra,$ra,%lo(sl_loader_rom)
block rom
    lui $a0,0x01fe
    j sl_loader_ram
    ori $a0,$a0,0x2000
block ram
    lui $a1,0x803f
    j sl_loader_dma
    .ifdef SL_RUNTIME_FULL
    lui $a2,1
    .else
    addiu $a2,$zero,0x100
    .endif
block dma
    lui $ra,%hi(sl_loader_cache_args)
    j sl_rom_dma
    addiu $ra,$ra,%lo(sl_loader_cache_args)
block cache_args
    lui $a0,0x803f
    j sl_loader_cache
    .ifdef SL_RUNTIME_FULL
    lui $a1,1
    .else
    addiu $a1,$zero,0x100
    .endif
block cache
    lui $ra,%hi(sl_loader_run)
    j sl_invalidate_icache
    addiu $ra,$ra,%lo(sl_loader_run)
block run
    lui $ra,%hi(sl_loader_return)
    j sl_runtime_probe
    addiu $ra,$ra,%lo(sl_loader_return)
block return
    lw $ra,20($sp)
    jr $ra
    addiu $sp,$sp,24

.section .sl_runtime_probe,"ax"
.globl sl_runtime_probe
sl_runtime_probe:
    lui $t0,0x803f
    lui $t1,0x534c
    ori $t1,$t1,0x5254
    sw $t1,0x80($t0)
    jr $ra
    nop
    .space 0x100-24
