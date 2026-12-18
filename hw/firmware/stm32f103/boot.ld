ENTRY(boot)
MEMORY {
    LOADER (rx) : ORIGIN = 0x08000000, LENGTH = APP_START - 0x08000000
    RAM (rw) : ORIGIN = 0x20000004, LENGTH = 20K - 4
}
SECTIONS {
    .vectors : { KEEP(*(.vectors)) } > LOADER
    .text : { *(.text*) *(.rodata*) . = ALIGN(4); } > LOADER
    .data : { *(.data*) } > RAM
    ASSERT(SIZEOF(.data) == 0, "Unexpected initialized RAM")
    .bss (NOLOAD) : { _bss = .; *(.bss*) *(COMMON) . = ALIGN(4); _ebss = .; } > RAM
    /DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) *(.comment*) }
}
