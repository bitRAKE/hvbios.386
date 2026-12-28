; Shutdown, time sync and heartbeat: the small services of the host.
;
; They share one form of message. The host asks, the guest changes a few fields and sends the same message back.

SERVICE_NEGOTIATE = 0
SERVICE_HEARTBEAT = 1
SERVICE_SHUTDOWN = 3
SERVICE_TIME	= 4

SERVICE_OK	= 0
SERVICE_FAILED	= 80004005h

virtual at ring.contents
  SERVICE:
		dd ?
	.pipe_size dd ?
	.framework dw ?,?		; major, minor
	.message dw ?
	.version dw ?,?
	.size	dw ?			; of what follows the header
	.status	dd ?
	.number	db ?
	.flags	db ?			; 1 transaction, 2 request, 4 answer
		dw ?
	.data:
	virtual at .data		; SERVICE_NEGOTIATE: how many versions the host knows, and which
		.frameworks dw ?
		.messages dw ?
			 dd ?
		.versions dd ?,?
	end virtual
	virtual at .data		; SERVICE_HEARTBEAT
		.sequence dd ?,?
	end virtual
	virtual at .data		; SERVICE_SHUTDOWN
		.reason	 dd ?
		.timeout dd ?
		.how	 dd ?		; bit 0 force; 0 turn off, 2 restart, 4 hibernate
	end virtual
	virtual at .data		; SERVICE_TIME, version 3
		.host_time dd ?,?	; 100 ns since 1601, UTC
		.guest_time dd ?,?
		.round_trip dd ?,?
		.time_flags db ?	; 1 set the clock, 2 just so you know
	end virtual
end virtual

	gap
services.start:
	pushad
	call	power.find
	mov	esi,services.list
    .next:
	lodsd
	test	eax,eax
	jz	.done
	mov	ebx,eax
	cmp	[ebx+CHANNEL.number],0
	je	.next
	push	esi
	mov	esi,[ebx+CHANNEL.name]
	call	log.zstring
	pop	esi
	say	': '
	call	channel.open
	jc	.failed
	sayline 'ready'
	jmp	.next
    .failed:
	sayline 'the channel could not be opened'
	jmp	.next
    .done:
	popad
	ret

services.handle:			; EBX -> channel, message in ring.contents
	cmp	[ring.length],SERVICE.data-SERVICE
	jb	.ignore
	cmp	[ring.length],ring.CONTENTS
	ja	.ignore
if defined SERIAL
	say	'IC bytes '
	mov	eax,[ring.length]
	call	log.dec
	say	' pipe '
	mov	eax,[SERVICE.pipe_size]
	call	log.dec
	say	' body '
	movzx	eax,[SERVICE.size]
	call	log.dec
	say	' version '
	mov	eax,dword [SERVICE.version]
	call	log.hex32
	sayline
end if
	mov	edx,[ring.length]
	sub	edx,8
	cmp	[SERVICE.pipe_size],edx
	ja	.ignore
	movzx	edx,[SERVICE.size]
	lea	eax,[edx+20]
	cmp	eax,[SERVICE.pipe_size]
	ja	.ignore
	test	[SERVICE.flags],2
	jz	.ignore
	mov	[SERVICE.status],SERVICE_OK
	mov	ax,[SERVICE.message]
	cmp	ax,SERVICE_NEGOTIATE
	je	.negotiate
	cmp	ax,word [ebx+CHANNEL.message]
	jne	.unknown
	mov	eax,[ebx+CHANNEL.chosen]
	test	eax,eax
	jz	.unknown
	cmp	eax,dword [SERVICE.version]
	jne	.unknown
	cmp	edx,8
	jb	.ignore
	cmp	ebx,heartbeat.channel
	je	.valid
	cmp	edx,12
	jb	.ignore
	cmp	ebx,shutdown.channel
	je	.valid
	cmp	edx,22			; v4 reference time, flags and padding
	jb	.ignore
	cmp	eax,4
	je	.valid
	cmp	edx,25
	jb	.ignore
    .valid:
	push	ebx
	call	[ebx+CHANNEL.service]
	pop	ebx
	jmp	.answer
    .unknown:
	mov	[SERVICE.status],SERVICE_FAILED
	jmp	.answer
    .negotiate:
	cmp	edx,8
	jb	.ignore
	movzx	eax,[SERVICE.frameworks]
	movzx	ecx,[SERVICE.messages]
	add	eax,ecx
	lea	eax,[8+eax*4]
	cmp	eax,edx
	ja	.ignore
	call	services.negotiate
    .answer:
	mov	[SERVICE.flags],1+4
	mov	esi,ring.contents
	mov	ecx,[ring.length]
	xor	edx,edx
	mov	eax,[ring.packet+8]	; same number as the question
	mov	[ring.number],eax
	mov	eax,[ring.packet+12]
	mov	[ring.number+4],eax
	call	channel.send
	jnc	.sent
	; Retain the reply and ID, never invoke the handler twice on ring backpressure.
	mov	edi,[ebx+CHANNEL.retry]
	mov	[edi],ecx
	mov	dword [edi+4],32
	mov	eax,[ring.number]
	mov	[edi+8],eax
	mov	eax,[ring.number+4]
	mov	[edi+12],eax
	add	edi,16
	rep	movsb
    .sent:
	mov	[ring.number],0
	mov	[ring.number+4],0
    .ignore:
	ret

services.retry:
	mov	edi,[ebx+CHANNEL.retry]
	test	edi,edi
	jz	.ok
	mov	ecx,[edi]
	test	ecx,ecx
	jz	.ok
	mov	eax,[edi+8]
	mov	[ring.number],eax
	mov	eax,[edi+12]
	mov	[ring.number+4],eax
	push	esi
	lea	esi,[edi+16]
	xor	edx,edx
	call	channel.send
	pop	esi
	mov	[ring.number],0
	mov	[ring.number+4],0
	jnc	.clear
	dec	dword [edi+4]
	jz	.exhausted
	stc
	ret
    .exhausted:
	sayline 'Service reply timed out'
    .clear:
	mov	dword [edi],0
    .ok:
	clc
	ret

	gap
services.negotiate:			; take the newest versions that both sides know
	movzx	ecx,[SERVICE.frameworks]
	mov	edx,30000h
	mov	esi,SERVICE.versions
	call	.best
	push	eax
	movzx	ecx,[SERVICE.messages]
	mov	edx,[ebx+CHANNEL.version]
	call	.best
	pop	edx
	test	eax,eax
	jz	.unsupported
	test	edx,edx
	jz	.unsupported
	mov	[SERVICE.frameworks],1
	mov	[SERVICE.messages],1
	jmp	.selected
    .unsupported:
	xor	eax,eax
	xor	edx,edx
	mov	[SERVICE.frameworks],0
	mov	[SERVICE.messages],0
	mov	[SERVICE.status],SERVICE_FAILED
    .selected:
	mov	[ebx+CHANNEL.chosen],eax
	mov	[SERVICE.versions],edx
	mov	[SERVICE.versions+4],eax
	mov	[SERVICE.pipe_size],36
	mov	[SERVICE.size],16
	mov	[ring.length],SERVICE.versions+8-SERVICE
	ret
    .best:				; ESI -> list, ECX = count, EDX = newest wanted. Returns EAX as the host writes it
	push	ebx
	xor	ebx,ebx
	jecxz	.end
    .each:
	lodsd
	rol	eax,16			; major shl 16 + minor
	cmp	eax,edx
	ja	@f
	cmp	eax,10000h
	je	.known
	cmp	eax,30000h
	je	.known
	cmp	eax,edx			; 3.1 shutdown or 4.0 time sync
	jne	@f
    .known:
	cmp	eax,ebx
	jb	@f
	mov	ebx,eax
    @@:	loop	.each
    .end:
	mov	eax,ebx
	rol	eax,16
	pop	ebx
	ret

; ---- heartbeat ----------------------------------------------------------------------------------
	gap

heartbeat.handle:
	add	[SERVICE.sequence],1
	adc	[SERVICE.sequence+4],0
	ret

; ---- shutdown -----------------------------------------------------------------------------------
	gap

shutdown.handle:
if defined DOS_GUEST
	jmp	dos.shutdown
end if
if ~ defined DOS_GUEST
	cmp	[windows.task],0	; nobody to ask
	je	.failed
	mov	eax,[SERVICE.how]
	shr	eax,1
	cmp	eax,1			; 0 turn off, 1 restart
	ja	.failed
	add	eax,WINDOWS_SHUTDOWN
	jmp	windows.ask
end if
    .failed:
	mov	[SERVICE.status],SERVICE_FAILED
	ret

; ---- time ---------------------------------------------------------------------------------------
; The host tells UTC; DOS and Windows 3.1x live in local time and know no time zones. But the clock chip of the VM starts
; with the local time of the host, so the difference between the two, to a quarter of an hour, is the time zone.
; Times are in 100 ns since 1601, as the host counts, or in seconds since 1980, as DOS begins.
	gap

SECOND		= 10000000		; in 100 ns
YEAR_1980	= 138426*86400*SECOND	; 100 ns between 1601 and 1980
ZONE_STEP	= 15*60
ZONE_LIMIT	= 15*60*60

time.handle:
	cmp	[ebx+CHANNEL.chosen],4
	je	.v4
	mov	al,[SERVICE.time_flags]
	jmp	.flags
    .v4:
	mov	al,byte [SERVICE.round_trip] ; v4 flags follow reference time
    .flags:
	test	al,3
	jz	.done
	mov	[time.flags],al
	mov	eax,[SERVICE.host_time]
	mov	edx,[SERVICE.host_time+4]
	sub	eax,YEAR_1980 and 0FFFFFFFFh
	sbb	edx,YEAR_1980 shr 32
	mov	esi,eax
	mov	edi,edx
	cmp	edx,SECOND		; after 2116, or nonsense
	jae	.done
	test	[time.flags],1		; sync after restore may cross a time-zone change
	jnz	.measure
	cmp	[time.zone_known],1
	je	.zone
    .measure:
	mov	ecx,SECOND
	div	ecx
	mov	ebx,eax			; EBX = UTC
	call	clock.read
	sub	eax,ebx
	add	eax,ZONE_STEP/2 + 1000*ZONE_STEP
	xor	edx,edx
	mov	ecx,ZONE_STEP
	div	ecx
	mul	ecx
	sub	eax,1000*ZONE_STEP
	lea	edx,[eax+ZONE_LIMIT]
	cmp	edx,2*ZONE_LIMIT
	ja	.odd
	mov	[time.zone],eax
	mov	[time.zone_known],1
	call	time.say_zone
    .zone:
	mov	eax,[time.zone]
	mov	ecx,SECOND
	imul	ecx
	add	esi,eax
	adc	edi,edx
	cmp	edi,SECOND
	jae	.done
	cmp	dword [SERVICE.version],4
	jne	.legacy
	mov	eax,[SERVICE.guest_time] ; v4 reference at sampling, in 100 ns units
	mov	edx,[SERVICE.guest_time+4]
	jmp	.base
    .legacy:
	call	time.counter
    .base:
	sub	esi,eax
	sbb	edi,edx
	mov	[time.base],esi		; local time = this + the counter of the hypervisor
	mov	[time.base+4],edi
	test	[time.flags],1
	jnz	.set
	call	time.now
	jc	.done
	mov	ecx,eax
	sub	eax,[time.asked]	; samples come every few seconds: once a minute is enough
	cmp	eax,60
	jb	.done
    .set:
	call	time.now
	jc	.done
	mov	[time.asked],eax
if defined DOS_GUEST
	mov	[dos.set_clock],1
	ret
else
	mov	eax,WINDOWS_TIME
	jmp	windows.ask
end if
    .odd:
	sayline 'Time sync: the clock of this computer is too far off to tell the time zone'
    .done:
	ret

time.say_zone:
	say	'Time zone: UTC'
	mov	eax,[time.zone]
	test	eax,eax
	jns	.east
	neg	eax
	say	'-'
	jmp	.hours
    .east:
	say	'+'
    .hours:
	xor	edx,edx
	mov	ecx,3600
	div	ecx
	call	log.dec
	say	':'
	mov	eax,edx
	xor	edx,edx
	mov	ecx,60
	div	ecx
	aam				; 0, 15, 30 or 45: two digits
	add	ax,'00'
	xchg	al,ah
	call	log.char
	mov	al,ah
	call	log.char
	sayline
	ret

time.counter:				; returns EDX:EAX = 100 ns since the VM was started
if defined FAKE
	xor	eax,eax
	xor	edx,edx
else
	push	ecx
	mov	ecx,MSR_TIME
	rdmsr
	pop	ecx
end if
	ret

time.now:				; returns EAX = local time
	push	ecx edx
	call	time.counter
	add	eax,[time.base]
	adc	edx,[time.base+4]
	mov	ecx,SECOND
	cmp	edx,ecx
	jae	.invalid
	div	ecx
	clc
	pop	edx ecx
	ret
    .invalid:
	stc
	pop	edx ecx
	ret

	gap
time.report:				; for HVWIN.DRV. AX = 1: CX = year, DH = month, DL = day, BH = hour, BL = minute, SI = second
	xor	eax,eax
	cmp	[time.zone_known],1
	jne	.none
	pushad
	call	time.now
	jc	.invalid
	mov	ecx,60
	xor	edx,edx
	div	ecx
	mov	word [Client.esi],dx
	xor	edx,edx
	div	ecx
	mov	byte [Client.ebx],dl
	xor	edx,edx
	mov	ecx,24
	div	ecx
	mov	byte [Client.ebx+1],dl	; EAX = days since 1980
	mov	ebx,1980
    .year:
	mov	ecx,365
	cmp	ebx,2100		; only non-leap century in 1980..2116
	je	@f
	test	bl,3
	jnz	@f
	inc	ecx
    @@:	cmp	eax,ecx
	jb	.month
	sub	eax,ecx
	inc	ebx
	jmp	.year
    .month:
	mov	word [Client.ecx],bx
	xor	esi,esi
    @@:	call	clock.month
	cmp	eax,ecx
	jb	@f
	sub	eax,ecx
	inc	esi
	jmp	@b
    @@:	inc	eax
	mov	byte [Client.edx],al
	lea	eax,[esi+1]
	mov	byte [Client.edx+1],al
	popad
	inc	eax
	jmp	.none
    .invalid:
	popad
    .none:
	mov	word [Client.eax],ax
	ret

clock.month:				; ESI = month from 0, EBX = year. Returns ECX = days in it
	movzx	ecx,byte [clock.months+esi]
	cmp	esi,1
	jne	@f
	cmp	ebx,2100
	je	@f
	test	bl,3
	jnz	@f
	inc	ecx
    @@:	ret

	gap
clock.read:				; the clock chip. Returns EAX = seconds since 1980
	push	ebx ecx edx esi edi
	pushfd
	cli
	mov	ecx,100000
    @@:	mov	al,0Ah			; not while it is counting
	call	clock.register
	test	al,80h
	loopnz	@b
	mov	al,0Bh
	call	clock.register
	mov	bh,al			; bit 1: 24 hours, bit 2: binary
	mov	al,4
	call	clock.register
	mov	bl,al			; bit 7: afternoon, if it counts 12 hours
	and	al,7Fh
	call	clock.number
	test	bh,2
	jnz	.hours
	cmp	eax,12
	jne	@f
	xor	eax,eax
    @@:	test	bl,80h
	jz	.hours
	add	eax,12
    .hours:
	imul	edi,eax,3600
	mov	al,2
	call	clock.register
	call	clock.number
	imul	eax,60
	add	edi,eax
	mov	al,0
	call	clock.register
	call	clock.number
	add	edi,eax
	mov	al,8
	call	clock.register
	call	clock.number
	lea	esi,[eax-1]
	mov	al,7
	call	clock.register
	call	clock.number
	lea	edx,[eax-1]		; EDX = days
	push	edx
	mov	al,9
	call	clock.register
	call	clock.number
	pop	edx
	popfd
	cmp	eax,80
	jae	@f
	add	eax,100
    @@:	lea	ebx,[eax+1900]		; EBX = year
	cmp	esi,12
	jb	@f
	xor	esi,esi
    @@:	dec	esi
	js	.months
	call	clock.month
	add	edx,ecx
	jmp	@b
    .months:
	lea	eax,[ebx-1980]
	imul	ecx,eax,365
	add	edx,ecx
	add	eax,3			; leap years before this one
	shr	eax,2
	add	eax,edx
	imul	eax,86400
	add	eax,edi
	pop	edi esi edx ecx ebx
	ret

clock.register:				; AL = number. Returns AL
if defined DOS_GUEST
	or	al,80h			; keep NMIs masked until the real-mode IDT is usable
end if
	out	70h,al
	jmp	@f
    @@:	in	al,71h
	ret

clock.number:				; AL as the chip has it, BH = its register 0Bh. Returns EAX
	movzx	eax,al
	test	bh,4
	jnz	@f
	mov	ah,al
	shr	ah,4
	and	al,0Fh
	aad
	movzx	eax,al
    @@:	ret

; ---- data ---------------------------------------------------------------------------------------
	gap

align 4
services.list	dd shutdown.channel, time.channel, heartbeat.channel, 0

shutdown.channel:
	guid	0E0B6031h,5213h,4934h,818Bh,38D90CED39DBh
	dd	0, 0, HV_SHUTDOWN, 2000h, services.handle, 0, SERVICE_SHUTDOWN, 30001h, shutdown.handle, shutdown.name
	dd	0, 0, shutdown.retry, 0
time.channel:
	guid	9527E630h,0D0AEh,497Bh,0ADCEh,0E80AB0175CAFh
	dd	0, 0, HV_TIME, 2000h, services.handle, 0, SERVICE_TIME, 40000h, time.handle, time.name
	dd	0, 0, time.retry, 0
heartbeat.channel:
	guid	57164F39h,9115h,4E78h,0AB55h,382F3BD5422Dh
	dd	0, 0, HV_HEARTBEAT, 2000h, services.handle, 0, SERVICE_HEARTBEAT, 30000h, heartbeat.handle, heartbeat.name
	dd	0, 0, heartbeat.retry, 0

shutdown.retry	db 16+ring.CONTENTS dup 0
time.retry	db 16+ring.CONTENTS dup 0
heartbeat.retry	db 16+ring.CONTENTS dup 0
	gap
shutdown.name	db 'Shutdown',0
time.name	db 'Time sync',0
heartbeat.name	db 'Heartbeat',0
clock.months	db 31,28,31,30,31,30,31,31,30,31,30,31
align 4
time.zone	dd 0
time.base	dd 0,0
time.asked	dd 0
time.zone_known	db 0
time.flags	db 0
