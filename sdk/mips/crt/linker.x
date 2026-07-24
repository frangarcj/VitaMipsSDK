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
  .bss : {
    __bss_start = .;
    *(.bss) *(.bss.*) *(COMMON)
    *(.sbss) *(.sbss.*) *(.scommon)
    . = ALIGN(16);
    __bss_end = .;
  }
  /* Empty second zero-fill range; linker-bigmem.x points these at the
     user-RAM application .bss instead. */
  __bss2_start = __bss_end;
  __bss2_end = __bss_end;
  __heap_start = __bss_end;
  __heap_end = 0x887e0000;
  __stack_top = 0x88800000;

  /* PSPSDK metadata refers to these symbols. The sections are discarded by
     --gc-sections for bare-metal applications, but defining the boundaries
     lets unmodified PSPSDK sources link cleanly. */
  __lib_ent_bottom = .;
  __lib_ent_top = .;
  __lib_stub_bottom = .;
  __lib_stub_top = .;
}
