; TOUR - what programming for Windows 3.1 was like, shown by a program that does it.
;	fasmg tour.asm tour.exe
; Start it twice and compare the two windows. Then try the Demo menu while both are running.

include 'win16.inc'

program 'TOUR','A tour of 16-bit Windows'
entry	CODE:start
heap	1024
stack	8192

ID_ICON  = 1
ID_MENU  = 1
ID_ABOUT = 1
CM_HOG	 = 101
CM_SHARE = 102
CM_EXIT  = 103
CM_ABOUT = 201

; A segment holds at most 64 KB; big programs were cut into many. Windows loads a DISCARDABLE segment when it is needed
; and throws it away when memory runs low, because it can always read it from the EXE again.
segment CODE code preload discardable

  quit:
	mov	ax,4CFFh
	int	21h

  start:
	; Registers on entry are the program's whole world: InitTask turns them into
	; DI = this instance, SI = previous instance, ES:BX = command line, DX = how to show the window.
	invoke	InitTask
	test	ax,ax
	jz	quit
	mov	[instance],di
	mov	[previous],si
	mov	[show],dx
	invoke	WaitEvent, 0
	invoke	InitApp, [instance]
	test	ax,ax
	jz	quit

	; All copies of a program share its code, and its window classes. Only the first copy registers them.
	cmp	[previous],0
	jne	registered
	mov	ax,[instance]
	mov	[wc.instance],ax
	invoke	LoadIcon, [instance], long ID_ICON
	mov	[wc.icon],ax
	invoke	LoadCursor, 0, long IDC_ARROW
	mov	[wc.cursor],ax
	; A far pointer to our data cannot be written down in advance: every copy has its own data segment.
	mov	[wc.menu],ID_MENU
	mov	[wc.class],class
	mov	[wc.class+2],ds
	invoke	RegisterClass, far wc
	test	ax,ax
	jnz	registered
	jmp	quit
  registered:

	invoke	CreateWindow, far class, far title, long WS_OVERLAPPEDWINDOW,\
			CW_USEDEFAULT, CW_USEDEFAULT, 500, 330, 0, 0, [instance], long 0
	test	ax,ax
	jnz	@f
	jmp	quit
@@:	mov	[window],ax
	invoke	ShowWindow, [window], [show]
	invoke	UpdateWindow, [window]

	; GetMessage is where Windows switches to other programs. There are no threads and no time slices between Windows
	; programs: whoever is running keeps the CPU until it asks for its next message.
  next_message:
	invoke	GetMessage, far message, 0, 0, 0
	test	ax,ax
	jz	finished
	add	word [messages],1
	adc	word [messages+2],0
	invoke	TranslateMessage, far message
	invoke	DispatchMessage, far message
	jmp	next_message
  finished:
	mov	al,byte [message.wparam]
	mov	ah,4Ch
	int	21h

; ---- the main window ----------------------------------------------------------------------------

; Arguments were pushed left to right, so the last one is nearest to the return address.
wnd.lparam equ bp+6
wnd.wparam equ bp+10
wnd.msg    equ bp+12
wnd.window equ bp+14

messages_table:
	dw	WM_PAINT, MainWindow.paint
	dw	WM_TIMER, MainWindow.timer
	dw	WM_COMMAND, MainWindow.command
	dw	WM_CREATE, MainWindow.create
	dw	WM_DESTROY, MainWindow.destroy
	dw	0, MainWindow.default
commands_table:
	dw	CM_HOG, MainWindow.hog
	dw	CM_SHARE, MainWindow.share
	dw	CM_ABOUT, MainWindow.about
	dw	CM_EXIT, MainWindow.exit
	dw	0, MainWindow.zero

callback MainWindow
	mov	ax,[wnd.msg]
	mov	bx,messages_table
  .find:					; AX = value to look for, BX = table
	cmp	word [cs:bx],0
	je	.found
	cmp	[cs:bx],ax
	je	.found
	add	bx,4
	jmp	.find
  .found:
	jmp	word [cs:bx+2]

  .default:
	invoke	DefWindowProc, word [wnd.window], word [wnd.msg], word [wnd.wparam], word [wnd.lparam+2]:word [wnd.lparam]
	jmp	.done				; the answer is in DX:AX

  .create:
	; Timers were scarce: 32 for the whole system. A careful program checks the result.
	invoke	SetTimer, word [wnd.window], 1, 500, long 0
	test	ax,ax
	jz	@f
	jmp	.zero
@@:	mov	ax,-1				; WM_CREATE: -1 cancels the window
	cwd
	jmp	.done

  .timer:
	inc	[ticks]
	invoke	InvalidateRect, word [wnd.window], long 0, 0
	jmp	.zero

  .paint:
	call	paint
	jmp	.zero

  .destroy:
	invoke	KillTimer, word [wnd.window], 1
	invoke	PostQuitMessage, 0
	jmp	.zero

  .command:
	mov	ax,[wnd.wparam]
	mov	bx,commands_table
	jmp	.find

  .exit:
	invoke	DestroyWindow, word [wnd.window]
	jmp	.zero

  .hog:
	; The whole of Windows waits for us now. Other windows do not repaint and menus do not open.
	invoke	LoadCursor, 0, long IDC_WAIT
	invoke	SetCursor, ax
	push	ax
	invoke	GetTickCount
	mov	[began],ax
    .busy:
	invoke	GetTickCount
	sub	ax,[began]
	cmp	ax,3000
	jb	.busy
	invoke	SetCursor			; the old cursor is still on the stack
	jmp	.zero

  .share:
	; The same wait, but with a look at the message queue in every round: PeekMessage lets the others run.
	cmp	[sharing],0
	je	@f				; the menu works while we are in here, so we can be called again
	jmp	.zero
@@:	mov	[sharing],1
	invoke	GetTickCount
	mov	[began],ax
    .polite:
	invoke	PeekMessage, far message, 0, 0, 0, PM_REMOVE
	test	ax,ax
	jz	.no_message
	cmp	[message.msg],12h		; WM_QUIT belongs to the main loop: put it back and leave
	je	.quit_seen
	invoke	TranslateMessage, far message
	invoke	DispatchMessage, far message
    .no_message:
	invoke	GetTickCount
	sub	ax,[began]
	cmp	ax,3000
	jb	.polite
	mov	[sharing],0
	jmp	.zero
    .quit_seen:
	invoke	PostQuitMessage, [message.wparam]
	jmp	.zero

  .about:
	; Windows needs an address that also carries our data segment. MakeProcInstance builds a few bytes of code that load
	; AX with it and jump to the real function.
	invoke	MakeProcInstance, CODE:AboutBox, [instance]
	mov	[thunk],ax
	mov	[thunk+2],dx
	invoke	DialogBox, [instance], long ID_ABOUT, word [wnd.window], dx:ax
	invoke	FreeProcInstance, [thunk+2]:[thunk]

  .zero:
	xor	ax,ax
	cwd
  .done:
endcallback 10

; ---- painting -----------------------------------------------------------------------------------

macro line format, bytes:0, arguments&
	match any, arguments
		cinvoke 8+bytes, wsprintf, far buffer, far format, arguments
	else
		cinvoke 8, wsprintf, far buffer, far format
	end match
	call	show_line
end macro

paint:
	invoke	BeginPaint, word [wnd.window], far ps
	mov	[dc],ax
	invoke	GetTextMetrics, ax, far metrics
	invoke	GetSysColor, COLOR_WINDOW	; users chose their own colours, so ask
	invoke	SetBkColor, [dc], dx:ax
	mov	[y],8

	invoke	GetVersion			; AL.AH = Windows, DH.DL = DOS
	mov	bl,al
	xor	bh,bh
	mov	[a],bx
	mov	bl,ah
	mov	[b],bx
	mov	bl,dh
	mov	[c],bx
	mov	bl,dl
	mov	[d],bx
	invoke	GetWinFlags
	mov	bx,enhanced
	test	ax,WF_ENHANCED
	jnz	@f
	mov	bx,standard
@@:	mov	[mode],bx
	line	f_version, 12, [a], [b], far [mode], [c], [d]
	line	f_empty

	line	f_code, 2, cs
	line	f_data, 4, ds, ss
	line	f_instance, 4, [instance], [previous]
	line	f_empty

	invoke	GetNumTasks
	line	f_tasks, 2, ax
	invoke	GetFreeSpace, 0
	mov	cx,10
@@:	shr	dx,1				; a 32-bit shift on a 286: one bit at a time
	rcr	ax,1
	loop	@b
	line	f_memory, 4, dx:ax
	invoke	GetFreeSystemResources, GFSR_USERRESOURCES
	mov	[a],ax
	invoke	GetFreeSystemResources, GFSR_GDIRESOURCES
	line	f_resources, 4, [a], ax
	line	f_empty

	line	f_messages, 4, [messages+2]:[messages]
	line	f_ticks, 2, [ticks]
	invoke	EndPaint, word [wnd.window], far ps
	ret

show_line:					; AX = length, as wsprintf left it
	invoke	TextOut, [dc], 12, [y], far buffer, ax
	mov	ax,[metrics.height]
	add	ax,[metrics.leading]
	add	ax,4
	add	[y],ax
	ret

; ---- the about box ------------------------------------------------------------------------------

callback AboutBox
	mov	ax,[wnd.msg]
	cmp	ax,WM_INITDIALOG
	je	.handled
	cmp	ax,WM_COMMAND
	jne	.ignored
	mov	ax,[wnd.wparam]
	cmp	ax,IDOK
	je	.close
	cmp	ax,IDCANCEL
	jne	.ignored
  .close:
	invoke	EndDialog, word [wnd.window], ax
  .handled:
	mov	ax,1
	jmp	.return
  .ignored:
	xor	ax,ax
  .return:
endcallback 10

; ---- data ---------------------------------------------------------------------------------------

; One segment for everything near: static data, the stack and the local heap together stay under 64 KB.
segment DATA data preload

  class  db 'TourWindow',0
  title  db 'A tour of 16-bit Windows',0

  wc:	dw CS_HREDRAW or CS_VREDRAW
	dw MainWindow, CODE			; far pointers are stored offset first
	dw 0, 0
  wc.instance	dw 0
  wc.icon	dw 0
  wc.cursor	dw 0
		dw COLOR_WINDOW+1
  wc.menu	dw 0, 0
  wc.class	dw 0, 0

  enhanced	db '386 enhanced',0
  standard	db 'standard',0
  f_version	db 'Windows %u.%02u in %s mode, on DOS %u.%02u',0
  f_code	db 'Code segment: CS = %04X, the same in every copy of this program   ',0
  f_data	db 'Data segment: DS = %04X, SS = %04X, one per copy   ',0
  f_instance	db 'Instance: %04X   Previous instance: %04X   ',0
  f_tasks	db 'Programs running: %u. They take turns; nobody is interrupted.   ',0
  f_memory	db 'Free memory: %lu KB   ',0
  f_resources	db 'Free system resources: USER %u%%, GDI %u%%   ',0
  f_messages	db 'Messages handled by the main loop: %lu   ',0
  f_ticks	db 'Timer ticks: %u   ',0
  f_empty	db ' ',0

  align 2
  instance	dw 0
  previous	dw 0
  show		dw 0
  window	dw 0
  messages	dw 0, 0
  ticks 	dw 0
  sharing	dw 0
  began 	dw 0
  thunk 	dw 0, 0
  dc		dw 0
  y		dw 0
  mode		dw 0
  a		dw 0
  b		dw 0
  c		dw 0
  d		dw 0

  message	dw 0
  message.msg	dw 0
  message.wparam dw 0
		dw 6 dup 0
  ps		db 32 dup 0
  metrics.height dw 0
		dw 2 dup 0
		dw 0
  metrics.leading dw 0
		db 21 dup 0
  metrics = metrics.height
  buffer	db 128 dup 0

; ---- resources ----------------------------------------------------------------------------------
; Resources had a compiler of their own (RC.EXE). They are plain data, so the assembler can do it.

resource RT_MENU, ID_MENU
	dw 0, 0
	dw MF_POPUP
	db '&Demo',0
		dw 0, CM_HOG
		db '&Hog the CPU for 3 seconds',0
		dw 0, CM_SHARE
		db '&Share the CPU for 3 seconds',0
		dw MF_SEPARATOR, 0
		db 0
		dw MF_END, CM_EXIT
		db 'E&xit',0
	dw MF_POPUP or MF_END
	db '&Help',0
		dw MF_END, CM_ABOUT
		db '&About Tour...',0

macro control x,y,width,height, id, style, class, text&
	dw x, y, width, height, id
	dd style or WS_CHILD or WS_VISIBLE
	db class, text				; text ends with 0, or is 0FFh and the number of a resource
	db 0					; no extra data
end macro

resource RT_DIALOG, ID_ABOUT
	dd WS_POPUP or WS_CAPTION or WS_SYSMENU or DS_MODALFRAME
	db 5					; controls
	dw 40, 30, 170, 86			; in units of a quarter and an eighth of a character
	db 0, 0, 'About Tour',0
	control 8,12,16,16, -1, 3, 82h, 0FFh,ID_ICON,0	; class 82h = static, 3 = icon number ID_ICON
	control 36,10,128,10, -1, 0, 82h, 'A tour of 16-bit Windows',0
	control 36,22,128,10, -1, 0, 82h, 'Assembled with flat assembler g',0
	control 36,34,128,10, -1, 0, 82h, 'No linker, no resource compiler',0
	control 65,60,40,14, IDOK, WS_TABSTOP or 1, 80h, 'OK',0	; class 80h = button, 1 = default

resource RT_GROUP_ICON, ID_ICON
	dw 0, 1, 1
	db 32, 32, 16, 0
	dw 1, 4
	dd ICON_SIZE
	dw 1

resource RT_ICON, 1				; drawn by the assembler: a disc in four colours
  icon: dd 40, 32, 64
	dw 1, 4
	dd 0, 32*16+32*4, 0, 0, 0, 0
	dd 000000h,800000h,008000h,808000h,000080h,800080h,008080h,0C0C0C0h
	dd 808080h,0FF0000h,00FF00h,0FFFF00h,0000FFh,0FF00FFh,00FFFFh,0FFFFFFh
  repeat 32, row:0				; picture, bottom row first, 4 bits per pixel
	repeat 16, pair:0
		pixels = 0
		repeat 2, half:0
			column = pair*2+half
			distance = (2*column-31)*(2*column-31) + (2*row-31)*(2*row-31)
			colour = 0
			if distance < 27*27
				if row < 16
					colour = 9 + 5 * (column / 16)
				else
					colour = 12 - 2 * (column / 16)
				end if
				if column = 15 | column = 16 | row = 15 | row = 16
					colour = 15
				end if
			end if
			pixels = pixels shl 4 + colour
		end repeat
		db pixels
	end repeat
  end repeat
  repeat 32, row:0				; mask, 1 = transparent
	bits = 0
	repeat 32, column:0
		bits = bits shl 1
		if (2*column-31)*(2*column-31) + (2*row-31)*(2*row-31) >= 31*31
			bits = bits + 1
		end if
	end repeat
	db (bits shr 24) and 0FFh, (bits shr 16) and 0FFh, (bits shr 8) and 0FFh, bits and 0FFh
  end repeat
  ICON_SIZE := $ - icon
