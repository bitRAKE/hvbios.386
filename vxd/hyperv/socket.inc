; Guest-initiated AF_HYPERV stream, opened once at VMBus startup.
; TX is nonblocking, RX is deliberately limited to small host replies.
include 'wire.inc'
SOCK_MAX = 1024
SOCK_RX = 256
	gap
sock.connect:
	mov	[sock.closed],0
	mov	[sock.count],0
	mov	[sock.head],0
	mov	ecx,MSR_TIME
	rdmsr
	or	eax,80000000h
	mov	[sock.endpoint],eax
	mov	eax,MSG_TL_CONNECT_REQUEST
	call	vmbus.begin
	add	edi,8
	mov	esi,sock.endpoint
	mov	ecx,8			; guest endpoint followed by host service
	rep	movsd
	mov	[sock.pending],1
	mov	ecx,40
	call	vmbus.post
	jc	.fail
	mov	eax,MSG_OFFER
	call	vmbus.wait
	jc	.fail
	mov	[sock.pending],0
	mov	ebx,sock.channel
	call	channel.open
	jc	.fail
	sayline 'HVS connected'
	ret
    .fail:
	mov	[sock.pending],0
	sayline 'HVS unavailable'
	ret

sock.offered:				; TLNPI offers belong to individual connections
	cmp	[sock.pending],1
	jne	.done
	cmp	byte [esi+OFFER.user+4],0
	jne	.done
	push	esi
	add	esi,OFFER.class
	mov	edi,sock.service
	mov	ecx,4
	repe	cmpsd
	pop	esi
	jne	.done
	push	esi
	add	esi,OFFER.instance
	mov	edi,sock.endpoint
	mov	ecx,4
	repe	cmpsd
	pop	esi
	jne	.done
	mov	eax,[esi+OFFER.channel]
	test	eax,eax
	jz	.done
	cmp	eax,4000h
	jae	.done
	mov	[sock.channel+CHANNEL.number],eax
	mov	eax,[esi+OFFER.connection]
	mov	[sock.channel+CHANNEL.connection],eax
    .done:
	ret

sock.handle:
	cmp	[ring.length],8
	jb	.close
	cmp	[ring.contents],PIPE_DATA
	jne	.close
	mov	ecx,[ring.contents+4]
	test	ecx,ecx			; EOF
	jz	.close
	mov	eax,SOCK_RX
	sub	eax,[sock.count]
	cmp	ecx,eax
	ja	.close
	lea	eax,[ecx+8]
	cmp	eax,[ring.length]
	ja	.close
	mov	esi,ring.contents+8
	mov	edi,[sock.head]
	add	edi,[sock.count]
	add	[sock.count],ecx
    .append:
	and	edi,SOCK_RX-1
	lodsb
	mov	[sock.rx+edi],al
	inc	edi
	loop	.append
	ret
    .close:
	mov	[sock.closed],1
	ret

; AX=7 send CX bytes from ES:DI. 1 queued, 0 retry, FFFFh unavailable.
; AX=8 read one byte, 100h empty, FFFFh EOF. AX=9 connection signature.
; Called with interrupts masked on the supported uniprocessor guest.
sock.api:
	cld
	mov	ebx,sock.channel
	cmp	ax,8
	jne	.open
	cmp	[sock.count],0
	je	.open
	mov	edi,[sock.head]
	movzx	eax,byte [sock.rx+edi]
	inc	edi
	and	edi,SOCK_RX-1
	mov	[sock.head],edi
	dec	[sock.count]
	ret
    .open:
	cmp	[ebx+CHANNEL.open],1
	jne	.offline
	cmp	[sock.closed],0
	jne	.offline
	cmp	ax,9
	je	.signature
	cmp	ax,8
	je	.empty
	test	ecx,ecx
	jz	.offline
	cmp	ecx,SOCK_MAX
	ja	.offline
	mov	[sock.tx+4],ecx
	mov	edi,sock.tx+8
	rep	movsb
	mov	ecx,[sock.tx+4]
	add	ecx,8
	mov	esi,sock.tx
	xor	edx,edx
	push	dword [ring.number]
	push	dword [ring.number+4]
	mov	[ring.number],edx
	mov	[ring.number+4],edx
	call	channel.send
	pop	dword [ring.number+4]
	pop	dword [ring.number]
	setnc	al
	movzx	eax,al
	ret
    .signature:
	mov	eax,5348h
	ret
    .empty:
	mov	eax,100h
	ret
    .offline:
	mov	eax,0FFFFh
	ret

if defined DOS_GUEST
sock.dos32:
	movzx	eax,[sock.op]
	movzx	ecx,cx
	movzx	esi,di
	movzx	ebx,[sock.seg]
	shl	ebx,4
	add	esi,ebx
	sub	esi,[dos.base]
	call	sock.api
	mov	[sock.result],ax
	ret
use16
sock.dos:
	pushf
	cli
	cmp	[cs:busy],0
	jne	.reject
	cmp	[cs:sleeping],0
	jne	.reject
	mov	[cs:sock.op],ax
	smsw	ax
	test	al,1
	jnz	.reject
	mov	[cs:busy],1
	mov	[cs:sock.seg],es
	push	si
	mov	si,sock.dos32
	call	enter_pm
	pop	si
	mov	ax,[cs:sock.result]
	mov	[cs:busy],0
	popf
	retf
    .reject:
	mov	ax,0FFFFh
	popf
	retf
sock.op dw 0
sock.seg dw 0
sock.result dw 0
use32
else
sock.win:
	pushfd
	cmp	word [Client.eax],7
	jne	.invoke
	movzx	ecx,word [Client.ecx]
	movzx	edx,word [Client.edi]
	lea	edx,[edx+ecx-1]
	cmp	edx,0FFFFh
	ja	.invalid
	mov	ax,word [Client.es]
	verr	ax
	jnz	.invalid
	lsl	eax,ax
	jnz	.invalid
	cmp	edx,eax
	ja	.invalid
	mov	ax,(Client.es - Client.edi) shl 8
	VMMcall Map_Flat
	cmp	eax,-1
	je	.invalid
	mov	esi,eax
    .invoke:
	cli
	movzx	eax,word [Client.eax]
	movzx	ecx,word [Client.ecx]
	call	sock.api
	jmp	.store
    .invalid:
	mov	eax,0FFFFh
    .store:
	mov	word [Client.eax],ax
	popfd
	ret
end if

align 4
sock.endpoint:
	service_guid
sock.service:
	service_guid
sock.channel:
	service_guid
	dd 0,0,HV_SOCKET,6000h,sock.handle,0,0,0,0,0
	dd 0,0,0,0
sock.tx dd PIPE_DATA,0
	db SOCK_MAX dup 0
sock.count dd 0
sock.head dd 0
sock.rx db SOCK_RX dup 0
sock.closed db 0
sock.pending db 0

