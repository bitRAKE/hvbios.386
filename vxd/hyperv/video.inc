; The Hyper-V screen. It can have any size that the host knows, not only those of the video BIOS.
;
; Display drivers for Windows 3.1x that use the VESA BIOS Extensions need not know about it. This driver answers their
; INT 10h calls: it puts its modes in front of those of the BIOS, and sets them by a message to the host. Without the
; device its modes are missing from the list, and a display driver takes one from the BIOS.
;
; The host has to be told what has changed on the screen. The processor keeps track of that: it marks every page that is
; written to, in the page tables. video.tick collects these marks, up to 50 times a second, and sends them as bands.
;
; The BIOS and the device share one memory. In a mode of this driver the card of the BIOS is also in some graphics mode,
; which nobody sees, so that BIOS and Windows' own video driver agree about who owns the screen.

VIDEO_HELLO	= 1			; the answer to a message is the next number
VIDEO_MEMORY	= 3
VIDEO_SCREEN	= 5
VIDEO_POINTER	= 7			; where it is
VIDEO_SHAPE	= 8
VIDEO_FEATURES	= 9
VIDEO_CHANGED	= 10
VIDEO_SIZES	= 13

VIDEO_MODES	= 700h			; VBE numbers of our modes: size * 2, + 1 for 32 bits instead of 16
VIDEO_STANDIN	= 0C117h		; what the BIOS sets meanwhile: 1024x768, 16 bits, linear, keep the memory
VIDEO_MAX_SIZES	= 48
VIDEO_MAX_BANDS	= 16
VIDEO_LIST	= 256			; bytes for the list of modes
VIDEO_NEAR	= 8			; unchanged pages that are not worth a new band
VIDEO_MAX_MB	= 32
VIDEO_POINTER_SIZE = 32

PAGE_DIRTY	= 40h

virtual at ring.contents
  VIDEO:
		dd ?,?
	.type	dd ?
	.size	dd ?
	.contents:
	.version dd ?			; VIDEO_HELLO+1
	.accepted db ?
	virtual at .contents		; VIDEO_SIZES+1
			db 128 dup ?	; EDID
		.count	db ?
		.preferred db ?
			db ?
		.sizes:			; width, height: words
	end virtual
	virtual at .contents		; VIDEO_FEATURES: what the host wants to be told
		.changes db ?
		.position db ?
		.shape	db ?
		.screen	db ?
	end virtual
end virtual

macro video.init
	VMMcall _Allocate_Global_V86_Data_Area, VIDEO_LIST, 0
	mov	[video.list],eax	; 0 if it failed
	mov	esi,video.on_int10
	mov	eax,10h
	VMMcall Hook_V86_Int_Chain
end macro

; ---- start, at Init_Complete --------------------------------------------------------------------
	gap

video.start:
	pushad
	mov	ebx,video.channel
	cmp	[ebx+CHANNEL.number],0
	je	.done
	say	'Video: '
	call	video.find_card
	jc	.no_card
	call	channel.open
	jc	.not_open
	mov	esi,video.versions
    .version:
	lodsd
	test	eax,eax
	jz	.refused
	mov	[video.version],eax
	mov	[video.accepted],0
	push	esi
	mov	eax,VIDEO_HELLO
	mov	esi,video.version
	mov	ecx,4
	call	video.ask
	pop	esi
	jc	.refused
	cmp	[video.accepted],0
	je	.version
	cmp	[video.version],50003h	; the host has a list of sizes
	jne	@f
	mov	eax,VIDEO_SIZES
	mov	esi,video.max_sizes
	mov	ecx,1
	call	video.ask
    @@:	mov	eax,VIDEO_MEMORY
	mov	esi,video.place
	mov	ecx,17
	call	video.ask
	jc	.refused
	call	video.map
	jc	.not_mapped
	mov	[video.ready],1
	movzx	eax,word [video.version]
	call	log.dec
	say	'.'
	movzx	eax,word [video.version+2]
	call	log.dec
	say	', '
	mov	eax,[video.megabytes]
	call	log.dec
	say	' MB at '
	mov	eax,[video.memory]
	call	log.hex32
	say	', '
	mov	eax,[video.count]
	call	log.dec
	sayline ' sizes, ready'
    .done:
	popad
	ret
    .no_card:
	sayline 'no graphics card found'
	jmp	.done
    .not_open:
	sayline 'the channel could not be opened'
	jmp	.done
    .not_mapped:
	sayline 'its memory cannot be mapped'
	jmp	.close
    .refused:
	sayline 'the host does not agree'
    .close:
	call	channel.close
	jmp	.done

video.find_card:			; the first display on PCI bus 0. Carry set if there is none
	pushad
	mov	dx,0CF8h
	in	eax,dx
	mov	edi,eax
	mov	esi,80000008h
    .device:
	mov	eax,esi
	call	.read
	shr	eax,16
	cmp	ax,0300h		; a VGA?
	jne	.next
	lea	eax,[esi+8]		; its first block of memory
	call	.read
	test	al,1
	jnz	.next
	and	eax,0FFFFFFF0h
	jnz	.found
    .next:
	add	esi,100h
	cmp	esi,80010000h
	jb	.device
	xor	eax,eax
    .found:
	mov	[video.memory],eax
	mov	[video.place],eax
	mov	[video.place+9],eax
	xchg	eax,edi
	mov	dx,0CF8h
	out	dx,eax
	cmp	edi,1
	popad
	ret
    .read:
	mov	dx,0CF8h
	out	dx,eax
	mov	dx,0CFCh
	in	eax,dx
	ret

	gap
video.map:				; carry set if it failed
	pushad
	mov	eax,[video.megabytes]
	cmp	eax,VIDEO_MAX_MB
	jbe	@f
	mov	eax,VIDEO_MAX_MB
	mov	[video.megabytes],eax
    @@:	shl	eax,20
	jz	.failed
	mov	[video.bytes],eax
	mov	ecx,eax
	mov	eax,[video.memory]
	call	power.map		; Windows gives everyone who maps this memory the same address, and so also the
	jc	.failed			; same page tables
	mov	[video.linear],esi
	mov	ebx,esi
	shr	ebx,22
	mov	edx,[video.bytes]
	lea	edx,[esi+edx-1]
	shr	edx,22			; EBX to EDX: page tables
	mov	eax,cr3
	and	eax,0FFFFF000h
	mov	ecx,1000h
	call	power.map
	jc	.failed
	mov	ebp,esi			; EBP -> page directory
	mov	edi,video.tables
    .table:
	mov	eax,[ebp+ebx*4]
	test	al,1
	jz	.failed
	and	eax,0FFFFF000h
	call	power.map
	jc	.failed
	mov	[edi],esi
	add	edi,4
	inc	ebx
	cmp	ebx,edx
	jbe	.table
	popad
	clc
	ret
    .failed:
	popad
	stc
	ret

; ---- messages -----------------------------------------------------------------------------------
	gap

video.send:				; EAX = type, ESI -> contents, ECX = bytes. Carry set if there is no room
	pushad
	mov	edi,video.out+8
	mov	[edi],eax
	lea	eax,[ecx+8]
	mov	[edi+4],eax
	mov	[edi-4],eax
	add	edi,8
	mov	edx,ecx
	cld
	rep	movsb
	lea	ecx,[edx+16]
	xor	edx,edx
	mov	esi,video.out
	mov	ebx,video.channel
	call	channel.send
	popad
	ret

video.ask:				; the same, and waits for the answer. Carry set if there is none for a second
	pushad
	mov	[video.answer],0
	call	video.send
if defined SERIAL
	pushfd
	say	'[message '
	call	log.dec
	sayline ']'
	popfd
end if
	jc	.out
	lea	edx,[eax+1]
	mov	ebx,video.channel
	mov	ecx,1000
	cmp	eax,VIDEO_SCREEN
	jne	.wait
	mov	ecx,100			; cap synchronous mode/focus stalls
    .wait:
if defined FAKE
	call	fake.video
end if
	call	devices.poll
	cmp	[video.answer],edx
	je	.out			; carry clear
if ~ defined FAKE
	push	ecx
	mov	ecx,1000
	call	vmbus.delay
	pop	ecx
end if
	loop	.wait
	stc
    .out:
	popad
	ret

	gap
video.handle:				; a message from the host
if defined SERIAL
	pushad
	say	'[from host, length '
	mov	eax,[ring.length]
	call	log.dec
	mov	al,':'
	call	log.char
	mov	esi,ring.contents
	mov	ecx,16
    .log:
	mov	al,' '
	call	log.char
	lodsd
	call	log.hex32
	loop	.log
	sayline	']'
	popad
end if
	cmp	[ring.length],16
	jb	.done
	cmp	[ring.length],ring.CONTENTS
	ja	.done
	cmp	dword [ring.contents],1
	jne	.done
	mov	edx,[ring.length]
	sub	edx,8
	mov	ecx,[ring.contents+4]
	cmp	ecx,edx
	ja	.done
	mov	edx,[VIDEO.size]
	cmp	edx,ecx
	ja	.done
	sub	edx,8			; validated video payload
	jb	.done
	mov	eax,[VIDEO.type]
	cmp	eax,VIDEO_FEATURES
	je	.features
	cmp	eax,VIDEO_HELLO+1
	je	.hello
	cmp	eax,VIDEO_SIZES+1
	je	.sizes
	cmp	edx,8
	jb	.done
	cmp	eax,VIDEO_MEMORY+1
	je	.memory
	cmp	eax,VIDEO_SCREEN+1
	jne	.done
	mov	ecx,dword [VIDEO.contents]
	cmp	ecx,dword [video.situation]
	jne	.done
	jmp	.ack
    .memory:
	mov	ecx,dword [VIDEO.contents]
	cmp	ecx,[video.place]
	jne	.done
    .ack:
	mov	[video.answer],eax
    .done:
	ret
    .features:
	cmp	edx,4
	jb	.done
	mov	al,[VIDEO.changes]
	mov	[video.changes_wanted],al
	mov	al,[VIDEO.shape]
	mov	[video.shape_wanted],al
	mov	[video.all],1
	test	al,al
	jnz	video.pointer_again
	ret
    .hello:
	cmp	edx,5
	jb	.done
	mov	[video.answer],eax
	mov	al,[VIDEO.accepted]
	mov	[video.accepted],al
	ret
    .sizes:				; keep those that fit into the memory
	sub	edx,131
	jb	.done
	shr	edx,2
	movzx	ecx,[VIDEO.count]
	cmp	ecx,edx
	ja	.done
	mov	[video.answer],eax
	mov	esi,VIDEO.sizes
	mov	edi,video.sizes
	xor	ebx,ebx
	test	ecx,ecx
	jz	.done
    .size:
	lodsd
	movzx	edx,ax
	shr	eax,16
	test	edx,edx
	jz	@f
	cmp	edx,32767
	ja	@f
	test	eax,eax
	jz	@f
	imul	eax,edx
	add	eax,eax
	jc	@f
	mov	edx,[video.megabytes]
	shl	edx,20
	cmp	eax,edx
	ja	@f
	mov	eax,[esi-4]
	stosd
	inc	ebx
	cmp	ebx,VIDEO_MAX_SIZES
	jae	.enough
    @@:	loop	.size
    .enough:
	test	ebx,ebx
	jz	.done
	mov	[video.count],ebx
	ret

; ---- showing and hiding -------------------------------------------------------------------------
	gap

video.show:
	cmp	[video.ready],0
	je	video.unavailable
	pushad
	mov	[video.active],1
	call	video.submit
	jc	.failed
	mov	[video.all],1
	mov	[video.shown],1
	call	video.pointer_again
	popad
	clc
	ret
    .failed:
	mov	[video.shown],0
	mov	[video.retry],1
	popad
video.unavailable:
	stc
	ret

video.submit:
	mov	[video.retry],0
	inc	dword [video.situation]	; distinguish late acknowledgments
	mov	eax,VIDEO_SCREEN
	mov	esi,video.situation
	mov	ecx,video.situation_size
	jmp	video.ask

video.hide:
	cmp	[video.shown],0
	jne	.hide
	cmp	[video.retry],0
	je	.done
    .hide:
	mov	[video.shown],0
	mov	[video.retry],0
	cmp	[video.ready],0
	je	.done
	pushad
	mov	[video.active],0
	call	video.pointer_hidden
	call	video.submit
	jnc	@f
	mov	[video.retry],2
    @@:	popad
    .done:
	clc
	ret

video.recover:
	cmp	[video.ready],0
	je	.done
	cmp	[video.retry],0
	je	.cursor
	; Retry focus transitions asynchronously. Never wait for the host on a timer tick.
	cmp	[video.answer],VIDEO_SCREEN+1
	je	.confirm
	dec	[video.backoff]
	jns	.done
	mov	[video.backoff],9
	inc	dword [video.situation]
	mov	eax,VIDEO_SCREEN
	mov	esi,video.situation
	mov	ecx,video.situation_size
	jmp	video.send
    .confirm:
	mov	[video.retry],0
	cmp	[video.active],0
	je	.done
	mov	[video.shown],1
	mov	[video.all],1
	jmp	video.pointer_again
    .cursor:
	cmp	[video.cursor_retry],0
	jne	video.pointer_again
    .done:
	ret

video.focus:				; EBX = virtual machine that has the screen now
	mov	[video.focused],ebx
video.update:				; show our mode if the one that has set it has the screen
	cmp	[video.ready],0
	je	video.unavailable
	push	eax
	mov	eax,[video.owner]
	test	eax,eax
	jz	.hide
	cmp	[video.focused],0
	je	.show
	cmp	eax,[video.focused]
	jne	.hide
    .show:
	pop	eax
	cmp	[video.shown],0
	je	video.show
	clc
	ret
    .hide:
	pop	eax
	jmp	video.hide

; ---- INT 10h ------------------------------------------------------------------------------------
; EBX = virtual machine, EBP -> its registers. Carry set: pass it on.
	gap

video.on_int10:
	cld
	cmp	[video.ready],0
	je	.not_ready
	cmp	[video.nested],ebx
	je	.not_ready
	pushad
	mov	eax,[Client.eax]
if defined SERIAL
	say	'INT 10h '
	call	log.hex16
	mov	al,' '
	call	log.char
	mov	eax,[Client.ebx]
	call	log.hex16
	mov	al,' '
	call	log.char
	mov	eax,[Client.ecx]
	call	log.hex16
	sayline
	mov	eax,[Client.eax]
end if
	test	ah,ah
	jz	.other_mode
	cmp	ah,4Fh
	jne	.pass
	cmp	al,0
	je	.list
	cmp	al,1
	je	.about
	cmp	al,2
	je	.set
	cmp	al,3
	je	.current
	cmp	al,5
	jb	.pass
	cmp	al,0Ah
	ja	.pass
	cmp	ebx,[video.owner]
	jne	.pass
	mov	word [Client.eax],014Fh
    .handled:
	popad
	clc
	ret
    .other_mode:
	cmp	ebx,[video.owner]
	jne	.pass
	mov	[video.owner],0
	call	video.hide
    .pass:
	popad
    .not_ready:
	stc
	ret

    .current:
	cmp	ebx,[video.owner]
	jne	.pass
	mov	ax,[video.current]
	mov	word [Client.ebx],ax
	mov	word [Client.eax],004Fh
	jmp	.handled
    .failed:
	mov	word [Client.eax],014Fh
	jmp	.handled

    .about:
	mov	eax,[Client.ecx]
	call	video.mode
	jc	.pass
	movzx	edi,word [Client.es]
	shl	edi,4
	movzx	ebx,word [Client.edi]
	add	edi,ebx
	call	video.describe
	mov	word [Client.eax],004Fh
	jmp	.handled

    .set:
	mov	eax,[Client.ebx]
	call	video.mode
	jc	.other_mode
	bt	[Client.ebx],14		; linear framebuffer only
	jnc	.failed
	mov	word [video.regs_ax],4F02h
	mov	word [video.regs_bx],VIDEO_STANDIN
	call	video.bios
	cmp	word [video.regs_ax],004Fh
	jne	.failed
	mov	[video.width],ecx
	mov	[video.height],edx
	mov	[video.pitch],esi
	mov	byte [video.depth],al
	imul	edx,esi
	mov	[video.used],edx
	bt	[Client.ebx],15		; keep what is in the memory?
	jc	@f
	mov	edi,[video.linear]
	mov	ecx,[video.used]
	shr	ecx,2
	xor	eax,eax
	rep	stosd
    @@:	mov	ax,word [Client.ebx]
	mov	[video.current],ax
	mov	[video.owner],ebx
	mov	[video.shown],0
	call	video.update
	jnc	@f
	mov	[video.owner],0
	call	video.hide
	jmp	.failed
    @@:
	mov	word [Client.eax],004Fh
	jmp	.handled

    .list:
	mov	eax,[Client.eax]
	mov	[video.regs_ax],eax
	mov	eax,[Client.ebx]
	mov	[video.regs_bx],eax
	call	video.bios
	mov	eax,[video.regs_ax]
	mov	word [Client.eax],ax
	cmp	ax,004Fh
	jne	.handled
	call	video.add_modes
	jmp	.handled

video.bios:				; INT 10h with AX and BX from video.regs, for the BIOS only. AX is returned there
	pushad
	mov	[video.nested],ebx
	sub	esp,Client.size
	mov	edi,esp
	VMMcall Save_Client_State
	VMMcall Begin_Nest_V86_Exec
	mov	eax,[video.regs_ax]
	mov	word [Client.eax],ax
	mov	eax,[video.regs_bx]
	mov	word [Client.ebx],ax
	mov	eax,10h
	VMMcall Exec_Int
	mov	eax,[Client.eax]
	mov	[video.regs_ax],eax
	VMMcall End_Nest_Exec
	mov	esi,esp
	VMMcall Restore_Client_State
	add	esp,Client.size
	mov	[video.nested],0
	popad
	ret

	gap
video.mode:				; AX = VBE mode number. Returns ECX = width, EDX = height, ESI = bytes in a line, AL = bits
	and	eax,3FFFh		; in a pixel. Carry set if it is not ours
	sub	eax,VIDEO_MODES
	jb	.no
	mov	esi,eax
	shr	eax,1
	cmp	eax,[video.count]
	jae	.no
	movzx	ecx,word [video.sizes+eax*4]
	movzx	edx,word [video.sizes+eax*4+2]
	and	esi,1
	lea	eax,[esi*8+8]
	add	eax,eax			; EAX = 16 or 32
	mov	esi,ecx
	imul	esi,eax
	shr	esi,3
	cmp	esi,0FFFFh
	ja	.no
	test	esi,esi
	jz	.no
	test	edx,edx
	jz	.no
	push	eax
	mov	eax,esi
	imul	eax,edx
	cmp	[video.bytes],eax	; carry set if it does not fit
	pop	eax
	ret
    .no:
	stc
	ret

video.describe:				; ECX, EDX, ESI, AL as above, EDI -> 256 bytes
	pushad
	push	edi
	mov	ebx,esi
	mov	ah,al
	mov	esi,video.about_16
	cmp	al,16
	je	@f
	mov	esi,video.about_32
    @@:	push	eax ecx
	mov	ecx,40h/4
	rep	movsd
	xor	eax,eax
	mov	ecx,(100h-40h)/4
	rep	stosd
	pop	ecx eax
	pop	edi
	mov	[edi+10h],bx
	mov	[edi+32h],bx
	mov	[edi+12h],cx
	mov	[edi+14h],dx
	mov	eax,[video.memory]
	mov	[edi+28h],eax
	popad
	ret

	gap
video.add_modes:			; to the information that the BIOS has just given at ES:DI
	pushad
	movzx	edi,word [Client.es]
	shl	edi,4
	movzx	eax,word [Client.edi]
	add	edi,eax
	cmp	dword [edi],'VESA'
	jne	.done
	cmp	[video.list],0
	je	.done
	movzx	esi,word [edi+0Eh]	; the list of the BIOS
	movzx	eax,word [edi+10h]
	shl	eax,4
	add	esi,eax
	push	edi
	mov	edi,[video.list]	; in memory of its own, as with most BIOSes: display drivers can miss a list that is in
	lea	ebp,[edi+VIDEO_LIST-4]	; their own block
	xor	edx,edx
    .ours:
	mov	eax,edx
	shr	eax,1
	cmp	eax,[video.count]
	jae	.theirs
	push	ecx edx esi
	lea	eax,[edx+VIDEO_MODES]
	call	video.mode
	pop	esi edx ecx
	jc	@f
	lea	eax,[edx+VIDEO_MODES]
	stosw
    @@:	inc	edx
	cmp	edi,ebp
	jb	.ours
    .theirs:
	cmp	edi,ebp
	jae	.end
	lodsw
	cmp	ax,0FFFFh
	je	.end
	stosw
	jmp	.theirs
    .end:
	mov	ax,0FFFFh
	stosw
	pop	edi
	mov	eax,[video.list]
	mov	edx,eax
	and	eax,0Fh
	mov	[edi+0Eh],ax
	shr	edx,4
	mov	[edi+10h],dx
    .done:
	popad
	ret

; ---- the pointer --------------------------------------------------------------------------------
; The host draws it over the picture, where its own mouse is, so that it never lags behind. HVWIN.DRV passes on every
; shape that Windows gives to the display driver, which then has no pointer to draw.
	gap

video.point:				; for HVWIN.DRV: ES:DI -> shape or 0. AX = 1: the host draws it. 0: it cannot
	mov	word [Client.eax],0
	cmp	[video.ready],0
	je	.no
	cmp	[video.owner],0		; a mode of the BIOS
	je	.no
	cmp	[mouse.target],0	; the host's mouse is somewhere else
	je	.no
	mov	eax,[Client.es]
	or	eax,[Client.edi]
	test	ax,ax
	jz	.none
	mov	ax,(Client.es - Client.edi) shl 8
	VMMcall Map_Flat
	cmp	eax,-1
	je	.no
	mov	esi,eax
	movzx	ecx,word [esi+4]	; hot spot, width, height, bytes in a line, planes, bits; two pictures, AND and XOR
	movzx	edx,word [esi+6]
	mov	eax,ecx
	imul	eax,edx
	test	eax,eax
	jz	.none
	cmp	ecx,VIDEO_POINTER_SIZE
	ja	.no
	cmp	edx,VIDEO_POINTER_SIZE
	ja	.no
	cmp	word [esi+10],101h	; in colour?
	jne	.no
	movzx	eax,word [esi+8]
	add	ecx,7
	shr	ecx,3
	cmp	eax,ecx
	jb	.no
	; Compare the two bitmaps without locked XCHG on every pixel byte.
	; Keep the previous shape untouched on the common identical-shape path.
	movzx	ebx,word [esi+4]
	cmp	[video.shape_width],ebx
	jne	.changed
	cmp	[video.shape_height],edx
	jne	.changed
	movzx	ebx,word [esi]
	cmp	[video.shape_x],ebx
	jne	.changed
	movzx	ebx,word [esi+2]
	cmp	[video.shape_y],ebx
	jne	.changed
	cmp	[video.shape_size],0
	je	.changed
	push	esi edx
	add	esi,12
	mov	edi,video.shape_bits
	add	edx,edx
    .compare:
	push	esi ecx
	repe	cmpsb
	pop	ecx esi
	jne	.different
	add	esi,eax
	dec	edx
	jnz	.compare
	pop	edx esi
	jmp	.yes
    .different:
	pop	edx esi
    .changed:
	movzx	ebx,word [esi+4]
	mov	[video.shape_width],ebx
	mov	[video.shape_height],edx
	movzx	ebx,word [esi]
	mov	[video.shape_x],ebx
	movzx	ebx,word [esi+2]
	mov	[video.shape_y],ebx
	add	edx,edx
	add	esi,12
	mov	edi,video.shape_bits
    .line:
	push	esi ecx
	rep	movsb
	pop	ecx esi
	add	esi,eax
	dec	edx
	jnz	.line
	sub	edi,video.shape
	mov	[video.shape_size],edi
	call	video.pointer_again
    .yes:
	mov	word [Client.eax],1
    .no:
	ret
    .none:
	mov	[video.shape_size],0
	cmp	[video.shown],0
	je	.yes
	cmp	[video.pointer],0
	jne	.hide
	cmp	[video.cursor_retry],0
	je	.yes
    .hide:
	call	video.pointer_hidden
	jmp	.yes

video.pointer_again:			; tell the host about the pointer, if it is on our screen
	cmp	[video.shown],0
	je	@f
	cmp	[video.shape_size],0
	je	video.pointer_hidden
	pushad
	mov	eax,VIDEO_SHAPE
	mov	esi,video.shape
	mov	ecx,[video.shape_size]
	call	video.send
	jc	.failed
	mov	al,1
	call	video.pointer_visible
	popad
	ret
    .failed:
	mov	[video.cursor_retry],1
	popad
    @@:	ret

video.pointer_hidden:
	pushad
	mov	al,0
	call	video.pointer_visible
	popad
	ret

video.pointer_visible:			; AL = 1 or 0. Changes registers
	mov	[video.desired],al
	movzx	eax,word [mouse.position]
	mul	[video.width]
	shr	eax,16
	mov	[video.pointer_x],eax
	movzx	eax,word [mouse.position+2]
	mul	[video.height]
	shr	eax,16
	mov	[video.pointer_y],eax
	mov	eax,VIDEO_POINTER
	mov	esi,video.desired
	mov	ecx,10
	call	video.send
	setc	[video.cursor_retry]
	jc	@f
	mov	al,[video.desired]
	mov	[video.pointer],al
    @@:	ret

; ---- what has changed? --------------------------------------------------------------------------
	gap

video.tick:
	cmp	[video.shown],0
	je	.idle
	cmp	[video.changes_wanted],0
	je	.idle
	cmp	[mouse.target],0
	je	.scan
	xor	[video.phase],1
	jnz	.idle
    .scan:
	pushad
	mov	[video.bands],0
	mov	edi,video.band
	mov	ebx,video.tables
	mov	esi,[video.linear]
	shr	esi,12
	and	esi,3FFh		; ESI = place in the page table
	mov	ecx,[video.used]
	add	ecx,0FFFh
	shr	ecx,12
	xor	edx,edx			; EDX = page, ECX = pages
	mov	ebp,-1			; EBP = last changed page of the band, -1 if there is no band
    .table:
	mov	eax,[ebx]
    .page:
	test	dword [eax+esi*4],PAGE_DIRTY
	jz	.clean
	and	dword [eax+esi*4],not PAGE_DIRTY
	test	ebp,ebp
	js	.first
	push	edx
	sub	edx,ebp
	cmp	edx,VIDEO_NEAR
	pop	edx
	jbe	.same
	call	video.end_band
    .first:
	mov	[video.band_start],edx
    .same:
	mov	ebp,edx
    .clean:
	inc	edx
	cmp	edx,ecx
	jae	.scanned
	inc	esi
	cmp	esi,400h
	jb	.page
	xor	esi,esi
	add	ebx,4
	jmp	.table
    .scanned:
	test	ebp,ebp
	js	.nothing
	call	video.end_band
	mov	eax,cr3			; the processor remembers which pages it has marked: make it forget
	mov	cr3,eax
    .nothing:
	cmp	[video.all],0
	je	@f
	mov	[video.bands],1
	mov	edi,video.band
	xor	eax,eax
	mov	[edi],eax
	mov	[edi+4],eax
	mov	eax,[video.width]
	mov	[edi+8],eax
	mov	eax,[video.height]
	mov	[edi+12],eax
    @@:	movzx	ecx,[video.bands]
	jecxz	.done
	shl	ecx,4
	add	ecx,2
	mov	eax,VIDEO_CHANGED
	mov	esi,video.changed
	call	video.send
	setc	[video.all]		; no room: everything next time
    .done:
	popad
    .idle:
	ret

	gap
video.end_band:				; pages video.band_start to EBP, EDI -> place for the band; advances it
	push	eax edx
	mov	eax,[video.band_start]
	shl	eax,12
	xor	edx,edx
	div	[video.pitch]
	cmp	[video.bands],VIDEO_MAX_BANDS
	jae	@f			; the last one gets longer instead
	inc	[video.bands]
	mov	dword [edi],0
	mov	[edi+4],eax
	mov	eax,[video.width]
	mov	[edi+8],eax
    @@:	lea	eax,[ebp+1]
	shl	eax,12
	add	eax,[video.pitch]
	dec	eax
	xor	edx,edx
	div	[video.pitch]
	cmp	eax,[video.height]
	jbe	@f
	mov	eax,[video.height]
    @@:	mov	[edi+12],eax
	cmp	[video.bands],VIDEO_MAX_BANDS
	jae	@f
	add	edi,16
    @@:	pop	edx eax
	ret

; ---- data ---------------------------------------------------------------------------------------
	gap

align 4
video.channel:
	guid	0DA0A7802h,0E377h,4AACh,8E77h,0558EB1073F8h
	dd	0, 0, HV_VIDEO, 5000h, video.handle, 0, 0, 0, 0, 0
	dd	0, 0, 0, 0
video.versions	dd 50003h, 20003h, 3, 0	; minor, major
video.version	dd 0
video.megabytes	dd 0			; from the offer
video.bytes	dd 0
video.memory	dd 0			; physical address
video.linear	dd 0
video.tables	dd VIDEO_MAX_MB/4+1 dup 0
video.answer	dd 0
video.owner	dd 0			; virtual machine that has set one of our modes
video.focused	dd 0			; virtual machine that has the screen, 0 = not known yet
video.nested	dd 0			; virtual machine whose INT 10h is our own
video.regs_ax	dd 0
video.regs_bx	dd 0
video.used	dd 0			; bytes on the screen
video.band_start dd 0
video.ready	db 0
video.accepted	db 0
video.shown	db 0
video.all	db 0			; send the whole screen
video.phase	db 0
video.changes_wanted db 1
video.shape_wanted db 1
video.max_sizes	db 64
video.current	dw 0
video.retry	db 0
video.backoff	db 0
video.cursor_retry db 0
video.pointer	db 0			; last submitted visibility

align 4
video.place	dd 0, 0			; any number; is there an address?; the address
		db 1
		db 8 dup 0
align 4					; VIDEO_SCREEN has single bytes in it: begin so that its last numbers are aligned
		db 0
video.situation	db 8 dup 0
		db 1
video.active	db 0
		db 4 dup 0
video.depth	db 0
video.width	dd 0
video.height	dd 0
video.pitch	dd 0
video.situation_size = $ - video.situation

align 4
video.shape_size dd 0			; 0 = no pointer
		db 2 dup 0
video.shape	db 0FFh, 0		; all in one message; black and white
video.shape_width dd 0
video.shape_height dd 0
video.shape_x	dd 0
video.shape_y	dd 0
video.shape_bits db VIDEO_POINTER_SIZE*VIDEO_POINTER_SIZE/8*2 dup 0

align 4
		db 2 dup 0
video.desired	db 0, 0
video.pointer_x	dd 0
video.pointer_y	dd 0

align 4
		db 2 dup 0
video.changed	db 0
video.bands	db 0
video.band	dd 4*VIDEO_MAX_BANDS dup 0

; Only used if the host has no list
video.count	dd (video.sizes_end-video.sizes)/4
video.sizes	dw 640,480, 800,600, 1024,768, 1152,864, 1280,720, 1280,1024, 1366,768, 1440,900, 1600,900, 1600,1200
		dw 1680,1050, 1920,1080
video.sizes_end:
		dd VIDEO_MAX_SIZES-(video.sizes_end-video.sizes)/4 dup 0

align 4
video.list	dd 0			; linear address below 1 MB

; What VBE function 1 returns, from offset 0 to 3Fh
macro about_mode bits*, red*, red_at*, green*, green_at*, blue*, blue_at*, rest*, rest_at*
	dw	0FBh			; there, colour, graphics, not VGA, no windows, linear
	db	0, 0
	dw	64, 64, 0A000h, 0, 0, 0
	dw	0, 0, 0
	db	8, 16, 1, bits, 1, 6, 0, 0, 1
	db	red,red_at, green,green_at, blue,blue_at, rest,rest_at, 0
	db	4+4+2 dup 0
	dw	0
	db	0, 0
	db	red,red_at, green,green_at, blue,blue_at, rest,rest_at
	db	2 dup 0
end macro

align 4
video.about_16:
	about_mode 16, 5,11, 6,5, 5,0, 0,0
	assert	$ - video.about_16 = 40h
video.about_32:
	about_mode 32, 8,16, 8,8, 8,0, 8,24
	assert	$ - video.about_32 = 40h

align 4
video.out	dd 1, 0, 0, 0
		db 512 dup 0
