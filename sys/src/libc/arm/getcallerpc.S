/*
 * This file is part of the Harvey operating system. It is subject to the
 * license terms of the GNU GPL v2 in the top-level LICENSE.gpl file.
 */
	.syntax unified
	.arch armv7-a
	.arm
	.text

	.globl getcallerpc
	.type getcallerpc, %function
getcallerpc:
	add	r1, sp, #8
	str	r1, [r0]
	bx	lr
