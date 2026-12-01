/*
 * This file is part of the Harvey operating system. It is subject to the
 * license terms of the GNU GPL v2 in LICENSE.gpl found in the top-level
 * directory of this distribution at http://www.gnu.org/licenses/gpl-2.0.txt
 */
OUTPUT_FORMAT("elf32-littlearm")
OUTPUT_ARCH(arm)
ENTRY(_start)

SECTIONS
{
	. = 0x40010000;
	__image_start = .;

	.text : {
		*(.text.head)
		*(.text.vectors)
		/*
		 * l.S keeps the exception vectors and the user-mode entry
		 * path (arm32enteruser, arm32fpsave/fprestore) in .vectors.
		 * Place it explicitly so it cannot drift into an orphan
		 * section outside the loaded text segment.
		 */
		KEEP(*(.vectors))
		*(.text*)
	}

	etext = .;

	/*
	 * .rodata.userinit holds the embedded boot/init ELFs and, when
	 * util/arm/build_kernel.py finds a userland build, every program
	 * arm32registerbootfiles() hands to devroot.  It must stay in the
	 * loaded image ahead of __image_end; .bss follows it, so the
	 * physical allocator never reuses those pages.
	 */
	.rodata : ALIGN(4) {
		KEEP(*(.rodata.userinit))
		*(.rodata*)
		. = ALIGN(4);
	}

	.data : {
		*(.data*)
	}

	.bss : {
		__bss_start = .;
		*(.bss.stack)
		*(.bss*)
		*(COMMON)
		. = ALIGN(4);
		__bss_end = .;
	}

	end = .;
	__image_end = .;
}
