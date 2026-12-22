/*
 * F-38: link resource_decompress_limits.c at the code-section offsets of D11E4's Resources library that it
 * replaces. The two output sections are the two old routines (DonnDecompress, 0xC44 bytes; GreggyDecompress,
 * 0x494 bytes), up to their traceback tables; unused words are nop. The linker fails if code does not fit.
 */
rdl_read_call = 0x11250;   /* the import glue both callers used */
rdl_donn_exit = 0x67A4;    /* DecompressDonnResource's error exit */
rdl_greggy_exit = 0x63B8;  /* DecompressGreggyResource's error exit */

SECTIONS
{
    .donn_area 0xFD08 : {
        KEEP(*(.donn.entry))
        *(.donn)
        . = 0xC44;
    } =0x60000000
    .greggy_area 0x10BB8 : {
        KEEP(*(.greggy.entry))
        *(.greggy)
        . = 0x10FD4 - 0x10BB8;
        KEEP(*(.stub.donn))     /* goldenpatch hooks 0x10FD4 */
        . = 0x11008 - 0x10BB8;
        KEEP(*(.stub.greggy))   /* goldenpatch hooks 0x11008 */
        . = 0x494;
    } =0x60000000
    /* empty sections of any object; code or data that landed in one of them would fail the link */
    /DISCARD/ : {
        *(.comment) *(.eh_frame) *(.note*) *(.gnu.attributes)
        *(.text) *(.data) *(.bss) *(.sdata) *(.sdata2) *(.glink) *(.iplt) *(.rela.iplt) *(.branch_lt)
    }
}
