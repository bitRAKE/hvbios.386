; -i "FAKE=1": no host. This plays its part, so that everything from the ring buffers to Windows can be tested in any
; emulator. The pointer goes to Program Manager's File menu, clicks, and then keeps moving along the diagonal; the clock
; is set two minutes ahead; there is a heartbeat. The screen is that of QEMU's standard VGA. It shows a copy, in which
; only those parts are renewed that the driver reports as changed. FAKE=2 then turns the computer off, FAKE=3 restarts it.

macro vmbus.start
	call	fake.start
end macro

	gap
fake.start:
	pushad
	cmp	[vmbus.pages],0
	je	.done
	mov	[vmbus.online],1
	mov	esi,devices.list
    @@:	lodsd
	test	eax,eax
	jz	@f
	mov	[eax+CHANNEL.open],1
	jmp	@b
    @@:	sayline 'Fake host'
if ~ defined DOS_GUEST
	mov	[video.channel+CHANNEL.number],1
	mov	[video.megabytes],8
	call	video.start
end if
	call	power.find
	say	'Power: '
	mov	ax,[power.port_a]
	call	log.hex16
	say	' '
	mov	ax,word [power.value_a]
	call	log.hex16
	say	' '
	mov	ax,[power.smi]
	call	log.hex16
	say	' '
	mov	al,[power.enable]
	call	log.hex8
	sayline
	mov	ebx,mouse.channel
	mov	esi,fake.hello_reply
	mov	ecx,24
	call	fake.put
	mov	esi,fake.about
	mov	ecx,66
	call	fake.put
	mov	esi,services.list
    .service:
	lodsd
	test	eax,eax
	jz	.done
	mov	ebx,eax
	push	esi
	mov	esi,fake.negotiate
	mov	ecx,fake.negotiate_size
	call	fake.put
	pop	esi
	jmp	.service
    .done:
if ~ defined DOS_GUEST
	call	poll.arm
end if
	popad
	ret

fake.put:				; EBX -> channel, ESI -> data, ECX = bytes
	push	edx edi
	call	channel.rings
	add	edi,[ebx+CHANNEL.ring]
	xor	edx,edx
	call	ring.put
	pop	edi edx
	ret

	gap
fake.answers:				; what did the guest say?
	mov	esi,services.list
    .service:
	lodsd
	test	eax,eax
	jz	.done
	mov	ebx,eax
    .next:
	call	channel.rings
	call	ring.get
	jc	.service
	push	esi
	mov	esi,[ebx+CHANNEL.name]
	call	log.zstring
	pop	esi
	say	' answers '
	mov	ax,[SERVICE.message]
	call	log.hex16
	say	' '
	mov	eax,[SERVICE.status]
	call	log.hex32
	say	' '
	mov	eax,[SERVICE.data+8]
	call	log.hex32
	say	' '
	mov	eax,[SERVICE.data+12]
	call	log.hex32
	say	' length '
	mov	eax,[ring.length]
	call	log.dec
	sayline
	jmp	.next
    .done:
	ret

	gap
fake.tick:
	pushad
if ~ defined DOS_GUEST
	call	fake.video
end if
	call	fake.answers
	cmp	[mouse.target],0
	je	.done
	mov	eax,[fake.step]
	inc	[fake.step]
	cmp	eax,100
	je	.time
	cmp	eax,150
	je	.heartbeat
if FAKE > 1
if defined DOS_GUEST
	cmp	eax,180
else
	cmp	eax,900
end if
	je	.shutdown
end if
if defined DOS_GUEST
	imul	eax,6
end if
	sub	eax,300			; wait 3 seconds for Program Manager
	jb	.done
	cmp	eax,100
	jbe	.glide
	mov	edi,1			; button down, still on the menu
	mov	ecx,FAKE_X
	mov	edx,FAKE_Y
	cmp	eax,120
	jb	.send
	xor	edi,edi
	cmp	eax,300
	jb	.send
	sub	eax,300
	and	eax,1FFh		; then along the diagonal, for ever
	mov	ecx,eax
	shl	ecx,6
	mov	edx,ecx
	jmp	.send
    .glide:				; from the centre
	xor	edi,edi
	push	eax
	imul	eax,(FAKE_X-4000h)
	cdq
	mov	ecx,100
	idiv	ecx
	lea	esi,[eax+4000h]
	pop	eax
	imul	eax,(FAKE_Y-4000h)
	cdq
	idiv	ecx
	lea	edx,[eax+4000h]
	mov	ecx,esi
    .send:
	mov	eax,edi
	mov	byte [fake.report+16],al
	mov	word [fake.report+17],cx
	mov	word [fake.report+19],dx
	mov	ebx,mouse.channel
	mov	esi,fake.report
	mov	ecx,23
	call	fake.put
    .done:
	popad
	ret
    .time:
	call	clock.read
	add	eax,7*3600+120		; a host in UTC-7, two minutes ahead
	mov	ecx,SECOND
	mul	ecx
	add	eax,YEAR_1980 and 0FFFFFFFFh
	adc	edx,YEAR_1980 shr 32
	mov	[fake.message_data],eax
	mov	[fake.message_data+4],edx
	mov	byte [fake.message_data+16],1
	mov	word [fake.message+14],4
	mov	ebx,time.channel
	mov	word [fake.message+12],SERVICE_TIME
	mov	ecx,28+22
	jmp	.message
    .heartbeat:
	mov	[fake.message_data+8],0
	mov	ebx,heartbeat.channel
	mov	word [fake.message+12],SERVICE_HEARTBEAT
	mov	ecx,28+40
	jmp	.message
    .shutdown:
	mov	[fake.message_data+8],(FAKE-2)*2
	mov	ebx,shutdown.channel
	mov	word [fake.message+12],SERVICE_SHUTDOWN
	mov	ecx,28+12+2048		; a long one
    .message:
	cmp	ebx,time.channel
	je	@f
	mov	eax,[ebx+CHANNEL.chosen]
	mov	dword [fake.message+14],eax
    @@:	lea	eax,[ecx-8]
	mov	[fake.message+4],eax
	sub	eax,20
	mov	word [fake.message+18],ax
	mov	esi,fake.message
	call	fake.put
	jmp	.done

	gap
if ~ defined DOS_GUEST
fake.video:				; the host's side of the screen
	pushad
	mov	ebx,video.channel
    .next:
	call	channel.rings
	call	ring.get
	jc	.done
	mov	eax,[VIDEO.type]
	cmp	eax,VIDEO_CHANGED
	je	.changed
	cmp	eax,VIDEO_POINTER
	je	.pointer
	cmp	eax,VIDEO_SHAPE
	je	.shape
	push	eax
	say	'[screen message '
	call	log.dec
	sayline ']'
	pop	eax
	mov	ecx,8
	cmp	eax,VIDEO_HELLO
	jne	@f
	mov	word [VIDEO.accepted],101h
	mov	ecx,6
    @@:	cmp	eax,VIDEO_SIZES
	jne	@f
	mov	ecx,128+3+4*4
	mov	[VIDEO.count],4
	mov	dword [VIDEO.sizes],1024+768 shl 16
	mov	dword [VIDEO.sizes+4],1280+720 shl 16
	mov	dword [VIDEO.sizes+8],1920+1080 shl 16
	mov	dword [VIDEO.sizes+12],3840+2160 shl 16	; does not fit
    @@:	cmp	eax,VIDEO_SCREEN
	jne	@f
	call	fake.screen
    @@:	lea	edx,[eax+1]
	mov	[VIDEO.type],edx
	lea	edx,[ecx+8]
	mov	[VIDEO.size],edx
	mov	[ring.contents+4],edx
	add	ecx,16
	mov	esi,ring.contents
	call	fake.put
	cmp	[VIDEO.type],VIDEO_HELLO+1
	jne	.next
	mov	[VIDEO.type],VIDEO_FEATURES	; the real host sends this right behind the answer
	mov	dword [VIDEO.contents],1010101h
	mov	ecx,16+4+128
	mov	[VIDEO.size],8+4+128
	mov	[ring.contents+4],8+4+128
	mov	esi,ring.contents
	call	fake.put
	jmp	.next
    .pointer:
	say	'[pointer '
	mov	al,byte [VIDEO.contents]
	call	log.hex8
	mov	al,' '
	call	log.char
	mov	eax,dword [VIDEO.contents+2]
	call	log.dec
	mov	al,' '
	call	log.char
	mov	eax,dword [VIDEO.contents+6]
	call	log.dec
	sayline	']'
	jmp	.next
    .shape:
	say	'[shape'
	mov	esi,VIDEO.contents+2
	mov	ecx,4+64
    @@:	mov	al,' '
	call	log.char
	lodsd
	call	log.hex32
	loop	@b
	sayline	']'
	jmp	.next
    .changed:
	movzx	ecx,byte [VIDEO.contents+1]
	mov	esi,VIDEO.contents+2
	add	[fake.bands],ecx
    .band:
	push	ecx esi
	mov	eax,[esi+4]
	mov	ecx,[esi+12]
	sub	ecx,eax
	add	[fake.rows],ecx
	imul	eax,[video.pitch]
	imul	ecx,[video.pitch]
	shr	ecx,2
	mov	esi,[fake.linear]
	add	esi,eax
	mov	edi,esi
	add	edi,[fake.copy]
	rep	movsd
	pop	esi ecx
	add	esi,16
	loop	.band
	inc	[fake.changes]
	test	[fake.changes],63
	jnz	.next
	say	'64 changes, bands '
	mov	eax,[fake.bands]
	call	log.dec
	say	', lines '
	mov	eax,[fake.rows]
	call	log.dec
	sayline
	mov	[fake.bands],0
	mov	[fake.rows],0
	jmp	.next
    .done:
	popad
	ret

	gap
fake.screen:				; set or leave the mode, through the ports of QEMU's (Bochs') card
	pushad
	mov	esi,VIDEO.contents
	xor	ebx,ebx
	cmp	byte [esi+9],0
	je	.set
	mov	eax,[video.memory]
	mov	ecx,1000000h
	push	esi
	call	power.map
	mov	[fake.linear],esi
	pop	esi
	mov	eax,[esi+19]
	imul	eax,[esi+23]
	mov	[fake.copy],eax
	iterate <index,value>, 4,<xor eax,eax>, 1,<mov eax,[esi+15]>, 2,<mov eax,[esi+19]>, 3,<movzx eax,byte [esi+14]>, 4,<mov eax,0C1h>, 6,<mov eax,[esi+15]>, 9,<mov eax,[esi+19]>
		mov	ebx,index
		value
		call	.port
	end iterate
	popad
	ret
    .set:
	mov	ebx,4
	xor	eax,eax
	call	.port
	popad
	ret
    .port:
	push	eax
	mov	eax,ebx
	mov	dx,1CEh
	out	dx,ax
	pop	eax
	inc	edx
	out	dx,ax
	ret

end if
FAKE_X = 42*8000h/1600
FAKE_Y = 52*8000h/1200

align 4
fake.step	dd 0
fake.linear	dd 0
fake.copy	dd 0
fake.changes	dd 0
fake.bands	dd 0
fake.rows	dd 0
fake.hello_reply dd 1, 16, MOUSE_HELLO_REPLY, 8, MOUSE_VERSION, 1
fake.about	dd 1, 58, MOUSE_ABOUT, 50, 8 dup 0
		db 9, 21h, 1,1, 0, 1, 22h, 9,0, 9 dup 0AAh
align 4
fake.report	dd 1, 15, MOUSE_REPORT, 7
		db 8 dup 0
fake.negotiate	dd 0, 56
		dw 3,0, SERVICE_NEGOTIATE, 3,0, 36
		dd 0
		db 1, 3, 0, 0
		dw 2, 5				; two framework versions, five message versions
		dd 0
		dw 1,0, 3,0,  1,0, 3,0, 3,1, 3,2, 4,0
fake.negotiate_size = $ - fake.negotiate
align 4
fake.message	dd 0, 0
		dw 3,0, 0, 3,0, 0
		dd 0
		db 2, 3, 0, 0
fake.message_data dd (12+2048)/4 dup 0
