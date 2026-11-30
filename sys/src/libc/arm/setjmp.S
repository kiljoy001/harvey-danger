/*
 * This file is part of the Harvey operating system. It is subject to the
 * license terms of the GNU GPL v2 in the top-level LICENSE.gpl file.
 */
	.syntax unified
	.arch armv7-a
	.fpu vfpv3-d16
	.arm
	.text

	.globl setjmp
	.type setjmp, %function
setjmp:
	add	r12, r0, #8
	stmia	r12, {r4-r11, lr}
	str	sp, [r0, #44]
	add	r12, r0, #48
	vstmia	r12, {d8-d15}
	str	r1, [r0, #112]
	str	r2, [r0, #116]
	mov	r0, #0
	bx	lr

	.globl longjmp
	.type longjmp, %function
longjmp:
	movs	r3, r1
	moveq	r3, #1
	add	r12, r0, #48
	vldmia	r12, {d8-d15}
	ldr	sp, [r0, #44]
	ldr	r1, [r0, #112]
	ldr	r2, [r0, #116]
	add	r12, r0, #8
	ldmia	r12, {r4-r11, lr}
	mov	r0, r3
	bx	lr
