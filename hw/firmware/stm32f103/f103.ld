ENTRY(reset)
MEMORY {
    FLASH (rx)  : ORIGIN = APP_START, LENGTH = 0x0800F000 - APP_START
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
    /DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) *(.comment*) }
}
