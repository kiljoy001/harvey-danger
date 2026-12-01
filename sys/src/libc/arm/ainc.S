/*
 * This file is part of the Harvey operating system. It is subject to the
 * license terms of the GNU GPL v2 in the top-level LICENSE.gpl file.
 */
	.syntax unified
	.arch armv7-a
	.arm
	.text

	.globl ainc
	.type ainc, %function
ainc:
1:	ldrex	r1, [r0]
	add	r1, r1, #1
	strex	r2, r1, [r0]
	cmp	r2, #0
	bne	1b
	dmb	ish
	mov	r0, r1
	bx	lr

	.globl adec
	.type adec, %function
adec:
1:	ldrex	r1, [r0]
	sub	r1, r1, #1
	strex	r2, r1, [r0]
	cmp	r2, #0
	bne	1b
	dmb	ish
	mov	r0, r1
	bx	lr
