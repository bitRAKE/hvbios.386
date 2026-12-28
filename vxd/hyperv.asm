; HYPERV.386 - one driver for Windows 3.1x in 386 enhanced mode under Hyper-V (generation 1 VM).
; Assemble with flat assembler g:  fasmg hyperv.asm hyperv.386
; Install: copy to WINDOWS\SYSTEM and add  device=hyperv.386  to [386Enh] in SYSTEM.INI, in place of hvbios.386.
;
; It is meant to grow. Each part is a file in hyperv\ :
;	bios.inc	what the BIOS needs, including reference-counter detection
;	vmbus.inc	hypercalls and VMBus, which every device below uses
;	channel.inc	the ring buffers between a device and the host
;	devices.inc	the list of devices, and the timer that serves them
;	mouse.inc	the mouse
;	video.inc	the screen
;	services.inc	shutdown, time sync, heartbeat
;	power.inc	how to turn this computer off
;	windows.inc	requests to Windows; HVWIN.DRV answers them
;	fake.inc	a host for tests in an emulator
;	log.inc		messages, shown by HVINFO.COM

include 'cpu/p5.inc'
include 'macro/@@.inc'
include 'include/vxd.inc'

HYPERV_DEVICE_ID = 4856h		; 'HV'. Not registered with anyone; programs find the driver by it

macro align? boundary*
	db	(-($-LE.image)) and (boundary-1) dup 90h
end macro

macro pause?
	db	0F3h,90h
end macro

vxd 'HYPERV', HYPERV_DEVICE_ID, 1, control, api, pm_api	; order 1: right after the kernel, before anything uses the disk

; Windows may call the driver from an interrupt, with the direction flag as the interrupted code had it: every procedure
; that Windows calls starts with CLD.

control:
	cld
	cmp	eax,Device_Init
	je	device_init
	cmp	eax,Init_Complete
	je	init_complete
	cmp	eax,Set_Device_Focus
	je	set_focus
	cmp	eax,Begin_Message_Mode	; Windows writes a message on the screen of the BIOS
	je	message_mode
	cmp	eax,End_Message_Mode
	je	message_mode_ends
	cmp	eax,Sys_VM_Terminate
	je	windows_gone
	cmp	eax,System_Exit
	je	stop
	cmp	eax,Sys_Critical_Exit
	je	stop
	cmp	eax,Device_Reboot_Notify
	je	stop
	clc
	ret

device_init:
	pushad
	bios.init
	video.init
	vmbus.init
	popad
	clc
	ret

init_complete:
	pushad
	log.init
	sayline 'HYPERV.386'
	vmbus.start
	popad
	clc
	ret

set_focus:				; EBX = VM, EDX = device, 0 for all
	test	edx,edx
	jz	@f
	cmp	edx,VMD
	jne	.not_mouse
    @@:	mov	[mouse.focus],ebx
    .not_mouse:
	test	edx,edx
	jz	@f
	cmp	edx,VDD
	jne	.other
    @@:	call	video.focus
    .other:
	clc
	ret

message_mode:
	call	video.hide
	clc
	ret

message_mode_ends:
	call	video.update
	clc
	ret

windows_gone:
	mov	[mouse.target],0
	mov	[windows.task],0
	clc
	ret

stop:
	pushad
	call	vmbus.stop
	popad
	clc
	ret

; For DOS programs: INT 2Fh, AX=1684h, BX=HYPERV_DEVICE_ID returns the address to call in ES:DI.
;	AX=0	returns AX = version
;	AX=1	copies the log from offset DX to ES:DI, at most CX bytes; returns AX = number of bytes
api:
	cld
	mov	eax,[Client.eax]
	test	ax,ax
	jz	.version
	cmp	ax,1
	je	.log
	ret
    .version:
	mov	word [Client.eax],100h
	ret
    .log:
	mov	esi,[log.buffer]
	movzx	edx,word [Client.edx]
	movzx	ecx,word [Client.ecx]
	mov	eax,[log.used]
	sub	eax,edx
	jae	@f
	xor	eax,eax
    @@:	cmp	ecx,eax
	jb	@f
	mov	ecx,eax
    @@:	mov	word [Client.eax],cx
	add	esi,edx
	movzx	edi,word [Client.es]
	shl	edi,4
	movzx	eax,word [Client.edi]
	add	edi,eax
	cld
	rep	movsb
	ret

; For HVWIN.DRV, the same way from a Windows program:
;	AX=0	returns AX = version
;	AX=2	mouse events go to the function at CX:DX from now on, 0 for none; returns AX = 1 if there is a mouse
;	AX=3	requests go to task BX, through the PostAppMessage at CX:DX; 0 for none
;	AX=4	how to turn the computer off: see power.report
;	AX=5	the time of the host: see time.report
;	AX=6	the pointer has the shape at ES:DI, 0 for none; returns AX = 1 if the host draws it, 0 if it cannot
; AX=7/8/9 are reserved for optional socket builds. See hyperv/socket.inc.
pm_api:
	cld
if defined SERIAL
	cmp	word [Client.eax],6	; pointer and stream traffic are too frequent to log
	jae	@f
	push	eax
	say	'Windows asks '
	mov	ax,word [Client.eax]
	call	log.hex16
	say	' '
	mov	ax,word [Client.ebx]
	call	log.hex16
	say	' '
	mov	ax,word [Client.ecx]
	call	log.hex16
	say	' '
	mov	ax,word [Client.edx]
	call	log.hex16
	sayline
	pop	eax
    @@:
end if
	mov	eax,[Client.eax]
	test	ax,ax
	jz	api.version
	VMMcall Get_Cur_VM_Handle
	mov	eax,ebx
	VMMcall Get_Sys_VM_Handle
	cmp	eax,ebx
	jne	.done
	mov	ax,word [Client.eax]
	cmp	ax,4
	je	power.report
	cmp	ax,5
	je	time.report
	cmp	ax,6
	je	video.point
if defined HVSOCK
	cmp	ax,7
	je	sock.win
	cmp	ax,8
	je	sock.win
	cmp	ax,9
	je	sock.win
end if
	sub	ax,2
	cmp	ax,1
	ja	.done
	mov	eax,[Client.ecx]
	shl	eax,16
	mov	ax,word [Client.edx]
	cmp	word [Client.eax],3
	je	.post
	call	mouse.attach
	mov	word [Client.eax],ax
    .done:
	ret
    .post:
	movzx	ebx,word [Client.ebx]
	jmp	windows.attach

include 'hyperv/bios.inc'
include 'hyperv/log.inc'
if defined FAKE
	include 'hyperv/fake.inc'
end if
include 'hyperv/vmbus.inc'
include 'hyperv/channel.inc'
include 'hyperv/devices.inc'
if defined HVSOCK
	include 'hyperv/socket.inc'
end if
include 'hyperv/windows.inc'
include 'hyperv/mouse.inc'
include 'hyperv/video.inc'
include 'hyperv/services.inc'
include 'hyperv/power.inc'
