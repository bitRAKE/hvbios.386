; HVDOS.COM - MS-DOS 6.22 personality of the unified driver, for a single
; processor Gen 1 guest with HIMEM.SYS. Keeps the BIOS keyboard and video.
include 'cpu/p5.inc'
include 'macro/@@.inc'
include 'macro/struct.inc'
include 'macro/proc32.inc'
include 'dos.inc'
include 'pm386.inc'
DOS_GUEST = 1
HYPERV_DEVICE_ID = 4856h
macro gap?
end macro
macro pause?
	db	0F3h,90h
end macro
macro align? n*
	db	(-$) and (n-1) dup 0
end macro
use16
org 100h
	jmp	install
align 8
gdt:	dq 0
code32	descriptor 0FFFFh,0,0,9Ah,0CFh,0
data32	descriptor 0FFFFh,0,0,92h,0CFh,0
code16	descriptor 0FFFFh,0,0,9Ah,0,0
data16	descriptor 0FFFFh,0,0,92h,0,0
gdtr	table_ptr $-gdt-1,0
previous table_ptr 0,0
dos.base dd 0
caller_sp dd 0
caller_ss dw 0
old_tick dd 0
old_idle dd 0
old_mux dd 0
old_mouse dd 0
xms_entry dd 0
handle	dw 0
shell	dw 0
busy	db 0
sleeping db 0
resume	db 0
dos.set_clock db 0
dos.idle db 0
dos.action db 0
dos.log	db LOG_SIZE dup 0
virtual at $
  Client:
	.eax dd ?
	.ebx dd ?
	.ecx dd ?
	.edx dd ?
	.esi dd ?
end virtual
	dd 5 dup 0
; Interrupt and mode-switch frames cannot use the 32-bit procedure ABI.
; On entry SI is the required near procedure, interrupts masked. The timer
; and foreground calls use the same private stack under the busy flag.
enter_pm:
	pushad
	push	ds es
	push	cs
	pop	ds
	cld
	mov	[caller_sp],esp
	mov	[caller_ss],ss
	mov	ax,cs
	mov	ss,ax
	mov	esp,stack_end
	movzx	esi,si
	mov	al,80h
	out	70h,al
	db	66h
	sgdt	[previous]
	lgdt	[gdtr]
	mov	eax,cr0
	or	al,1
	mov	cr0,eax
	jmp	8:protected
use32
protected:
	mov	ax,16
	mov	ds,ax
	mov	es,ax
	mov	ss,ax
	call	esi
	jmp	24:leave_pm
use16
leave_pm:
	mov	ax,32
	mov	ds,ax
	mov	es,ax
	mov	ss,ax
	mov	eax,cr0
	and	al,0FEh
	mov	cr0,eax
	db	0EAh
	dw	real
real_cs dw 0
real:
	push	cs
	pop	ds
	db	66h
	lgdt	[previous]
	mov	ss,[caller_ss]
	mov	esp,[caller_sp]
	mov	al,0Dh
	out	70h,al
	pop	es ds
	popad
	ret

use32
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
include 'hyperv/mouse.inc'
include 'hyperv/services.inc'
include 'hyperv/power.inc'

dos_start:
	log.init
	mov	[log.buffer],dos.log
	sayline 'HVDOS.COM - DOS 6.22'
	call	reset_channels
if defined SERIAL
	say	'XMS '
	mov	eax,[vmbus.phys]
	call	log.hex32
	sayline
end if
	vmbus.start
if defined FAKE
	call	poll.tick		; finish synthetic HID negotiation before hooking INT 33h
end if
	ret

reset_channels:
	mov	edi,[vmbus.pages]
	call	clear_pages
	xor	eax,eax
	mov	[vmbus.offers],eax
	mov	[poll.stopping],al
	mov	[mouse.head],eax
	mov	[mouse.queued],eax
	mov	[mouse.buttons],eax
	mov	[mouse.ready],al
	mov	[mouse.accepted],al
	mov	[mouse.target],1
	mov	[time.zone_known],al
	mov	[time.asked],eax
	mov	[dos.set_clock],al
	mov	[dos.action],al
	mov	[dos.idle],al
	mov	esi,devices.list
    .next:
	lodsd
	test	eax,eax
	jz	.connect
	mov	[eax+CHANNEL.number],0
	mov	[eax+CHANNEL.open],0
	mov	[eax+CHANNEL.shared],0
	mov	[eax+CHANNEL.notify],0
	mov	[eax+CHANNEL.chosen],0
	mov	edi,[eax+CHANNEL.retry]
	test	edi,edi
	jz	.next
	mov	dword [edi],0
	jmp	.next
    .connect:
	ret


; EDI points at the locked, page-aligned XMS block.
proc clear_pages
	mov	ecx,HV_PAGES*1024
	xor	eax,eax
	rep	stosd
	ret
endp

dos.shutdown:
	cmp	[dos.idle],0		; only while COMMAND.COM is waiting at the prompt
	je	shutdown.handle.failed
	mov	eax,[SERVICE.how]
	shr	eax,1
	cmp	eax,1
	ja	shutdown.handle.failed
	je	.ok
	cmp	[power.known],1
	jne	shutdown.handle.failed
	cmp	[power.port_a],0
	je	shutdown.handle.failed
    .ok:
	inc	eax
	mov	[dos.action],al
	ret
dos_tick:
	call	poll.tick
	cmp	[dos.idle],0
	je	@f
	dec	[dos.idle]
    @@:	cmp	[dos.set_clock],0
	je	@f
	call	time.report
    @@:	ret

use16
include 'dos/mouse.inc'
include 'dos/hooks.inc'
align 4
	db 2048 dup 0
stack_end:
resident_end:
assert resident_end < 0F000h
include 'dos/install.inc'
