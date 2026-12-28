; Real-mode entry points have interrupt frames on the interrupted program's stack.
timer:
	pushf
	call	far [cs:old_tick]
	cli
	cmp	[cs:busy],0
	jne	.done
	cmp	[cs:sleeping],0
	jne	.done
	push	ax
	smsw	ax
	test	al,1
	pop	ax
	jnz	.done
	mov	[cs:busy],1
	push	si
	mov	si,dos_tick
	call	enter_pm
	call	mouse_events
	pop	si
	mov	[cs:busy],0
    .done:
	iret

multiplex:
	cmp	ax,0D748h
	jne	.windows
	cmp	bx,4856h
	jne	.chain
	mov	ax,4856h
	iret
    .windows:
	cmp	ax,WIN_START
	je	.suspend
	cmp	ax,WIN_EXIT
	je	.resume
	cmp	ax,WIN_GET_API
	jne	.chain
	cmp	bx,HYPERV_DEVICE_ID
	jne	.chain
	cmp	[cs:sleeping],0
	jne	.chain
	push	cs
	pop	es
	mov	di,api
	iret
    .suspend:
	cli
	cmp	[cs:sleeping],0
	jne	.chain
	push	ax
	smsw	ax
	test	al,1
	pop	ax
	jnz	.chain
	mov	[cs:sleeping],1
	push	ds
	push	cs
	pop	ds
	call	erase
	pop	ds
	push	si
	mov	si,vmbus.stop
	call	enter_pm
	pop	si
	cmp	[cs:vmbus.uncertain],0
	je	.chain
	mov	cx,1
	jmp	.chain
    .resume:
	cmp	[cs:sleeping],0
	je	.chain
	push	ax
	smsw	ax
	test	al,1
	pop	ax
	jnz	.chain
	cli
	cmp	[cs:vmbus.uncertain],0
	jne	.chain
	push	si
	mov	si,dos_start		; reconnect before the next batch command
	call	enter_pm
	pop	si
	cmp	[cs:vmbus.online],0
	je	.chain
	mov	[cs:sleeping],0
    .chain:
	jmp	far [cs:old_mux]

api:					; same AX=0/1 contract as HYPERV.386
if defined HVSOCK
	cmp	ax,7
	je	sock.dos
	cmp	ax,8
	je	sock.dos
	cmp	ax,9
	je	sock.dos
end if
	cmp	ax,1
	je	.copy
	mov	ax,100h
	retf
    .copy:
	pushf
	push	ds si di cx
	cld
	push	cs
	pop	ds
	mov	ax,word [log.used]
	sub	ax,dx
	jae	@f
	xor	ax,ax
    @@:	cmp	ax,cx
	jbe	@f
	mov	ax,cx
    @@:	mov	cx,ax
	mov	si,dos.log
	add	si,dx
	rep	movsb
	pop	cx di si ds
	popf
	retf

; INT 28h is the only context where we call DOS. Use the current PSP to
; distinguish command input from a user program waiting for console input.
idle:
	pushf
	call	far [cs:old_idle]
	cli
	cmp	[cs:busy],0
	jne	.done
	push	ax
	smsw	ax
	test	al,1
	pop	ax
	jnz	.done
	cmp	[cs:sleeping],0
	je	.active
	cmp	[cs:resume],0
	je	.done
    .active:
	mov	[cs:busy],1
	pushad
	push	ds es
	push	cs
	pop	ds
	cld
	mov	ah,51h
	int	21h
	cmp	bx,[shell]
	jne	.client
	cmp	[resume],0
	je	.prompt
	mov	[resume],0
	cmp	[vmbus.uncertain],0
	jne	.leave
	mov	si,dos_start
	call	enter_pm
	cmp	[vmbus.online],0
	je	.leave
	mov	[sleeping],0
    .prompt:
	mov	[dos.idle],2
	cmp	[dos.action],0
	jne	power_request
	cmp	[dos.set_clock],0
	je	.leave
	mov	[dos.set_clock],0
	cmp	word [Client.eax],1
	jne	.leave
	mov	cx,word [Client.ecx]
	mov	dx,word [Client.edx]
	mov	ah,2Bh
	int	21h
	mov	cx,word [Client.ebx]
	mov	dh,byte [Client.esi]
	xor	dl,dl
	mov	ah,2Dh
	int	21h
	jmp	.leave
    .client:
	mov	[dos.idle],0
    .leave:
	pop	es ds
	popad
	mov	[cs:busy],0
    .done:
	iret

power_request:
	cmp	dword [shutdown.retry],0
	jne	idle.leave
	cmp	[shutdown.channel+CHANNEL.notify],0
	jne	idle.leave
	sti
	mov	ah,0Dh
	int	21h
	mov	ax,4A10h
	mov	bx,1
	int	2Fh
	cli
	mov	si,vmbus.stop
	call	enter_pm
	cmp	[dos.action],2
	je	.restart
	mov	dx,[power.smi]
	test	dx,dx
	jz	.off
	mov	al,[power.enable]
	out	dx,al
    .off:
	mov	dx,[power.port_a]
	mov	bl,[power.value_a]
	call	.sleep
	mov	dx,[power.port_b]
	test	dx,dx
	jz	.failed
	mov	bl,[power.value_b]
	call	.sleep
    .failed:
	mov	[dos.action],0
	mov	[sleeping],1
	mov	[resume],1
	jmp	idle.leave
    .restart:
	mov	al,0FEh
	out	64h,al
	jmp	0FFFFh:0
    .sleep:
	in	ax,dx
	and	ax,not (7 shl 10)
	and	bx,7
	shl	bx,10
	or	ax,bx
	out	dx,ax
	or	ax,1 shl 13
	out	dx,ax
	ret
