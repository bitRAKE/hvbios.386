include 'mouse33.inc'

; INT 33h must preserve all registers other than documented results.
int33:
	cmp	[cs:sleeping],0
	jne	.none
	cmp	[cs:mouse.ready],0
	je	.none
	push	ds
	push	cs
	pop	ds
	cld
	cmp	ax,M_RESET
	je	.reset
	cmp	ax,M_SOFT_RESET
	je	.reset
	cmp	ax,M_SHOW
	je	.show
	cmp	ax,M_HIDE
	je	.hide
	cmp	ax,M_STATE
	je	.get
	cmp	ax,M_POSITION
	je	.position
	cmp	ax,M_DOWN
	je	.edge
	cmp	ax,M_UP
	je	.edge
	cmp	ax,M_XRANGE
	je	.range
	cmp	ax,M_YRANGE
	je	.range
	cmp	ax,M_TEXT_CURSOR
	je	.mask
	cmp	ax,M_MOTION
	je	.motion
	cmp	ax,M_CALLBACK
	je	.callback
	cmp	ax,M_SWAP_CALLBACK
	je	.swap
	cmp	ax,M_VERSION
	jne	.done
	mov	bx,0626h
	mov	cx,0400h
    .done:
	pop	ds
	iret
    .none:
	xor	ax,ax
	iret
    .reset:
	call	erase
	push	es di cx
	push	ds
	pop	es
	mov	di,mouse_state
	xor	ax,ax
	mov	cx,state_end-mouse_state
	rep	stosb
	pop	cx di es
	mov	[xaxis.hi],639
	mov	[yaxis.hi],199
	mov	[xaxis.position],320
	mov	[yaxis.position],100
	mov	[visibility],-1
	mov	[screen_mask],0FFFFh
	mov	[cursor_mask],7700h
	mov	ax,-1
	mov	bx,M_BUTTONS
	jmp	.done
    .show:
	cmp	[visibility],0
	jge	.done
	inc	[visibility]
	jmp	.redraw
    .hide:
	call	erase
	dec	[visibility]
	jmp	.done
    .mask:
	test	bx,bx
	jnz	.done
	mov	[screen_mask],cx
	mov	[cursor_mask],dx
	jmp	.redraw
    .position:
	mov	[xaxis.position],cx
	mov	[yaxis.position],dx
	call	clamp
    .redraw:
	call	draw
	jmp	.done
    .get:
	mov	bx,word [mouse.buttons]
	mov	cx,[xaxis.position]
	mov	dx,[yaxis.position]
	jmp	.done
    .motion:
	xor	cx,cx
	xor	dx,dx
	xchg	cx,[xaxis.delta]
	xchg	dx,[yaxis.delta]
	jmp	.done
    .edge:
	cmp	bx,M_BUTTONS
	jae	.done
	push	si
	imul	si,bx,2
	sub	ax,M_DOWN
	add	si,ax
	imul	si,sizeof.mouse_edge
	mov	ax,word [mouse.buttons]
	mov	cx,word [edges+si+mouse_edge.x]
	mov	dx,word [edges+si+mouse_edge.y]
	xor	bx,bx
	xchg	bx,word [edges+si+mouse_edge.count]
	pop	si
	jmp	.done
    .range:
	push	si
	mov	si,xaxis
	cmp	ax,M_XRANGE
	je	@f
	mov	si,yaxis
    @@:	mov	[si+mouse_axis.lo],cx
	mov	[si+mouse_axis.hi],dx
	cmp	cx,dx
	jbe	@f
	mov	[si+mouse_axis.lo],dx
	mov	[si+mouse_axis.hi],cx
    @@:	pop	si
	call	clamp
	jmp	.redraw
    .callback:
	mov	[event_mask],cx
	mov	word [callback],dx
	mov	word [callback+2],es
	jmp	.done
    .swap:
	xchg	cx,[event_mask]
	xchg	dx,word [callback]
	push	ax
	mov	ax,es
	xchg	ax,word [callback+2]
	mov	es,ax
	pop	ax
	jmp	.done

clamp:
	push	ax
	iterate axis,xaxis,yaxis
		mov	ax,[axis.position]
		cmp	ax,[axis.lo]
		jae	@f
		mov	ax,[axis.lo]
	    @@:	cmp	ax,[axis.hi]
		jbe	@f
		mov	ax,[axis.hi]
	    @@:	mov	[axis.position],ax
	end iterate
	pop	ax
	ret

; Only undo our own write. An application may have refreshed the cell.
erase:
	cmp	[drawn],0
	je	.done
	mov	[drawn],0
	push	ax di es
	les	di,[cell]
	mov	ax,[after]
	cmp	[es:di],ax
	jne	@f
	mov	ax,[before]
	mov	[es:di],ax
    @@:	pop	es di ax
    .done:
	ret
draw:
	call	erase
	cmp	[visibility],0
	jl	.done
	pushad
	push	es
	mov	ax,40h
	mov	es,ax
	mov	al,[es:49h]
	mov	bx,0B800h
	cmp	al,3
	jbe	.text
	cmp	al,7
	jne	.skip
	mov	bx,0B000h
    .text:
	movzx	ecx,word [es:4Ah]
	cmp	ecx,132
	ja	.skip
	test	ecx,ecx
	jz	.skip
	movzx	eax,[yaxis.position]
	shr	eax,3
	cmp	eax,256
	jae	.skip
	cmp	al,[es:84h]
	ja	.skip
	imul	eax,ecx
	movzx	edx,[xaxis.position]
	shr	edx,3
	cmp	edx,ecx
	jae	.skip
	add	eax,edx
	movzx	edi,word [es:4Eh]
	lea	edi,[edi+eax*2]
	cmp	edi,7FFEh
	ja	.skip
	mov	es,bx
	mov	word [cell],di
	mov	word [cell+2],bx
	mov	ax,[es:di]
	mov	[before],ax
	and	ax,[screen_mask]
	xor	ax,[cursor_mask]
	mov	[after],ax
	mov	[es:di],ax
	mov	[drawn],1
    .skip:
	pop	es
	popad
    .done:
	ret

; IRQ tail. Run client callbacks on our own stack, never the BIOS stack.
mouse_events:
	cmp	[cs:mouse.queued],0
	je	.none
	mov	[cs:caller_sp],esp
	mov	[cs:caller_ss],ss
	push	cs
	pop	ss
	mov	esp,stack_end
	pushad
	push	ds es fs gs
	push	cs
	pop	ds
	cld
    .next:
	mov	esi,[mouse.head]
	mov	ebp,[mouse.queue+esi*8]
	mov	ebx,[mouse.queue+esi*8+4]
	inc	esi
	and	esi,MOUSE_QUEUE-1
	mov	[mouse.head],esi
	dec	[mouse.queued]
	xor	di,di
	iterate axis,xaxis,yaxis
		movzx	eax,[axis.hi]
		movzx	edx,[axis.lo]
		sub	eax,edx
		inc	eax
		movzx	ecx,bp
		imul	eax,ecx
		shr	eax,16
		add	ax,dx
		xchg	ax,[axis.position]
		mov	dx,[axis.position]
		sub	dx,ax
		jz	@f
		or	di,1
		add	[axis.delta],dx
	    @@:	shr	ebp,16
	end iterate
	mov	cx,[xaxis.position]
	mov	dx,[yaxis.position]
	mov	ax,word [mouse.buttons]
	mov	word [mouse.buttons],bx
	xor	ax,bx
	repeat 3
		test	ax,1 shl (%-1)
		jz	.finish#%
		mov	si,edges+2*(%-1)*sizeof.mouse_edge
		test	bx,1 shl (%-1)
		jz	.release#%
		or	di,2 shl ((%-1)*2)
		jmp	.count#%
	    .release#%:
		add	si,sizeof.mouse_edge
		or	di,4 shl ((%-1)*2)
	    .count#%:
		inc	word [si+mouse_edge.count]
		mov	[si+mouse_edge.x],cx
		mov	[si+mouse_edge.y],dx
	    .finish#%:
	end repeat
	call	draw
	inc	[mouse.delivered]
	test	di,[event_mask]
	jz	.more
	cmp	[callback],0
	je	.more
	mov	ax,di
	mov	si,[xaxis.delta]
	mov	di,[yaxis.delta]
	push	ds
	call	far [callback]
	cli
	cld
	pop	ds
    .more:
	cmp	[mouse.queued],0
	jne	.next
	pop	gs fs es ds
	popad
	mov	ss,[cs:caller_ss]
	mov	esp,[cs:caller_sp]
    .none:
	ret

mouse_state:
xaxis	mouse_axis 0,639,320,0
yaxis	mouse_axis 0,199,100,0
visibility dw -1
screen_mask dw 0FFFFh
cursor_mask dw 7700h
event_mask dw 0
callback dd 0
edges:	db M_BUTTONS*2*sizeof.mouse_edge dup 0
state_end:
cell	dd 0
before	dw 0
after	dw 0
drawn	db 0
