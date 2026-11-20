/*
 * This file is part of the Harvey operating system. It is subject to the
 * license terms of the GNU GPL v2 in the top-level LICENSE.gpl file.
 *
 * A tiny stand-alone program linked as ELF32 ARM, used to exercise the
 * loader and the user-mode entry path.  It calls an invalid syscall
 * (which must return -1), then exits(0).
 */

	.syntax unified
	.arch armv7-a
	.arm

	.section .text
	.global _start
_start:
	mov	r7, #99			/* invalid syscall */
	svc	#0
	mov	r7, #8			/* exits */
	mov	r0, #0
	svc	#0
1:	b	1b
	.size	_start, .-_start
