OUTPUT_ARCH(mips)
ENTRY(sl_loader_entry)
SECTIONS {
    .sl_loader_entry 0x80053844 : { *(.sl_loader_entry) }
    .sl_loader_init 0x80055bb4 : { *(.sl_loader_init) }
    .sl_loader_rom 0x80055f24 : { *(.sl_loader_rom) }
    .sl_loader_ram 0x80056764 : { *(.sl_loader_ram) }
    .sl_loader_dma 0x800592d4 : { *(.sl_loader_dma) }
    .sl_loader_cache_args 0x8005aa14 : { *(.sl_loader_cache_args) }
    .sl_loader_cache 0x8005b084 : { *(.sl_loader_cache) }
    .sl_loader_run 0x8005cfe4 : { *(.sl_loader_run) }
    .sl_loader_return 0x8005e224 : { *(.sl_loader_return) }
    .sl_runtime_probe 0x803f0000 : { *(.sl_runtime_probe) }
    sl_rom_init = 0x8004ae80;
    sl_rom_dma = 0x8004aef0;
    sl_invalidate_icache = 0x8005e510;
    /DISCARD/ : { *(.reginfo) *(.MIPS.abiflags) *(.pdr) *(.gnu.attributes) *(.text) *(.data) *(.bss) }
}
