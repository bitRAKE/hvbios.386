; The transient part is discarded by AH=31h. Leave no hooks on detection,
; allocation or connection failure. Never free memory after uncertain unload.
install:
	cld
	smsw	ax
	test	al,1
	jnz	badmode
	mov	ax,0D748h
	mov	bx,4856h
	int	2Fh
	cmp	ax,4856h
	je	duplicate
	get_vector DOS_MOUSE,old_mouse
	mov	ax,es
	or	ax,bx
	jz	.no_mouse
	cmp	byte [es:bx],0CFh
	jne	conflict
    .no_mouse:
	mov	ax,XMS_QUERY
	int	2Fh
	cmp	al,80h
	jne	no_xms
	mov	ax,XMS_ENTRY
	int	2Fh
	mov	word [xms_entry],bx
	mov	word [xms_entry+2],es
	; HIMEM may mask A20 while running an application, despite a local
	; enable request. Select pages whose physical addresses never need
	; bit 20. Keep unsuitable extents allocated just during this search.
    .allocate:
	mov	dx,(HV_PAGES+1)*4
	xms	XMS_ALLOCATE
	test	ax,ax
	jz	no_block
	mov	[handle],dx
	xms	XMS_LOCK
	test	ax,ax
	jz	release_xms
	movzx	eax,dx
	shl	eax,16
	mov	ax,bx
	add	eax,4095
	and	eax,-4096
	mov	ecx,eax
	and	ecx,1FFFFFh
	cmp	ecx,100000h-HV_PAGES*4096
	jbe	.found
	mov	dx,[handle]
	xms	XMS_UNLOCK
	mov	bx,[nskip]
	mov	dx,[handle]
	mov	[skipped+bx],dx
	add	[nskip],2
	cmp	[nskip],32
	jb	.allocate
	jmp	no_block
    .found:
	mov	[vmbus.phys],eax
	call	release_skipped
	xms	XMS_ENABLE_LOCAL
	test	ax,ax
	jz	unlock_xms
	xor	eax,eax
	mov	ax,cs
	mov	[real_cs],ax
	shl	eax,4
	mov	[dos.base],eax
	mov	edx,eax
	shr	edx,16
	iterate entry,code32,data32,code16,data16
		set_base entry
	end iterate
	add	eax,gdt
	mov	[gdtr.address],eax
	mov	eax,[vmbus.phys]
	sub	eax,[dos.base]
	mov	[vmbus.pages],eax
	mov	ax,[PSP_PARENT]
	mov	[shell],ax
	cli
	mov	si,dos_start
	call	enter_pm
	sti
	xms	XMS_DISABLE_LOCAL
	cmp	[vmbus.online],0
	je	failed
	get_vector DOS_IRQ_TICK,old_tick
	get_vector DOS_IDLE,old_idle
	get_vector DOS_MUX,old_mux
	set_vector DOS_MUX,multiplex
	set_vector DOS_IDLE,idle
	cmp	[mouse.ready],0
	je	@f
	set_vector DOS_MOUSE,int33
    @@:	set_vector DOS_IRQ_TICK,timer
	mov	es,[PSP_ENV]
	mov	ah,49h
	int	21h
	dos_print m_ready
	mov	dx,(resident_end+15) shr 4
	mov	ax,3100h
	int	21h
failed:
	mov	dx,dos.log
	mov	cx,word [log.used]
	mov	bx,1
	mov	ah,40h
	int	21h
	cmp	[vmbus.uncertain],0
	jne	no_host
unlock_xms:
	mov	dx,[handle]
	xms	XMS_UNLOCK
release_xms:
	mov	dx,[handle]
	xms	XMS_RELEASE
no_block:
	call	release_skipped
no_host:
	dos_print m_failed
	dos_exit 1
badmode:
	dos_print m_mode
	dos_exit 2
no_xms:
	dos_print m_xms
	dos_exit 3
duplicate:
	dos_print m_duplicate
	dos_exit 0
conflict:
	dos_print m_mouse
	dos_exit 4
m_ready db 'HVDOS resident. Run HVINFO for details.',13,10,'$'
m_mode db 'HVDOS requires real DOS without EMM386 or Windows.',13,10,'$'
m_failed db 'HVDOS did not connect. No hooks installed.',13,10,'$'
m_xms db 'HVDOS requires HIMEM.SYS and free XMS.',13,10,'$'
m_duplicate db 'HVDOS already resident.',13,10,'$'
m_mouse db 'Another mouse driver owns INT 33h. Load HVDOS first.',13,10,'$'

release_skipped:
	cmp	[nskip],0
	je	.done
	sub	[nskip],2
	mov	bx,[nskip]
	mov	dx,[skipped+bx]
	xms	XMS_RELEASE
	jmp	release_skipped
    .done:
	ret
nskip	dw 0
skipped dw 16 dup 0
