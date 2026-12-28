; A text log in memory, which HVINFO.COM shows. With  -i "SERIAL=1"  it also goes to COM1 as it is written.
; Everything here preserves all registers.

macro say? text*&
	call	log.inline
	db	text, 0
end macro

macro sayline? text&
	match any, text
		say	text, 13, 10
	else
		say	13, 10
	end match
end macro

macro log.init
	if defined SERIAL
		iterate <port,value>, 3F9h,0, 3FBh,80h, 3F8h,1, 3F9h,0, 3FBh,3, 3FCh,3	; 115200 8N1
			mov	dx,port
			mov	al,value
			out	dx,al
		end iterate
	end if
end macro

log.inline:					; text follows the call
	xchg	esi,[esp]
	pushfd
	push	eax
	cld
    .next:
	lodsb
	test	al,al
	jz	.done
	call	log.char
	jmp	.next
    .done:
	pop	eax
	popfd
	xchg	esi,[esp]
	ret

log.zstring:					; ESI -> text
	push	eax esi
	cld
    .next:
	lodsb
	test	al,al
	jz	.done
	call	log.char
	jmp	.next
    .done:
	pop	esi eax
	ret

log.char:					; AL
	push	ecx edx
	mov	ecx,[log.used]
	cmp	ecx,LOG_SIZE
	jae	.full
	mov	edx,[log.buffer]
	test	edx,edx
	jz	.full
	mov	[edx+ecx],al
	inc	[log.used]
    .full:
if defined SERIAL
	push	eax
	mov	ecx,20000
	mov	dx,3FDh
    @@:	in	al,dx
	test	al,20h
	loopz	@b
	pop	eax
	mov	dx,3F8h
	out	dx,al
end if
	pop	edx ecx
	ret

log.hex32:					; EAX
	push	ecx
	mov	ecx,8
	jmp	log.hex
log.hex16:					; AX
	push	ecx
	mov	ecx,4
	jmp	log.hex
log.hex8:					; AL
	push	ecx
	mov	ecx,2
log.hex:
	push	eax edx
	mov	edx,eax
	push	ecx
	neg	ecx
	add	ecx,8
	shl	ecx,2
	shl	edx,cl
	pop	ecx
    .digit:
	rol	edx,4
	mov	al,dl
	and	al,0Fh
	cmp	al,10
	sbb	al,69h
	das
	call	log.char
	loop	.digit
	pop	edx eax ecx
	ret

log.dec:					; EAX
	pushad
	mov	ebx,10
	xor	ecx,ecx
    .divide:
	xor	edx,edx
	div	ebx
	push	edx
	inc	ecx
	test	eax,eax
	jnz	.divide
    .digit:
	pop	eax
	add	al,'0'
	call	log.char
	loop	.digit
	popad
	ret

align 4
log.buffer	dd 0
log.used	dd 0
