; WIN16.INC - what WINDOWS.H was to a C programmer: functions, constants, and the calling conventions.
; Add more functions by name; the assembler needs no import library.

include 'ne.inc'
include 'cpu/80286.inc'		; Windows 3.1 ran on a 286: no 32-bit registers, and conditional jumps reach 127 bytes
include 'macro/@@.inc'

import KERNEL, InitTask, WaitEvent, MakeProcInstance, FreeProcInstance, GetVersion, GetWinFlags, GetFreeSpace,\
	GetNumTasks, Yield, GlobalAlloc, GlobalLock, GlobalUnlock, GlobalFree, WinExec, FatalExit

import USER, InitApp, MessageBox, RegisterClass, CreateWindow, ShowWindow, UpdateWindow, DestroyWindow,\
	GetMessage, PeekMessage, TranslateMessage, DispatchMessage, DefWindowProc, PostQuitMessage, SendMessage, PostMessage,\
	BeginPaint, EndPaint, GetDC, ReleaseDC, InvalidateRect, GetClientRect, FillRect,\
	LoadIcon, LoadCursor, SetCursor, DialogBox, EndDialog, SetTimer, KillTimer, GetTickCount, MessageBeep,\
	GetFreeSystemResources, GetSysColor, SetWindowText, wsprintf='_WSPRINTF'

import GDI, TextOut, SetTextColor, SetBkColor, SetBkMode, GetTextMetrics, GetStockObject, SelectObject, DeleteObject,\
	CreateSolidBrush, CreatePen, MoveTo, LineTo, Rectangle, Ellipse

; ---- calls --------------------------------------------------------------------------------------
; Almost every Windows function is FAR PASCAL: arguments are pushed left to right and the function removes them.
;	invoke	Function, arg, ...	word argument: register, constant or word variable
;		far label		far pointer to something in the data segment (DS:label)
;		long constant		32-bit constant
;		hi:lo			32-bit value in two parts, such as dx:ax or CODE:proc
; Results come back in AX, or DX:AX when 32 bits long. BP, SI, DI and DS are preserved; AX, BX, CX, DX and ES are not.

macro NE.argument value&
	match =far? label, value
		push	ds
		push	label
	else match =long? number, value
		push	((number) shr 16) and 0FFFFh
		push	(number) and 0FFFFh
	else match hi:lo, value
		push	hi
		push	lo
	else
		push	value
	end match
end macro

macro callfar? function*
	db	9Ah
	dd	function
end macro

macro invoke? function*, arguments&
	match any, arguments
		iterate arg, arguments
			NE.argument arg
		end iterate
	end match
	callfar	function
end macro

; wsprintf is the exception: a C function. Arguments go right to left, and the caller removes them.
;	cinvoke	bytes, Function, arg, ...
macro cinvoke? bytes*, function*, arguments*&
	iterate arg, arguments
		indx	1 + %% - %
		NE.argument arg
	end iterate
	callfar	function
	add	sp,bytes
end macro

; Functions that Windows calls. It arrives with its own DS, so the function must load ours. PUSH DS / POP AX / NOP is
; not what runs: because the function is exported, Windows replaces those three bytes with NOPs, and AX is set by the
; caller - from the window's instance, or by the small stub that MakeProcInstance creates. The INC BP marks a far frame,
; so that Windows can walk the stack and fix return addresses when it moves code in memory.
macro callback? name*
	export	name
    name:
	push	ds
	pop	ax
	nop
	inc	bp
	push	bp
	mov	bp,sp
	push	ds
	mov	ds,ax
end macro

macro endcallback? bytes*
	pop	ds
	pop	bp
	dec	bp
	retf	bytes
end macro

; ---- constants ----------------------------------------------------------------------------------

CW_USEDEFAULT = 8000h
WS_OVERLAPPED = 0
WS_POPUP = 80000000h
WS_CHILD = 40000000h
WS_VISIBLE = 10000000h
WS_CAPTION = 0C00000h
WS_BORDER = 800000h
WS_SYSMENU = 80000h
WS_THICKFRAME = 40000h
WS_MINIMIZEBOX = 20000h
WS_MAXIMIZEBOX = 10000h
WS_TABSTOP = 10000h
WS_OVERLAPPEDWINDOW = WS_CAPTION + WS_SYSMENU + WS_THICKFRAME + WS_MINIMIZEBOX + WS_MAXIMIZEBOX
DS_MODALFRAME = 80h
CS_VREDRAW = 1
CS_HREDRAW = 2

WM_CREATE = 1
WM_DESTROY = 2
WM_SIZE = 5
WM_PAINT = 0Fh
WM_CLOSE = 10h
WM_INITDIALOG = 110h
WM_COMMAND = 111h
WM_TIMER = 113h

MB_OK = 0
MB_ICONINFORMATION = 40h
PM_REMOVE = 1
IDOK = 1
IDCANCEL = 2
IDC_ARROW = 32512
IDC_WAIT = 32514
COLOR_WINDOW = 5
SW_SHOWNORMAL = 1

WF_STANDARD = 10h
WF_ENHANCED = 20h
GFSR_GDIRESOURCES = 1
GFSR_USERRESOURCES = 2

MF_POPUP = 10h
MF_END = 80h
MF_SEPARATOR = 0

RT_CURSOR = 1
RT_BITMAP = 2
RT_ICON = 3
RT_MENU = 4
RT_DIALOG = 5
RT_GROUP_ICON = 14
