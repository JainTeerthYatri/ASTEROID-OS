ENTRY(_start)
PHDRS { text PT_LOAD FLAGS(5); }
SECTIONS {
  . = 0x00400200;
  .text : ALIGN(16) { *(.text*) *(.rodata*) } :text
  /DISCARD/ : { *(.data*) *(.bss*) *(COMMON) *(.comment*) *(.note*) *(.eh_frame*) }
}
