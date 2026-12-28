OUTPUT_ARCH(mips)
ENTRY(sl_runtime_boot_vector)
SECTIONS {
    . = 0x803f0000;
    .vectors : { KEEP(*(.sl_vectors)) }
    .text : { *(.text.sl_retail_boot) *(.text .text.*) }
    .rodata : { *(.rodata .rodata.*) }
    .data : { *(.data .data.* .sdata .sdata.*) }
    .bss : { *(.bss .bss.* .sbss .sbss.* COMMON) }
    ASSERT(. < 0x803fe000, "runtime exceeds reserved code/state window")
    .sl_mock_signal 0x803fe800 : { KEEP(*(.sl_mock_signal)) }
    .sl_config 0x803ff000 : { KEEP(*(.sl_config)) }
    .sl_status 0x803ff010 : { KEEP(*(.sl_status)) }
    .sl_outcome 0x803ff020 : { KEEP(*(.sl_outcome)) }
    /DISCARD/ : { *(.reginfo) *(.MIPS.abiflags) *(.pdr) *(.gnu.attributes) *(.comment) }
}
