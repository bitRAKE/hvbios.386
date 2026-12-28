; What Hyper-V's BIOS needs from Windows 3.1x. See hvbios.asm for the original standalone workaround.

macro bios.init
	VMMcall _Allocate_Global_V86_Data_Area, 16, 4	; paragraph aligned
	mov	[bios.v86_copy],eax
	; The first disk access may precede Init_Complete.
if ~ defined TESTING
	pushad
	call	bios.has_counter
	popad
	jc	.skip_gp
end if
	mov	esi,bios.on_gp
	mov	eax,0Dh
	VMMcall Hook_V86_Fault
	mov	[bios.old_gp],esi
    .skip_gp:
	cmp	[bios.v86_copy],0
	je	@f				; no room for a copy: leave INT 4Bh alone
	mov	esi,bios.on_int4b
	mov	eax,4Bh
	VMMcall Hook_V86_Int_Chain
    @@:
end macro

bios.has_counter:
	pushfd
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
	jz	.no
	mov	eax,1
	cpuid
	test	ecx,ecx
	jns	.no
	mov	eax,40000000h
	cpuid
	cmp	eax,40000003h
	jb	.no
	mov	eax,40000001h
	cpuid
	cmp	eax,'Hv#1'
	jne	.no
	mov	eax,40000003h
	cpuid
	test	al,2
	jz	.no
	clc
	ret
    .no:
	stc
	ret

; V86 general protection fault. EBX = VM, EBP -> client registers. Must preserve everything if it chains.
bios.on_gp:
	cld
	pushad
	movzx	esi,word [Client.cs]
	shl	esi,4
	add	esi,[Client.eip]
	cmp	word [esi],320Fh		; RDMSR
	jne	.chain
	mov	ecx,[Client.ecx]
	cmp	ecx,MSR_TIME
	jne	.chain
	rdmsr
	mov	[Client.eax],eax
	mov	[Client.edx],edx
	add	[Client.eip],2
	popad
	ret
    .chain:
	popad
	jmp	[bios.old_gp]

; INT 4Bh in V86 mode. EBX = VM, EBP -> client registers. Always returns carry set: pass it on.
bios.on_int4b:
	cld
	pushad
	mov	ax,word [Client.eax]
	cmp	ax,8105h
	je	.ours
	cmp	ax,8106h
	jne	.pass
    .ours:
if ~ defined TESTING			; -i "TESTING=1" also serves callers outside ROM, for test\hvtest.asm
	cmp	word [Client.cs],0E000h
	jb	.pass
end if
	movzx	esi,word [Client.es]		; ESI = linear address of the caller's descriptor
	shl	esi,4
	movzx	ecx,word [Client.edi]
	add	esi,ecx
	cld
	cmp	ax,8106h
	je	.unlock

	mov	[bios.lock_vm],ebx		; lock: remember the descriptor
	mov	[bios.lock_dds],esi
	mov	edi,bios.lock_copy
	mov	ecx,4
	rep	movsd
	jmp	.pass

    .unlock:
	cmp	[bios.lock_vm],ebx
	jne	.pass
	cmp	[bios.lock_dds],esi
	jne	.pass
	mov	[bios.lock_vm],0
	mov	edi,bios.lock_copy
	mov	ecx,10				; size, linear offset, segment
	repe	cmpsb
	je	.pass				; not damaged
	mov	esi,bios.lock_copy
	mov	eax,[bios.v86_copy]
	mov	edi,eax
	mov	ecx,4
	rep	movsd
	shr	eax,4				; the ROM saves and restores ES:DI around the call
	mov	word [Client.es],ax
	mov	word [Client.edi],0
    .pass:
	popad
	stc
	ret

align 4
bios.old_gp	dd 0
bios.v86_copy	dd 0				; linear address of 16 bytes that V86 code can see
bios.lock_vm	dd 0				; last lock: VM, address and contents of the descriptor
bios.lock_dds	dd 0
bios.lock_copy	dd 0,0,0,0
