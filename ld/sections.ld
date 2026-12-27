ENTRY(Reset_Handler)
_estack = ORIGIN(RAM) + LENGTH(RAM);
_stack_size = 1K;

SECTIONS {
  .text : {
    KEEP(*(.vectors))
    KEEP(*(.mailbox))
    *(.text*) *(.rodata*)
    . = ALIGN(4);
  } > CODE
  .ARM.exidx : { *(.ARM.exidx*) } > CODE
  .data : { . = ALIGN(4); _sdata = .; *(.data*) . = ALIGN(4); _edata = .; } > RAM AT > CODE
  _sidata = LOADADDR(.data);
  .bss (NOLOAD) : { . = ALIGN(4); _sbss = .; *(.bss*) *(COMMON) . = ALIGN(4); _ebss = .; } > RAM
  .stack (NOLOAD) : { . = ALIGN(8); . += _stack_size; } > RAM
}
