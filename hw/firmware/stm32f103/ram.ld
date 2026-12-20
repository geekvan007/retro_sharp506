/* Use only SRAM. Live vectors, code, data and BSS must fit below the stack. */
ENTRY(ram_start)
MEMORY { RAM (rwx) : ORIGIN = 0x20001000, LENGTH = 14K }
_stack = 0x20005000;
SECTIONS {
  .vectors : { KEEP(*(.vectors)) } > RAM
  .text : { *(.text*) *(.rodata*) *(.data*) . = ALIGN(4); } > RAM
  .bss (NOLOAD) : { _bss = .; *(.bss*) *(COMMON) . = ALIGN(4); _ebss = .; } > RAM
  ASSERT(SIZEOF(.vectors) >= 64, "Provide at least the 16 core vectors")
  /DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) *(.comment*) }
}
