; HVWIN.DRV - the Windows half of HYPERV.386, for what a virtual device cannot do by itself.
; Assemble with flat assembler g:  fasmg hvwin.asm hvwin.drv		(needs dev\include in INCLUDE)
; Install: copy to WINDOWS\SYSTEM and add  hvwin.drv  to the  drivers=  line under [boot] in SYSTEM.INI, after a space.
; HVOFF.COM belongs in the WINDOWS directory.
;
; It is an installable driver: Windows loads it at startup, before any program, and tells it when input starts and stops.
;	Mouse	  Windows hands every mouse movement to one function, mouse_event in USER, which also takes absolute
;		  positions. HYPERV.386 only needs to know where it is. mouse.drv stays as it is.
;	Pointer	  The host can draw it, always exactly under the user's hand. For that, SetCursor of the display driver
;		  jumps to set_cursor below while Windows runs.
;	Requests  HYPERV.386 posts a message. A hook sees it when some program - usually Program Manager - fetches it, and
;		  there, in the middle of nothing, all of Windows can be used.

include 'win16.inc'

library	'HVWIN','Hyper-V support'
import	KERNEL, GetCurrentTask, GetWindowsDirectory, lstrcat, GetModuleHandle, GetProcAddress, AllocSelector, PrestoChangoSelector, FreeSelector
import	USER, DefDriverProc, mouse_event=299, PostAppMessage, ExitWindowsExec, SetWindowsHookEx, UnhookWindowsHookEx, CallNextHookEx

HYPERV_DEVICE_ID = 4856h

HYPERV_MOUSE = 2			; services of HYPERV.386, in AX
HYPERV_POST = 3
HYPERV_POWER = 4
HYPERV_TIME = 5
HYPERV_POINTER = 6

DISPLAY_SETCURSOR = 102			; its number in every display driver

WM_HYPERV = 7E56h			; its message; the request is in wParam
REQUEST_SHUTDOWN = 1
REQUEST_RESTART = 2
REQUEST_TIME = 3

DRV_ENABLE = 2
DRV_DISABLE = 5
DRV_FREE = 6
DRV_EXITAPPLICATION = 0Ch
WH_GETMESSAGE = 3

segment CODE code preload fixed	; set_cursor is called by interrupts

  export DriverProc
  DriverProc:				; id (dword), driver (word), message (word), two parameters (dwords)
	push	bp
	mov	bp,sp
	push	si di ds
	mov	ax,DATA
	mov	ds,ax
	mov	ax,[bp+14]
	cmp	ax,DRV_ENABLE
	je	enable
	cmp	ax,DRV_DISABLE
	jne	@f
	jmp	disable
    @@:	cmp	ax,DRV_EXITAPPLICATION
	jne	@f
	jmp	program_ends
    @@:	cmp	ax,DRV_FREE
	jbe	accept
	invoke	DefDriverProc, word [bp+20]:word [bp+18], word [bp+16], ax, word [bp+12]:word [bp+10], word [bp+8]:word [bp+6]
	jmp	return

  enable:				; comes twice when Windows starts
	cmp	word [vxd+2],0
	jne	accept
	xor	di,di
	mov	es,di
	mov	ax,1684h
	mov	bx,HYPERV_DEVICE_ID
	int	2Fh
	mov	word [vxd],di
	mov	word [vxd+2],es
	mov	ax,es
	test	ax,ax
	jz	accept			; not there, or Windows runs in standard mode
	mov	dx,word [cs:event]
	mov	cx,word [cs:event+2]
	mov	ax,HYPERV_MOUSE
	call	far dword [vxd]
	invoke	SetWindowsHookEx, WH_GETMESSAGE, CODE:get_message, DATA, 0
	mov	word [hook],ax
	mov	word [hook+2],dx
  accept:
	mov	ax,1
	xor	dx,dx
  return:
	pop	ds di si
	pop	bp
	retf	16

  disable:
	cmp	word [vxd+2],0
	je	accept
	xor	cx,cx
	xor	dx,dx
	mov	ax,HYPERV_MOUSE
	call	far dword [vxd]
	call	no_post
	call	release_pointer
	mov	word [vxd+2],0
	mov	ax,word [hook]
	or	ax,word [hook+2]
	jz	accept
	invoke	UnhookWindowsHookEx, word [hook+2]:word [hook]
	jmp	accept

  program_ends:				; the one that gets our messages? Then the next one to fetch a message will
	invoke	GetCurrentTask
	cmp	ax,[task]
	jne	accept
	cmp	word [vxd+2],0
	je	accept
	call	no_post
	jmp	accept

  no_post:
	xor	bx,bx
	xor	cx,cx
	xor	dx,dx
	mov	[task],bx
	mov	ax,HYPERV_POST
	call	far dword [vxd]
	ret

  export get_message
  get_message:				; code (word), removed (word), MSG (far pointer)
	push	bp
	mov	bp,sp
	push	si di ds
	mov	ax,DATA
	mov	ds,ax
	cmp	[task],0
	je	first
  look:	cmp	word [bp+12],0		; HC_ACTION
	jne	pass
	test	word [bp+10],PM_REMOVE
	jz	pass
	les	bx,[bp+6]
	cmp	word [es:bx+2],WM_HYPERV
	jne	pass
	cmp	word [es:bx],0		; posted to the task, not to a window
	jne	pass
	mov	word [es:bx+2],0
	mov	ax,[es:bx+4]
	call	request
  pass:	invoke	CallNextHookEx, word [hook+2]:word [hook], word [bp+12], word [bp+10], word [bp+8]:word [bp+6]
	pop	ds di si
	pop	bp
	retf	8

  first:				; the first program that fetches a message will get ours too
	cmp	word [vxd+2],0
	je	look
	invoke	GetCurrentTask
	mov	[task],ax
	mov	bx,ax
	mov	dx,word [cs:post]
	mov	cx,word [cs:post+2]
	mov	ax,HYPERV_POST
	call	far dword [vxd]
	call	take_pointer
	jmp	look

  take_pointer:
	cmp	word [pointer.alias],0
	jne	.done
	xor	di,di
	mov	es,di
	mov	ax,HYPERV_POINTER
	call	far dword [vxd]
	test	ax,ax
	jz	.done			; the host cannot
	invoke	GetModuleHandle, far driver
	test	ax,ax
	jz	.done
	invoke	GetProcAddress, ax, 0, DISPLAY_SETCURSOR
	mov	word [pointer.code],ax
	mov	word [pointer.code+2],dx
	or	ax,dx
	jz	.done
	les	bx,[pointer.code]
	cmp	byte [es:bx],0B8h	; MOV AX,data segment: Windows has filled that in. Drawing routines read it from here,
	jne	.done			; so it has to stay; the jump goes behind it
	invoke	AllocSelector, 0	; to write there
	mov	[pointer.alias],ax
	test	ax,ax
	jz	.done
	invoke	SetCursor, 0		; the display driver removes its pointer
	push	ax
	mov	si,pointer.jump
	call	swap_code
	pop	ax
	invoke	SetCursor, ax
    .done:
	ret

  release_pointer:			; the display driver draws it again
	cmp	word [pointer.alias],0
	je	.done
	cmp	[pointer.taken],0
	je	@f
	mov	si,pointer.original
	call	swap_code
    @@:	invoke	FreeSelector, [pointer.alias]
	mov	word [pointer.alias],0
	xor	di,di
	mov	es,di
	mov	ax,HYPERV_POINTER
	call	far dword [vxd]
    .done:
	ret

  swap_code:				; SI -> 5 bytes for the display driver's SetCursor, behind its first instruction. When the
	push	es			; jump goes in, the original goes to pointer.original
	push	di ax bx cx dx
	invoke	PrestoChangoSelector, word [pointer.code+2], [pointer.alias]	; every time: the code may have moved
	mov	di,word [pointer.code]
	add	di,3
	mov	es,[pointer.alias]
	cli
	cmp	si,pointer.jump
	jne	@f
	mov	ax,[es:di]
	mov	word [pointer.original],ax
	mov	ax,[es:di+2]
	mov	word [pointer.original+2],ax
	mov	al,[es:di+4]
	mov	[pointer.original+4],al
	mov	[pointer.taken],1
    @@:	mov	ax,[si]
	mov	[es:di],ax
	mov	ax,[si+2]
	mov	[es:di+2],ax
	mov	al,[si+4]
	mov	[es:di+4],al
	sti
	pop	dx cx bx ax di
	pop	es
	ret

  set_cursor:				; shape (far pointer or 0)
	sub	sp,4
	push	bp
	mov	bp,sp
	push	si di ds es
	mov	ax,DATA
	mov	ds,ax
	les	di,[bp+10]
	mov	ax,HYPERV_POINTER
	call	far dword [vxd]
	test	ax,ax
	jz	.cannot
	pop	es ds di si
	pop	bp
	add	sp,4
	mov	ax,1
	retf	4
    .cannot:				; the display driver does it from now on
	mov	si,pointer.original
	call	swap_code
	mov	[pointer.taken],0
	xor	di,di
	mov	es,di
	mov	ax,HYPERV_POINTER
	call	far dword [vxd]
	mov	ax,word [pointer.code]
	mov	[bp+2],ax
	mov	ax,word [pointer.code+2]
	mov	[bp+4],ax
	pop	es ds di si
	pop	bp
	retf				; to SetCursor

  request:
	cmp	ax,REQUEST_TIME
	jne	@f
	jmp	set_time
    @@:	mov	word [arguments],'R'	; for HVOFF: restart
	cmp	ax,REQUEST_RESTART
	je	leave_windows
	cmp	ax,REQUEST_SHUTDOWN
	jne	.done
	mov	ax,HYPERV_POWER
	call	far dword [vxd]
	test	ax,ax
	jz	.unknown
	push	di cx dx si bx
	mov	di,arguments
	pop	ax			; port, value, port to turn ACPI on, value, second port, value
	call	hex
	pop	si dx
	mov	al,dh
	xor	ah,ah
	call	hex
	mov	ax,si
	call	hex
	pop	cx ax
	call	hex
	mov	ax,cx
	call	hex
	mov	al,dl
	xor	ah,ah
	call	hex
	mov	byte [di],0
	jmp	leave_windows
    .unknown:
	mov	word [arguments],'?'	; HVOFF will say that it is safe to turn off
	jmp	leave_windows
    .done:
	ret

  hex:					; AX -> 4 digits at DI
	push	cx ds
	pop	es
	cld
	mov	cx,4
    .digit:
	rol	ax,4
	push	ax
	and	al,0Fh
	cmp	al,10
	sbb	al,69h
	das
	stosb
	pop	ax
	loop	.digit
	pop	cx
	ret

  leave_windows:			; every program is asked first, and may refuse. Then HVOFF runs in DOS
	invoke	GetWindowsDirectory, far path, 128
	invoke	lstrcat, far path, far hvoff
	invoke	ExitWindowsExec, far path, far arguments
	ret

  set_time:
	mov	ax,HYPERV_TIME
	call	far dword [vxd]
	test	ax,ax
	jz	.done
	mov	[date.year],cx
	mov	[date.day],dx
	mov	[date.time],bx
	mov	[date.second],si
	mov	ah,2Ah
	int	21h
	cmp	cx,[date.year]
	jne	.set
	cmp	dx,[date.day]
	jne	.set
	mov	ah,2Ch
	int	21h			; CH = hour, CL = minute, DH = second
	mov	al,60
	mul	ch
	xor	ch,ch
	add	ax,cx
	mov	bx,ax			; minutes here
	mov	al,60
	mul	byte [date.time+1]
	mov	cl,byte [date.time]
	add	ax,cx			; minutes there
	sub	ax,bx
	cmp	ax,1			; more than a minute apart?
	jg	.set
	cmp	ax,-1
	jl	.set
	mov	cl,60
	imul	cl
	add	ax,[date.second]
	mov	dl,dh
	xor	dh,dh
	sub	ax,dx			; seconds that this clock is behind
	inc	ax
	cmp	ax,2
	jbe	.done			; one second does not matter
    .set:
	mov	cx,[date.year]
	mov	dx,[date.day]
	mov	ah,2Bh
	int	21h
	mov	cx,[date.time]
	mov	dh,byte [date.second]
	xor	dl,dl
	mov	ah,2Dh
	int	21h
    .done:
	ret

  align	2
  event	dd mouse_event
  post	dd PostAppMessage

segment DATA data preload fixed

  vxd	dd 0				; entry of HYPERV.386
  hook	dd 0
  task	dw 0				; who gets our messages
  date.year dw 0
  date.day dw 0				; month, day
  date.time dw 0			; hour, minute
  date.second dw 0
  pointer.code dd 0			; SetCursor of the display driver
  pointer.alias dw 0			; to write to it; not 0 = this has been done
  pointer.taken db 0
  pointer.original db 5 dup 0
  pointer.jump db 0EAh
		dw set_cursor, CODE
  driver db 'DISPLAY',0
  hvoff	db '\HVOFF.COM',0
  arguments db 32 dup 0
  path	db 144 dup 0
