; The Hyper-V mouse. It reports where the pointer is, not how far it moved, so that the pointer in Windows is always
; under the one of the host.
;
; Host -> ring buffer -> mouse.handle (100 times a second) -> queue -> mouse.deliver -> mouse_event in Windows' USER.
; HVWIN.DRV, loaded by Windows, tells this driver where mouse_event is, and when to start and stop. Without it, or
; without the device, Windows' own mouse driver goes on working as before.

MOUSE_VERSION	= 20000h
MOUSE_PERIOD	= 10			; ms
MOUSE_QUEUE	= 64			; power of two

; Data of the packets: 1, size of the rest, type, size of the rest, contents
MOUSE_HELLO	= 0
MOUSE_HELLO_REPLY = 1
MOUSE_ABOUT	= 2
MOUSE_ABOUT_REPLY = 3
MOUSE_REPORT	= 4

virtual at ring.contents
  MOUSE:
		dd ?,?
	.type	dd ?
	.size	dd ?
	.contents:
	.version dd ?			; in MOUSE_HELLO_REPLY
	.accepted db ?
	virtual at .contents		; in MOUSE_REPORT, as its HID descriptor says
		.buttons db ?		; 1 left, 2 right, 4 middle
		.x	dw ?		; 0 to 7FFFh across the screen
		.y	dw ?
		.wheel	dw ?		; Windows 3.1x has no use for it
	end virtual
	virtual at .contents+32		; in MOUSE_ABOUT, behind vendor and product
		.hid_size db ?
			db 6 dup ?
		.descriptor_size dw ?
		.descriptor:
	end virtual
end virtual

; ---- start, at Init_Complete --------------------------------------------------------------------
	gap

mouse.start:
	pushad
	mov	ebx,mouse.channel
	cmp	[ebx+CHANNEL.number],0
	je	.done
	say	'Mouse: '
	call	channel.open
	jnc	@f
	sayline 'the channel could not be opened'
	jmp	.done
    @@:	mov	esi,mouse.hello
	mov	ecx,mouse.hello_size
	mov	edx,PACKET_REPLY
	call	channel.send
	mov	ecx,300			; up to 3 seconds
    .wait:
	call	devices.poll
	cmp	[mouse.ready],0
	jne	.ready
	push	ecx
	mov	ecx,10000
	call	vmbus.delay
	pop	ecx
	loop	.wait
	sayline 'no answer from the host'
	call	channel.close
	jmp	.done
    .ready:
	sayline 'ready'
    .done:
	popad
	ret

; ---- packets from the host ----------------------------------------------------------------------
	gap

	gap
mouse.handle:				; a packet
	cmp	[ring.length],16
	jb	.done
	cmp	[ring.length],ring.CONTENTS
	ja	.done
	cmp	dword [ring.contents],1
	jne	.done
	mov	ecx,[ring.contents+4]
	add	ecx,8
	jc	.done
	cmp	ecx,[ring.length]
	ja	.done
	sub	ecx,16
	jb	.done
	cmp	[MOUSE.size],ecx
	ja	.done
	mov	eax,[MOUSE.type]
	cmp	eax,MOUSE_REPORT
	je	.report
	cmp	eax,MOUSE_ABOUT
	je	.about
	cmp	eax,MOUSE_HELLO_REPLY
	jne	.done
	cmp	[MOUSE.size],5
	jb	.done
	cmp	[MOUSE.version],MOUSE_VERSION
	jne	.done
	mov	al,[MOUSE.accepted]
	mov	[mouse.accepted],al
	ret
    .about:
	cmp	[MOUSE.size],41
	jb	.done
	movzx	eax,[MOUSE.descriptor_size]
	add	eax,41
	cmp	eax,[MOUSE.size]
	ja	.done
	say	'descriptor '
	movzx	eax,[MOUSE.descriptor_size]
	call	log.dec
	say	' bytes, '
if defined SERIAL
	mov	ecx,eax
	cmp	ecx,128
	ja	@f
	jecxz	@f
	mov	esi,MOUSE.descriptor
    .byte:
	lodsb
	call	log.hex8
	loop	.byte
	say	' '
    @@:
end if
	mov	esi,mouse.about_reply
	mov	ecx,mouse.about_reply_size
	mov	edx,PACKET_REPLY
	call	channel.send
	jc	.done
	mov	al,[mouse.accepted]
	mov	[mouse.ready],al
	ret
    .report:
	cmp	[MOUSE.size],5
	jb	.done
	cmp	[mouse.ready],0
	je	.done
if defined SERIAL
	cmp	[mouse.shown],8
	jae	@f
	inc	[mouse.shown]
	say	'report '
	mov	eax,[MOUSE.size]
	call	log.dec
	say	' '
	mov	eax,[MOUSE.contents+4]
	call	log.hex32
	mov	eax,[MOUSE.contents]
	call	log.hex32
	sayline
    @@:
end if
	movzx	eax,[MOUSE.x]		; the host counts to 7FFFh and rounds down, Windows counts to 0FFFFh: the 4 makes
	movzx	edx,[MOUSE.y]		; up for the rounding, so that every pixel can be reached
	lea	eax,[eax*2+4]
	lea	edx,[edx*2+4]
	cmp	eax,0FFFFh
	jbe	@f
	mov	eax,0FFFFh
    @@:	cmp	edx,0FFFFh
	jbe	@f
	mov	edx,0FFFFh
    @@:	shl	edx,16
	or	eax,edx
	mov	dl,[MOUSE.buttons]
	and	edx,111b
	call	mouse.queue_add
    .done:
	ret

; ---- queue --------------------------------------------------------------------------------------
; Keep the coordinates of button edges and coalesce only motion.
	gap

mouse.queue_add:			; EAX = position, EDX = buttons
	mov	[mouse.position],eax
	push	ecx ebx
	mov	ecx,[mouse.queued]
	mov	ebx,[mouse.head]
	add	ebx,ecx
	and	ebx,MOUSE_QUEUE-1
	jecxz	.first
	dec	ebx
	and	ebx,MOUSE_QUEUE-1
	cmp	[mouse.queue+ebx*8+4],edx
	jne	.edge
	cmp	[mouse.motion],0	; never overwrite the position of a transition
	jne	.merge
	inc	ebx
	and	ebx,MOUSE_QUEUE-1
	jmp	.motion
    .edge:
	inc	ebx
	and	ebx,MOUSE_QUEUE-1
	jmp	.transition
    .first:
	cmp	[mouse.buttons],edx
	jne	.transition
    .motion:
	mov	[mouse.motion],1
	jmp	.new
    .transition:
	mov	[mouse.motion],0
    .new:
	cmp	ecx,MOUSE_QUEUE		; devices.poll normally leaves excess reports in the ring
	jae	.full
	inc	[mouse.queued]
    .merge:
	mov	[mouse.queue+ebx*8],eax
	mov	[mouse.queue+ebx*8+4],edx
	pop	ebx ecx
	ret
    .full:
	inc	[mouse.overflows]
	mov	[mouse.resync],edx
	pop	ebx ecx
	ret

if ~ defined DOS_GUEST
mouse.flush:				; after the ring has been emptied
	cmp	[mouse.queued],0
	je	@f
	cmp	[mouse.pending],0
	jne	@f
	mov	[mouse.pending],1
	mov	esi,mouse.deliver
	call	windows.schedule
    @@:	ret

; ---- in the system VM, when it can take an interrupt --------------------------------------------
	gap

mouse.deliver:				; EBX = system VM, EBP -> its registers
	cld
	pushad
	mov	[mouse.pending],0
	cmp	[mouse.target],0
	je	.drop
	mov	eax,[mouse.focus]	; a DOS program has the whole screen: Windows must not see the mouse
	test	eax,eax
	jz	@f
	cmp	eax,ebx
	jne	.drop
    @@:	into_windows
    .next:
	cmp	[mouse.queued],0
	jne	.take
	mov	edx,[mouse.resync]
	cmp	edx,-1
	je	.finished
	mov	[mouse.resync],-1
	mov	eax,[mouse.position]
	call	mouse.queue_add
    .take:
	cmp	[mouse.target],0
	je	.finished
	mov	esi,[mouse.head]
	mov	ebx,[mouse.queue+esi*8]
	mov	edx,[mouse.queue+esi*8+4]
	inc	esi
	and	esi,MOUSE_QUEUE-1
	mov	[mouse.head],esi
	dec	[mouse.queued]
	mov	eax,8001h		; absolute position
	mov	ecx,[mouse.buttons]
	mov	[mouse.buttons],edx
	xor	ecx,edx			; ECX = buttons that changed
	iterate <button,down,up>, 1,2,4, 2,8,10h, 4,20h,40h
		test	cl,button
		jz	.same#button
		test	dl,button
		jz	.up#button
		or	al,down
		jmp	.same#button
	    .up#button:
		or	al,up
	    .same#button:
	end iterate
	mov	word [Client.eax],ax
	mov	word [Client.ebx],bx
	shr	ebx,16
	mov	word [Client.ecx],bx
	mov	word [Client.edx],3	; buttons
	mov	word [Client.esi],0	; extra information
	mov	word [Client.edi],0
	movzx	ecx,word [mouse.target+2]
	movzx	edx,word [mouse.target]
	VMMcall Simulate_Far_Call
	VMMcall Resume_Exec
	inc	[mouse.delivered]
	jmp	.next
    .finished:
	out_of_windows
	popad
	ret
    .drop:
	mov	[mouse.queued],0
	mov	[mouse.resync],-1
	popad
	ret

; ---- requests of HVWIN.DRV --------------------------------------------------------------------
	gap

mouse.attach:				; EAX = selector:offset of mouse_event, 0 to stop. Returns EAX = 1 if there is a mouse
	cmp	[mouse.ready],0
	je	.none
	test	eax,eax
	jz	.stop
	xchg	eax,[mouse.target]
	test	eax,eax
	jnz	.yes
	mov	[mouse.queued],0
	mov	[mouse.resync],-1
	call	poll.period
	call	poll.arm
    .yes:
	mov	eax,1
	ret
    .stop:
	xchg	eax,[mouse.target]
	test	eax,eax
	jz	.yes
	call	poll.period
	jmp	.yes
    .none:
	xor	eax,eax
	ret

end if
; ---- data ---------------------------------------------------------------------------------------
	gap

align 4
mouse.channel:
	guid	0CFA8B69Eh,5B4Ah,4CC0h,0B98Bh,8BA1A1F3F95Ah
	dd	0, 0, HV_MOUSE, 4000h, mouse.handle, 0, 0, 0, 0, 0
	dd	0, 0, 0, 0

mouse.hello	dd 1, 12, MOUSE_HELLO, 4, MOUSE_VERSION
mouse.hello_size = $ - mouse.hello
mouse.about_reply dd 1, 9, MOUSE_ABOUT_REPLY, 1
		db 0
mouse.about_reply_size = $ - mouse.about_reply

align 4
mouse.target	dd 0			; mouse_event, while Windows wants the mouse
mouse.focus	dd 0			; the VM that has the mouse; 0 = nobody said yet
mouse.buttons	dd 0			; as Windows knows them
mouse.delivered	dd 0
mouse.queued	dd 0
mouse.position	dd 0			; x, y: words, 0 to 0FFFFh
mouse.head	dd 0
mouse.motion	dd 0
mouse.overflows	dd 0
mouse.resync	dd -1
mouse.queue	dd MOUSE_QUEUE*2 dup 0
mouse.accepted	db 0
mouse.ready	db 0
mouse.pending	db 0
mouse.shown	db 0
