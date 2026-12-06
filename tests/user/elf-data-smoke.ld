ENTRY(_start)

PHDRS
{
    text PT_LOAD FLAGS(5);
    data PT_LOAD FLAGS(6);
}

SECTIONS
{
    . = 0x400000;
    .text : ALIGN(16) { *(.text*) } :text
    .rodata : ALIGN(16) { *(.rodata*) } :text

    . = ALIGN(0x1000);
    .data : ALIGN(16) { *(.data*) } :data
    .bss : ALIGN(16) { *(COMMON) *(.bss*) } :data

    /DISCARD/ : { *(.comment*) *(.note*) *(.eh_frame*) }
}
