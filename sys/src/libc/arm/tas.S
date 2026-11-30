/*
 * This file is part of the Harvey operating system. It is subject to the
 * license terms of the GNU GPL v2 in the top-level LICENSE.gpl file.
 */
	.syntax unified
	.arch armv7-a
	.arm
	.text

	.globl _tas
	.type _tas, %function
_tas:
	movw	r1, #0xdead
	movt	r1, #0xbeef
1:	ldrex	r2, [r0]
	cmp	r2, #0
	bne	2f
	strex	r3, r1, [r0]
	cmp	r3, #0
	bne	1b
	dmb	ish
2:	mov	r0, r2
	bx	lr
