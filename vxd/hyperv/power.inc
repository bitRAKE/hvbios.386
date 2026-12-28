; How to turn this computer off. ACPI has it: a value to write to a port, both found in tables of the BIOS.
;
; The fixed table (FACP) names the port. The value is in the object \_S5_ of the big table (DSDT), which is meant for an
; interpreter; but the few bytes that define it always look the same, so a search is enough.
;
; This driver only looks it up. HVOFF.COM does it, in DOS, when Windows has ended and nothing is left to be written.

	gap
power.find:
if defined DOS_GUEST
	cmp	[power.known],0		; reuse ACPI values measured with A20 enabled
	jne	.return
end if
	pushad
	mov	eax,0E0000h
	mov	ecx,20000h
	call	power.map
	jc	.none
    .root:
	cmp	dword [esi],'RSD '
	jne	@f
	cmp	dword [esi+4],'PTR '
	je	.found
    @@:	add	esi,16
	sub	ecx,16
	ja	.root
	jmp	.none
    .found:
	mov	eax,[esi+16]
	call	power.table
	jc	.none
	lea	edi,[ecx-36]		; a list of tables
	add	esi,36
	shr	edi,2
	jz	.none
    .next:
	lodsd
	push	esi
	mov	ecx,8
	call	power.map
	jc	@f
	cmp	dword [esi],'FACP'
	je	.fixed
    @@:	pop	esi
	dec	edi
	jnz	.next
	jmp	.none
    .fixed:
	pop	esi
	mov	eax,[esi-4]
	call	power.table
	jc	.none
	cmp	ecx,72
	jb	.none
	mov	eax,[esi+48]
	mov	[power.smi],ax		; port and value that turn ACPI on
	mov	al,[esi+52]
	mov	[power.enable],al
	mov	eax,[esi+64]
	mov	[power.port_a],ax
	mov	eax,[esi+68]
	mov	[power.port_b],ax
	mov	eax,[esi+40]
	call	power.table
	jc	.none
	sub	ecx,36+12
	jbe	.none
	add	esi,36
    .search:
	cmp	dword [esi],'_S5_'
	je	.object
    .no:	inc	esi
	dec	ecx
	jnz	.search
	jmp	.none
    .object:
	cmp	byte [esi+4],12h	; a package ...
	jne	.no
	movzx	eax,byte [esi+5]	; ... its size, in 1 to 4 bytes, and the number of elements
	shr	eax,6
	lea	esi,[esi+eax+7]
	call	.element
	mov	[power.value_a],ah
	call	.element
	mov	[power.value_b],ah
	mov	[power.known],1
    .none:
	popad
    .return:
	ret
    .element:				; ESI -> small number. Returns AH
	mov	ah,[esi]		; 0 and 1 stand for themselves
	inc	esi
	cmp	ah,0Ah			; others have a prefix
	jne	@f
	mov	ah,[esi]
	inc	esi
    @@:	ret

	gap
power.table:				; EAX = physical address. Returns ESI -> table, ECX = size. Carry set if it cannot be
	push	eax
	mov	ecx,8
	call	power.map
	pop	eax
	jc	@f
	mov	ecx,[esi+4]
	cmp	ecx,36
	jb	@f
	cmp	ecx,100000h
	cmc
	jnc	power.map
    @@:	ret

power.map:				; EAX = physical address, ECX = bytes. Returns ESI = linear. Carry set if it failed
if defined DOS_GUEST
	mov	esi,eax
	sub	esi,[dos.base]
	clc
	ret
else
	push	eax ecx edx
	VMMcall _MapPhysToLinear, eax, ecx, 0
	mov	esi,eax
	cmp	eax,-1
	cmc
	jne	@f
	stc
	jmp	.out
    @@:	clc
    .out:
	pop	edx ecx eax
	ret

end if
if ~ defined DOS_GUEST
power.report:				; for HVWIN.DRV. AX = 1: BX, CX = ports, DH, DL = values for them; SI = port to turn
	movzx	eax,[power.known]	; ACPI on, or 0, DI = value for it
	mov	word [Client.eax],ax
	mov	ax,[power.port_a]
	mov	word [Client.ebx],ax
	mov	ax,[power.port_b]
	mov	word [Client.ecx],ax
	mov	ah,[power.value_a]
	mov	al,[power.value_b]
	mov	word [Client.edx],ax
	mov	ax,[power.smi]
	mov	word [Client.esi],ax
	movzx	eax,[power.enable]
	mov	word [Client.edi],ax
	ret

end if
align 4
power.port_a	dw 0
power.port_b	dw 0
power.smi	dw 0
power.value_a	db 0
power.value_b	db 0
power.enable	db 0
power.known	db 0
