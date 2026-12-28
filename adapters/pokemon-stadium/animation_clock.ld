OUTPUT_ARCH(mips)
ENTRY(sl_animation_clock)
SECTIONS {
    .sl_animation 0x80050154 : SUBALIGN(4) { *(.sl_animation) }
    sl_animation_state = 0x8005e424;
    sl_clock_common = 0x800082a4;
    /DISCARD/ : { *(.reginfo) *(.MIPS.abiflags) *(.pdr) *(.gnu.attributes) *(.text) *(.data) *(.bss) }
}
