/*
 * This file is part of the Harvey operating system. It is subject to the
 * license terms of the GNU GPL v2 in the top-level LICENSE.gpl file.
 *
 * 64-bit ARM EABI division helpers (__aeabi_uldivmod, __aeabi_ldivmod).
 */
	.syntax unified
	.arch armv7-a
	.arm
	.text

	.globl __aeabi_uldivmod
	.type __aeabi_uldivmod, %function
__aeabi_uldivmod:
	push	{r4-r11, lr}
	mov	r4, r0
	mov	r5, r1
	mov	r6, r2
	mov	r7, r3
	mov	r8, #0
	mov	r9, #0
	mov	r10, #0
	mov	r11, #0
	mov	r12, #64
1:	movs	r8, r8, lsl #1
	adcs	r9, r9, r9
	movs	r4, r4, lsl #1
	adcs	r5, r5, r5
	adcs	r10, r10, r10
	adc	r11, r11, r11
	cmp	r11, r7
	bhi	2f
	blo	3f
	cmp	r10, r6
	blo	3f
2:	subs	r10, r10, r6
	sbc	r11, r11, r7
	orr	r8, r8, #1
3:	subs	r12, r12, #1
	bne	1b
	mov	r0, r8
	mov	r1, r9
	mov	r2, r10
	mov	r3, r11
	pop	{r4-r11, pc}

	.globl __aeabi_ldivmod
	.type __aeabi_ldivmod, %function
__aeabi_ldivmod:
	push	{r4-r11, lr}
	mov	r4, r0
	mov	r5, r1
	mov	r6, r2
	mov	r7, r3
	mov	r8, #0
	mov	r9, #0
	cmp	r5, #0
	bge	1f
	mvn	r8, r8
	mov	r9, r8
	rsbs	r4, r4, #0
	rsc	r5, r5, #0
1:	cmp	r7, #0
	bge	2f
	mvn	r8, r8
	rsbs	r6, r6, #0
	rsc	r7, r7, #0
2:	mov	r0, r4
	mov	r1, r5
	mov	r2, r6
	mov	r3, r7
	bl	__aeabi_uldivmod
	cmp	r9, #0
	beq	3f
	rsbs	r2, r2, #0
	rsc	r3, r3, #0
3:	cmp	r8, #0
	beq	4f
	rsbs	r0, r0, #0
	rsc	r1, r1, #0
4:	pop	{r4-r11, pc}
