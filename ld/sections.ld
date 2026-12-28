ENTRY(Reset_Handler)
_estack = ORIGIN(RAM) + LENGTH(RAM);
_boot_flag = _estack; /* in 16 bytes kept out of RAM; see src/image.h */
_stack_size = 1K;

SECTIONS {
  .text : {
    KEEP(*(.vectors))
    KEEP(*(.mailbox))
    KEEP(*(.header))
    *(.text*) *(.rodata*)
    . = ALIGN(4);
  } > CODE
  .ARM.exidx : { *(.ARM.exidx*) } > CODE
  .data : { . = ALIGN(4); _sdata = .; *(.data*) . = ALIGN(4); _edata = .; } > RAM AT > CODE
  _sidata = LOADADDR(.data);
  _image_size = LOADADDR(.data) + SIZEOF(.data) - ORIGIN(CODE);
  .bss (NOLOAD) : { . = ALIGN(4); _sbss = .; *(.bss*) *(COMMON) . = ALIGN(4); _ebss = .; } > RAM
  .stack (NOLOAD) : { . = ALIGN(8); . += _stack_size; } > RAM
}
