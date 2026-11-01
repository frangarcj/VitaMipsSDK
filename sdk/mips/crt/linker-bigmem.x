/* Large-payload layout. Loadable sections stay inside the ARM-copied shared
   CDRAM window; application .bss and the heap move to PSP user RAM
   (0x88800000..0x8c000000), proven rw/coherent/executable by sample
   43-user-ram-probe. SDK library .bss stays in CDRAM because the ARM reads
   some of those statics by physical address (MSFS bounce buffers, service
   rings); application statics have no such contract.
   Never place anything at or beyond 0x8c000000: the first access hangs the
   Allegrex bus (no exception) and wedges SceCompat until a hard reboot. */

OUTPUT_FORMAT("elf32-littlemips")
OUTPUT_ARCH(mips)
ENTRY(_start)

SECTIONS
{
  . = 0x88600000;
  __executable_start = .;
  .text.start : { KEEP(*(.text.start)) }
  .text : { *(.text) *(.text.*) }
  .rodata : {
    *(.rodata) *(.rodata.*)
    *(.sdata2) *(.sdata2.*)
  }
  . = ALIGN(16);
  _gp = . + 0x7ff0;
  .data : {
    *(.data) *(.data.*)
    *(.sdata) *(.sdata.*)
  }
  .vitamips.modules : {
    __vitamips_modules_start = .;
    KEEP(*(.vitamips.modules))
    __vitamips_modules_end = .;
  }
  .preinit_array : {
    __preinit_array_start = .;
    KEEP(*(.preinit_array))
    __preinit_array_end = .;
  }
  .init_array : {
    __init_array_start = .;
    KEEP(*(SORT_BY_INIT_PRIORITY(.init_array.*)))
    KEEP(*(.init_array))
    __init_array_end = .;
  }
  .fini_array : {
    __fini_array_start = .;
    KEEP(*(.fini_array))
    KEEP(*(SORT_BY_INIT_PRIORITY(.fini_array.*)))
    __fini_array_end = .;
  }
  /* ARM-visible SDK statics (MSFS bounce buffers, service rings, libpspgu's
     runtime-built GE lists) live in the free megabyte between the emulated
     eDRAM and the payload window instead of trailing the image. That keeps
     them at fixed addresses independent of image growth. (This layout was
     introduced chasing a suspected unbacked CDRAM range past 0x08760000;
     that theory was disproven - the zeros came from a GE service context
     bug - but the separated layout is hardware-validated and kept.) */
  ASSERT(. <= 0x887e0000, "load image overflows the pcbctool payload window")
  /* Application statics the GE reads (GU display lists, vertex pools),
     tagged VITAMIPS_GE_VISIBLE: application .bss lands in user RAM, which
     the ARM cannot map. They take the free CDRAM between the GE list arena
     and the pspDebugScreen framebuffer (0x08200000), linked at the KU0
     alias like PSP user memory: libpspgu writes lists through
     `list | 0x40000000`, which is only the KU1 alias for a KU0 address. The
     GE module opens USER protection for both aliases at start. */
  . = 0x080c0000;
  .vitamips.ge_bss (NOLOAD) : {
    __vitamips_ge_bss_start = .;
    *(.vitamips.ge_bss .vitamips.ge_bss.*)
    . = ALIGN(16);
    __vitamips_ge_bss_end = .;
  }
  ASSERT(. <= 0x08200000,
         "GE-visible statics overflow 0x080c0000..0x08200000")
  . = 0x88500000;
  .bss.sdk (NOLOAD) : {
    __bss_start = .;
    *libvitamips_mips.a:(.bss .bss.* .sbss .sbss.* COMMON .scommon)
    *libvitamips_pspcompat.a:(.bss .bss.* .sbss .sbss.* COMMON .scommon)
    /* libpspgu builds GE lists in its own statics (init list, contexts);
       the GE path requires list storage the ARM can read. */
    *libpspgu.a:(.bss .bss.* .sbss .sbss.* COMMON .scommon)
    *libpspgum.a:(.bss .bss.* .sbss .sbss.* COMMON .scommon)
    . = ALIGN(16);
    __bss_end = .;
  }
  ASSERT(. <= 0x88600000, "SDK statics overflow the 0x88500000 megabyte")

  . = 0x88800000;
  .bss (NOLOAD) : {
    __bss2_start = .;
    *(.bss) *(.bss.*) *(COMMON)
    *(.sbss) *(.sbss.*) *(.scommon)
    . = ALIGN(16);
    __bss2_end = .;
  }
  /* Stop at the ARM's hole (rpc_contract.h): the GE cannot read memory handed
     out past it. .bss stays at K0 because JIT code buffers live in .bss and the
     heap, and j/jal cannot reach them from K0 code through a KU0 link. */
  ASSERT(. <= 0x8a000000, "user RAM overflow: .bss too large")
  __heap_start = __bss2_end;
  __heap_end = 0x8a000000;
  __stack_top = 0x88800000;

  /* PSPSDK metadata refers to these symbols. The sections are discarded by
     --gc-sections for bare-metal applications, but defining the boundaries
     lets unmodified PSPSDK sources link cleanly. */
  __lib_ent_bottom = .;
  __lib_ent_top = .;
  __lib_stub_bottom = .;
  __lib_stub_top = .;
}
