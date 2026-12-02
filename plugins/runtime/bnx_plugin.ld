/*
 * burnout-nx plugin module for the Switch: one position-independent AArch64 image the host maps itself
 * (sdk/src/core/native_module_switch.cpp). Three page-aligned parts, so each gets its own permissions:
 * code (read + execute), constants (read), data (read + write). The image starts at address 0; the host adds
 * the address it mapped it at to every R_AARCH64_RELATIVE entry of .rela.dyn before the first call.
 * The entry point is the plugin's one export, bnx_plugin_main (plugins/include/bnx_plugin.h).
 */
OUTPUT_FORMAT("elf64-littleaarch64")
OUTPUT_ARCH(aarch64)
ENTRY(bnx_plugin_main)

PHDRS
{
  text    PT_LOAD FLAGS(5);
  rodata  PT_LOAD FLAGS(4);
  data    PT_LOAD FLAGS(6);
  dynamic PT_DYNAMIC FLAGS(6);
}

SECTIONS
{
  . = 0;
  __bnx_image_start = .;

  .text : {
    KEEP(*(.text.bnx_plugin_main))
    *(.text .text.* .gnu.linkonce.t.*)
    *(.plt .plt.* .iplt)
  } :text

  . = ALIGN(0x1000);

  .rodata : {
    *(.rodata .rodata.* .gnu.linkonce.r.*)
  } :rodata
  .eh_frame_hdr     : { *(.eh_frame_hdr) } :rodata
  .eh_frame         : { KEEP(*(.eh_frame)) } :rodata
  .gcc_except_table : { *(.gcc_except_table .gcc_except_table.*) } :rodata
  .hash             : { *(.hash) } :rodata
  .gnu.hash         : { *(.gnu.hash) } :rodata
  .dynsym           : { *(.dynsym) } :rodata
  .dynstr           : { *(.dynstr) } :rodata
  .rela.dyn         : { *(.rela.*) } :rodata

  . = ALIGN(0x1000);

  .init_array : {
    __bnx_init_array_start = .;
    KEEP(*(SORT_BY_INIT_PRIORITY(.init_array.*)))
    KEEP(*(.init_array))
    KEEP(*(.ctors .ctors.*))
    __bnx_init_array_end = .;
  } :data
  .fini_array : { KEEP(*(.fini_array .fini_array.* .dtors .dtors.*)) } :data
  .data.rel.ro : { *(.data.rel.ro .data.rel.ro.*) } :data
  .dynamic : { *(.dynamic) } :data :dynamic
  .got     : { *(.got) *(.got.plt) *(.igot .igot.plt) } :data
  .data    : { *(.data .data.* .gnu.linkonce.d.*) } :data

  /* A plugin has no thread-local storage: the host's threads were not made with room for it. */
  .tdata : { *(.tdata .tdata.* .gnu.linkonce.td.*) } :data
  .tbss  : { *(.tbss .tbss.* .gnu.linkonce.tb.*) *(.tcommon) } :data
  ASSERT(SIZEOF(.tdata) == 0 && SIZEOF(.tbss) == 0, "a burnout-nx plugin cannot use thread_local data")

  .bss (NOLOAD) : {
    __bnx_bss_start = .;
    *(.dynbss) *(.bss .bss.* .gnu.linkonce.b.*) *(COMMON)
    . = ALIGN(16);
    __bnx_bss_end = .;
  } :data

  . = ALIGN(0x1000);
  __bnx_image_end = .;

  /DISCARD/ : { *(.comment) *(.note .note.*) *(.interp) *(.ARM.attributes) *(.group) }
}
