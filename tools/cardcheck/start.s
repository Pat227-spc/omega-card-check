@ start.s: the first 512 bytes of the file. The program behind it runs from 0x02000000 in the console's memory; this copies it there.
@ devkitARM's own start code can do that too, but it jumps to the copy of the ROM's very first instruction, and a kernel that hooks its in-game menu
@ into a game has changed exactly that one: the copy would jump into nothing (white screen). So the first instruction here
@ belongs to the kernel, and nothing behind it depends on it. Works from the card (0x08000000) and over the link cable (0x02000000) alike.
	.arm
	.text
	.global	_start
_start:	b	start			@ 0x00: a kernel may change this one
	.space	0xC0 - 4		@ logo, title, checksum: gbafix
	b	start			@ 0xC0: start over the link cable
	.space	0xE0 - 0xC4
	b	start			@ 0xE0: start over JOY BUS
start:	mov	r0, #0x04000000
	str	r0, [r0, #0x208]	@ no interrupts
	adr	r1, mover
	mov	r2, #0x03000000
	mov	r3, #10			@ mover's length in words
1:	ldr	r4, [r1], #4
	str	r4, [r2], #4
	subs	r3, r3, #1
	bne	1b
	adr	r3, _start
	add	r3, r3, #0x200		@ the program
	mov	r4, #0x02000000
	ldr	r5, size
	mov	r0, #0x03000000
	bx	r0
mover:	ldmia	r3!, {r6-r9}		@ from the console's fast memory: over the cable the copy runs over this very file
	stmia	r4!, {r6-r9}
	subs	r5, r5, #16
	bgt	mover
	mov	r0, #0x02000000
	add	r0, r0, #0xC0
	bx	r0
	nop
	nop
	nop
size:	.word	PROGRAM_BYTES
	.space	0x200 - (. - _start)
