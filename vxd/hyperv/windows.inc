; Asking Windows for something. HVWIN.DRV, loaded by Windows, is the other end; see hvwin.asm.
;
; Only a few functions of Windows may be called in the middle of whatever it is doing. PostAppMessage is one of them, so
; a request becomes a message, and HVWIN.DRV acts on it when Program Manager fetches it.

WINDOWS_SHUTDOWN = 1
WINDOWS_RESTART	= 2
WINDOWS_TIME	= 3
WINDOWS_REQUESTS = 3

WM_HYPERV	= 7E56h

macro into_windows			; from here on code of Windows can be run in the system VM
	sub	esp,Client.size
	mov	edi,esp
	VMMcall Save_Client_State
	VMMcall Begin_Nest_Exec
	VMMcall Begin_Use_Locked_PM_Stack
end macro

macro out_of_windows
	VMMcall End_Use_Locked_PM_Stack
	VMMcall End_Nest_Exec
	mov	esi,esp
	VMMcall Restore_Client_State
	add	esp,Client.size
end macro

	gap
windows.schedule:			; ESI = what to call in the system VM, when it can take an interrupt
	pushad
	VMMcall Get_Sys_VM_Handle
	mov	eax,Low_Pri_Device_Boost
	mov	ecx,PEF_Wait_For_STI+PEF_Wait_Not_Crit+PEF_Always_Sched
	xor	edx,edx
	VMMcall Call_Priority_VM_Event
	popad
	ret

windows.retry:				; re-arm deferred work only on the next poll
	pushad
	jmp	windows.ask.check

windows.ask:				; EAX = request. Waits until Windows is there
	pushad
	mov	byte [windows.attempts+eax],16
	bts	[windows.wanted],eax
    .check:
	cmp	[windows.wanted],0
	je	.done
	cmp	[windows.task],0
	je	.done
	cmp	[windows.pending],0
	jne	.done
	mov	[windows.pending],1
	mov	esi,windows.deliver
	call	windows.schedule
    .done:
	popad
	ret

windows.deliver:			; EBX = system VM, EBP -> its registers
	cld
	pushad
	cmp	[windows.task],0
	je	.done
	into_windows
	mov	ebx,1
    .next:
	btr	[windows.wanted],ebx
	jnc	.not_wanted
	iterate argument, [windows.task], WM_HYPERV, ebx, 0, 0	; task, message, request, 0:0
		mov	eax,argument
		VMMcall Simulate_Push
	end iterate
	movzx	ecx,word [windows.post+2]
	movzx	edx,word [windows.post]
	VMMcall Simulate_Far_Call
	VMMcall Resume_Exec
	cmp	word [Client.eax],0
	jne	.not_wanted
	dec	byte [windows.attempts+ebx]
	jz	.lost
	bts	[windows.wanted],ebx
	jmp	.not_wanted
    .lost:
	sayline 'Windows message queue unavailable'
    .not_wanted:
	inc	ebx
	cmp	ebx,WINDOWS_REQUESTS
	jbe	.next
	out_of_windows
    .done:
	mov	[windows.pending],0
	popad
	ret

windows.attach:				; EAX = selector:offset of PostAppMessage, EBX = task; 0 for none
	mov	[windows.post],eax
	mov	[windows.task],ebx
	pushad
	jmp	windows.ask.check

align 4
windows.post	dd 0
windows.task	dd 0
windows.wanted	dd 0
windows.pending	dd 0
windows.attempts db WINDOWS_REQUESTS+1 dup 0
