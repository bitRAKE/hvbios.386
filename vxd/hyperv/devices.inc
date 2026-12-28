; The devices this driver uses, and the timer that looks into their channels.
;
; To add one: a CHANNEL record with a handler, a line in devices.list, and a place in the hypervisor block (vmbus.inc).

POLL_PERIOD	= 100			; ms while neither mouse nor video needs faster service

	gap
devices.list	dd mouse.channel
if defined HVSOCK
		dd sock.channel
end if
if ~ defined DOS_GUEST
		dd video.channel
end if
		dd shutdown.channel, time.channel, heartbeat.channel, 0

	gap
devices.start:				; at Init_Complete, connected
if defined HVSOCK & ~ defined FAKE
	call	sock.connect
end if
	call	mouse.start
if defined DOS_GUEST
	jmp	services.start
else
	call	video.start
	call	services.start
	jmp	poll.arm

poll.period:				; one VTD request shared by display and mouse
	cmp	[poll.stopping],0
	jne	.done
	pushad
	mov	eax,MOUSE_PERIOD
	cmp	[mouse.target],0
	jne	.fast
	cmp	[video.shown],0
	jne	.fast
	cmp	[poll.fast],0
	je	.out
	mov	[poll.fast],0
	VxDcall VTD, VTD_End_Min_Int_Period
	jmp	.out
    .fast:
	cmp	[poll.fast],0
	jne	.out
	mov	[poll.fast],1
	VxDcall VTD, VTD_Begin_Min_Int_Period
    .out:
	popad
    .done:
	ret

poll.arm:
	cmp	[poll.timer],0
	jne	.armed
	push	eax esi
	mov	eax,POLL_PERIOD
	cmp	[mouse.target],0
	jne	.mouse
	cmp	[video.shown],0
	je	@f
	mov	eax,20			; video alone needs 50 Hz
	jmp	@f
    .mouse:
	mov	eax,MOUSE_PERIOD
    @@:	mov	esi,poll.tick
	VMMcall Set_Global_Time_Out
	mov	[poll.timer],esi
	pop	esi eax
    .armed:
	ret

end if
poll.tick:
	cld
	pushad
	mov	[poll.timer],0
	cmp	[poll.stopping],0
	jne	.done
	cmp	[vmbus.online],0
	je	.done
if defined FAKE
	call	fake.tick
else
	call	vmbus.idle
end if
	mov	esi,devices.list
    .device:
	lodsd
	test	eax,eax
	jz	.polled
	mov	ebx,eax
	cmp	[ebx+CHANNEL.open],0
	je	.device
	cmp	[ebx+CHANNEL.notify],0
	je	@f
	call	channel.signal
    @@:	call	services.retry
	jc	.device
	call	devices.poll
	jmp	.device
    .polled:
if ~ defined DOS_GUEST
	call	mouse.flush
	call	windows.retry
	call	video.recover
	call	poll.period
	call	video.tick
	call	poll.arm
end if
    .done:
	popad
	ret

devices.poll:				; EBX -> channel: hand every waiting packet to its handler
	pushad
	mov	edi,64			; one busy device cannot starve the others
    .next:
	dec	edi
	js	.done
	cmp	ebx,mouse.channel
	jne	@f
	cmp	[mouse.queued],MOUSE_QUEUE
	jae	.done
    @@:	cmp	[ebx+CHANNEL.retry],0
	je	.more
	mov	eax,[ebx+CHANNEL.retry]
	cmp	dword [eax],0
	jne	.done
    .more:
	cmp	[ebx+CHANNEL.open],0
	je	.done
	call	channel.receive
	jc	.done
	cmp	word [ring.packet],PACKET_DATA
	jne	.next
	push	edi ebx
	call	[ebx+CHANNEL.handler]
	pop	ebx edi
	jmp	.next
    .done:
	popad
	ret

align 4
poll.timer	dd 0
poll.fast	db 0
poll.stopping	db 0
