/*
 * Link script for Harvey/APEX amd64 programs (the V8 toolchain uses it;
 * it is the same layout as apex/src/9front/apex9front-amd64.ld).
 *
 * The kernel's ELF loader takes one executable and one writable PT_LOAD
 * and maps each at 4 KiB granularity, so the data segment is placed on
 * the page after the text.  The TLS geometry and the two phdrs libunwind
 * needs are recorded as symbols because the exec path does not map the
 * ELF header, so __ehdr_start cannot be read at run time.
 *
 * No read-only PT_LOAD: lld's default (-z separate-code) puts headers and
 * .rodata in a leading R segment, which the loader rejects; the text
 * segment carries both here.
 */
ENTRY(_start)
PHDRS {
  text PT_LOAD FLAGS(5);
  data PT_LOAD FLAGS(6);
  tls PT_TLS FLAGS(4);
  eh_frame_hdr PT_GNU_EH_FRAME FLAGS(4);
}
SECTIONS {
  /* Must match UTZERO in sys/src/9/pc64/mem.h: the first address in
   * user text above the kernel's identity mapping (2 MiB). */
  . = 0x200000 + SIZEOF_HEADERS;
  .text : SUBALIGN(16) { *(.text .text.*) *(.rodata .rodata.*) } :text
  .eh_frame_hdr : { *(.eh_frame_hdr) } :text :eh_frame_hdr
  . = ALIGN(0x1000);
  .data : { *(.data .data.*) *(.data.rel.ro*) } :data
  .init_array : ALIGN(8) {
    __init_array_start = .;
    KEEP(*(SORT_BY_INIT_PRIORITY(.init_array.*)))
    KEEP(*(.init_array .ctors .ctors.*))
    __init_array_end = .;
  } :data
  .tdata : { *(.tdata .tdata.*) } :data :tls
  .tbss : { *(.tbss .tbss.*) } :data :tls
  .bss : { *(.bss .bss.* COMMON) } :data
  PROVIDE(end = .);
  /* Non-zero whenever the script provided the TLS geometry: .tdata can be
   * empty (all TLS in .tbss), which would make __tls_vaddr zero. */
  __tls_present = 1;
  __tls_vaddr = ADDR(.tdata);
  __tls_filesz = SIZEOF(.tdata);
  /* The span, not the sum: .tbss may be padded for alignment and the
   * linker's thread-pointer offsets are relative to the end of the span. */
  __tls_memsz = ADDR(.tbss) + SIZEOF(.tbss) - ADDR(.tdata);
  __tls_align = 16;
  __harvey_text_start = ADDR(.text);
  __harvey_text_size = SIZEOF(.text);
  __harvey_eh_frame_hdr = ADDR(.eh_frame_hdr);
  __harvey_eh_frame_hdr_size = SIZEOF(.eh_frame_hdr);
  /DISCARD/ : { *(.comment) *(.note*) }
}
