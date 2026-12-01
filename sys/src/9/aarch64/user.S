/* One-shot EL0 entry and isolated code used to validate the trap path. */
	.section .text.user, "ax"
	.balign 4
	.globl arm64enteruser
arm64enteruser:
	/*
	 * The ELR_EL1/SPSR_EL1 pair below only survives to the eret if no
	 * interrupt is taken at EL1 in between: the IRQ vector restores
	 * ELR_EL1 to the interrupted kernel pc, so the eret would enter EL0
	 * there.  initprocess calls this with interrupts enabled, so mask
	 * them here.  SPSR_EL1 (0x340) enables them again at EL0.
	 */
	msr	daifset, #2
	sub	sp, sp, #112
	str	x18, [sp, #0]
	stp	x19, x20, [sp, #16]
	stp	x21, x22, [sp, #32]
	stp	x23, x24, [sp, #48]
	stp	x25, x26, [sp, #64]
	stp	x27, x28, [sp, #80]
	stp	x29, x30, [sp, #96]
	msr	sp_el0, x1
	msr	elr_el1, x0
#ifdef ARM64_TEST_USERENTRY_WINDOW
	/*
	 * Widen the ELR_EL1-to-SPSR_EL1 window so a timer interrupt lands
	 * between them.  The early EL0 probes run with interrupts masked and
	 * must not wait, so only initprocess arms this.  With the mask below
	 * the interrupt is not taken at EL1 and the entry is unchanged;
	 * without it the handler restores ELR_EL1 to the interrupted loop
	 * instruction, and the eret that follows the SPSR_EL1 write enters
	 * EL0 at that kernel address.
	 */
	ldr	x9, =arm64userentrywindow
	ldr	x9, [x9]
	cbz	x9, 1f
	mov	x10, #0x2000000
2:
	subs	x10, x10, #1
	b.ne	2b
1:
#endif
	mov	x0, x2
	mov	x1, x3
	mov	x2, x4
	mov	x15, #0x340	/* EL0t with IRQ enabled */
	msr	spsr_el1, x15
	/* Do not expose the kernel's general registers to EL0. */
	mov	x3, xzr
	mov	x4, xzr
	mov	x5, xzr
	mov	x6, xzr
	mov	x7, xzr
	mov	x8, xzr
	mov	x9, xzr
	mov	x10, xzr
	mov	x11, xzr
	mov	x12, xzr
	mov	x13, xzr
	mov	x14, xzr
	mov	x15, xzr
	mov	x16, xzr
	mov	x17, xzr
	mov	x18, xzr
	mov	x19, xzr
	mov	x20, xzr
	mov	x21, xzr
	mov	x22, xzr
	mov	x23, xzr
	mov	x24, xzr
	mov	x25, xzr
	mov	x26, xzr
	mov	x27, xzr
	mov	x28, xzr
	mov	x29, xzr
	mov	x30, xzr
	isb
	eret
	.globl arm64userresume
arm64userresume:
	ldr	x18, [sp, #0]
	ldp	x19, x20, [sp, #16]
	ldp	x21, x22, [sp, #32]
	ldp	x23, x24, [sp, #48]
	ldp	x25, x26, [sp, #64]
	ldp	x27, x28, [sp, #80]
	ldp	x29, x30, [sp, #96]
	add	sp, sp, #112
	ret

	.globl arm64usercode
arm64usercode:
	cbnz	x18, 1f
	cbnz	x19, 1f
	cbnz	x30, 1f
	mov	x0, #40
	svc	#1
	mov	x3, #0x1000000
2:
	subs	x3, x3, #1
	b.ne	2b
	add	x0, x0, #1
	/* Keep SP 16-byte aligned: SCTLR_EL1.SA is set on real cores,
	 * and an 8-byte-aligned SP store raises an SP alignment fault
	 * there (QEMU TCG does not model SA, so it only shows on KVM). */
	sub	sp, sp, #16
	str	x0, [sp]
	ldr	x0, [sp]
	add	sp, sp, #16
	svc	#0
	b	.
1:
	svc	#2
	b	.
	.globl arm64usercodeend
arm64usercodeend:

	.globl arm64userfaultcode
arm64userfaultcode:
	ldr	x0, [x0]
	svc	#0
	b	.
	.globl arm64userfaultcodeend
arm64userfaultcodeend:

	.globl arm64userwritecode
arm64userwritecode:
	str	xzr, [x0]
	svc	#0
	b	.
	.globl arm64userwritecodeend
arm64userwritecodeend:

	.globl arm64userexecstack
arm64userexecstack:
	br	x0
	svc	#0
	b	.
	.globl arm64userexecstackend
arm64userexecstackend:

	/* Minimal payload used to prove that a scheduled Harvey Proc owns an
	 * address space and can cross the EL1/EL0 boundary. */

#ifdef ARM64_TEST_USERENTRY_WINDOW
	/*
	 * The interrupt-window test arms this just before the FILE-EXEC
	 * entry; arm64enteruser waits for one timer interrupt when set.
	 */
	.data
	.balign 8
	.globl arm64userentrywindow
arm64userentrywindow:
	.quad 0
#endif
