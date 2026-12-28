OUTPUT_ARCH(mips)
ENTRY(sl_clock_random)
SECTIONS {
    .sl_clock_common 0x800082a4 : { *(.sl_clock_common) }
    .sl_clock_inactive 0x80005494 : { *(.sl_clock_inactive) }
    .sl_clock_random 0x8000b444 : { *(.sl_clock_random) }
    .sl_clock_accuracy 0x8000d984 : { *(.sl_clock_accuracy) }
    .sl_clock_ai 0x8001b164 : { *(.sl_clock_ai) }
    .sl_clock_shift 0x8002b5d4 : { *(.sl_clock_shift) }
    .sl_clock_store 0x8002f2b4 : { *(.sl_clock_store) }
    .sl_clock_increment 0x8004ae74 : { *(.sl_clock_increment) }
    .sl_clock_return 0x8004fec4 : { *(.sl_clock_return) }
    .sl_clock_inactive_finish 0x80058f44 : { *(.sl_clock_inactive_finish) }
    sl_clock_state_random = 0x80050cd4;
    sl_clock_state_accuracy = 0x80050dd4;
    sl_clock_state_ai = 0x800510f4;
    sl_original_count = 0x8005be40;
    /DISCARD/ : { *(.reginfo) *(.MIPS.abiflags) *(.pdr) *(.gnu.attributes) *(.text) *(.data) *(.bss) }
}
