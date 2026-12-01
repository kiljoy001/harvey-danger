/*
 * This file is part of the Harvey operating system. It is subject to the
 * license terms of the GNU GPL v2 in the top-level LICENSE.gpl file.
 *
 * The first user program: exec("/boot/init", argv).  If exec fails it
 * exits(1) so the failure is visible instead of spinning.
 */

	.syntax unified
	.arch armv7-a
	.arm

	.section .text
	.global _start
_start:
	adr	r0, path
	adr	r1, argv
	mov	r7, #7			/* exec */
	svc	#0
	mov	r7, #8			/* exits(1) */
	mov	r0, #1
	svc	#0
1:	b	1b

path:
	.asciz "/boot/init"
	.balign 4
argv:
	.word	path
	.word	0
	.size	_start, .-_start
