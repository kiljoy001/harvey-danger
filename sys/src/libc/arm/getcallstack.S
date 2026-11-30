/*
 * This file is part of the Harvey operating system. It is subject to the
 * license terms of the GNU GPL v2 in the top-level LICENSE.gpl file.
 */
	.syntax unified
	.arch armv7-a
	.arm
	.text

	.globl getcallstack
	.type getcallstack, %function
getcallstack:
	add	r1, sp, #8
	str	r1, [r0]
	mov	r1, #0
	str	r1, [r0, #4]
	bx	lr
