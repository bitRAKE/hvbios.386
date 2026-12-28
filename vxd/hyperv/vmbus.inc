; The hypervisor and VMBus: connect, find out what the host offers, and leave no trace when Windows ends.
;
; Protocol: Hypervisor Top Level Functional Specification (Microsoft), and the message layouts in FreeBSD's
; sys/dev/hyperv (BSD licence, Microsoft Corp. and others). No code was taken from either.
;
; Messages from the host arrive in a page of 16 slots, one per synthetic interrupt source. This driver polls its
; slot instead of taking an interrupt, because Windows 3.1x knows nothing about the local APIC.

MSR_GUEST_OS_ID	= 40000000h
MSR_HYPERCALL	= 40000001h
MSR_TIME	= 40000020h		; 100 ns units
MSR_SCONTROL	= 40000080h
MSR_SIEFP	= 40000082h
MSR_SIMP	= 40000083h
MSR_EOM		= 40000084h
MSR_SINT2	= 40000092h

; Who we are: vendor 1 (Microsoft), OS 2 (Windows 3.x), version 3.10, build 103
GUEST_OS_ID	= 0001_02_03_0A_00_0067h

SINT_MASKED	= 1 shl 16
SINT_POLLING	= 1 shl 18
VMBUS_VECTOR	= 0F0h			; never raised while polling, but it has to be a valid one

HvPostMessage	= 5Ch

MSG_OFFER	= 1
MSG_REQUEST_OFFERS = 3
MSG_OFFERS_DONE	= 4
MSG_CONNECT	= 14
MSG_CONNECTED	= 15
MSG_UNLOAD	= 16
MSG_UNLOADED	= 17

; One physically contiguous block
HV_CALL		= 0			; hypercall code, supplied by the hypervisor
HV_INPUT	= 1000h			; hypercall input
HV_MESSAGES	= 2000h			; messages from the host
HV_EVENTS	= 3000h			; event flags from the host
HV_INTERRUPT	= 4000h			; VMBus "interrupt page"
HV_MONITOR1	= 5000h
HV_MONITOR2	= 6000h
HV_LOG		= 7000h
HV_MOUSE	= 9000h			; two rings each: this one 4 pages, the next three 2
HV_SHUTDOWN	= 11000h
HV_TIME		= 15000h
HV_HEARTBEAT	= 19000h
HV_VIDEO	= 1D000h		; 5 pages each
HV_PAGES	= 27h
LOG_SIZE	= 2000h

virtual at 0				; HvPostMessage input
  POST:
	.connection dd ?,?
	.type	dd ?
	.size	dd ?
	.data:
end virtual

virtual at 0				; message slot
  SLOT:
	.type	dd ?
	.size	db ?
	.flags	db ?
	.rsvd	dw ?
	.sender	dq ?
	.data	dd ?,?			; VMBus message: type, padding, contents
end virtual

virtual at SLOT.data			; an offer, as it lies in the slot
  OFFER:
	.header	 dd ?,?
	.class	 db 16 dup ?
	.instance db 16 dup ?
	.rsvd	 db 16 dup ?
	.flags	 dw ?
	.mmio	 dw ?			; MB
	.user	 db 120 dup ?
	.sub	 dw ?,?
	.channel dd ?
	.monitor db ?
	.flags1	 db ?
	.flags2	 dw ?
	.connection dd ?
end virtual

macro setmsr? number*, low*, high:0
	mov	ecx,number
	mov	eax,low
	mov	edx,high
	wrmsr
end macro

; ---- memory, at Device_Init (contiguous pages can only be had this early) -----------------------
	gap

macro vmbus.init
	VMMcall _PageAllocate, HV_PAGES, PG_SYS, 0, 0, 0, 0FFFFFh, vmbus.phys, PageUseAlign+PageContig+PageFixed+PageZeroInit
	test	eax,eax
	jz	@f
	mov	[vmbus.pages],edx
	lea	eax,[edx+HV_LOG]
	mov	[log.buffer],eax
    @@:
end macro

; ---- start, at Init_Complete --------------------------------------------------------------------
	gap

if ~ defined FAKE
	macro vmbus.start
		call	vmbus.begin_all
	end macro
end if

vmbus.begin_all:
	cmp	[vmbus.pages],0
	jne	.memory
	sayline 'No memory for the hypervisor pages'
	ret
    .memory:
	pushfd				; is there a CPUID instruction?
	pop	eax
	mov	ecx,eax
	xor	eax,200000h
	push	eax
	popfd
	pushfd
	pop	eax
	push	ecx
	popfd
	xor	eax,ecx
	test	eax,200000h
	jz	.no_hypervisor
	mov	eax,1
	cpuid
	test	ecx,ecx
	js	.hypervisor
    .no_hypervisor:
	sayline 'No hypervisor'
	ret
    .hypervisor:
	mov	eax,40000000h
	cpuid
	mov	[vmbus.vendor],ebx
	mov	[vmbus.vendor+4],ecx
	mov	[vmbus.vendor+8],edx
	say	'Hypervisor: '
	mov	esi,vmbus.vendor
	call	log.zstring
	cmp	ebx,'Micr'
	jne	.not_ours
	cmp	ecx,'osof'
	jne	.not_ours
	cmp	edx,'t Hv'
	jne	.not_ours
	cmp	eax,40000003h
	jae	.features
    .not_ours:
	sayline ', not Hyper-V: nothing more to do'
	ret

    .features:
	mov	eax,40000002h
	cpuid
	push	eax
	say	', version '
	mov	eax,ebx
	shr	eax,16
	call	log.dec
	say	'.'
	movzx	eax,bx
	call	log.dec
	say	'.'
	pop	eax
	call	log.dec
	sayline
	mov	eax,40000003h
	cpuid
	say	'Features '
	call	log.hex32
	say	' '
	xchg	eax,ebx
	call	log.hex32
	xchg	eax,ebx
	say	' '
	xchg	eax,edx
	call	log.hex32
	xchg	eax,edx
	sayline
	and	eax,100110b		; hypercalls, synthetic interrupts, time
	cmp	eax,100110b
	jne	.lacking
	and	ebx,110000b		; PostMessages and SignalEvents
	cmp	ebx,110000b
	jne	.lacking
	test	edx,1 shl 17		; can poll without interrupts
	jnz	.usable
    .lacking:
	sayline 'A feature that VMBus needs is missing'
	ret

    .usable:
	mov	esi,vmbus.saved		; what did the BIOS leave?
    .state:
	mov	ecx,[esi]
	rdmsr
	mov	[esi+4],eax
	mov	[esi+8],edx
	add	esi,12
	cmp	esi,vmbus.saved_end
	jb	.state
	mov	[vmbus.active],1

	mov	eax,[vmbus.saved_guest+4]
	or	eax,[vmbus.saved_guest+8]
	jnz	.identified
	setmsr	MSR_GUEST_OS_ID, GUEST_OS_ID and 0FFFFFFFFh, GUEST_OS_ID shr 32
    .identified:
	mov	eax,[vmbus.saved_hypercall+4]
	test	al,1
	jz	.enable_calls
	and	eax,0FFFFF000h		; the BIOS has a hypercall page: share it
	VMMcall _MapPhysToLinear, eax, 1000h, 0
	cmp	eax,-1
	jne	.calls
	sayline 'Cannot map the hypercall page of the BIOS'
	jmp	.restore
    .enable_calls:
	mov	eax,[vmbus.phys]
	or	al,1
	setmsr	MSR_HYPERCALL, eax
	rdmsr
	test	al,1
	jnz	.enabled
	sayline 'Hypercall page refused'
	jmp	.restore
    .enabled:
	mov	eax,[vmbus.pages]
    .calls:
	mov	[vmbus.hypercall],eax

	mov	eax,[vmbus.phys]
	add	eax,HV_MESSAGES+1
	setmsr	MSR_SIMP, eax
	mov	eax,[vmbus.phys]
	add	eax,HV_EVENTS+1
	setmsr	MSR_SIEFP, eax
	setmsr	MSR_SINT2, SINT_POLLING+VMBUS_VECTOR
	setmsr	MSR_SCONTROL, 1

	call	vmbus.negotiate
	jnc	.connected
	sayline 'VMBus: the host accepts no version that this driver knows'
	jmp	.restore
    .connected:
	mov	[vmbus.online],1
	say	'VMBus '
	call	vmbus.say_version
	sayline
	mov	eax,MSG_REQUEST_OFFERS
	call	vmbus.begin
	mov	ecx,8
	call	vmbus.post
	jc	.restore
	mov	eax,MSG_OFFERS_DONE
	call	vmbus.wait
	jnc	.listed
	sayline 'The list of devices did not end'
    .listed:
	mov	eax,[vmbus.offers]
	call	log.dec
	sayline ' channels offered'
	jmp	devices.start
    .restore:

; ---- stop, when Windows ends --------------------------------------------------------------------
; May run with interrupts off, and more than once: it uses no services of Windows.
	gap

vmbus.stop:
if defined FAKE
	call	video.hide
	mov	[video.ready],0
	mov	[vmbus.online],0
	ret
end if
	cmp	[vmbus.active],0
	je	.stopped
	mov	[vmbus.active],0
	mov	[poll.stopping],1
	mov	[mouse.target],0
	mov	[mouse.ready],0
	mov	[windows.task],0
	call	video.hide
	mov	[video.ready],0
	mov	esi,devices.list
	cld
    .device:
	lodsd
	test	eax,eax
	jz	.closed
	mov	ebx,eax
	call	channel.close
	jmp	.device
    .closed:
	cmp	[vmbus.online],0
	je	@f
	mov	[vmbus.online],0
	call	vmbus.unload
	jnc	@f
	mov	[vmbus.uncertain],1
    @@:	mov	esi,vmbus.saved_end
    @@:	sub	esi,12
	mov	ecx,[esi]
	mov	eax,[esi+4]
	mov	edx,[esi+8]
	wrmsr
	cmp	esi,vmbus.saved
	ja	@b
	cmp	[vmbus.uncertain],0
	jne	.unconfirmed
	sayline 'Disconnected.'
	ret
    .unconfirmed:
	sayline 'VMBus unload unconfirmed.'
    .stopped:
	ret

; ---- versions -----------------------------------------------------------------------------------
	gap

vmbus.negotiate:			; connects with the first version that the host accepts. Carry set if there is none
	mov	esi,vmbus.versions
    @@:	lodsd
	test	eax,eax
	jz	@f
	call	vmbus.connect
	jc	@b
	clc
	ret
    @@:	stc
	ret

vmbus.say_version:			; EAX = major shl 16 + minor
	push	eax
	shr	eax,16
	call	log.dec
	say	'.'
	movzx	eax,word [esp]
	call	log.dec
	pop	eax
	ret

; ---- connection ---------------------------------------------------------------------------------
	gap

vmbus.connect:				; EAX = version. Carry set if refused
	pushad
	mov	edx,eax
	mov	[vmbus.connection],1
	mov	eax,MSG_CONNECT
	call	vmbus.begin
	mov	[edi+8],edx
	mov	ecx,[vmbus.phys]
	lea	eax,[ecx+HV_INTERRUPT]
	cmp	edx,50000h
	jb	.old
	mov	[vmbus.connection],4	; from 5.0 on the host is told which interrupt source to use instead
	mov	eax,2
    .old:
	mov	[edi+16],eax
	lea	eax,[ecx+HV_MONITOR1]
	mov	[edi+24],eax
	lea	eax,[ecx+HV_MONITOR2]
	mov	[edi+32],eax
	mov	ecx,40
	call	vmbus.post
	jc	.failed
	mov	eax,MSG_CONNECTED
	call	vmbus.wait
	jc	.failed
	cmp	byte [vmbus.reply+8],0
	je	.failed
	cmp	edx,50000h
	jb	.connected
	mov	eax,[vmbus.reply+12]	; and it says where later messages go
	mov	[vmbus.connection],eax
    .connected:
	popad
	clc
	ret
    .failed:
	popad
	stc
	ret

vmbus.unload:				; carry set if the host did not confirm
	pushad
	mov	eax,MSG_UNLOAD
	call	vmbus.begin
	mov	ecx,8
	call	vmbus.post
	jc	.failed
	mov	eax,MSG_UNLOADED
	call	vmbus.wait
	jnc	.done
	sayline 'The host did not confirm the disconnection'
    .failed:
	stc
    .done:
	popad
	ret

; ---- sending ------------------------------------------------------------------------------------
	gap

vmbus.begin:				; EAX = message type. Returns EDI -> cleared message
	push	eax ecx
	mov	edi,[vmbus.pages]
	add	edi,HV_INPUT
	mov	ecx,256/4
	xor	eax,eax
	cld
	rep	stosd
	sub	edi,256-POST.data
	pop	ecx eax
	mov	[edi],eax
	ret

vmbus.post:				; ECX = size of the message. Carry set if it could not be sent
	pushad
	mov	edi,[vmbus.pages]
	add	edi,HV_INPUT
	mov	eax,[vmbus.connection]
	mov	[edi+POST.connection],eax
	mov	[edi+POST.type],1
	mov	[edi+POST.size],ecx
	mov	ebp,20
    .again:
	push	ebp
	mov	eax,HvPostMessage
	xor	edx,edx			; EDX:EAX = control, EBX:ECX = input, EDI:ESI = output
	xor	ebx,ebx
	mov	ecx,[vmbus.phys]
	add	ecx,HV_INPUT
	xor	edi,edi
	xor	esi,esi
	call	[vmbus.hypercall]
	pop	ebp
	test	ax,ax
	jz	.sent
	mov	ecx,2000		; the host may be short of buffers for a moment: wait 2 ms
	call	vmbus.delay
	dec	ebp
	jnz	.again
	say	' [message not sent, status '
	call	log.hex16
	say	']'
	stc
    .sent:
	popad
	ret

vmbus.delay:				; ECX = microseconds
	pushad
	lea	ebx,[ecx*5]
	add	ebx,ebx
	mov	ecx,MSR_TIME
	rdmsr
	mov	esi,eax
    @@:	pause
	rdmsr
	sub	eax,esi
	cmp	eax,ebx
	jb	@b
	popad
	ret

; ---- receiving ----------------------------------------------------------------------------------
	gap

vmbus.wait:				; one three-second deadline, including unrelated messages
	pushad
	mov	ebp,ebx			; channel for OPEN and GPADL responses
	mov	ebx,eax
	mov	ecx,MSR_TIME
	rdmsr
	mov	edi,eax
	mov	esi,[vmbus.pages]
	add	esi,HV_MESSAGES+2*256
    .poll:
	mov	ecx,MSR_TIME
	rdmsr
	sub	eax,edi
	cmp	eax,30000000
	jae	.timeout
	cmp	[esi+SLOT.type],0
	jne	.arrived
	pause
	jmp	.poll
    .timeout:
	popad
	stc
	ret
    .arrived:
	cmp	[esi+SLOT.type],1
	jne	.release
	movzx	ecx,[esi+SLOT.size]
	cmp	ecx,8
	jb	.release
	mov	eax,[esi+SLOT.data]
	cmp	eax,MSG_RESCIND
	jne	.offer
	cmp	ecx,12
	jb	.release
	call	vmbus.rescind
	jmp	.release
    .offer:
	cmp	eax,MSG_OFFER
	jne	.match
	cmp	ecx,OFFER.connection+4-SLOT.data
	jb	.release
	call	vmbus.offer
	jmp	.release
    .match:
	cmp	eax,ebx
	jne	.release
	cmp	eax,MSG_CONNECTED
	jne	.channel
	cmp	ecx,9
	jb	.release
	cmp	[vmbus.connection],4
	jne	.accept
	cmp	ecx,16
	jb	.release
	jmp	.accept
    .channel:
	cmp	eax,MSG_MEMORY_RETURNED
	je	.returned
	cmp	eax,MSG_OPENED
	je	.created
	cmp	eax,MSG_MEMORY_SHARED
	jne	.accept
    .created:
	cmp	ecx,20
	jb	.release
	mov	edx,[ebp+CHANNEL.number]
	test	edx,edx
	jz	.release
	cmp	[esi+SLOT.data+8],edx
	jne	.release
	cmp	eax,MSG_OPENED
	je	.open_id
	add	edx,0E0000h
    .open_id:
	cmp	[esi+SLOT.data+12],edx
	jne	.release
	jmp	.accept
    .returned:
	cmp	ecx,12
	jb	.release
	mov	edx,[ebp+CHANNEL.number]
	add	edx,0E0000h
	cmp	[esi+SLOT.data+8],edx
	je	.accept
    .release:
	call	vmbus.release
	jmp	.poll
    .accept:
	push	esi
	add	esi,SLOT.data
	mov	edi,vmbus.reply
	cmp	ecx,24
	jbe	@f
	mov	ecx,24
    @@:	cld
	rep	movsb
	pop	esi
	call	vmbus.release
	popad
	clc
	ret

vmbus.release:				; ESI -> message slot
	push	eax ecx edx
	mov	[esi+SLOT.type],0
	lock	add dword [esp],0	; pending may change until the slot is free
	test	[esi+SLOT.flags],1
	jz	@f
	setmsr	MSR_EOM, 0
    @@:	pop	edx ecx eax
	ret

vmbus.idle:				; look for messages nobody waits for. The one that matters: a device has gone
	pushad
	mov	esi,[vmbus.pages]
	add	esi,HV_MESSAGES+2*256
	cmp	[esi+SLOT.type],0
	je	.none
	cmp	[esi+SLOT.type],1
	jne	.release
	cmp	[esi+SLOT.size],12
	jb	.release
	cmp	[esi+SLOT.data],MSG_RESCIND
	jne	.release
	call	vmbus.rescind
    .release:
	call	vmbus.release
    .none:
	popad
	ret

vmbus.rescind:
	pushad
	mov	eax,[esi+SLOT.data+8]
	test	eax,eax
	jz	.none
	mov	edi,devices.list-4
    @@:	add	edi,4
	mov	ebx,[edi]
	test	ebx,ebx
	jz	.none
	cmp	eax,[ebx+CHANNEL.number]
	jne	@b
	mov	[ebx+CHANNEL.open],0
	mov	[ebx+CHANNEL.number],0
	mov	[ebx+CHANNEL.shared],0
	mov	[ebx+CHANNEL.notify],0
	cmp	ebx,video.channel
	jne	@f
	mov	[video.ready],0
	mov	[video.shown],0
	mov	[video.owner],0
	mov	[video.active],0
	mov	[video.retry],0
	mov	[video.cursor_retry],0
    @@:	cmp	ebx,mouse.channel
	jne	@f
	push	eax
	xor	eax,eax
	call	mouse.attach
	pop	eax
	mov	[mouse.ready],0
    @@:	say	'The host took back device '
	call	log.dec
	sayline
    .none:
	popad
	ret

vmbus.offer:				; ESI -> message slot
	pushad
	cld
	mov	edx,devices.list-4
    .device:				; does this driver use it?
	add	edx,4
	mov	ebx,[edx]
	test	ebx,ebx
	jz	.show
	push	esi
	lea	esi,[esi+OFFER.class]
	lea	edi,[ebx+CHANNEL.class]
	mov	ecx,4
	repe	cmpsd
	pop	esi
	jne	.device
	cmp	[ebx+CHANNEL.number],0
	jne	.show
	mov	eax,[esi+OFFER.channel]
	cmp	eax,4000h
	jae	.show
	mov	[ebx+CHANNEL.number],eax
	mov	eax,[esi+OFFER.connection]
	mov	[ebx+CHANNEL.connection],eax
	cmp	ebx,video.channel
	jne	.show
	movzx	eax,[esi+OFFER.mmio]
	mov	[video.megabytes],eax
    .show:
	inc	[vmbus.offers]
	say	'  '
	mov	eax,[esi+OFFER.channel]
	cmp	eax,10
	jae	@f
	say	' '
    @@:	call	log.dec
	say	'  '
	mov	ebx,vmbus.classes
    .search:
	cmp	dword [ebx],0
	je	.unknown
	push	esi
	lea	esi,[esi+OFFER.class]
	mov	edi,ebx
	mov	ecx,4
	repe	cmpsd
	pop	esi
	je	.known
	add	ebx,36
	jmp	.search
    .known:
	push	esi
	lea	esi,[ebx+16]
	call	log.zstring
	pop	esi
	jmp	.details
    .unknown:
	say	'?  '
	lea	edx,[esi+OFFER.class]
	call	vmbus.say_guid
    .details:
	movzx	eax,[esi+OFFER.mmio]
	test	eax,eax
	jz	@f
	call	log.dec
	say	' MB of address space'
    @@:	sayline
	popad
	ret

vmbus.say_guid:				; EDX -> GUID
	push	eax ecx
	mov	eax,[edx]
	call	log.hex32
	say	'-'
	mov	ax,[edx+4]
	call	log.hex16
	say	'-'
	mov	ax,[edx+6]
	call	log.hex16
	say	'-'
	xor	ecx,ecx
    .byte:
	cmp	ecx,2
	jne	@f
	say	'-'
    @@:	mov	al,[edx+8+ecx]
	call	log.hex8
	inc	ecx
	cmp	ecx,8
	jb	.byte
	pop	ecx eax
	ret

; ---- data ---------------------------------------------------------------------------------------
	gap

align 4
vmbus.pages	dd 0			; linear and physical address of the block
vmbus.phys	dd 0
vmbus.hypercall	dd 0
vmbus.connection dd 0			; where messages are posted to
vmbus.active	dd 0			; the registers of the hypervisor are ours
vmbus.online	dd 0			; connected
vmbus.uncertain dd 0
vmbus.offers	dd 0
vmbus.reply	dd 6 dup 0
vmbus.vendor	dd 4 dup 0

; 4.0 first, because it is documented best and not old
vmbus.versions	dd 40000h, 50003h, 50002h, 50001h, 50000h, 40001h, 30000h, 20004h, 10001h, 0000Dh, 0

vmbus.saved:				; number and original value; restored from the last to the first
vmbus.saved_guest     dd MSR_GUEST_OS_ID,0,0
vmbus.saved_hypercall dd MSR_HYPERCALL,0,0
		dd MSR_SIMP,0,0
		dd MSR_SIEFP,0,0
		dd MSR_SINT2,0,0
		dd MSR_SCONTROL,0,0
vmbus.saved_end:

macro guid? a*, b*, c*, d*, e*
	dd	a
	dw	b, c
	db	d shr 8, d and 0FFh
	repeat 6
		db	(e shr (8*(6-%))) and 0FFh
	end repeat
end macro

macro classes list&
	iterate <name,a,b,c,d,e>, list
		guid	a, b, c, d, e
		db	name, 19-lengthof name dup ' ', 0
	end iterate
	dd	0
end macro

vmbus.classes:
	classes \
	  'Shutdown',		0E0B6031h,5213h,4934h,818Bh,38D90CED39DBh, \
	  'Time sync',		9527E630h,0D0AEh,497Bh,0ADCEh,0E80AB0175CAFh, \
	  'Heartbeat',		57164F39h,9115h,4E78h,0AB55h,382F3BD5422Dh, \
	  'Data exchange',	0A9A0F4E7h,5A45h,4D96h,0B827h,8A841E8C03E6h, \
	  'Backup',		35FA2E29h,0EA23h,4236h,96AEh,3A6EBACBA440h, \
	  'File copy',		34D14BE3h,0DEE4h,41C8h,9AE7h,6B174977C192h, \
	  'Mouse',		0CFA8B69Eh,5B4Ah,4CC0h,0B98Bh,8BA1A1F3F95Ah, \
	  'Keyboard',		0F912AD6Dh,2B17h,48EAh,0BD65h,0F927A61C7684h, \
	  'Video',		0DA0A7802h,0E377h,4AACh,8E77h,0558EB1073F8h, \
	  'Network',		0F8615163h,0DF3Eh,46C5h,913Fh,0F2D2F965ED0Eh, \
	  'SCSI disk',		0BA6163D9h,04A1h,4D29h,0B605h,72E2FFB1DC7Fh, \
	  'IDE disk',		32412632h,86CBh,44A2h,9B5Ch,50D1417354F5h, \
	  'Fibre Channel',	2F9BCC4Ah,0069h,4AF3h,0B76Bh,6FD0BE528CDAh, \
	  'Dynamic memory',	525074DCh,8985h,46E2h,8057h,0A307DC18A502h, \
	  'PCI pass-through',	44C4F61Dh,4444h,4400h,9D52h,802E27EDE19Fh, \
	  'Activation',		0F8E65716h,3CB3h,4A06h,9A60h,1889C5CCCAB5h, \
	  'Activation 2',	3375BAF4h,9E15h,4B30h,0B765h,67ACB10D607Bh, \
	  'Remote desktop',	276AACF4h,0AC15h,426Ch,98DDh,7521AD3F01FEh
