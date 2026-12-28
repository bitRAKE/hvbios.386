; VMBus channels: a device talks to the host through two ring buffers in shared memory.
;
; A channel is described by a CHANNEL record. EBX -> record in every call here.
; Nothing in this file waits for an interrupt: the device looks into its receive ring when it wants to.

HvSignalEvent	= 5Dh
HV_FAST		= 10000h		; parameters in registers

MSG_RESCIND	= 2
MSG_OPEN	= 5
MSG_OPENED	= 6
MSG_CLOSE	= 7
MSG_MEMORY	= 8			; share memory with the host
MSG_MEMORY_SHARED = 10
MSG_MEMORY_RETURN = 11
MSG_MEMORY_RETURNED = 12

PACKET_DATA	= 6
PACKET_REPLY	= 1			; flag: tell me when this has been processed

virtual at 0				; first page of a ring: the indexes. The others have the data
  RING:
	.write	 dd ?			; next byte to be written, next byte to be read: empty when they are equal
	.read	 dd ?
	.quiet	 dd ?			; the reader does not want to be told about new packets
	.wanted	 dd ?			; the writer waits until this many bytes are free
		 dd 12 dup ?
	.features dd ?			; bit 0: .wanted is used
	.data	 = 1000h
end virtual

virtual at 0
  CHANNEL:
	.class	 db 16 dup ?
	.number	 dd ?			; 0 = not offered
	.connection dd ?
	.pages	 dd ?			; where its two rings are in the hypervisor block
	.ring	 dd ?			; bytes in each, including the page with the indexes
	.handler dd ?			; called for every packet
	.open	 dd ?
	.message dd ?			; for services.inc: kind of message, newest version, what to do, name
	.version dd ?
	.service dd ?
	.name	 dd ?
	.shared	 dd ?			; GPADL requested, independent of OPEN
	.notify	 dd ?			; failed notification, never enqueue twice
	.retry	 dd ?			; service reply buffer, or zero
	.chosen	 dd ?			; service version, in wire order
end virtual

; ---- opening and closing ------------------------------------------------------------------------
	gap

channel.rings:				; returns EDI -> send ring; the receive ring is CHANNEL.ring further
	mov	edi,[ebx+CHANNEL.ring]
	sub	edi,1000h
	mov	[ring.size],edi
	mov	edi,[vmbus.pages]
	add	edi,[ebx+CHANNEL.pages]
	ret

channel.open:				; carry set if it failed
if defined FAKE
	mov	[ebx+CHANNEL.open],1
	clc
	ret
end if
	pushad
	call	channel.rings
	mov	[edi+RING.features],1
	add	edi,[ebx+CHANNEL.ring]
	mov	[edi+RING.features],1
	mov	[edi+RING.quiet],1	; this driver polls

	mov	eax,MSG_MEMORY
	call	vmbus.begin
	mov	eax,[ebx+CHANNEL.number]
	mov	[edi+8],eax
	add	eax,0E0000h		; any number that is not in use
	mov	[edi+12],eax
	mov	edx,[ebx+CHANNEL.ring]
	add	edx,edx
	mov	[edi+20],edx
	shr	edx,12			; EDX = pages
	lea	eax,[10000h+8+edx*8]	; one range, and the bytes it takes to describe it
	mov	[edi+16],eax
	mov	eax,[vmbus.phys]
	add	eax,[ebx+CHANNEL.pages]
	shr	eax,12
	xor	ecx,ecx
    @@:	mov	[edi+28+ecx*8],eax
	inc	eax
	inc	ecx
	cmp	ecx,edx
	jb	@b
	lea	ecx,[28+edx*8]
	call	vmbus.post
	jc	.failed
	mov	[ebx+CHANNEL.shared],1
	mov	eax,MSG_MEMORY_SHARED
	call	vmbus.wait
	jc	.failed
	cmp	[vmbus.reply+16],0
	je	.open
	mov	[ebx+CHANNEL.shared],0
	jmp	.failed
    .open:
	mov	eax,MSG_OPEN
	call	vmbus.begin
	mov	eax,[ebx+CHANNEL.number]
	mov	[edi+8],eax
	mov	[edi+12],eax
	add	eax,0E0000h
	mov	[edi+16],eax
	mov	eax,[ebx+CHANNEL.ring]
	shr	eax,12
	mov	[edi+24],eax
	mov	ecx,148
	call	vmbus.post
	jc	.failed
	mov	[ebx+CHANNEL.open],1	; close even if the OPEN reply gets lost
	mov	eax,MSG_OPENED
	call	vmbus.wait
	jc	.failed
	cmp	[vmbus.reply+16],0
	je	.ready
	mov	[ebx+CHANNEL.open],0
	jmp	.failed
    .ready:
	popad
	clc
	ret
    .failed:
	call	channel.close
	popad
	stc
	ret

channel.close:
	pushad
	cmp	[ebx+CHANNEL.open],0
	je	.unshare
	mov	[ebx+CHANNEL.open],0
	mov	eax,MSG_CLOSE
	call	vmbus.begin
	mov	eax,[ebx+CHANNEL.number]
	mov	[edi+8],eax
	mov	ecx,12
	call	vmbus.post
    .unshare:
	cmp	[ebx+CHANNEL.shared],0
	je	.closed
	mov	eax,MSG_MEMORY_RETURN
	call	vmbus.begin
	mov	eax,[ebx+CHANNEL.number]
	mov	[edi+8],eax
	add	eax,0E0000h
	mov	[edi+12],eax
	mov	ecx,16
	call	vmbus.post
	jc	.closed
	mov	eax,MSG_MEMORY_RETURNED
	call	vmbus.wait
	jc	.closed
	mov	[ebx+CHANNEL.shared],0
    .closed:
	popad
	ret

; ---- packets ------------------------------------------------------------------------------------
	gap

channel.send:				; ESI -> data, ECX = bytes, EDX = flags. Carry set if there is no room
	pushad
	cmp	[ebx+CHANNEL.open],1
	jne	.closed
	call	channel.rings
	mov	ebp,[edi+RING.write]
	call	ring.put
	jc	@f
	; Publish before sampling the interrupt mask and peer's current read index.
	lock	add dword [esp],0
	cmp	[edi+RING.quiet],0
	jne	.sent
	cmp	[edi+RING.read],ebp
	jne	.sent
	call	channel.signal
    .sent:
	clc				; already published even if the signal needs retry
	jmp	@f
    .closed:
	stc
    @@:	popad
	ret

channel.receive:			; carry set if nothing is waiting. Otherwise the packet is in ring.packet and
	pushad				; its data in ring.contents, cut off after ring.CONTENTS bytes
	call	channel.rings
	add	edi,[ebx+CHANNEL.ring]
	call	ring.get
	jc	.empty
	popad
	clc
	ret
    .empty:
	cmp	[edi+RING.wanted],0	; the host found the ring full and waits for this
	je	@f
	call	channel.signal
    @@:	popad
	stc
	ret

channel.signal:				; tell the host to look into the rings
if ~ defined FAKE
	pushad
	mov	eax,[vmbus.pages]
	mov	ecx,[ebx+CHANNEL.number]
	lock	bts dword [eax+HV_INTERRUPT+800h],ecx
	mov	ecx,[ebx+CHANNEL.connection]
	xor	ebx,ebx
	xor	esi,esi
	xor	edi,edi
	xor	edx,edx
	mov	eax,HvSignalEvent+HV_FAST
	call	[vmbus.hypercall]
	test	ax,ax
	popad
	setnz	byte [ebx+CHANNEL.notify]
end if
	ret

; ---- rings --------------------------------------------------------------------------------------
; A packet is: type, header size, total size (both in 8 bytes), flags, 64-bit number; data; and behind it 8 bytes that
; are not counted, with the place where the packet started. Any part may continue at the start of the ring.
; ring.size has to be set, as channel.rings does.
	gap

ring.put:				; EDI -> ring, ESI -> data, ECX = bytes, EDX = flags. Carry set if there is no room
	pushad
	cmp	ecx,[ring.size]
	jae	.full
	mov	ebp,ecx			; source has only this many bytes
	mov	eax,[edi+RING.read]
	sub	eax,[edi+RING.write]
	ja	@f
	add	eax,[ring.size]
    @@:	add	ecx,7
	and	ecx,not 7
	lea	ebx,[ecx+16+8]
	cmp	eax,ebx			; must not become full, because full looks like empty
	jbe	.full
	mov	[ring.out],20000h+PACKET_DATA
	lea	eax,[ecx+16]
	shr	eax,3
	shl	edx,16
	or	eax,edx
	mov	[ring.out+4],eax
	mov	eax,[ring.number]
	mov	[ring.out+8],eax
	mov	eax,[ring.number+4]
	mov	[ring.out+12],eax
	mov	eax,[edi+RING.write]
	mov	[ring.out+20],eax
	push	ecx esi
	mov	esi,ring.out
	mov	ecx,16
	call	ring.write
	pop	esi ecx
	sub	ecx,ebp
	push	ecx
	mov	ecx,ebp
	call	ring.write
	pop	ecx
	mov	esi,ring.zeros
	call	ring.write
	mov	esi,ring.out+16
	mov	ecx,8
	call	ring.write
	lock	add dword [esp],0
	mov	[edi+RING.write],eax	; now the other side can see it
	popad
	clc
	ret
    .full:
	popad
	stc
	ret

ring.write:				; EDI -> ring, EAX = place in it, ESI -> data, ECX = bytes. Advances EAX and ESI
	push	edi edx ebx
	mov	ebx,edi
	lea	edi,[edi+RING.data+eax]
	mov	edx,[ring.size]
	sub	edx,eax
	cmp	ecx,edx
	jb	.tail
	sub	ecx,edx
	push	ecx
	mov	ecx,edx
	call	ring.copy
	pop	ecx
	lea	edi,[ebx+RING.data]
	xor	eax,eax
    .tail:
	add	eax,ecx
	call	ring.copy
	pop	ebx edx edi
	ret

ring.copy:
	mov	edx,ecx
	shr	ecx,2
	rep	movsd
	mov	ecx,edx
	and	ecx,3
	rep	movsb
	ret

ring.get:				; EDI -> ring. Carry set if it is empty
	pushad
	mov	eax,[edi+RING.write]
	mov	ebp,eax
	cmp	eax,[ring.size]
	jae	.empty
	sub	eax,[edi+RING.read]
	je	.empty
	ja	@f
	add	eax,[ring.size]
    @@:	mov	edx,eax			; EDX = bytes waiting
	mov	eax,[edi+RING.read]
	cmp	edx,16+8
	jb	.damaged
	mov	esi,ring.packet
	mov	ecx,16
	call	ring.read
	movzx	ebx,word [ring.packet+4]
	shl	ebx,3			; EBX = size of the packet
	movzx	ecx,word [ring.packet+2]
	shl	ecx,3
	cmp	ecx,16
	jb	.damaged
	cmp	ecx,ebx
	ja	.damaged
	lea	esi,[ebx+8]
	cmp	esi,edx
	ja	.damaged
	mov	eax,[edi+RING.read]
	push	ebx
	sub	ebx,ecx			; EBX = size of the data
	add	eax,ecx
	call	ring.wrap
	mov	[ring.length],ebx
	mov	ecx,ebx
	cmp	ecx,ring.CONTENTS
	jbe	@f
	mov	ecx,ring.CONTENTS
    @@:	mov	esi,ring.contents
	jecxz	@f
	call	ring.read
    @@:	pop	ebx
	mov	eax,[edi+RING.read]
	lea	eax,[eax+ebx+8]
	call	ring.wrap
	lock	add dword [esp],0
	mov	[edi+RING.read],eax	; now the other side can use the space
	popad
	clc
	ret
    .damaged:				; no way to tell where the next packet starts: drop everything
	mov	[edi+RING.read],ebp
    .empty:
	popad
	stc
	ret

ring.read:				; EDI -> ring, EAX = place in it, ESI -> buffer, ECX = bytes
	push	edi esi edx ebx
	mov	ebx,edi
	mov	edi,esi
	lea	esi,[ebx+RING.data+eax]
	mov	edx,[ring.size]
	sub	edx,eax
	cmp	ecx,edx
	jb	.tail
	sub	ecx,edx
	push	ecx
	mov	ecx,edx
	call	ring.copy
	pop	ecx
	lea	esi,[ebx+RING.data]
	xor	eax,eax
    .tail:
	add	eax,ecx
	call	ring.copy
	pop	ebx edx esi edi
	ret

ring.wrap:				; EAX = place that may lie behind the end
	cmp	eax,[ring.size]
	jb	@f
	sub	eax,[ring.size]
    @@:	ret

align 4
ring.size	dd 0			; bytes of data in a ring
ring.number	dd 0,0			; goes into the next packet
ring.zeros	dd 0,0
ring.out	dd 6 dup 0
ring.packet	dd 4 dup 0
ring.length	dd 0
ring.CONTENTS	= 2400			; a request to shut down carries 2 KB of text
ring.contents	dd ring.CONTENTS/4 dup 0
