ENTRY(core_ram_start)
MEMORY { ITCM (rwx) : ORIGIN = 0x0001c000, LENGTH = 0x1b40 }
SECTIONS {
 .vectors ORIGIN(ITCM) : { KEEP(*(.vectors.core_ram)) } > ITCM
 .text : { KEEP(*(.text.core_ram_start)) *(.text .text.* .rodata .rodata.*) . = ALIGN(4); } > ITCM
 .forbidden : { *(.data .data.* .bss .bss.* COMMON .ramfunc* .boot_hdr*) } > ITCM
 /DISCARD/ : { *(.ARM.exidx* .ARM.extab* .ARM.attributes .comment .note*) }
 ASSERT(SIZEOF(.vectors)==0x400,"wrong vector table size")
 ASSERT(ADDR(.text)==0x1c400,"wrong runtime entry region")
 ASSERT(SIZEOF(.forbidden)==0,"unexpected static storage")
 ASSERT(ADDR(.text)+SIZEOF(.text)<=0x1db40,"ITCM footprint exceeded")
}
