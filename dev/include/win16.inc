; Windows 3.1 applications and DLLs. Add optional headers after this one.

include 'ne.inc'
if defined WIN16_386
	include 'cpu/80386.inc'
	use16
else
	include 'cpu/80286.inc'		; Windows 3.1 ran on a 286: no 32-bit registers, and conditional jumps reach 127 bytes
end if
include 'macro/@@.inc'

include 'macro/struct.inc'
include 'winconst.inc'
include 'wintypes.inc'
include 'winapi.inc'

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

; Initialize a DWORD field or a DS-relative far pointer using 286 instructions.
macro setlong? field*, value*
	mov	word [field], (value) and 0FFFFh
	mov	word [field+2], ((value) shr 16) and 0FFFFh
end macro

macro setptr? field*, address*
	mov	word [field], address
	mov	word [field+2], ds
end macro
