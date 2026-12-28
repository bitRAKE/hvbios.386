; Standalone DOS mouse probe. Redirect stdout to a file. 200 records
; (ticks, buttons, x, y, callback count, cumulative event mask), all u16.
include 'cpu/80386.inc'
include 'macro/struct.inc'
include 'mouse33.inc'
use16
org 100h
	xor	ax,ax
	int	33h
	cmp	ax,-1
	jne	missing
	mov	ax,M_CALLBACK
	mov	cx,7Fh
	mov	dx,report
	int	33h
	mov	ax,M_SHOW
	int	33h
	mov	di,buffer
	mov	bp,200
    .next:
	mov	ah,0
	int	1Ah
	mov	si,dx
    .wait:
	sti
	hlt
	mov	ah,0
	int	1Ah
	cmp	dx,si
	je	.wait
	mov	ax,dx
	stosw
	mov	ax,M_STATE
	int	33h
	mov	ax,bx
	stosw
	mov	ax,cx
	stosw
	mov	ax,dx
	stosw
	mov	ax,[count]
	stosw
	mov	ax,[events]
	stosw
	dec	bp
	jnz	.next
	mov	ax,M_HIDE
	int	33h
	xor	ax,ax
	int	33h
	mov	ah,40h
	mov	bx,1
	mov	cx,200*12
	mov	dx,buffer
	int	21h
	mov	ax,4C00h
	int	21h
missing:
	mov	ax,4C01h
	int	21h
report:
	inc	[cs:count]
	or	[cs:events],ax
	retf
count	dw 0
events	dw 0
buffer	rb 200*12
