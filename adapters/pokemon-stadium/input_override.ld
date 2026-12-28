/* Fixed verified Rev 2 diagnostic addresses, not a general game allocator. */
SECTIONS {
    .text 0x80058da0 : { *(.text) }
    .inactive 0x80051ff0 : { *(.text.inactive) }
    .trap 0x8005b950 : { *(.text.trap) }
    /DISCARD/ : { *(.reginfo) *(.MIPS.abiflags) *(.pdr) *(.comment) *(.gnu.attributes) }
}
sl_diagnostic_mailbox = 0x800005b0;
sl_controller_pads = 0x800a7510;
sl_original_queue_release = 0x80005d48;
ASSERT(SIZEOF(.text) <= 96, "override exceeds documented pad")
ASSERT(SIZEOF(.inactive) <= 16, "inactive gate exceeds documented pad")
ASSERT(SIZEOF(.trap) <= 16, "trap exceeds documented pad")
