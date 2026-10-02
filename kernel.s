	.file	"kernel.cpp"
	.text
	.section	.text._ZL9clear_bssv,"ax",@progbits
	.type	_ZL9clear_bssv, @function
_ZL9clear_bssv:
	pushl	%ebp
	movl	%esp, %ebp
	subl	$16, %esp
	movl	$__bss_start, -4(%ebp)
	movl	$__bss_end, -8(%ebp)
	jmp	.L2
.L3:
	movl	-4(%ebp), %eax
	movl	$0, (%eax)
	addl	$4, -4(%ebp)
.L2:
	movl	-4(%ebp), %eax
	cmpl	-8(%ebp), %eax
	jb	.L3
	nop
	nop
	leave
	ret
	.size	_ZL9clear_bssv, .-_ZL9clear_bssv
	.section	.text._ZL3inbt,"ax",@progbits
	.type	_ZL3inbt, @function
_ZL3inbt:
	pushl	%ebp
	movl	%esp, %ebp
	subl	$20, %esp
	movl	8(%ebp), %eax
	movw	%ax, -20(%ebp)
	movzwl	-20(%ebp), %eax
	movl	%eax, %edx
#APP
# 33 "kernel.cpp" 1
	inb %dx, %al
# 0 "" 2
#NO_APP
	movb	%al, -1(%ebp)
	movzbl	-1(%ebp), %eax
	leave
	ret
	.size	_ZL3inbt, .-_ZL3inbt
	.section	.text._ZL4outbth,"ax",@progbits
	.type	_ZL4outbth, @function
_ZL4outbth:
	pushl	%ebp
	movl	%esp, %ebp
	subl	$8, %esp
	movl	8(%ebp), %edx
	movl	12(%ebp), %eax
	movw	%dx, -4(%ebp)
	movb	%al, -8(%ebp)
	movzbl	-8(%ebp), %eax
	movzwl	-4(%ebp), %edx
#APP
# 47 "kernel.cpp" 1
	outb %al, %dx
# 0 "" 2
#NO_APP
	nop
	leave
	ret
	.size	_ZL4outbth, .-_ZL4outbth
	.section	.text._ZL8read_cr0v,"ax",@progbits
	.type	_ZL8read_cr0v, @function
_ZL8read_cr0v:
	pushl	%ebp
	movl	%esp, %ebp
	subl	$16, %esp
#APP
# 58 "kernel.cpp" 1
	mov %cr0, %eax
# 0 "" 2
#NO_APP
	movl	%eax, -4(%ebp)
	movl	-4(%ebp), %eax
	leave
	ret
	.size	_ZL8read_cr0v, .-_ZL8read_cr0v
	.section	.text._ZL8read_cr3v,"ax",@progbits
	.type	_ZL8read_cr3v, @function
_ZL8read_cr3v:
	pushl	%ebp
	movl	%esp, %ebp
	subl	$16, %esp
#APP
# 70 "kernel.cpp" 1
	mov %cr3, %eax
# 0 "" 2
#NO_APP
	movl	%eax, -4(%ebp)
	movl	-4(%ebp), %eax
	leave
	ret
	.size	_ZL8read_cr3v, .-_ZL8read_cr3v
	.section	.text._ZL9write_cr3j,"ax",@progbits
	.type	_ZL9write_cr3j, @function
_ZL9write_cr3j:
	pushl	%ebp
	movl	%esp, %ebp
	movl	8(%ebp), %eax
#APP
# 82 "kernel.cpp" 1
	mov %eax, %cr3
# 0 "" 2
#NO_APP
	nop
	popl	%ebp
	ret
	.size	_ZL9write_cr3j, .-_ZL9write_cr3j
	.section	.text._ZL6invlpgj,"ax",@progbits
	.type	_ZL6invlpgj, @function
_ZL6invlpgj:
	pushl	%ebp
	movl	%esp, %ebp
	movl	8(%ebp), %eax
#APP
# 94 "kernel.cpp" 1
	invlpg (%eax)
# 0 "" 2
#NO_APP
	nop
	popl	%ebp
	ret
	.size	_ZL6invlpgj, .-_ZL6invlpgj
	.section	.text._Z12clear_screenPVhRiS1_,"ax",@progbits
	.globl	_Z12clear_screenPVhRiS1_
	.type	_Z12clear_screenPVhRiS1_, @function
_Z12clear_screenPVhRiS1_:
	pushl	%ebp
	movl	%esp, %ebp
	subl	$16, %esp
	movl	$0, -4(%ebp)
	jmp	.L14
.L15:
	movl	-4(%ebp), %eax
	addl	%eax, %eax
	movl	%eax, %edx
	movl	8(%ebp), %eax
	addl	%edx, %eax
	movb	$32, (%eax)
	movl	-4(%ebp), %eax
	addl	%eax, %eax
	leal	1(%eax), %edx
	movl	8(%ebp), %eax
	addl	%edx, %eax
	movb	$15, (%eax)
	addl	$1, -4(%ebp)
.L14:
	cmpl	$1999, -4(%ebp)
	jle	.L15
	movl	12(%ebp), %eax
	movl	$0, (%eax)
	movl	16(%ebp), %eax
	movl	$0, (%eax)
	nop
	leave
	ret
	.size	_Z12clear_screenPVhRiS1_, .-_Z12clear_screenPVhRiS1_
	.section	.text._Z6scrollPVhRiS1_,"ax",@progbits
	.globl	_Z6scrollPVhRiS1_
	.type	_Z6scrollPVhRiS1_, @function
_Z6scrollPVhRiS1_:
	pushl	%ebp
	movl	%esp, %ebp
	subl	$32, %esp
	movl	16(%ebp), %eax
	movl	(%eax), %eax
	cmpl	$24, %eax
	jle	.L25
	movl	$0, -4(%ebp)
	jmp	.L19
.L22:
	movl	$0, -8(%ebp)
	jmp	.L20
.L21:
	movl	-4(%ebp), %edx
	movl	%edx, %eax
	sall	$2, %eax
	addl	%edx, %eax
	sall	$4, %eax
	movl	%eax, %edx
	movl	-8(%ebp), %eax
	addl	%edx, %eax
	addl	%eax, %eax
	movl	%eax, -20(%ebp)
	movl	-4(%ebp), %eax
	leal	1(%eax), %edx
	movl	%edx, %eax
	sall	$2, %eax
	addl	%edx, %eax
	sall	$4, %eax
	movl	%eax, %edx
	movl	-8(%ebp), %eax
	addl	%edx, %eax
	addl	%eax, %eax
	movl	%eax, -24(%ebp)
	movl	-24(%ebp), %edx
	movl	8(%ebp), %eax
	addl	%edx, %eax
	movl	-20(%ebp), %ecx
	movl	8(%ebp), %edx
	addl	%ecx, %edx
	movzbl	(%eax), %eax
	movb	%al, (%edx)
	movl	-24(%ebp), %eax
	leal	1(%eax), %edx
	movl	8(%ebp), %eax
	addl	%edx, %eax
	movl	-20(%ebp), %edx
	leal	1(%edx), %ecx
	movl	8(%ebp), %edx
	addl	%ecx, %edx
	movzbl	(%eax), %eax
	movb	%al, (%edx)
	addl	$1, -8(%ebp)
.L20:
	cmpl	$79, -8(%ebp)
	jle	.L21
	addl	$1, -4(%ebp)
.L19:
	cmpl	$23, -4(%ebp)
	jle	.L22
	movl	$0, -12(%ebp)
	jmp	.L23
.L24:
	movl	-12(%ebp), %eax
	addl	$1920, %eax
	addl	%eax, %eax
	movl	%eax, -16(%ebp)
	movl	-16(%ebp), %edx
	movl	8(%ebp), %eax
	addl	%edx, %eax
	movb	$32, (%eax)
	movl	-16(%ebp), %eax
	leal	1(%eax), %edx
	movl	8(%ebp), %eax
	addl	%edx, %eax
	movb	$15, (%eax)
	addl	$1, -12(%ebp)
.L23:
	cmpl	$79, -12(%ebp)
	jle	.L24
	movl	16(%ebp), %eax
	movl	$24, (%eax)
	jmp	.L16
.L25:
	nop
.L16:
	leave
	ret
	.size	_Z6scrollPVhRiS1_, .-_Z6scrollPVhRiS1_
	.section	.text._Z8put_charPVhRiS1_ch,"ax",@progbits
	.globl	_Z8put_charPVhRiS1_ch
	.type	_Z8put_charPVhRiS1_ch, @function
_Z8put_charPVhRiS1_ch:
	pushl	%ebp
	movl	%esp, %ebp
	subl	$24, %esp
	movl	20(%ebp), %edx
	movl	24(%ebp), %eax
	movb	%dl, -20(%ebp)
	movb	%al, -24(%ebp)
	cmpb	$10, -20(%ebp)
	jne	.L27
	movl	12(%ebp), %eax
	movl	$0, (%eax)
	movl	16(%ebp), %eax
	movl	(%eax), %eax
	leal	1(%eax), %edx
	movl	16(%ebp), %eax
	movl	%edx, (%eax)
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z6scrollPVhRiS1_
	addl	$12, %esp
	jmp	.L26
.L27:
	cmpb	$8, -20(%ebp)
	jne	.L29
	movl	12(%ebp), %eax
	movl	(%eax), %eax
	testl	%eax, %eax
	jle	.L30
	movl	12(%ebp), %eax
	movl	(%eax), %eax
	leal	-1(%eax), %edx
	movl	12(%ebp), %eax
	movl	%edx, (%eax)
	jmp	.L31
.L30:
	movl	16(%ebp), %eax
	movl	(%eax), %eax
	testl	%eax, %eax
	jle	.L34
	movl	16(%ebp), %eax
	movl	(%eax), %eax
	leal	-1(%eax), %edx
	movl	16(%ebp), %eax
	movl	%edx, (%eax)
	movl	12(%ebp), %eax
	movl	$79, (%eax)
.L31:
	movl	16(%ebp), %eax
	movl	(%eax), %edx
	movl	%edx, %eax
	sall	$2, %eax
	addl	%edx, %eax
	sall	$4, %eax
	movl	%eax, %edx
	movl	12(%ebp), %eax
	movl	(%eax), %eax
	addl	%edx, %eax
	addl	%eax, %eax
	movl	%eax, -8(%ebp)
	movl	-8(%ebp), %edx
	movl	8(%ebp), %eax
	addl	%edx, %eax
	movb	$32, (%eax)
	movl	-8(%ebp), %eax
	leal	1(%eax), %edx
	movl	8(%ebp), %eax
	addl	%edx, %eax
	movb	$15, (%eax)
	jmp	.L26
.L29:
	movl	12(%ebp), %eax
	movl	(%eax), %eax
	cmpl	$79, %eax
	jle	.L33
	movl	12(%ebp), %eax
	movl	$0, (%eax)
	movl	16(%ebp), %eax
	movl	(%eax), %eax
	leal	1(%eax), %edx
	movl	16(%ebp), %eax
	movl	%edx, (%eax)
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z6scrollPVhRiS1_
	addl	$12, %esp
.L33:
	movl	16(%ebp), %eax
	movl	(%eax), %edx
	movl	%edx, %eax
	sall	$2, %eax
	addl	%edx, %eax
	sall	$4, %eax
	movl	%eax, %edx
	movl	12(%ebp), %eax
	movl	(%eax), %eax
	addl	%edx, %eax
	addl	%eax, %eax
	movl	%eax, -4(%ebp)
	movl	-4(%ebp), %edx
	movl	8(%ebp), %eax
	addl	%eax, %edx
	movzbl	-20(%ebp), %eax
	movb	%al, (%edx)
	movl	-4(%ebp), %eax
	leal	1(%eax), %edx
	movl	8(%ebp), %eax
	addl	%eax, %edx
	movzbl	-24(%ebp), %eax
	movb	%al, (%edx)
	movl	12(%ebp), %eax
	movl	(%eax), %eax
	leal	1(%eax), %edx
	movl	12(%ebp), %eax
	movl	%edx, (%eax)
	movl	12(%ebp), %eax
	movl	(%eax), %eax
	cmpl	$79, %eax
	jle	.L26
	movl	12(%ebp), %eax
	movl	$0, (%eax)
	movl	16(%ebp), %eax
	movl	(%eax), %eax
	leal	1(%eax), %edx
	movl	16(%ebp), %eax
	movl	%edx, (%eax)
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z6scrollPVhRiS1_
	addl	$12, %esp
	jmp	.L26
.L34:
	nop
.L26:
	leave
	ret
	.size	_Z8put_charPVhRiS1_ch, .-_Z8put_charPVhRiS1_ch
	.section	.text._Z5printPVhRiS1_PKch,"ax",@progbits
	.globl	_Z5printPVhRiS1_PKch
	.type	_Z5printPVhRiS1_PKch, @function
_Z5printPVhRiS1_PKch:
	pushl	%ebp
	movl	%esp, %ebp
	subl	$20, %esp
	movl	24(%ebp), %eax
	movb	%al, -20(%ebp)
	movl	$0, -4(%ebp)
	jmp	.L36
.L37:
	movzbl	-20(%ebp), %edx
	movl	-4(%ebp), %ecx
	movl	20(%ebp), %eax
	addl	%ecx, %eax
	movzbl	(%eax), %eax
	movsbl	%al, %eax
	pushl	%edx
	pushl	%eax
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z8put_charPVhRiS1_ch
	addl	$20, %esp
	addl	$1, -4(%ebp)
.L36:
	movl	-4(%ebp), %edx
	movl	20(%ebp), %eax
	addl	%edx, %eax
	movzbl	(%eax), %eax
	testb	%al, %al
	jne	.L37
	nop
	nop
	leave
	ret
	.size	_Z5printPVhRiS1_PKch, .-_Z5printPVhRiS1_PKch
	.globl	idt
	.section	.bss.idt,"aw",@nobits
	.align 32
	.type	idt, @object
	.size	idt, 2048
idt:
	.zero	2048
	.globl	idt_pointer
	.section	.bss.idt_pointer,"aw",@nobits
	.align 4
	.type	idt_pointer, @object
	.size	idt_pointer, 6
idt_pointer:
	.zero	6
	.section	.text._Z12set_idt_gateijth,"ax",@progbits
	.globl	_Z12set_idt_gateijth
	.type	_Z12set_idt_gateijth, @function
_Z12set_idt_gateijth:
	pushl	%ebp
	movl	%esp, %ebp
	subl	$8, %esp
	movl	16(%ebp), %edx
	movl	20(%ebp), %eax
	movw	%dx, -4(%ebp)
	movb	%al, -8(%ebp)
	movl	12(%ebp), %eax
	movl	%eax, %edx
	movl	8(%ebp), %eax
	movw	%dx, idt(,%eax,8)
	movl	8(%ebp), %eax
	movzwl	-4(%ebp), %edx
	movw	%dx, idt+2(,%eax,8)
	movl	8(%ebp), %eax
	movb	$0, idt+4(,%eax,8)
	movl	8(%ebp), %eax
	movzbl	-8(%ebp), %edx
	movb	%dl, idt+5(,%eax,8)
	movl	12(%ebp), %eax
	shrl	$16, %eax
	movl	%eax, %edx
	movl	8(%ebp), %eax
	movw	%dx, idt+6(,%eax,8)
	nop
	leave
	ret
	.size	_Z12set_idt_gateijth, .-_Z12set_idt_gateijth
	.section	.text._ZL8load_idtv,"ax",@progbits
	.type	_ZL8load_idtv, @function
_ZL8load_idtv:
	pushl	%ebp
	movl	%esp, %ebp
#APP
# 293 "kernel.cpp" 1
	lidt idt_pointer
# 0 "" 2
#NO_APP
	nop
	popl	%ebp
	ret
	.size	_ZL8load_idtv, .-_ZL8load_idtv
	.globl	timer_ticks
	.section	.bss.timer_ticks,"aw",@nobits
	.align 4
	.type	timer_ticks, @object
	.size	timer_ticks, 4
timer_ticks:
	.zero	4
	.section	.text._Z8init_pitv,"ax",@progbits
	.globl	_Z8init_pitv
	.type	_Z8init_pitv, @function
_Z8init_pitv:
	pushl	%ebp
	movl	%esp, %ebp
	subl	$16, %esp
	movl	$11931, -4(%ebp)
	pushl	$54
	pushl	$67
	call	_ZL4outbth
	addl	$8, %esp
	movl	-4(%ebp), %eax
	movzbl	%al, %eax
	pushl	%eax
	pushl	$64
	call	_ZL4outbth
	addl	$8, %esp
	movl	-4(%ebp), %eax
	shrl	$8, %eax
	movzbl	%al, %eax
	pushl	%eax
	pushl	$64
	call	_ZL4outbth
	addl	$8, %esp
	nop
	leave
	ret
	.size	_Z8init_pitv, .-_Z8init_pitv
	.globl	keyboard_buffer
	.section	.bss.keyboard_buffer,"aw",@nobits
	.align 32
	.type	keyboard_buffer, @object
	.size	keyboard_buffer, 256
keyboard_buffer:
	.zero	256
	.globl	keyboard_head
	.section	.bss.keyboard_head,"aw",@nobits
	.align 4
	.type	keyboard_head, @object
	.size	keyboard_head, 4
keyboard_head:
	.zero	4
	.globl	keyboard_tail
	.section	.bss.keyboard_tail,"aw",@nobits
	.align 4
	.type	keyboard_tail, @object
	.size	keyboard_tail, 4
keyboard_tail:
	.zero	4
	.globl	shift_pressed
	.section	.bss.shift_pressed,"aw",@nobits
	.type	shift_pressed, @object
	.size	shift_pressed, 1
shift_pressed:
	.zero	1
	.section	.text._Z13keyboard_pushc,"ax",@progbits
	.globl	_Z13keyboard_pushc
	.type	_Z13keyboard_pushc, @function
_Z13keyboard_pushc:
	pushl	%ebp
	movl	%esp, %ebp
	subl	$20, %esp
	movl	8(%ebp), %eax
	movb	%al, -20(%ebp)
	movl	keyboard_head, %eax
	addl	$1, %eax
	andl	$255, %eax
	movl	%eax, -4(%ebp)
	movl	keyboard_tail, %eax
	cmpl	%eax, -4(%ebp)
	sete	%al
	testb	%al, %al
	jne	.L44
	movzbl	-20(%ebp), %edx
	movl	keyboard_head, %eax
	movb	%dl, keyboard_buffer(%eax)
	movl	-4(%ebp), %eax
	movl	%eax, keyboard_head
	jmp	.L41
.L44:
	nop
.L41:
	leave
	ret
	.size	_Z13keyboard_pushc, .-_Z13keyboard_pushc
	.section	.rodata._ZZ17scancode_to_asciihE12normal_table,"a"
	.align 32
	.type	_ZZ17scancode_to_asciihE12normal_table, @object
	.size	_ZZ17scancode_to_asciihE12normal_table, 58
_ZZ17scancode_to_asciihE12normal_table:
	.string	""
	.string	"\0331234567890-=\b\tqwertyuiop[]\n"
	.string	"asdfghjkl;'`"
	.string	"\\zxcvbnm,./"
	.string	"*"
	.ascii	" "
	.section	.rodata._ZZ17scancode_to_asciihE11shift_table,"a"
	.align 32
	.type	_ZZ17scancode_to_asciihE11shift_table, @object
	.size	_ZZ17scancode_to_asciihE11shift_table, 58
_ZZ17scancode_to_asciihE11shift_table:
	.string	""
	.string	"\033!@#$%^&*()_+\b\tQWERTYUIOP{}\n"
	.string	"ASDFGHJKL:\"~"
	.string	"|ZXCVBNM<>?"
	.string	"*"
	.ascii	" "
	.section	.text._Z17scancode_to_asciih,"ax",@progbits
	.globl	_Z17scancode_to_asciih
	.type	_Z17scancode_to_asciih, @function
_Z17scancode_to_asciih:
	pushl	%ebp
	movl	%esp, %ebp
	subl	$4, %esp
	movl	8(%ebp), %eax
	movb	%al, -4(%ebp)
	cmpb	$57, -4(%ebp)
	jbe	.L46
	movl	$0, %eax
	jmp	.L47
.L46:
	movzbl	shift_pressed, %eax
	testb	%al, %al
	je	.L48
	movzbl	-4(%ebp), %eax
	movzbl	_ZZ17scancode_to_asciihE11shift_table(%eax), %eax
	jmp	.L47
.L48:
	movzbl	-4(%ebp), %eax
	movzbl	_ZZ17scancode_to_asciihE12normal_table(%eax), %eax
.L47:
	leave
	ret
	.size	_Z17scancode_to_asciih, .-_Z17scancode_to_asciih
	.section	.text._Z9pic_remapv,"ax",@progbits
	.globl	_Z9pic_remapv
	.type	_Z9pic_remapv, @function
_Z9pic_remapv:
	pushl	%ebp
	movl	%esp, %ebp
	pushl	$17
	pushl	$32
	call	_ZL4outbth
	addl	$8, %esp
	pushl	$17
	pushl	$160
	call	_ZL4outbth
	addl	$8, %esp
	pushl	$32
	pushl	$33
	call	_ZL4outbth
	addl	$8, %esp
	pushl	$40
	pushl	$161
	call	_ZL4outbth
	addl	$8, %esp
	pushl	$4
	pushl	$33
	call	_ZL4outbth
	addl	$8, %esp
	pushl	$2
	pushl	$161
	call	_ZL4outbth
	addl	$8, %esp
	pushl	$1
	pushl	$33
	call	_ZL4outbth
	addl	$8, %esp
	pushl	$1
	pushl	$161
	call	_ZL4outbth
	addl	$8, %esp
	pushl	$252
	pushl	$33
	call	_ZL4outbth
	addl	$8, %esp
	pushl	$255
	pushl	$161
	call	_ZL4outbth
	addl	$8, %esp
	nop
	leave
	ret
	.size	_Z9pic_remapv, .-_Z9pic_remapv
	.section	.text.interrupt_handler,"ax",@progbits
	.globl	interrupt_handler
	.type	interrupt_handler, @function
interrupt_handler:
	pushl	%ebp
	movl	%esp, %ebp
	subl	$16, %esp
	pushl	$96
	call	_ZL3inbt
	addl	$4, %esp
	movb	%al, -1(%ebp)
	cmpb	$42, -1(%ebp)
	je	.L51
	cmpb	$54, -1(%ebp)
	jne	.L52
.L51:
	movb	$1, shift_pressed
	jmp	.L53
.L52:
	cmpb	$-86, -1(%ebp)
	je	.L54
	cmpb	$-74, -1(%ebp)
	jne	.L55
.L54:
	movb	$0, shift_pressed
	jmp	.L53
.L55:
	movzbl	-1(%ebp), %eax
	testb	%al, %al
	js	.L53
	movzbl	-1(%ebp), %eax
	pushl	%eax
	call	_Z17scancode_to_asciih
	addl	$4, %esp
	movb	%al, -2(%ebp)
	cmpb	$0, -2(%ebp)
	je	.L53
	movsbl	-2(%ebp), %eax
	pushl	%eax
	call	_Z13keyboard_pushc
	addl	$4, %esp
.L53:
	pushl	$32
	pushl	$32
	call	_ZL4outbth
	addl	$8, %esp
	nop
	leave
	ret
	.size	interrupt_handler, .-interrupt_handler
	.section	.text._Z8init_idtv,"ax",@progbits
	.globl	_Z8init_idtv
	.type	_Z8init_idtv, @function
_Z8init_idtv:
	pushl	%ebp
	movl	%esp, %ebp
	subl	$16, %esp
	movl	$0, -4(%ebp)
	jmp	.L57
.L58:
	movl	$isr_default, %eax
	pushl	$142
	pushl	$8
	pushl	%eax
	pushl	-4(%ebp)
	call	_Z12set_idt_gateijth
	addl	$16, %esp
	addl	$1, -4(%ebp)
.L57:
	cmpl	$255, -4(%ebp)
	jle	.L58
	movl	$isr_timer, %eax
	pushl	$142
	pushl	$8
	pushl	%eax
	pushl	$32
	call	_Z12set_idt_gateijth
	addl	$16, %esp
	movl	$isr_keyboard, %eax
	pushl	$142
	pushl	$8
	pushl	%eax
	pushl	$33
	call	_Z12set_idt_gateijth
	addl	$16, %esp
	movw	$2047, idt_pointer
	movl	$idt, %eax
	movl	%eax, idt_pointer+2
	call	_ZL8load_idtv
	nop
	leave
	ret
	.size	_Z8init_idtv, .-_Z8init_idtv
	.section	.text._Z18keyboard_availablev,"ax",@progbits
	.globl	_Z18keyboard_availablev
	.type	_Z18keyboard_availablev, @function
_Z18keyboard_availablev:
	pushl	%ebp
	movl	%esp, %ebp
	movl	keyboard_head, %edx
	movl	keyboard_tail, %eax
	cmpl	%eax, %edx
	setne	%al
	popl	%ebp
	ret
	.size	_Z18keyboard_availablev, .-_Z18keyboard_availablev
	.section	.text._Z12keyboard_getv,"ax",@progbits
	.globl	_Z12keyboard_getv
	.type	_Z12keyboard_getv, @function
_Z12keyboard_getv:
	pushl	%ebp
	movl	%esp, %ebp
	subl	$16, %esp
.L64:
	call	_Z18keyboard_availablev
	testb	%al, %al
	je	.L62
#APP
# 566 "kernel.cpp" 1
	cli
# 0 "" 2
#NO_APP
	movl	keyboard_tail, %eax
	movzbl	keyboard_buffer(%eax), %eax
	movb	%al, -1(%ebp)
	movl	keyboard_tail, %eax
	addl	$1, %eax
	movzbl	%al, %eax
	movl	%eax, keyboard_tail
#APP
# 575 "kernel.cpp" 1
	sti
# 0 "" 2
#NO_APP
	movzbl	-1(%ebp), %eax
	jmp	.L65
.L62:
#APP
# 580 "kernel.cpp" 1
	hlt
# 0 "" 2
#NO_APP
	jmp	.L64
.L65:
	leave
	ret
	.size	_Z12keyboard_getv, .-_Z12keyboard_getv
	.section	.text._Z13memory_bitmapv,"ax",@progbits
	.globl	_Z13memory_bitmapv
	.type	_Z13memory_bitmapv, @function
_Z13memory_bitmapv:
	pushl	%ebp
	movl	%esp, %ebp
	movl	$393216, %eax
	popl	%ebp
	ret
	.size	_Z13memory_bitmapv, .-_Z13memory_bitmapv
	.section	.text._Z10bitmap_setj,"ax",@progbits
	.globl	_Z10bitmap_setj
	.type	_Z10bitmap_setj, @function
_Z10bitmap_setj:
	pushl	%ebp
	movl	%esp, %ebp
	pushl	%esi
	pushl	%ebx
	subl	$16, %esp
	call	_Z13memory_bitmapv
	movl	%eax, -12(%ebp)
	movl	8(%ebp), %eax
	shrl	$3, %eax
	movl	-12(%ebp), %edx
	addl	%eax, %edx
	movzbl	(%edx), %edx
	movl	%edx, %esi
	movl	8(%ebp), %edx
	andl	$7, %edx
	movl	$1, %ebx
	movl	%edx, %ecx
	sall	%cl, %ebx
	movl	%ebx, %edx
	movl	%esi, %ecx
	orl	%edx, %ecx
	movl	-12(%ebp), %edx
	addl	%edx, %eax
	movl	%ecx, %edx
	movb	%dl, (%eax)
	nop
	addl	$16, %esp
	popl	%ebx
	popl	%esi
	popl	%ebp
	ret
	.size	_Z10bitmap_setj, .-_Z10bitmap_setj
	.section	.text._Z12bitmap_clearj,"ax",@progbits
	.globl	_Z12bitmap_clearj
	.type	_Z12bitmap_clearj, @function
_Z12bitmap_clearj:
	pushl	%ebp
	movl	%esp, %ebp
	pushl	%esi
	pushl	%ebx
	subl	$16, %esp
	call	_Z13memory_bitmapv
	movl	%eax, -12(%ebp)
	movl	8(%ebp), %eax
	shrl	$3, %eax
	movl	-12(%ebp), %edx
	addl	%eax, %edx
	movzbl	(%edx), %edx
	movl	%edx, %esi
	movl	8(%ebp), %edx
	andl	$7, %edx
	movl	$1, %ebx
	movl	%edx, %ecx
	sall	%cl, %ebx
	movl	%ebx, %edx
	notl	%edx
	movl	%esi, %ecx
	andl	%edx, %ecx
	movl	-12(%ebp), %edx
	addl	%edx, %eax
	movl	%ecx, %edx
	movb	%dl, (%eax)
	nop
	addl	$16, %esp
	popl	%ebx
	popl	%esi
	popl	%ebp
	ret
	.size	_Z12bitmap_clearj, .-_Z12bitmap_clearj
	.section	.text._Z11bitmap_testj,"ax",@progbits
	.globl	_Z11bitmap_testj
	.type	_Z11bitmap_testj, @function
_Z11bitmap_testj:
	pushl	%ebp
	movl	%esp, %ebp
	subl	$16, %esp
	call	_Z13memory_bitmapv
	movl	%eax, -4(%ebp)
	movl	8(%ebp), %eax
	shrl	$3, %eax
	movl	%eax, %edx
	movl	-4(%ebp), %eax
	addl	%edx, %eax
	movzbl	(%eax), %eax
	movzbl	%al, %edx
	movl	8(%ebp), %eax
	andl	$7, %eax
	movl	%eax, %ecx
	sarl	%cl, %edx
	movl	%edx, %eax
	andl	$1, %eax
	testl	%eax, %eax
	setne	%al
	leave
	ret
	.size	_Z11bitmap_testj, .-_Z11bitmap_testj
	.globl	total_memory_pages
	.section	.bss.total_memory_pages,"aw",@nobits
	.align 4
	.type	total_memory_pages, @object
	.size	total_memory_pages, 4
total_memory_pages:
	.zero	4
	.globl	free_memory_pages
	.section	.bss.free_memory_pages,"aw",@nobits
	.align 4
	.type	free_memory_pages, @object
	.size	free_memory_pages, 4
free_memory_pages:
	.zero	4
	.section	.text._Z22mark_memory_range_freejj,"ax",@progbits
	.globl	_Z22mark_memory_range_freejj
	.type	_Z22mark_memory_range_freejj, @function
_Z22mark_memory_range_freejj:
	pushl	%ebp
	movl	%esp, %ebp
	subl	$16, %esp
	cmpl	$2097152, 12(%ebp)
	jbe	.L81
	cmpl	$2097151, 8(%ebp)
	ja	.L75
	movl	$2097152, 8(%ebp)
.L75:
	movl	8(%ebp), %eax
	addl	$4095, %eax
	shrl	$12, %eax
	movl	%eax, -12(%ebp)
	movl	12(%ebp), %eax
	shrl	$12, %eax
	movl	%eax, -4(%ebp)
	cmpl	$1048575, -12(%ebp)
	ja	.L82
	cmpl	$1048576, -4(%ebp)
	jbe	.L77
	movl	$1048576, -4(%ebp)
.L77:
	movl	-12(%ebp), %eax
	movl	%eax, -8(%ebp)
	jmp	.L78
.L80:
	pushl	-8(%ebp)
	call	_Z11bitmap_testj
	addl	$4, %esp
	testb	%al, %al
	je	.L79
	pushl	-8(%ebp)
	call	_Z12bitmap_clearj
	addl	$4, %esp
	movl	free_memory_pages, %eax
	addl	$1, %eax
	movl	%eax, free_memory_pages
.L79:
	addl	$1, -8(%ebp)
.L78:
	movl	-8(%ebp), %eax
	cmpl	-4(%ebp), %eax
	jb	.L80
	jmp	.L72
.L81:
	nop
	jmp	.L72
.L82:
	nop
.L72:
	leave
	ret
	.size	_Z22mark_memory_range_freejj, .-_Z22mark_memory_range_freejj
	.section	.text._Z19init_memory_managerv,"ax",@progbits
	.globl	_Z19init_memory_managerv
	.type	_Z19init_memory_managerv, @function
_Z19init_memory_managerv:
	pushl	%ebp
	movl	%esp, %ebp
	subl	$48, %esp
	call	_Z13memory_bitmapv
	movl	%eax, -20(%ebp)
	movl	$0, -4(%ebp)
	jmp	.L84
.L85:
	movl	-4(%ebp), %edx
	movl	-20(%ebp), %eax
	addl	%edx, %eax
	movb	$-1, (%eax)
	addl	$1, -4(%ebp)
.L84:
	cmpl	$131071, -4(%ebp)
	jle	.L85
	movl	$0, total_memory_pages
	movl	$0, free_memory_pages
	movl	$1280, %eax
	movzwl	(%eax), %eax
	movw	%ax, -22(%ebp)
	movl	$1284, -28(%ebp)
	movl	$0, -8(%ebp)
	jmp	.L86
.L94:
	movl	-8(%ebp), %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$3, %eax
	movl	%eax, %edx
	movl	-28(%ebp), %eax
	addl	%edx, %eax
	movl	%eax, -32(%ebp)
	movl	-32(%ebp), %eax
	movl	16(%eax), %eax
	cmpl	$1, %eax
	jne	.L98
	movl	-32(%ebp), %eax
	movl	4(%eax), %eax
	testl	%eax, %eax
	jne	.L99
	movl	-32(%ebp), %eax
	movl	(%eax), %eax
	movl	%eax, -36(%ebp)
	movl	-32(%ebp), %eax
	movl	8(%eax), %eax
	movl	%eax, -40(%ebp)
	movl	-32(%ebp), %eax
	movl	12(%eax), %eax
	testl	%eax, %eax
	jne	.L90
	movl	-36(%ebp), %edx
	movl	-40(%ebp), %eax
	addl	%edx, %eax
	cmpl	-36(%ebp), %eax
	jnb	.L91
.L90:
	movl	$-1, -12(%ebp)
	jmp	.L92
.L91:
	movl	-36(%ebp), %edx
	movl	-40(%ebp), %eax
	addl	%edx, %eax
	movl	%eax, -12(%ebp)
.L92:
	cmpl	$2097152, -12(%ebp)
	jbe	.L88
	pushl	-12(%ebp)
	pushl	-36(%ebp)
	call	_Z22mark_memory_range_freejj
	addl	$8, %esp
	jmp	.L88
.L98:
	nop
	jmp	.L88
.L99:
	nop
.L88:
	addl	$1, -8(%ebp)
.L86:
	movzwl	-22(%ebp), %eax
	cmpl	%eax, -8(%ebp)
	jnb	.L93
	cmpl	$31, -8(%ebp)
	jbe	.L94
.L93:
	movl	$512, -16(%ebp)
	jmp	.L95
.L97:
	pushl	-16(%ebp)
	call	_Z11bitmap_testj
	addl	$4, %esp
	xorl	$1, %eax
	testb	%al, %al
	je	.L96
	movl	total_memory_pages, %eax
	addl	$1, %eax
	movl	%eax, total_memory_pages
.L96:
	addl	$1, -16(%ebp)
.L95:
	cmpl	$1048575, -16(%ebp)
	jbe	.L97
	nop
	nop
	leave
	ret
	.size	_Z19init_memory_managerv, .-_Z19init_memory_managerv
	.section	.text._Z10alloc_pagev,"ax",@progbits
	.globl	_Z10alloc_pagev
	.type	_Z10alloc_pagev, @function
_Z10alloc_pagev:
	pushl	%ebp
	movl	%esp, %ebp
	subl	$16, %esp
	movl	$512, -4(%ebp)
	jmp	.L101
.L105:
	pushl	-4(%ebp)
	call	_Z11bitmap_testj
	addl	$4, %esp
	xorl	$1, %eax
	testb	%al, %al
	je	.L102
	pushl	-4(%ebp)
	call	_Z10bitmap_setj
	addl	$4, %esp
	movl	free_memory_pages, %eax
	testl	%eax, %eax
	je	.L103
	movl	free_memory_pages, %eax
	subl	$1, %eax
	movl	%eax, free_memory_pages
.L103:
	movl	-4(%ebp), %eax
	sall	$12, %eax
	jmp	.L104
.L102:
	addl	$1, -4(%ebp)
.L101:
	cmpl	$1048575, -4(%ebp)
	jbe	.L105
	movl	$0, %eax
.L104:
	leave
	ret
	.size	_Z10alloc_pagev, .-_Z10alloc_pagev
	.section	.text._Z9free_pagej,"ax",@progbits
	.globl	_Z9free_pagej
	.type	_Z9free_pagej, @function
_Z9free_pagej:
	pushl	%ebp
	movl	%esp, %ebp
	subl	$16, %esp
	cmpl	$2097151, 8(%ebp)
	jbe	.L111
	movl	8(%ebp), %eax
	andl	$4095, %eax
	testl	%eax, %eax
	jne	.L112
	movl	8(%ebp), %eax
	shrl	$12, %eax
	movl	%eax, -4(%ebp)
	cmpl	$1048575, -4(%ebp)
	ja	.L113
	pushl	-4(%ebp)
	call	_Z11bitmap_testj
	addl	$4, %esp
	testb	%al, %al
	je	.L106
	pushl	-4(%ebp)
	call	_Z12bitmap_clearj
	addl	$4, %esp
	movl	free_memory_pages, %eax
	addl	$1, %eax
	movl	%eax, free_memory_pages
	jmp	.L106
.L111:
	nop
	jmp	.L106
.L112:
	nop
	jmp	.L106
.L113:
	nop
.L106:
	leave
	ret
	.size	_Z9free_pagej, .-_Z9free_pagej
	.globl	paging_enabled
	.section	.bss.paging_enabled,"aw",@nobits
	.type	paging_enabled, @object
	.size	paging_enabled, 1
paging_enabled:
	.zero	1
	.section	.text._Z11init_pagingv,"ax",@progbits
	.globl	_Z11init_pagingv
	.type	_Z11init_pagingv, @function
_Z11init_pagingv:
	pushl	%ebp
	movl	%esp, %ebp
	subl	$48, %esp
	movl	$1048576, -20(%ebp)
	movl	$1052672, -24(%ebp)
	movl	$0, -4(%ebp)
	jmp	.L115
.L116:
	movl	-4(%ebp), %eax
	leal	0(,%eax,4), %edx
	movl	-20(%ebp), %eax
	addl	%edx, %eax
	movl	$0, (%eax)
	addl	$1, -4(%ebp)
.L115:
	cmpl	$1023, -4(%ebp)
	jle	.L116
	movl	$0, -8(%ebp)
	jmp	.L117
.L120:
	movl	-8(%ebp), %eax
	sall	$12, %eax
	movl	%eax, %edx
	movl	-24(%ebp), %eax
	addl	%edx, %eax
	movl	%eax, -36(%ebp)
	movl	$0, -12(%ebp)
	jmp	.L118
.L119:
	movl	-8(%ebp), %eax
	sall	$10, %eax
	movl	%eax, %edx
	movl	-12(%ebp), %eax
	addl	%edx, %eax
	sall	$12, %eax
	movl	%eax, -40(%ebp)
	movl	-12(%ebp), %eax
	leal	0(,%eax,4), %edx
	movl	-36(%ebp), %eax
	addl	%edx, %eax
	movl	-40(%ebp), %edx
	orl	$3, %edx
	movl	%edx, (%eax)
	addl	$1, -12(%ebp)
.L118:
	cmpl	$1023, -12(%ebp)
	jle	.L119
	movl	-36(%ebp), %edx
	movl	-8(%ebp), %eax
	leal	0(,%eax,4), %ecx
	movl	-20(%ebp), %eax
	addl	%ecx, %eax
	orl	$3, %edx
	movl	%edx, (%eax)
	addl	$1, -8(%ebp)
.L117:
	cmpl	$3, -8(%ebp)
	jle	.L120
	movl	$1069056, -28(%ebp)
	movl	$0, -16(%ebp)
	jmp	.L121
.L122:
	movl	-16(%ebp), %eax
	leal	0(,%eax,4), %edx
	movl	-28(%ebp), %eax
	addl	%edx, %eax
	movl	$0, (%eax)
	addl	$1, -16(%ebp)
.L121:
	cmpl	$1023, -16(%ebp)
	jle	.L122
	movl	-20(%ebp), %eax
	addl	$16, %eax
	movl	$1069059, (%eax)
	pushl	$1048576
	call	_ZL9write_cr3j
	addl	$4, %esp
	call	_ZL8read_cr0v
	movl	%eax, -32(%ebp)
	orl	$-2147483648, -32(%ebp)
	movl	-32(%ebp), %eax
#APP
# 912 "kernel.cpp" 1
	mov %eax, %cr0
# 0 "" 2
#NO_APP
	movb	$1, paging_enabled
	nop
	leave
	ret
	.size	_Z11init_pagingv, .-_Z11init_pagingv
	.section	.text._Z8page_mapjj,"ax",@progbits
	.globl	_Z8page_mapjj
	.type	_Z8page_mapjj, @function
_Z8page_mapjj:
	pushl	%ebp
	movl	%esp, %ebp
	subl	$32, %esp
	movl	8(%ebp), %eax
	shrl	$22, %eax
	movl	%eax, -8(%ebp)
	movl	8(%ebp), %eax
	shrl	$12, %eax
	andl	$1023, %eax
	movl	%eax, -12(%ebp)
	movl	$1048576, -16(%ebp)
	movl	-8(%ebp), %eax
	leal	0(,%eax,4), %edx
	movl	-16(%ebp), %eax
	addl	%edx, %eax
	movl	(%eax), %eax
	andl	$1, %eax
	testl	%eax, %eax
	jne	.L124
	call	_Z10alloc_pagev
	movl	%eax, -20(%ebp)
	cmpl	$0, -20(%ebp)
	je	.L129
	movl	-20(%ebp), %eax
	movl	%eax, -24(%ebp)
	movl	$0, -4(%ebp)
	jmp	.L127
.L128:
	movl	-4(%ebp), %eax
	leal	0(,%eax,4), %edx
	movl	-24(%ebp), %eax
	addl	%edx, %eax
	movl	$0, (%eax)
	addl	$1, -4(%ebp)
.L127:
	cmpl	$1023, -4(%ebp)
	jle	.L128
	movl	-8(%ebp), %eax
	leal	0(,%eax,4), %edx
	movl	-16(%ebp), %eax
	addl	%edx, %eax
	movl	-20(%ebp), %edx
	orl	$3, %edx
	movl	%edx, (%eax)
.L124:
	movl	-8(%ebp), %eax
	leal	0(,%eax,4), %edx
	movl	-16(%ebp), %eax
	addl	%edx, %eax
	movl	(%eax), %eax
	andl	$-4096, %eax
	movl	%eax, -28(%ebp)
	movl	-28(%ebp), %eax
	movl	%eax, -32(%ebp)
	movl	12(%ebp), %eax
	andl	$-4096, %eax
	movl	%eax, %edx
	movl	-12(%ebp), %eax
	leal	0(,%eax,4), %ecx
	movl	-32(%ebp), %eax
	addl	%ecx, %eax
	orl	$3, %edx
	movl	%edx, (%eax)
	pushl	8(%ebp)
	call	_ZL6invlpgj
	addl	$4, %esp
	jmp	.L123
.L129:
	nop
.L123:
	leave
	ret
	.size	_Z8page_mapjj, .-_Z8page_mapjj
	.section	.text._Z15page_is_presentj,"ax",@progbits
	.globl	_Z15page_is_presentj
	.type	_Z15page_is_presentj, @function
_Z15page_is_presentj:
	pushl	%ebp
	movl	%esp, %ebp
	subl	$32, %esp
	movl	8(%ebp), %eax
	shrl	$22, %eax
	movl	%eax, -4(%ebp)
	movl	8(%ebp), %eax
	shrl	$12, %eax
	andl	$1023, %eax
	movl	%eax, -8(%ebp)
	movl	$1048576, -12(%ebp)
	movl	-4(%ebp), %eax
	leal	0(,%eax,4), %edx
	movl	-12(%ebp), %eax
	addl	%edx, %eax
	movl	(%eax), %eax
	andl	$1, %eax
	testl	%eax, %eax
	jne	.L131
	movl	$0, %eax
	jmp	.L132
.L131:
	movl	-4(%ebp), %eax
	leal	0(,%eax,4), %edx
	movl	-12(%ebp), %eax
	addl	%edx, %eax
	movl	(%eax), %eax
	andl	$-4096, %eax
	movl	%eax, -16(%ebp)
	movl	-16(%ebp), %eax
	movl	%eax, -20(%ebp)
	movl	-8(%ebp), %eax
	leal	0(,%eax,4), %edx
	movl	-20(%ebp), %eax
	addl	%edx, %eax
	movl	(%eax), %eax
	andl	$1, %eax
	testl	%eax, %eax
	setne	%al
.L132:
	leave
	ret
	.size	_Z15page_is_presentj, .-_Z15page_is_presentj
	.section	.text._Z17page_get_physicalj,"ax",@progbits
	.globl	_Z17page_get_physicalj
	.type	_Z17page_get_physicalj, @function
_Z17page_get_physicalj:
	pushl	%ebp
	movl	%esp, %ebp
	subl	$32, %esp
	movl	8(%ebp), %eax
	shrl	$22, %eax
	movl	%eax, -4(%ebp)
	movl	8(%ebp), %eax
	shrl	$12, %eax
	andl	$1023, %eax
	movl	%eax, -8(%ebp)
	movl	$1048576, -12(%ebp)
	movl	-4(%ebp), %eax
	leal	0(,%eax,4), %edx
	movl	-12(%ebp), %eax
	addl	%edx, %eax
	movl	(%eax), %eax
	andl	$1, %eax
	testl	%eax, %eax
	jne	.L134
	movl	$0, %eax
	jmp	.L135
.L134:
	movl	-4(%ebp), %eax
	leal	0(,%eax,4), %edx
	movl	-12(%ebp), %eax
	addl	%edx, %eax
	movl	(%eax), %eax
	andl	$-4096, %eax
	movl	%eax, -16(%ebp)
	movl	-16(%ebp), %eax
	movl	%eax, -20(%ebp)
	movl	-8(%ebp), %eax
	leal	0(,%eax,4), %edx
	movl	-20(%ebp), %eax
	addl	%edx, %eax
	movl	(%eax), %eax
	andl	$1, %eax
	testl	%eax, %eax
	sete	%al
	testb	%al, %al
	je	.L136
	movl	$0, %eax
	jmp	.L135
.L136:
	movl	-8(%ebp), %eax
	leal	0(,%eax,4), %edx
	movl	-20(%ebp), %eax
	addl	%edx, %eax
	movl	(%eax), %eax
	andl	$-4096, %eax
.L135:
	leave
	ret
	.size	_Z17page_get_physicalj, .-_Z17page_get_physicalj
	.section	.text._Z10page_unmapj,"ax",@progbits
	.globl	_Z10page_unmapj
	.type	_Z10page_unmapj, @function
_Z10page_unmapj:
	pushl	%ebp
	movl	%esp, %ebp
	subl	$32, %esp
	movl	8(%ebp), %eax
	shrl	$22, %eax
	movl	%eax, -4(%ebp)
	movl	8(%ebp), %eax
	shrl	$12, %eax
	andl	$1023, %eax
	movl	%eax, -8(%ebp)
	movl	$1048576, -12(%ebp)
	movl	-4(%ebp), %eax
	leal	0(,%eax,4), %edx
	movl	-12(%ebp), %eax
	addl	%edx, %eax
	movl	(%eax), %eax
	andl	$1, %eax
	testl	%eax, %eax
	je	.L140
	movl	-4(%ebp), %eax
	leal	0(,%eax,4), %edx
	movl	-12(%ebp), %eax
	addl	%edx, %eax
	movl	(%eax), %eax
	andl	$-4096, %eax
	movl	%eax, -16(%ebp)
	movl	-16(%ebp), %eax
	movl	%eax, -20(%ebp)
	movl	-8(%ebp), %eax
	leal	0(,%eax,4), %edx
	movl	-20(%ebp), %eax
	addl	%edx, %eax
	movl	$0, (%eax)
	pushl	8(%ebp)
	call	_ZL6invlpgj
	addl	$4, %esp
	jmp	.L137
.L140:
	nop
.L137:
	leave
	ret
	.size	_Z10page_unmapj, .-_Z10page_unmapj
	.globl	heap_blocks
	.section	.bss.heap_blocks,"aw",@nobits
	.align 32
	.type	heap_blocks, @object
	.size	heap_blocks, 3072
heap_blocks:
	.zero	3072
	.globl	heap_next_address
	.section	.data.heap_next_address,"aw"
	.align 4
	.type	heap_next_address, @object
	.size	heap_next_address, 4
heap_next_address:
	.long	16777216
	.section	.text._Z9init_heapv,"ax",@progbits
	.globl	_Z9init_heapv
	.type	_Z9init_heapv, @function
_Z9init_heapv:
	pushl	%ebp
	movl	%esp, %ebp
	subl	$16, %esp
	movl	$0, -4(%ebp)
	jmp	.L142
.L143:
	movl	-4(%ebp), %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$2, %eax
	addl	$heap_blocks, %eax
	movl	$0, (%eax)
	movl	-4(%ebp), %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$2, %eax
	addl	$heap_blocks+4, %eax
	movl	$0, (%eax)
	movl	-4(%ebp), %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$2, %eax
	addl	$heap_blocks+8, %eax
	movb	$0, (%eax)
	addl	$1, -4(%ebp)
.L142:
	cmpl	$255, -4(%ebp)
	jle	.L143
	movl	$16777216, heap_next_address
	nop
	leave
	ret
	.size	_Z9init_heapv, .-_Z9init_heapv
	.section	.text._Z7kmallocj,"ax",@progbits
	.globl	_Z7kmallocj
	.type	_Z7kmallocj, @function
_Z7kmallocj:
	pushl	%ebp
	movl	%esp, %ebp
	subl	$48, %esp
	cmpl	$0, 8(%ebp)
	jne	.L145
	movl	$0, %eax
	jmp	.L146
.L145:
	movl	8(%ebp), %eax
	addl	$4095, %eax
	shrl	$12, %eax
	movl	%eax, -24(%ebp)
	movl	$-1, -4(%ebp)
	movl	$0, -8(%ebp)
	jmp	.L147
.L150:
	movl	-8(%ebp), %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$2, %eax
	addl	$heap_blocks+8, %eax
	movzbl	(%eax), %eax
	xorl	$1, %eax
	testb	%al, %al
	je	.L148
	movl	-8(%ebp), %eax
	movl	%eax, -4(%ebp)
	jmp	.L149
.L148:
	addl	$1, -8(%ebp)
.L147:
	cmpl	$255, -8(%ebp)
	jle	.L150
.L149:
	cmpl	$-1, -4(%ebp)
	jne	.L151
	movl	$0, %eax
	jmp	.L146
.L151:
	movl	heap_next_address, %eax
	movl	%eax, -28(%ebp)
	movl	$0, -12(%ebp)
	movl	$0, -16(%ebp)
	jmp	.L152
.L157:
	call	_Z10alloc_pagev
	movl	%eax, -32(%ebp)
	cmpl	$0, -32(%ebp)
	jne	.L153
	movl	$0, -20(%ebp)
	jmp	.L154
.L156:
	movl	-20(%ebp), %eax
	sall	$12, %eax
	movl	%eax, %edx
	movl	-28(%ebp), %eax
	addl	%edx, %eax
	movl	%eax, -36(%ebp)
	pushl	-36(%ebp)
	call	_Z17page_get_physicalj
	addl	$4, %esp
	movl	%eax, -40(%ebp)
	pushl	-36(%ebp)
	call	_Z10page_unmapj
	addl	$4, %esp
	cmpl	$0, -40(%ebp)
	je	.L155
	pushl	-40(%ebp)
	call	_Z9free_pagej
	addl	$4, %esp
.L155:
	addl	$1, -20(%ebp)
.L154:
	movl	-20(%ebp), %eax
	cmpl	-12(%ebp), %eax
	jb	.L156
	movl	$0, %eax
	jmp	.L146
.L153:
	movl	-16(%ebp), %eax
	sall	$12, %eax
	movl	%eax, %edx
	movl	-28(%ebp), %eax
	addl	%edx, %eax
	pushl	-32(%ebp)
	pushl	%eax
	call	_Z8page_mapjj
	addl	$8, %esp
	addl	$1, -12(%ebp)
	addl	$1, -16(%ebp)
.L152:
	movl	-16(%ebp), %eax
	cmpl	-24(%ebp), %eax
	jb	.L157
	movl	-4(%ebp), %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$2, %eax
	leal	heap_blocks(%eax), %edx
	movl	-28(%ebp), %eax
	movl	%eax, (%edx)
	movl	-4(%ebp), %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$2, %eax
	leal	heap_blocks+4(%eax), %edx
	movl	-24(%ebp), %eax
	movl	%eax, (%edx)
	movl	-4(%ebp), %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$2, %eax
	addl	$heap_blocks+8, %eax
	movb	$1, (%eax)
	movl	-24(%ebp), %eax
	sall	$12, %eax
	movl	%eax, %edx
	movl	heap_next_address, %eax
	addl	%edx, %eax
	movl	%eax, heap_next_address
	movl	-28(%ebp), %eax
.L146:
	leave
	ret
	.size	_Z7kmallocj, .-_Z7kmallocj
	.section	.text._Z5kfreePv,"ax",@progbits
	.globl	_Z5kfreePv
	.type	_Z5kfreePv, @function
_Z5kfreePv:
	pushl	%ebp
	movl	%esp, %ebp
	subl	$32, %esp
	cmpl	$0, 8(%ebp)
	je	.L167
	movl	8(%ebp), %eax
	movl	%eax, -12(%ebp)
	movl	$0, -4(%ebp)
	jmp	.L161
.L166:
	movl	-4(%ebp), %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$2, %eax
	addl	$heap_blocks+8, %eax
	movzbl	(%eax), %eax
	testb	%al, %al
	je	.L162
	movl	-4(%ebp), %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$2, %eax
	addl	$heap_blocks, %eax
	movl	(%eax), %eax
	cmpl	%eax, -12(%ebp)
	jne	.L162
	movl	-4(%ebp), %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$2, %eax
	addl	$heap_blocks, %eax
	movl	(%eax), %eax
	movl	%eax, -16(%ebp)
	movl	-4(%ebp), %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$2, %eax
	addl	$heap_blocks+4, %eax
	movl	(%eax), %eax
	movl	%eax, -20(%ebp)
	movl	$0, -8(%ebp)
	jmp	.L163
.L165:
	movl	-8(%ebp), %eax
	sall	$12, %eax
	movl	%eax, %edx
	movl	-16(%ebp), %eax
	addl	%edx, %eax
	movl	%eax, -24(%ebp)
	pushl	-24(%ebp)
	call	_Z17page_get_physicalj
	addl	$4, %esp
	movl	%eax, -28(%ebp)
	pushl	-24(%ebp)
	call	_Z10page_unmapj
	addl	$4, %esp
	cmpl	$0, -28(%ebp)
	je	.L164
	pushl	-28(%ebp)
	call	_Z9free_pagej
	addl	$4, %esp
.L164:
	addl	$1, -8(%ebp)
.L163:
	movl	-8(%ebp), %eax
	cmpl	-20(%ebp), %eax
	jb	.L165
	movl	-4(%ebp), %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$2, %eax
	addl	$heap_blocks+8, %eax
	movb	$0, (%eax)
	movl	-4(%ebp), %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$2, %eax
	addl	$heap_blocks, %eax
	movl	$0, (%eax)
	movl	-4(%ebp), %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$2, %eax
	addl	$heap_blocks+4, %eax
	movl	$0, (%eax)
	jmp	.L158
.L162:
	addl	$1, -4(%ebp)
.L161:
	cmpl	$255, -4(%ebp)
	jle	.L166
	jmp	.L158
.L167:
	nop
.L158:
	leave
	ret
	.size	_Z5kfreePv, .-_Z5kfreePv
	.globl	tasks
	.section	.bss.tasks,"aw",@nobits
	.align 32
	.type	tasks, @object
	.size	tasks, 384
tasks:
	.zero	384
	.section	.bss._ZL11task_stacks,"aw",@nobits
	.align 32
	.type	_ZL11task_stacks, @object
	.size	_ZL11task_stacks, 131072
_ZL11task_stacks:
	.zero	131072
	.globl	current_task
	.section	.bss.current_task,"aw",@nobits
	.align 4
	.type	current_task, @object
	.size	current_task, 4
current_task:
	.zero	4
	.globl	next_pid
	.section	.data.next_pid,"aw"
	.align 4
	.type	next_pid, @object
	.size	next_pid, 4
next_pid:
	.long	1
	.globl	task1_counter
	.section	.bss.task1_counter,"aw",@nobits
	.align 4
	.type	task1_counter, @object
	.size	task1_counter, 4
task1_counter:
	.zero	4
	.globl	task2_counter
	.section	.bss.task2_counter,"aw",@nobits
	.align 4
	.type	task2_counter, @object
	.size	task2_counter, 4
task2_counter:
	.zero	4
	.globl	task3_counter
	.section	.bss.task3_counter,"aw",@nobits
	.align 4
	.type	task3_counter, @object
	.size	task3_counter, 4
task3_counter:
	.zero	4
	.globl	scheduler_enabled
	.section	.bss.scheduler_enabled,"aw",@nobits
	.type	scheduler_enabled, @object
	.size	scheduler_enabled, 1
scheduler_enabled:
	.zero	1
	.section	.text._Z8task_onev,"ax",@progbits
	.globl	_Z8task_onev
	.type	_Z8task_onev, @function
_Z8task_onev:
	pushl	%ebp
	movl	%esp, %ebp
	movl	task1_counter, %eax
	addl	$1, %eax
	movl	%eax, task1_counter
	nop
	popl	%ebp
	ret
	.size	_Z8task_onev, .-_Z8task_onev
	.section	.text._Z8task_twov,"ax",@progbits
	.globl	_Z8task_twov
	.type	_Z8task_twov, @function
_Z8task_twov:
	pushl	%ebp
	movl	%esp, %ebp
	movl	task2_counter, %eax
	addl	$1, %eax
	movl	%eax, task2_counter
	nop
	popl	%ebp
	ret
	.size	_Z8task_twov, .-_Z8task_twov
	.section	.text._Z10task_threev,"ax",@progbits
	.globl	_Z10task_threev
	.type	_Z10task_threev, @function
_Z10task_threev:
	pushl	%ebp
	movl	%esp, %ebp
	movl	task3_counter, %eax
	addl	$1, %eax
	movl	%eax, task3_counter
	nop
	popl	%ebp
	ret
	.size	_Z10task_threev, .-_Z10task_threev
	.section	.text.task1_entry,"ax",@progbits
	.globl	task1_entry
	.type	task1_entry, @function
task1_entry:
	pushl	%ebp
	movl	%esp, %ebp
.L172:
	call	_Z8task_onev
	jmp	.L172
	.size	task1_entry, .-task1_entry
	.section	.text.task2_entry,"ax",@progbits
	.globl	task2_entry
	.type	task2_entry, @function
task2_entry:
	pushl	%ebp
	movl	%esp, %ebp
.L174:
	call	_Z8task_twov
	jmp	.L174
	.size	task2_entry, .-task2_entry
	.section	.text.task3_entry,"ax",@progbits
	.globl	task3_entry
	.type	task3_entry, @function
task3_entry:
	pushl	%ebp
	movl	%esp, %ebp
.L176:
	call	_Z10task_threev
	jmp	.L176
	.size	task3_entry, .-task3_entry
	.section	.text._Z19create_task_contextPjjj,"ax",@progbits
	.globl	_Z19create_task_contextPjjj
	.type	_Z19create_task_contextPjjj, @function
_Z19create_task_contextPjjj:
	pushl	%ebp
	movl	%esp, %ebp
	subl	$16, %esp
	movl	12(%ebp), %eax
	andl	$-4, %eax
	movl	%eax, %edx
	movl	8(%ebp), %eax
	addl	%edx, %eax
	movl	%eax, -4(%ebp)
	subl	$4, -4(%ebp)
	movl	-4(%ebp), %eax
	movl	$16, (%eax)
	subl	$4, -4(%ebp)
	movl	-4(%ebp), %eax
	movl	$16, (%eax)
	subl	$4, -4(%ebp)
	movl	-4(%ebp), %eax
	movl	$16, (%eax)
	subl	$4, -4(%ebp)
	movl	-4(%ebp), %eax
	movl	$16, (%eax)
	subl	$4, -4(%ebp)
	movl	-4(%ebp), %eax
	movl	$0, (%eax)
	subl	$4, -4(%ebp)
	movl	-4(%ebp), %eax
	movl	$0, (%eax)
	subl	$4, -4(%ebp)
	movl	-4(%ebp), %eax
	movl	$0, (%eax)
	subl	$4, -4(%ebp)
	movl	-4(%ebp), %eax
	movl	$0, (%eax)
	subl	$4, -4(%ebp)
	movl	-4(%ebp), %eax
	movl	$0, (%eax)
	subl	$4, -4(%ebp)
	movl	-4(%ebp), %eax
	movl	$0, (%eax)
	subl	$4, -4(%ebp)
	movl	-4(%ebp), %eax
	movl	$0, (%eax)
	subl	$4, -4(%ebp)
	movl	-4(%ebp), %eax
	movl	$0, (%eax)
	movl	16(%ebp), %edx
	subl	$4, -4(%ebp)
	movl	-4(%ebp), %eax
	movl	%edx, (%eax)
	subl	$4, -4(%ebp)
	movl	-4(%ebp), %eax
	movl	$8, (%eax)
	subl	$4, -4(%ebp)
	movl	-4(%ebp), %eax
	movl	$514, (%eax)
	movl	-4(%ebp), %eax
	leave
	ret
	.size	_Z19create_task_contextPjjj, .-_Z19create_task_contextPjjj
	.section	.rodata
.LC0:
	.string	"kernel"
.LC1:
	.string	"task1"
.LC2:
	.string	"task2"
.LC3:
	.string	"task3"
	.section	.text._Z10init_tasksv,"ax",@progbits
	.globl	_Z10init_tasksv
	.type	_Z10init_tasksv, @function
_Z10init_tasksv:
	pushl	%ebp
	movl	%esp, %ebp
	subl	$16, %esp
	movl	$0, -4(%ebp)
	jmp	.L180
.L181:
	movl	-4(%ebp), %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$3, %eax
	addl	$tasks, %eax
	movl	$-1, (%eax)
	movl	-4(%ebp), %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$3, %eax
	addl	$tasks+4, %eax
	movl	$0, (%eax)
	movl	-4(%ebp), %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$3, %eax
	addl	$tasks+8, %eax
	movl	$0, (%eax)
	movl	-4(%ebp), %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$3, %eax
	addl	$tasks+12, %eax
	movl	$0, (%eax)
	movl	-4(%ebp), %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$3, %eax
	addl	$tasks+16, %eax
	movl	$0, (%eax)
	movl	-4(%ebp), %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$3, %eax
	addl	$tasks+20, %eax
	movl	$0, (%eax)
	addl	$1, -4(%ebp)
.L180:
	cmpl	$15, -4(%ebp)
	jle	.L181
	movl	$0, current_task
	movl	$1, next_pid
	movl	$0, task1_counter
	movl	$0, task2_counter
	movl	$0, task3_counter
	movl	$0, tasks
	movl	$.LC0, tasks+4
	movl	$2, tasks+8
	movl	$0, tasks+12
	movl	$0, tasks+16
	movl	$0, tasks+20
	movl	next_pid, %eax
	leal	1(%eax), %edx
	movl	%edx, next_pid
	movl	%eax, tasks+24
	movl	$.LC1, tasks+28
	movl	$1, tasks+32
	movl	$_Z8task_onev, tasks+36
	movl	$0, tasks+40
	movl	$task1_entry, %eax
	pushl	%eax
	pushl	$8192
	pushl	$_ZL11task_stacks+8192
	call	_Z19create_task_contextPjjj
	addl	$12, %esp
	movl	%eax, tasks+44
	movl	next_pid, %eax
	leal	1(%eax), %edx
	movl	%edx, next_pid
	movl	%eax, tasks+48
	movl	$.LC2, tasks+52
	movl	$1, tasks+56
	movl	$_Z8task_twov, tasks+60
	movl	$0, tasks+64
	movl	$task2_entry, %eax
	pushl	%eax
	pushl	$8192
	pushl	$_ZL11task_stacks+16384
	call	_Z19create_task_contextPjjj
	addl	$12, %esp
	movl	%eax, tasks+68
	movl	next_pid, %eax
	leal	1(%eax), %edx
	movl	%edx, next_pid
	movl	%eax, tasks+72
	movl	$.LC3, tasks+76
	movl	$1, tasks+80
	movl	$_Z10task_threev, tasks+84
	movl	$0, tasks+88
	movl	$task3_entry, %eax
	pushl	%eax
	pushl	$8192
	pushl	$_ZL11task_stacks+24576
	call	_Z19create_task_contextPjjj
	addl	$12, %esp
	movl	%eax, tasks+92
	nop
	leave
	ret
	.size	_Z10init_tasksv, .-_Z10init_tasksv
	.section	.text._Z14find_next_taskv,"ax",@progbits
	.globl	_Z14find_next_taskv
	.type	_Z14find_next_taskv, @function
_Z14find_next_taskv:
	pushl	%ebp
	movl	%esp, %ebp
	subl	$16, %esp
	movl	$1, -4(%ebp)
	jmp	.L183
.L186:
	movl	current_task, %edx
	movl	-4(%ebp), %eax
	addl	%eax, %edx
	movl	%edx, %eax
	sarl	$31, %eax
	shrl	$28, %eax
	addl	%eax, %edx
	andl	$15, %edx
	subl	%eax, %edx
	movl	%edx, -8(%ebp)
	movl	-8(%ebp), %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$3, %eax
	addl	$tasks+8, %eax
	movl	(%eax), %eax
	cmpl	$1, %eax
	jne	.L184
	movl	-8(%ebp), %eax
	jmp	.L185
.L184:
	addl	$1, -4(%ebp)
.L183:
	cmpl	$16, -4(%ebp)
	jle	.L186
	movl	current_task, %eax
.L185:
	leave
	ret
	.size	_Z14find_next_taskv, .-_Z14find_next_taskv
	.section	.text.timer_interrupt,"ax",@progbits
	.globl	timer_interrupt
	.type	timer_interrupt, @function
timer_interrupt:
	pushl	%ebp
	movl	%esp, %ebp
	subl	$16, %esp
	movl	timer_ticks, %eax
	addl	$1, %eax
	movl	%eax, timer_ticks
	movzbl	scheduler_enabled, %eax
	xorl	$1, %eax
	testb	%al, %al
	je	.L188
	pushl	$32
	pushl	$32
	call	_ZL4outbth
	addl	$8, %esp
	movl	8(%ebp), %eax
	jmp	.L189
.L188:
	movl	current_task, %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$3, %eax
	leal	tasks+20(%eax), %edx
	movl	8(%ebp), %eax
	movl	%eax, (%edx)
	call	_Z14find_next_taskv
	movl	%eax, -4(%ebp)
	movl	current_task, %eax
	cmpl	%eax, -4(%ebp)
	je	.L190
	movl	current_task, %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$3, %eax
	addl	$tasks+8, %eax
	movl	(%eax), %eax
	cmpl	$2, %eax
	jne	.L191
	movl	current_task, %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$3, %eax
	addl	$tasks+8, %eax
	movl	$1, (%eax)
.L191:
	movl	-4(%ebp), %eax
	movl	%eax, current_task
	movl	current_task, %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$3, %eax
	addl	$tasks+8, %eax
	movl	$2, (%eax)
	movl	current_task, %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$3, %eax
	addl	$tasks+16, %eax
	movl	(%eax), %eax
	leal	1(%eax), %ecx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$3, %eax
	addl	$tasks+16, %eax
	movl	%ecx, (%eax)
.L190:
	pushl	$32
	pushl	$32
	call	_ZL4outbth
	addl	$8, %esp
	movl	current_task, %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$3, %eax
	addl	$tasks+20, %eax
	movl	(%eax), %eax
.L189:
	leave
	ret
	.size	timer_interrupt, .-timer_interrupt
	.section	.text._Z11task_createPKcPFvvE,"ax",@progbits
	.globl	_Z11task_createPKcPFvvE
	.type	_Z11task_createPKcPFvvE, @function
_Z11task_createPKcPFvvE:
	pushl	%ebp
	movl	%esp, %ebp
	subl	$16, %esp
	cmpl	$0, 12(%ebp)
	jne	.L193
	movl	$-1, %eax
	jmp	.L194
.L193:
#APP
# 1510 "kernel.cpp" 1
	cli
# 0 "" 2
#NO_APP
	movl	$1, -4(%ebp)
	jmp	.L195
.L198:
	movl	-4(%ebp), %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$3, %eax
	addl	$tasks+8, %eax
	movl	(%eax), %eax
	testl	%eax, %eax
	je	.L196
	movl	-4(%ebp), %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$3, %eax
	addl	$tasks+8, %eax
	movl	(%eax), %eax
	cmpl	$3, %eax
	jne	.L197
.L196:
	movl	next_pid, %edx
	leal	1(%edx), %eax
	movl	%eax, next_pid
	movl	-4(%ebp), %ecx
	movl	%ecx, %eax
	addl	%eax, %eax
	addl	%ecx, %eax
	sall	$3, %eax
	addl	$tasks, %eax
	movl	%edx, (%eax)
	movl	-4(%ebp), %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$3, %eax
	leal	tasks+4(%eax), %edx
	movl	8(%ebp), %eax
	movl	%eax, (%edx)
	movl	-4(%ebp), %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$3, %eax
	addl	$tasks+8, %eax
	movl	$1, (%eax)
	movl	-4(%ebp), %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$3, %eax
	leal	tasks+12(%eax), %edx
	movl	12(%ebp), %eax
	movl	%eax, (%edx)
	movl	-4(%ebp), %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$3, %eax
	addl	$tasks+16, %eax
	movl	$0, (%eax)
	movl	12(%ebp), %eax
	movl	-4(%ebp), %edx
	sall	$13, %edx
	addl	$_ZL11task_stacks, %edx
	pushl	%eax
	pushl	$8192
	pushl	%edx
	call	_Z19create_task_contextPjjj
	addl	$12, %esp
	movl	%eax, %ecx
	movl	-4(%ebp), %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$3, %eax
	addl	$tasks+20, %eax
	movl	%ecx, (%eax)
#APP
# 1530 "kernel.cpp" 1
	sti
# 0 "" 2
#NO_APP
	movl	-4(%ebp), %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$3, %eax
	addl	$tasks, %eax
	movl	(%eax), %eax
	jmp	.L194
.L197:
	addl	$1, -4(%ebp)
.L195:
	cmpl	$15, -4(%ebp)
	jle	.L198
#APP
# 1535 "kernel.cpp" 1
	sti
# 0 "" 2
#NO_APP
	movl	$-1, %eax
.L194:
	leave
	ret
	.size	_Z11task_createPKcPFvvE, .-_Z11task_createPKcPFvvE
	.section	.text._Z9task_killi,"ax",@progbits
	.globl	_Z9task_killi
	.type	_Z9task_killi, @function
_Z9task_killi:
	pushl	%ebp
	movl	%esp, %ebp
	subl	$16, %esp
#APP
# 1541 "kernel.cpp" 1
	cli
# 0 "" 2
#NO_APP
	movl	$1, -4(%ebp)
	jmp	.L200
.L203:
	movl	-4(%ebp), %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$3, %eax
	addl	$tasks, %eax
	movl	(%eax), %eax
	cmpl	%eax, 8(%ebp)
	jne	.L201
	movl	-4(%ebp), %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$3, %eax
	addl	$tasks+8, %eax
	movl	(%eax), %eax
	testl	%eax, %eax
	je	.L201
	movl	-4(%ebp), %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$3, %eax
	addl	$tasks+8, %eax
	movl	(%eax), %eax
	cmpl	$3, %eax
	je	.L201
	movl	-4(%ebp), %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$3, %eax
	addl	$tasks+8, %eax
	movl	$3, (%eax)
	movl	-4(%ebp), %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$3, %eax
	addl	$tasks+12, %eax
	movl	$0, (%eax)
	movl	-4(%ebp), %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$3, %eax
	addl	$tasks+20, %eax
	movl	$0, (%eax)
#APP
# 1554 "kernel.cpp" 1
	sti
# 0 "" 2
#NO_APP
	movl	$1, %eax
	jmp	.L202
.L201:
	addl	$1, -4(%ebp)
.L200:
	cmpl	$15, -4(%ebp)
	jle	.L203
#APP
# 1559 "kernel.cpp" 1
	sti
# 0 "" 2
#NO_APP
	movl	$0, %eax
.L202:
	leave
	ret
	.size	_Z9task_killi, .-_Z9task_killi
	.section	.text._Z12print_numberPVhRiS1_jh,"ax",@progbits
	.globl	_Z12print_numberPVhRiS1_jh
	.type	_Z12print_numberPVhRiS1_jh, @function
_Z12print_numberPVhRiS1_jh:
	pushl	%ebp
	movl	%esp, %ebp
	subl	$36, %esp
	movl	24(%ebp), %eax
	movb	%al, -36(%ebp)
	cmpl	$0, 20(%ebp)
	jne	.L205
	movzbl	-36(%ebp), %eax
	pushl	%eax
	pushl	$48
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z8put_charPVhRiS1_ch
	addl	$20, %esp
	jmp	.L204
.L205:
	movl	$0, -4(%ebp)
	jmp	.L207
.L208:
	movl	20(%ebp), %ecx
	movl	$-858993459, %edx
	movl	%ecx, %eax
	mull	%edx
	shrl	$3, %edx
	movl	%edx, %eax
	sall	$2, %eax
	addl	%edx, %eax
	addl	%eax, %eax
	subl	%eax, %ecx
	movl	%ecx, %edx
	movl	%edx, %eax
	addl	$48, %eax
	movl	%eax, %ecx
	leal	-24(%ebp), %edx
	movl	-4(%ebp), %eax
	addl	%edx, %eax
	movb	%cl, (%eax)
	movl	20(%ebp), %eax
	movl	$-858993459, %edx
	mull	%edx
	movl	%edx, %eax
	shrl	$3, %eax
	movl	%eax, 20(%ebp)
	addl	$1, -4(%ebp)
.L207:
	cmpl	$0, 20(%ebp)
	jne	.L208
	movl	-4(%ebp), %eax
	subl	$1, %eax
	movl	%eax, -8(%ebp)
	jmp	.L209
.L210:
	movzbl	-36(%ebp), %edx
	leal	-24(%ebp), %ecx
	movl	-8(%ebp), %eax
	addl	%ecx, %eax
	movzbl	(%eax), %eax
	movsbl	%al, %eax
	pushl	%edx
	pushl	%eax
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z8put_charPVhRiS1_ch
	addl	$20, %esp
	subl	$1, -8(%ebp)
.L209:
	cmpl	$0, -8(%ebp)
	jns	.L210
.L204:
	leave
	ret
	.size	_Z12print_numberPVhRiS1_jh, .-_Z12print_numberPVhRiS1_jh
	.section	.rodata._ZZ9print_hexPVhRiS1_jhE3hex,"a"
	.align 4
	.type	_ZZ9print_hexPVhRiS1_jhE3hex, @object
	.size	_ZZ9print_hexPVhRiS1_jhE3hex, 17
_ZZ9print_hexPVhRiS1_jhE3hex:
	.string	"0123456789ABCDEF"
	.section	.rodata
.LC4:
	.string	"0x"
	.section	.text._Z9print_hexPVhRiS1_jh,"ax",@progbits
	.globl	_Z9print_hexPVhRiS1_jh
	.type	_Z9print_hexPVhRiS1_jh, @function
_Z9print_hexPVhRiS1_jh:
	pushl	%ebp
	movl	%esp, %ebp
	pushl	%ebx
	subl	$20, %esp
	movl	24(%ebp), %eax
	movb	%al, -24(%ebp)
	movzbl	-24(%ebp), %eax
	pushl	%eax
	pushl	$.LC4
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	movl	$7, -8(%ebp)
	jmp	.L212
.L213:
	movzbl	-24(%ebp), %edx
	movl	-8(%ebp), %eax
	sall	$2, %eax
	movl	20(%ebp), %ebx
	movl	%eax, %ecx
	shrl	%cl, %ebx
	movl	%ebx, %eax
	andl	$15, %eax
	movzbl	_ZZ9print_hexPVhRiS1_jhE3hex(%eax), %eax
	movsbl	%al, %eax
	pushl	%edx
	pushl	%eax
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z8put_charPVhRiS1_ch
	addl	$20, %esp
	subl	$1, -8(%ebp)
.L212:
	cmpl	$0, -8(%ebp)
	jns	.L213
	nop
	nop
	movl	-4(%ebp), %ebx
	leave
	ret
	.size	_Z9print_hexPVhRiS1_jh, .-_Z9print_hexPVhRiS1_jh
	.section	.text._Z12string_equalPKcS0_,"ax",@progbits
	.globl	_Z12string_equalPKcS0_
	.type	_Z12string_equalPKcS0_, @function
_Z12string_equalPKcS0_:
	pushl	%ebp
	movl	%esp, %ebp
	subl	$16, %esp
	movl	$0, -4(%ebp)
	jmp	.L215
.L219:
	movl	-4(%ebp), %edx
	movl	8(%ebp), %eax
	addl	%edx, %eax
	movzbl	(%eax), %edx
	movl	-4(%ebp), %ecx
	movl	12(%ebp), %eax
	addl	%ecx, %eax
	movzbl	(%eax), %eax
	cmpb	%al, %dl
	je	.L216
	movl	$0, %eax
	jmp	.L217
.L216:
	addl	$1, -4(%ebp)
.L215:
	movl	-4(%ebp), %edx
	movl	8(%ebp), %eax
	addl	%edx, %eax
	movzbl	(%eax), %eax
	testb	%al, %al
	je	.L218
	movl	-4(%ebp), %edx
	movl	12(%ebp), %eax
	addl	%edx, %eax
	movzbl	(%eax), %eax
	testb	%al, %al
	jne	.L219
.L218:
	movl	-4(%ebp), %edx
	movl	8(%ebp), %eax
	addl	%edx, %eax
	movzbl	(%eax), %edx
	movl	-4(%ebp), %ecx
	movl	12(%ebp), %eax
	addl	%ecx, %eax
	movzbl	(%eax), %eax
	cmpb	%al, %dl
	sete	%al
.L217:
	leave
	ret
	.size	_Z12string_equalPKcS0_, .-_Z12string_equalPKcS0_
	.section	.text._Z18string_starts_withPKcS0_,"ax",@progbits
	.globl	_Z18string_starts_withPKcS0_
	.type	_Z18string_starts_withPKcS0_, @function
_Z18string_starts_withPKcS0_:
	pushl	%ebp
	movl	%esp, %ebp
	subl	$16, %esp
	movl	$0, -4(%ebp)
	jmp	.L221
.L224:
	movl	-4(%ebp), %edx
	movl	8(%ebp), %eax
	addl	%edx, %eax
	movzbl	(%eax), %edx
	movl	-4(%ebp), %ecx
	movl	12(%ebp), %eax
	addl	%ecx, %eax
	movzbl	(%eax), %eax
	cmpb	%al, %dl
	je	.L222
	movl	$0, %eax
	jmp	.L223
.L222:
	addl	$1, -4(%ebp)
.L221:
	movl	-4(%ebp), %edx
	movl	12(%ebp), %eax
	addl	%edx, %eax
	movzbl	(%eax), %eax
	testb	%al, %al
	jne	.L224
	movl	$1, %eax
.L223:
	leave
	ret
	.size	_Z18string_starts_withPKcS0_, .-_Z18string_starts_withPKcS0_
	.section	.rodata
.LC5:
	.string	""
.LC6:
	.string	"help"
.LC7:
	.string	"\nAvailable commands:\n"
.LC8:
	.string	"  help   Show commands\n"
.LC9:
	.string	"  clear  Clear screen\n"
.LC10:
	.string	"  cls    Alias of clear\n"
.LC11:
	.string	"  about  OS information\n"
.LC12:
	.string	"  ver    Kernel version\n"
.LC13:
	.string	"  ticks  Timer ticks\n"
.LC14:
	.string	"  mem    Memory information\n"
.LC15:
	.string	"  alloc  Allocate one page\n"
.LC16:
	.string	"  heap   Test kmalloc/kfree\n"
.LC17:
	.string	"  paging Show paging state\n"
.LC18:
	.string	"  map    Test page mapping\n"
.LC19:
	.string	"  ps     Show tasks\n"
.LC20:
	.string	"  echo   Print text\n"
.LC21:
	.string	"clear"
.LC22:
	.string	"cls"
.LC23:
	.string	"about"
.LC24:
	.string	"\nMyOS v2.0\n"
	.align 4
.LC25:
	.string	"C++ kernel in 32-bit Protected Mode.\n"
.LC26:
	.string	"IDT + IRQ0 + IRQ1 enabled.\n"
	.align 4
.LC27:
	.string	"E820 + physical memory manager.\n"
	.align 4
.LC28:
	.string	"Paging + kernel heap enabled.\n"
	.align 4
.LC29:
	.string	"Preemptive scheduler enabled.\n"
.LC30:
	.string	"ver"
.LC31:
	.string	"\nMyOS kernel v2.0\n"
.LC32:
	.string	"ticks"
.LC33:
	.string	"\nTimer ticks: "
.LC34:
	.string	"\n"
.LC35:
	.string	"mem"
.LC36:
	.string	"\nMemory information\n"
.LC37:
	.string	"Managed RAM : "
.LC38:
	.string	" MB\n"
.LC39:
	.string	"Used pages  : "
.LC40:
	.string	"Free pages  : "
.LC41:
	.string	"alloc"
.LC42:
	.string	"\nOut of memory.\n"
.LC43:
	.string	"\nAllocated page at "
.LC44:
	.string	"heap"
.LC45:
	.string	"\nTesting kmalloc(100)...\n"
.LC46:
	.string	"kmalloc failed.\n"
.LC47:
	.string	"Address: "
.LC48:
	.string	"Allocation: OK\n"
.LC49:
	.string	"Allocation: ERROR\n"
.LC50:
	.string	"kfree: OK\n"
.LC51:
	.string	"kfree: ERROR\n"
.LC52:
	.string	"paging"
.LC53:
	.string	"\nPaging state\n"
.LC54:
	.string	"Enabled : "
.LC55:
	.string	"YES\n"
.LC56:
	.string	"NO\n"
.LC57:
	.string	"CR3     : "
.LC58:
	.string	"map"
.LC59:
	.string	"\nNo free physical page.\n"
.LC60:
	.string	"\nMapping failed.\n"
.LC61:
	.string	"\nMapped virtual "
.LC62:
	.string	" -> physical "
.LC63:
	.string	"ps"
.LC64:
	.string	"\nPID   STATE   RUNS   NAME\n"
.LC65:
	.string	"     "
.LC66:
	.string	"RUNNING"
.LC67:
	.string	"READY"
.LC68:
	.string	"   "
.LC69:
	.string	"echo "
.LC70:
	.string	"\nUnknown command: "
	.align 4
.LC71:
	.string	"\nType 'help' for available commands.\n"
	.section	.text._Z11run_commandPVhRiS1_PKc,"ax",@progbits
	.globl	_Z11run_commandPVhRiS1_PKc
	.type	_Z11run_commandPVhRiS1_PKc, @function
_Z11run_commandPVhRiS1_PKc:
	pushl	%ebp
	movl	%esp, %ebp
	subl	$48, %esp
	pushl	$.LC5
	pushl	20(%ebp)
	call	_Z12string_equalPKcS0_
	addl	$8, %esp
	testb	%al, %al
	jne	.L259
	pushl	$.LC6
	pushl	20(%ebp)
	call	_Z12string_equalPKcS0_
	addl	$8, %esp
	testb	%al, %al
	je	.L228
	pushl	$14
	pushl	$.LC7
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	pushl	$15
	pushl	$.LC8
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	pushl	$15
	pushl	$.LC9
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	pushl	$15
	pushl	$.LC10
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	pushl	$15
	pushl	$.LC11
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	pushl	$15
	pushl	$.LC12
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	pushl	$15
	pushl	$.LC13
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	pushl	$15
	pushl	$.LC14
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	pushl	$15
	pushl	$.LC15
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	pushl	$15
	pushl	$.LC16
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	pushl	$15
	pushl	$.LC17
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	pushl	$15
	pushl	$.LC18
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	pushl	$15
	pushl	$.LC19
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	pushl	$15
	pushl	$.LC20
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	jmp	.L225
.L228:
	pushl	$.LC21
	pushl	20(%ebp)
	call	_Z12string_equalPKcS0_
	addl	$8, %esp
	testb	%al, %al
	jne	.L229
	pushl	$.LC22
	pushl	20(%ebp)
	call	_Z12string_equalPKcS0_
	addl	$8, %esp
	testb	%al, %al
	je	.L230
.L229:
	movl	$1, %eax
	jmp	.L231
.L230:
	movl	$0, %eax
.L231:
	testb	%al, %al
	je	.L232
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z12clear_screenPVhRiS1_
	addl	$12, %esp
	jmp	.L225
.L232:
	pushl	$.LC23
	pushl	20(%ebp)
	call	_Z12string_equalPKcS0_
	addl	$8, %esp
	testb	%al, %al
	je	.L233
	pushl	$11
	pushl	$.LC24
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	pushl	$15
	pushl	$.LC25
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	pushl	$15
	pushl	$.LC26
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	pushl	$15
	pushl	$.LC27
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	pushl	$15
	pushl	$.LC28
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	pushl	$15
	pushl	$.LC29
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	jmp	.L225
.L233:
	pushl	$.LC30
	pushl	20(%ebp)
	call	_Z12string_equalPKcS0_
	addl	$8, %esp
	testb	%al, %al
	je	.L234
	pushl	$11
	pushl	$.LC31
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	jmp	.L225
.L234:
	pushl	$.LC32
	pushl	20(%ebp)
	call	_Z12string_equalPKcS0_
	addl	$8, %esp
	testb	%al, %al
	je	.L235
	pushl	$11
	pushl	$.LC33
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	movl	timer_ticks, %eax
	pushl	$15
	pushl	%eax
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z12print_numberPVhRiS1_jh
	addl	$20, %esp
	pushl	$15
	pushl	$.LC34
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	jmp	.L225
.L235:
	pushl	$.LC35
	pushl	20(%ebp)
	call	_Z12string_equalPKcS0_
	addl	$8, %esp
	testb	%al, %al
	je	.L236
	movl	total_memory_pages, %eax
	sall	$2, %eax
	shrl	$10, %eax
	movl	%eax, -36(%ebp)
	movl	total_memory_pages, %edx
	movl	free_memory_pages, %eax
	subl	%eax, %edx
	movl	%edx, -40(%ebp)
	pushl	$11
	pushl	$.LC36
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	pushl	$15
	pushl	$.LC37
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	pushl	$14
	pushl	-36(%ebp)
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z12print_numberPVhRiS1_jh
	addl	$20, %esp
	pushl	$15
	pushl	$.LC38
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	pushl	$15
	pushl	$.LC39
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	pushl	$14
	pushl	-40(%ebp)
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z12print_numberPVhRiS1_jh
	addl	$20, %esp
	pushl	$15
	pushl	$.LC34
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	pushl	$15
	pushl	$.LC40
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	movl	free_memory_pages, %eax
	pushl	$10
	pushl	%eax
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z12print_numberPVhRiS1_jh
	addl	$20, %esp
	pushl	$15
	pushl	$.LC34
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	jmp	.L225
.L236:
	pushl	$.LC41
	pushl	20(%ebp)
	call	_Z12string_equalPKcS0_
	addl	$8, %esp
	testb	%al, %al
	je	.L237
	call	_Z10alloc_pagev
	movl	%eax, -32(%ebp)
	cmpl	$0, -32(%ebp)
	jne	.L238
	pushl	$12
	pushl	$.LC42
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	jmp	.L225
.L238:
	pushl	$10
	pushl	$.LC43
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	pushl	$15
	pushl	-32(%ebp)
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z9print_hexPVhRiS1_jh
	addl	$20, %esp
	pushl	$15
	pushl	$.LC34
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	jmp	.L225
.L237:
	pushl	$.LC44
	pushl	20(%ebp)
	call	_Z12string_equalPKcS0_
	addl	$8, %esp
	testb	%al, %al
	je	.L239
	movl	free_memory_pages, %eax
	movl	%eax, -24(%ebp)
	pushl	$11
	pushl	$.LC45
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	pushl	$100
	call	_Z7kmallocj
	addl	$4, %esp
	movl	%eax, -28(%ebp)
	cmpl	$0, -28(%ebp)
	jne	.L240
	pushl	$12
	pushl	$.LC46
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	jmp	.L225
.L240:
	pushl	$10
	pushl	$.LC47
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	movl	-28(%ebp), %eax
	pushl	$15
	pushl	%eax
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z9print_hexPVhRiS1_jh
	addl	$20, %esp
	pushl	$15
	pushl	$.LC34
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	movl	free_memory_pages, %eax
	addl	$1, %eax
	cmpl	%eax, -24(%ebp)
	jne	.L241
	pushl	$10
	pushl	$.LC48
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	jmp	.L242
.L241:
	pushl	$12
	pushl	$.LC49
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
.L242:
	pushl	-28(%ebp)
	call	_Z5kfreePv
	addl	$4, %esp
	movl	free_memory_pages, %eax
	cmpl	%eax, -24(%ebp)
	jne	.L243
	pushl	$10
	pushl	$.LC50
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	jmp	.L225
.L243:
	pushl	$12
	pushl	$.LC51
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	jmp	.L225
.L239:
	pushl	$.LC52
	pushl	20(%ebp)
	call	_Z12string_equalPKcS0_
	addl	$8, %esp
	testb	%al, %al
	je	.L245
	call	_ZL8read_cr0v
	movl	%eax, -16(%ebp)
	call	_ZL8read_cr3v
	movl	%eax, -20(%ebp)
	pushl	$11
	pushl	$.LC53
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	pushl	$15
	pushl	$.LC54
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	movl	-16(%ebp), %eax
	testl	%eax, %eax
	jns	.L246
	pushl	$10
	pushl	$.LC55
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	jmp	.L247
.L246:
	pushl	$12
	pushl	$.LC56
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
.L247:
	pushl	$15
	pushl	$.LC57
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	pushl	$14
	pushl	-20(%ebp)
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z9print_hexPVhRiS1_jh
	addl	$20, %esp
	pushl	$15
	pushl	$.LC34
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	jmp	.L225
.L245:
	pushl	$.LC58
	pushl	20(%ebp)
	call	_Z12string_equalPKcS0_
	addl	$8, %esp
	testb	%al, %al
	je	.L248
	movl	$1073741824, -8(%ebp)
	call	_Z10alloc_pagev
	movl	%eax, -12(%ebp)
	cmpl	$0, -12(%ebp)
	jne	.L249
	pushl	$12
	pushl	$.LC59
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	jmp	.L225
.L249:
	pushl	-12(%ebp)
	pushl	-8(%ebp)
	call	_Z8page_mapjj
	addl	$8, %esp
	pushl	-8(%ebp)
	call	_Z15page_is_presentj
	addl	$4, %esp
	xorl	$1, %eax
	testb	%al, %al
	je	.L250
	pushl	-12(%ebp)
	call	_Z9free_pagej
	addl	$4, %esp
	pushl	$12
	pushl	$.LC60
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	jmp	.L225
.L250:
	pushl	$11
	pushl	$.LC61
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	pushl	$15
	pushl	-8(%ebp)
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z9print_hexPVhRiS1_jh
	addl	$20, %esp
	pushl	$11
	pushl	$.LC62
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	pushl	$15
	pushl	-12(%ebp)
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z9print_hexPVhRiS1_jh
	addl	$20, %esp
	pushl	$15
	pushl	$.LC34
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	jmp	.L225
.L248:
	pushl	$.LC63
	pushl	20(%ebp)
	call	_Z12string_equalPKcS0_
	addl	$8, %esp
	testb	%al, %al
	je	.L251
	pushl	$11
	pushl	$.LC64
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	movl	$0, -4(%ebp)
	jmp	.L252
.L257:
	movl	-4(%ebp), %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$3, %eax
	addl	$tasks+8, %eax
	movl	(%eax), %eax
	cmpl	$1, %eax
	je	.L253
	movl	-4(%ebp), %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$3, %eax
	addl	$tasks+8, %eax
	movl	(%eax), %eax
	cmpl	$2, %eax
	jne	.L254
.L253:
	movl	-4(%ebp), %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$3, %eax
	addl	$tasks, %eax
	movl	(%eax), %eax
	pushl	$14
	pushl	%eax
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z12print_numberPVhRiS1_jh
	addl	$20, %esp
	pushl	$15
	pushl	$.LC65
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	movl	-4(%ebp), %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$3, %eax
	addl	$tasks+8, %eax
	movl	(%eax), %eax
	cmpl	$2, %eax
	jne	.L255
	pushl	$10
	pushl	$.LC66
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	jmp	.L256
.L255:
	pushl	$15
	pushl	$.LC67
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
.L256:
	pushl	$15
	pushl	$.LC68
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	movl	-4(%ebp), %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$3, %eax
	addl	$tasks+16, %eax
	movl	(%eax), %eax
	pushl	$14
	pushl	%eax
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z12print_numberPVhRiS1_jh
	addl	$20, %esp
	pushl	$15
	pushl	$.LC68
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	movl	-4(%ebp), %edx
	movl	%edx, %eax
	addl	%eax, %eax
	addl	%edx, %eax
	sall	$3, %eax
	addl	$tasks+4, %eax
	movl	(%eax), %eax
	pushl	$15
	pushl	%eax
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	pushl	$15
	pushl	$.LC34
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
.L254:
	addl	$1, -4(%ebp)
.L252:
	cmpl	$15, -4(%ebp)
	jle	.L257
	jmp	.L225
.L251:
	pushl	$.LC69
	pushl	20(%ebp)
	call	_Z18string_starts_withPKcS0_
	addl	$8, %esp
	testb	%al, %al
	je	.L258
	pushl	$15
	pushl	$.LC34
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	movl	20(%ebp), %eax
	addl	$5, %eax
	pushl	$15
	pushl	%eax
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	pushl	$15
	pushl	$.LC34
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	jmp	.L225
.L258:
	pushl	$12
	pushl	$.LC70
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	pushl	$12
	pushl	20(%ebp)
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	pushl	$15
	pushl	$.LC71
	pushl	16(%ebp)
	pushl	12(%ebp)
	pushl	8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	jmp	.L225
.L259:
	nop
.L225:
	leave
	ret
	.size	_Z11run_commandPVhRiS1_PKc, .-_Z11run_commandPVhRiS1_PKc
	.section	.rodata
	.align 4
.LC72:
	.string	"============================================\n"
.LC73:
	.string	"              MyOS v2.0\n"
.LC74:
	.string	"Boot: IDT...\n"
.LC75:
	.string	"Boot: PIC...\n"
.LC76:
	.string	"Boot: PIT...\n"
.LC77:
	.string	"Boot: memory...\n"
.LC78:
	.string	"Boot: heap...\n"
.LC79:
	.string	"Boot: paging...\n"
.LC80:
	.string	"Boot: tasks...\n"
	.align 4
.LC81:
	.string	"\nKernel started successfully.\n"
.LC82:
	.string	"PIT timer: 100 Hz.\n"
	.align 4
.LC83:
	.string	"Physical memory manager enabled.\n"
.LC84:
	.string	"Paging enabled.\n"
.LC85:
	.string	"Kernel heap enabled.\n"
	.align 4
.LC86:
	.string	"Preemptive scheduler enabled.\n\n"
	.align 4
.LC87:
	.string	"Type 'help' to see commands.\n\n"
.LC88:
	.string	"> "
	.section	.text._start,"ax",@progbits
	.globl	_start
	.type	_start, @function
_start:
	pushl	%ebp
	movl	%esp, %ebp
	subl	$160, %esp
	movl	$753664, -8(%ebp)
	movl	$0, -20(%ebp)
	movl	$0, -24(%ebp)
#APP
# 2504 "kernel.cpp" 1
	cli
# 0 "" 2
#NO_APP
	call	_ZL9clear_bssv
	movl	$0, timer_ticks
	movl	$0, keyboard_head
	movl	$0, keyboard_tail
	movb	$0, shift_pressed
	movb	$0, paging_enabled
	movb	$0, scheduler_enabled
	leal	-24(%ebp), %eax
	pushl	%eax
	leal	-20(%ebp), %eax
	pushl	%eax
	pushl	-8(%ebp)
	call	_Z12clear_screenPVhRiS1_
	addl	$12, %esp
	pushl	$10
	pushl	$.LC72
	leal	-24(%ebp), %eax
	pushl	%eax
	leal	-20(%ebp), %eax
	pushl	%eax
	pushl	-8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	pushl	$10
	pushl	$.LC73
	leal	-24(%ebp), %eax
	pushl	%eax
	leal	-20(%ebp), %eax
	pushl	%eax
	pushl	-8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	pushl	$10
	pushl	$.LC72
	leal	-24(%ebp), %eax
	pushl	%eax
	leal	-20(%ebp), %eax
	pushl	%eax
	pushl	-8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	pushl	$15
	pushl	$.LC74
	leal	-24(%ebp), %eax
	pushl	%eax
	leal	-20(%ebp), %eax
	pushl	%eax
	pushl	-8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	call	_Z8init_idtv
	pushl	$15
	pushl	$.LC75
	leal	-24(%ebp), %eax
	pushl	%eax
	leal	-20(%ebp), %eax
	pushl	%eax
	pushl	-8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	call	_Z9pic_remapv
	pushl	$15
	pushl	$.LC76
	leal	-24(%ebp), %eax
	pushl	%eax
	leal	-20(%ebp), %eax
	pushl	%eax
	pushl	-8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	call	_Z8init_pitv
	pushl	$15
	pushl	$.LC77
	leal	-24(%ebp), %eax
	pushl	%eax
	leal	-20(%ebp), %eax
	pushl	%eax
	pushl	-8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	call	_Z19init_memory_managerv
	pushl	$15
	pushl	$.LC78
	leal	-24(%ebp), %eax
	pushl	%eax
	leal	-20(%ebp), %eax
	pushl	%eax
	pushl	-8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	call	_Z9init_heapv
	pushl	$15
	pushl	$.LC79
	leal	-24(%ebp), %eax
	pushl	%eax
	leal	-20(%ebp), %eax
	pushl	%eax
	pushl	-8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	call	_Z11init_pagingv
	pushl	$15
	pushl	$.LC80
	leal	-24(%ebp), %eax
	pushl	%eax
	leal	-20(%ebp), %eax
	pushl	%eax
	pushl	-8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	call	_Z10init_tasksv
	pushl	$10
	pushl	$.LC81
	leal	-24(%ebp), %eax
	pushl	%eax
	leal	-20(%ebp), %eax
	pushl	%eax
	pushl	-8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	pushl	$15
	pushl	$.LC26
	leal	-24(%ebp), %eax
	pushl	%eax
	leal	-20(%ebp), %eax
	pushl	%eax
	pushl	-8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	pushl	$15
	pushl	$.LC82
	leal	-24(%ebp), %eax
	pushl	%eax
	leal	-20(%ebp), %eax
	pushl	%eax
	pushl	-8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	pushl	$15
	pushl	$.LC83
	leal	-24(%ebp), %eax
	pushl	%eax
	leal	-20(%ebp), %eax
	pushl	%eax
	pushl	-8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	pushl	$15
	pushl	$.LC84
	leal	-24(%ebp), %eax
	pushl	%eax
	leal	-20(%ebp), %eax
	pushl	%eax
	pushl	-8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	pushl	$15
	pushl	$.LC85
	leal	-24(%ebp), %eax
	pushl	%eax
	leal	-20(%ebp), %eax
	pushl	%eax
	pushl	-8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	pushl	$15
	pushl	$.LC86
	leal	-24(%ebp), %eax
	pushl	%eax
	leal	-20(%ebp), %eax
	pushl	%eax
	pushl	-8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	pushl	$15
	pushl	$.LC87
	leal	-24(%ebp), %eax
	pushl	%eax
	leal	-20(%ebp), %eax
	pushl	%eax
	pushl	-8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	movl	$0, -4(%ebp)
	pushl	$14
	pushl	$.LC88
	leal	-24(%ebp), %eax
	pushl	%eax
	leal	-20(%ebp), %eax
	pushl	%eax
	pushl	-8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	movb	$1, scheduler_enabled
#APP
# 2577 "kernel.cpp" 1
	sti
# 0 "" 2
#NO_APP
.L267:
	call	_Z18keyboard_availablev
	xorl	$1, %eax
	testb	%al, %al
	je	.L261
#APP
# 2583 "kernel.cpp" 1
	hlt
# 0 "" 2
#NO_APP
	jmp	.L262
.L261:
	call	_Z12keyboard_getv
	movb	%al, -9(%ebp)
	cmpb	$10, -9(%ebp)
	jne	.L263
	leal	-152(%ebp), %edx
	movl	-4(%ebp), %eax
	addl	%edx, %eax
	movb	$0, (%eax)
	leal	-152(%ebp), %eax
	pushl	%eax
	leal	-24(%ebp), %eax
	pushl	%eax
	leal	-20(%ebp), %eax
	pushl	%eax
	pushl	-8(%ebp)
	call	_Z11run_commandPVhRiS1_PKc
	addl	$16, %esp
	movl	$0, -4(%ebp)
	pushl	$14
	pushl	$.LC88
	leal	-24(%ebp), %eax
	pushl	%eax
	leal	-20(%ebp), %eax
	pushl	%eax
	pushl	-8(%ebp)
	call	_Z5printPVhRiS1_PKch
	addl	$20, %esp
	jmp	.L267
.L263:
	cmpb	$8, -9(%ebp)
	jne	.L264
	cmpl	$0, -4(%ebp)
	jle	.L267
	subl	$1, -4(%ebp)
	movl	-20(%ebp), %eax
	testl	%eax, %eax
	jle	.L265
	movl	-20(%ebp), %eax
	subl	$1, %eax
	movl	%eax, -20(%ebp)
	jmp	.L266
.L265:
	movl	-24(%ebp), %eax
	testl	%eax, %eax
	jle	.L266
	movl	-24(%ebp), %eax
	subl	$1, %eax
	movl	%eax, -24(%ebp)
	movl	$79, -20(%ebp)
.L266:
	movl	-24(%ebp), %edx
	movl	%edx, %eax
	sall	$2, %eax
	addl	%edx, %eax
	sall	$4, %eax
	movl	%eax, %edx
	movl	-20(%ebp), %eax
	addl	%edx, %eax
	addl	%eax, %eax
	movl	%eax, -16(%ebp)
	movl	-16(%ebp), %edx
	movl	-8(%ebp), %eax
	addl	%edx, %eax
	movb	$32, (%eax)
	movl	-16(%ebp), %eax
	leal	1(%eax), %edx
	movl	-8(%ebp), %eax
	addl	%edx, %eax
	movb	$15, (%eax)
	jmp	.L267
.L264:
	cmpb	$9, -9(%ebp)
	je	.L267
	cmpl	$126, -4(%ebp)
	jg	.L267
	leal	-152(%ebp), %edx
	movl	-4(%ebp), %eax
	addl	%eax, %edx
	movzbl	-9(%ebp), %eax
	movb	%al, (%edx)
	addl	$1, -4(%ebp)
	movsbl	-9(%ebp), %eax
	pushl	$15
	pushl	%eax
	leal	-24(%ebp), %eax
	pushl	%eax
	leal	-20(%ebp), %eax
	pushl	%eax
	pushl	-8(%ebp)
	call	_Z8put_charPVhRiS1_ch
	addl	$20, %esp
.L262:
	jmp	.L267
	.size	_start, .-_start
	.ident	"GCC: (Debian 14.2.0-19) 14.2.0"
	.section	.note.GNU-stack,"",@progbits
