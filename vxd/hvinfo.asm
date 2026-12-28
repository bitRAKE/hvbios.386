; HVINFO.COM - shows what HYPERV.386 found. Run it in an MS-DOS Prompt; HVINFO > FILE.TXT keeps it.
include 'cpu/80386.inc'
include 'macro/@@.inc'
use16
org 100h
	mov	ax,1684h
	mov	bx,4856h
	xor	di,di
	mov	es,di
	int	2Fh
	mov	ax,es
	or	ax,di
	jz	missing
	mov	word [driver],di
	mov	word [driver+2],es
	push	ds
	pop	es
	xor	si,si			; position in the log
next:	mov	ax,1
	mov	dx,si
	mov	cx,1024
	mov	di,buffer
	call	far [driver]
	test	ax,ax
	jz	done
	add	si,ax
	mov	cx,ax
	mov	dx,buffer
	call	write
	jmp	next
missing:
	mov	dx,m_missing
	mov	cx,m_missing.length
	call	write
done:	mov	ax,4400h		; on the screen, wait: the window may close
	mov	bx,1
	int	21h
	test	dl,80h
	jz	quit
	mov	dx,m_key
	mov	cx,m_key.length
	call	write
	mov	ah,8
	int	21h
quit:	mov	ax,4C00h
	int	21h

write:	mov	bx,1
	mov	ah,40h
	int	21h
	ret

m_missing db 'HYPERV.386 is not loaded.',13,10
.length = $ - m_missing
m_key	db 'Press a key'
.length = $ - m_key
driver	dd ?
buffer	rb 1024
