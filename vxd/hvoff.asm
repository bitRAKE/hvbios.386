; HVOFF.COM - turns the computer off, or restarts it. HVWIN.DRV has Windows run it when it has ended.
; Assemble with flat assembler g:  fasmg hvoff.asm hvoff.com
;	HVOFF R				restart
;	HVOFF ppppvvvvssssaaaabbbbwwww	turn off: ACPI port and value, port and value that turn ACPI on, second port and value.
;					HYPERV.386 has found them in the tables of the BIOS.

include 'cpu/80386.inc'
include 'macro/@@.inc'
use16
org 100h

SLEEP_NOW = 1 shl 13
ACPI_IS_ON = 1

	cld
	mov	ah,0Dh			; DOS: write everything to the disk
	int	21h
	mov	ax,4A10h		; SMARTDrive, if it is there: you too
	mov	bx,1
	int	2Fh

	mov	si,81h
    @@:	lodsb
	cmp	al,' '
	je	@b
	and	al,not 20h
	cmp	al,'R'
	je	restart
	dec	si
	mov	di,values
	mov	bp,6
    .word:
	xor	bx,bx
	mov	cx,4
    .digit:
	lodsb
	sub	al,'0'
	jb	failed
	cmp	al,9
	jbe	@f
	and	al,not 20h
	sub	al,'A'-'0'-10
	cmp	al,15
	ja	failed
    @@:	shl	bx,4
	or	bl,al
	loop	.digit
	mov	ax,bx
	stosw
	dec	bp
	jnz	.word

	mov	dx,[port]
	test	dx,dx
	jz	failed
	in	ax,dx
	test	al,ACPI_IS_ON
	jnz	off
	mov	dx,[enable_port]
	test	dx,dx
	jz	off
	mov	al,byte [enable_value]
	out	dx,al
	mov	cx,18			; give it a second
    @@:	call	tick
	mov	dx,[port]
	in	ax,dx
	test	al,ACPI_IS_ON
	loopz	@b
off:
	mov	dx,[port]
	mov	bx,[value]
	call	sleep
	mov	dx,[port2]
	test	dx,dx
	jz	@f
	mov	bx,[value2]
	call	sleep
    @@:	mov	cx,36
    @@:	call	tick
	loop	@b
failed:
	mov	dx,message
	mov	ah,9
	int	21h
	mov	ah,8
	int	21h
	mov	ax,4C00h
	int	21h

restart:
	xor	ax,ax
	mov	ds,ax
	mov	word [472h],1234h	; no memory test
	mov	al,0FEh			; the keyboard controller can pull the reset line
	out	64h,al
	mov	cx,9
    @@:	call	tick
	loop	@b
	jmp	0FFFFh:0

sleep:					; DX = port, BX = kind of sleep
	in	ax,dx
	and	ax,not (7 shl 10)
	and	bx,7
	shl	bx,10
	or	ax,bx
	out	dx,ax
	or	ax,SLEEP_NOW
	out	dx,ax
	ret

tick:					; wait for the next 55 ms
	push	ax ds
	sti
	mov	ax,40h
	mov	ds,ax
	mov	al,[6Ch]
    @@:	hlt
	cmp	al,[6Ch]
	je	@b
	pop	ds ax
	ret

message db 13,10,'Windows has ended. You can turn this computer off now, or press a key to start Windows again.',13,10,'$'

values:
port	dw ?
value	dw ?
enable_port dw ?
enable_value dw ?
port2	dw ?
value2	dw ?
