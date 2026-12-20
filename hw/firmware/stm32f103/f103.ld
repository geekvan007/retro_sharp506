ENTRY(reset)
MEMORY {
    FLASH (rx)  : ORIGIN = APP_START, LENGTH = 0x0800E800 - APP_START - STATE_BYTES /* state, settings, then 4 KiB ROM */
    RAM   (rwx) : ORIGIN = 0x20000004, LENGTH = 20K - 4
}
LI3301A_ROM = 0x0800F000;
_stack = ORIGIN(RAM) + LENGTH(RAM);
SECTIONS {
    .vectors : { KEEP(*(.vectors)) } > FLASH
    .text : { *(.text*) *(.rodata*) . = ALIGN(4); } > FLASH
    .data : {
        _data = .;
        *(.data*)
        . = ALIGN(4);
        _edata = .;
    } > RAM AT > FLASH
    _init = LOADADDR(.data);
    .bss (NOLOAD) : {
        _bss = .;
        *(.bss*) *(COMMON)
        . = ALIGN(4);
        _ebss = .;
    } > RAM
    ASSERT(_ebss + 2048 < _stack, "Insufficient space for stack")
    .ramstage 0x20001000 (NOLOAD) : { KEEP(*(.ramstage)) } > RAM
    ASSERT(SIZEOF(.ramstage) == 0 || (_ebss <= ADDR(.ramstage) &&
           ADDR(.ramstage) + SIZEOF(.ramstage) <= _stack - 2048), "RAM staging collision")
    /DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) *(.comment*) }
}
