OUTPUT_ARCH(mips)
ENTRY(sl_retail_input_gate)
SECTIONS {
    .text 0x80058da0 : { *(.text) }
    sl_runtime_poll_vector = 0x803f0008;
    sl_original_queue_release = 0x80005d48;
    /DISCARD/ : { *(.reginfo) *(.MIPS.abiflags) *(.pdr) *(.gnu.attributes) *(.data) *(.bss) }
}
