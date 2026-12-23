/* CORE M1 layout audit ONLY: use with ld -r, NOT a boot or runtime linker.
 * No entry, startup, FCB/IVT/DCD, vector table, SDRAM or flash-writing code.
 * The application envelope is a conservative budget from package length,
 * NOT a confirmed physical flash partition. Internal RAM model after reset. */
MEMORY {
  XIP (rx) : ORIGIN = 0x60002000, LENGTH = 0xBCE00
  ITCM (rwx) : ORIGIN = 0x00000000, LENGTH = 128K
  DTCM (rw) : ORIGIN = 0x20000000, LENGTH = 320K
}
SECTIONS {
  .text : { *(.text .text.* .rodata .rodata.* .ARM.extab* .gnu.linkonce.armextab.*) } > XIP
  .ARM.exidx : { *(.ARM.exidx* .gnu.linkonce.armexidx.*) } > XIP
  .ramfunc : { *(.ramfunc .ramfunc.*) . = ALIGN(8); } > ITCM
  .data : { *(.data .data.*) . = ALIGN(8); } > DTCM
  .bss (NOLOAD) : { *(.bss .bss.* COMMON) . = ALIGN(8); } > DTCM

  /* Deliberately fail on any attempt to include actual boot data, an ISR
     vector table or external RAM. No reserved area is declared usable. */
  .forbidden : {
    *(.boot_hdr .boot_hdr.* .vectors .vectors.* .sdram .sdram.* .ocram .ocram.*)
  } > XIP
  ASSERT(SIZEOF(.forbidden) == 0, "Core audit forbids boot/vectors/external RAM")
  ASSERT(SIZEOF(.ramfunc) <= LENGTH(ITCM), "Core ITCM budget exceeded")
  ASSERT(SIZEOF(.data) + SIZEOF(.bss) + 16K <= LENGTH(DTCM), "Core DTCM/stack budget exceeded")
  /* Reserve future aligned vector window (1024 B), hold/startup allowance
     (64 B, provisional) and existing LMA/alignment margin (256 B). */
  ASSERT(SIZEOF(.text) + SIZEOF(.ARM.exidx) + SIZEOF(.ramfunc) + SIZEOF(.data) + 1024 + 64 + 256 <= LENGTH(XIP), "Core XIP envelope exceeded")
}
