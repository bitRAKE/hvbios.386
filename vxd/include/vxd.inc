; VXD.INC - "linear executable" output for flat assembler g: virtual device drivers for Windows 3.1x enhanced mode.
;
;	include 'cpu/p5.inc'
;	include 'vxd.inc'
;	vxd 'NAME', device_id, init_order, control_procedure [, v86_api [, pm_api]]
;
; Everything after that is one 32-bit segment that is loaded before Windows starts and stays in memory. Addresses
; become fixups by themselves:  mov esi,label   dd label   mov [variable],eax
;
;	VMMcall  Service [, argument, ...]	; arguments are pushed C style and removed again
;	VxDcall  DEVICE, number
;	gap				; put this between procedures here and there, see below

format binary as '386'
use32

LE.BASE = 80h

org 0
LE::
	db	'MZ'
	dw	LE.BASE, 1, 0, 4, 0, 0FFFFh, 0, 0B8h, 0, 0, 0, 40h, 0
	db	3Ch-$ dup 0
	dd	LE.BASE
	db	0Eh, 1Fh, 0BAh,0Eh,0, 0B4h,9, 0CDh,21h, 0B8h,1,4Ch, 0CDh,21h
	db	'Windows 3.1x device driver.',13,10,'$'
	db	LE.BASE-$ dup 0

	db	'LE',0,0
	dd	0			; format level
	dw	2, 4			; 386, Windows 386
	dd	0			; module version
	dd	8020h			; module flags
	dd	LE.PAGES
	dd	0, 0, 0, 0		; no entry point or stack
	dd	1000h			; page size
	dd	LE.LAST_PAGE		; bytes on the last page
	dd	LE.FIXUP_SIZE, 0	; fixup section size, checksum
	dd	LE.LOADER_SIZE, 0	; loader section size, checksum
	dd	LE.OBJECTS-LE.BASE, 1	; object table, count
	dd	LE.PAGEMAP-LE.BASE, 0	; page map, iterated data
	dd	0, 0			; resources
	dd	LE.NAMES-LE.BASE, LE.ENTRIES-LE.BASE
	dd	0, 0			; module directives
	dd	LE.FIXUP_PAGES-LE.BASE, LE.FIXUPS-LE.BASE
	dd	LE.FIXUPS_END-LE.BASE, 0	; import modules, count
	dd	LE.FIXUPS_END-LE.BASE, 0	; import procedures, page checksums
	dd	LE.DATA			; data pages, from the start of the file
	dd	LE.PAGES		; preload pages
	dd	0, 0, 0			; non-resident names
	dd	0			; automatic data object
	db	LE.BASE+0C0h-$ dup 0
	dw	0, 30Ah			; device ID, DDK version: Windows refuses drivers without it
LE.TABLES:
	db	LE.TABLES_LENGTH dup 0	; filled in at the end
	db	(-$) and 1FFh dup 0
LE.DATA:

element LE.image

virtual at 0
	LE.relocations::
end virtual

org LE.image

; ---- the driver's own header --------------------------------------------------------------------

macro vxd? name*, id*, order*, control*, v86_api:0, pm_api:0
	LE.NAME := name
VxD_DDB:
	dd	0
	dw	30Ah, id
	db	1, 0
	dw	0
	db	name, 8-lengthof name dup ' '
	dd	order
	dd	control, v86_api, pm_api
	dd	0, 0, 0, 0, 0
end macro

; ---- calls --------------------------------------------------------------------------------------

macro VMMcall? service*, arguments&
	VxDcall 1, service, arguments
end macro

macro VxDcall? device*, service*, arguments&
	match any, arguments
		iterate argument, arguments
			indx	%% - % + 1
			push	argument
		end iterate
	end match
	int	20h
	dw	service, device
	match any, arguments
		iterate argument, arguments
			if % = %%
				add	esp,4*%%
			end if
		end iterate
	end match
end macro

iterate <service,number>, \
	Get_Cur_VM_Handle,1, Get_Sys_VM_Handle,3, Schedule_Global_Event,0Eh, Call_Priority_VM_Event,14h, \
	Map_Flat,1Ch, Set_Global_Time_Out,3Ch, Simulate_Far_Call,48h, Simulate_Push,4Dh, Begin_Nest_V86_Exec,82h, Begin_Nest_Exec,83h, Exec_Int,84h, Resume_Exec,85h, End_Nest_Exec,86h, \
	Begin_Use_Locked_PM_Stack,8Bh, End_Use_Locked_PM_Stack,8Ch, Save_Client_State,8Dh, Restore_Client_State,8Eh, \
	Cancel_Time_Out,3Eh, Hook_V86_Int_Chain,41h, _PageAllocate,53h, _PageFree,55h, _CopyPageTable,61h, \
	_MapPhysToLinear,6Ch, Hook_V86_Fault,7Fh, _Allocate_Global_V86_Data_Area,0A8h
	service := number
end iterate

; Control messages, in EAX when Windows calls the control procedure
Sys_Critical_Init = 0
Device_Init	  = 1
Init_Complete	  = 2
Sys_VM_Terminate  = 4
System_Exit	  = 5
Sys_Critical_Exit = 6
Set_Device_Focus  = 0Fh
Begin_Message_Mode = 10h
End_Message_Mode  = 11h
Device_Reboot_Notify = 17h

; Other devices and their services
VTD = 5					; timer
VTD_Begin_Min_Int_Period = 3
VTD_End_Min_Int_Period	 = 4
VDD = 0Ah				; display
VMD = 0Ch				; mouse

; Call_Priority_VM_Event: priority and conditions
Low_Pri_Device_Boost = 10h
PEF_Wait_For_STI  = 1
PEF_Wait_Not_Crit = 2
PEF_Always_Sched  = 8

; _PageAllocate: type and flags
PG_SYS	     = 1
PageZeroInit = 1
PageUseAlign = 2
PageContig   = 4
PageFixed    = 8

; Registers of the program that was interrupted: Windows passes EBP -> this
virtual at ebp
  Client:
	.edi dd ?
	.esi dd ?
	.ebp dd ?,?
	.ebx dd ?
	.edx dd ?
	.ecx dd ?
	.eax dd ?,?
	.eip dd ?
	.cs  dd ?
	.eflags dd ?
	.esp dd ?
	.ss  dd ?
	.es  dd ?
	.ds  dd ?
	.fs  dd ?
	.gs  dd ?
	     dd 9 dup ?			; the same from .eip on, for the mode the program is not in
	.size = $ - Client.edi
end virtual

; ---- page boundaries ----------------------------------------------------------------------------
; The Windows loader does not support an address that crosses a page boundary (every 4096 bytes). GAP inserts 4 bytes if
; that would happen before the next GAP.

LE.gaps = 0
LE.gap_size = 0
LE.crossing = 0

macro gap?
	LE.close_gap
	LE.gaps = LE.gaps + 1
	repeat 1, n:LE.gaps
		LE.gap_size = 4 * LE.gap#n
	end repeat
	db	LE.gap_size dup 90h
end macro

macro LE.close_gap
	if LE.gaps
		repeat 1, n:LE.gaps
			LE.gap#n := LE.crossing
		end repeat
	end if
	LE.crossing = 0
end macro

; ---- fixups -------------------------------------------------------------------------------------

calminstruction LE.fixup at*, target*
	local	cmd
	arrange cmd, =virtual =LE.=relocations
	assemble cmd
	emit	4, at
	emit	4, target
	arrange cmd, =end =virtual
	assemble cmd
end calminstruction

calminstruction dword? value*
	local	at, before, cmd
	compute value, value
	check	value relativeto LE.image & ~ value relativeto 0
	jyes	address
	emit	4, value
	exit
    address:
	compute at, $ - LE.image
	compute value, value - LE.image
	emit	4, value
	compute before, at - LE.gap_size	; judged as if there were no gap, so that the next pass decides the same
	check	before and 0FFFh > 0FFCh
	jno	uncrossed
	arrange cmd, =LE.=crossing == 1
	assemble cmd
    uncrossed:
	check	at and 0FFFh > 0FFCh
	jno	fits
	err	'address crosses a page boundary, which the Windows loader does not support: put GAP before this procedure'
    fits:
	call	LE.fixup, at, value
end calminstruction

calminstruction dd? definitions&
	local	value, n
    start:
	match	value=,definitions, definitions, ()
	jyes	recognize
	match	value, definitions
	arrange definitions,
    recognize:
	match	n =dup? value, value, ()
	jyes	duplicate
	match	?, value
	jyes	reserve
	call	dword, value
    next:
	match	, definitions
	jno	start
	take	, definitions
	take	definitions, definitions
	jyes	next
	exit
    reserve:
	emit	dword
	jump	next
    duplicate:
	match	(value), value
    stack:
	check	n
	jno	next
	take	definitions, value
	arrange value, definitions
	compute n, n - 1
	jump	stack
end calminstruction

calminstruction (label) dd? definitions&
	local	cmd
	arrange cmd, =label label : =dword
	assemble cmd
	arrange cmd, =dd definitions
	assemble cmd
end calminstruction

; ---- header tables, once everything is known ----------------------------------------------------

postpone
	LE.close_gap
	db	(-($-LE.image)) and 3 dup 0
	LE.SIZE := $ - LE.image
	LE.PAGES := (LE.SIZE + 0FFFh) shr 12
	LE.LAST_PAGE := LE.SIZE - (LE.PAGES - 1) shl 12
	if LE.SIZE > 10000h
		err 'driver is larger than 64 KB'
	end if
	LE.COUNT = (sizeof LE.relocations) shr 3
	virtual at LE.TABLES
		LE.tables::
		LE.OBJECTS := $
		dd	LE.SIZE, 0, 2045h, 1, LE.PAGES, 0	; readable, executable, preload, 32-bit
		LE.PAGEMAP := $
		repeat LE.PAGES
			db	0, 0, %, 0
		end repeat
		LE.NAMES := $
		db	lengthof LE.NAME, LE.NAME
		dw	0
		db	0
		LE.ENTRIES := $
		db	1, 3			; one 32-bit entry: the driver's header
		dw	1
		db	3
		dd	VxD_DDB - LE.image
		db	0
		LE.LOADER_SIZE := $ - LE.OBJECTS
		LE.FIXUP_PAGES := $
		repeat LE.PAGES, page:0
			LE.before = 0
			repeat LE.COUNT, n:0
				load LE.at : dword from LE.relocations : n*8
				if LE.at < page shl 12
					LE.before = LE.before + 1
				end if
			end repeat
			dd	LE.before * 7
		end repeat
		dd	LE.COUNT * 7
		LE.FIXUPS := $
		repeat LE.COUNT, n:0
			load LE.at : dword from LE.relocations : n*8
			load LE.target : dword from LE.relocations : n*8+4
			db	7, 0			; 32-bit offset, inside this driver
			dw	LE.at and 0FFFh
			db	1
			dw	+LE.target		; load gives a string: make it a number
		end repeat
		db	0
		LE.FIXUPS_END := $
		assert LE.FIXUPS_END - LE.FIXUPS = LE.COUNT * 7 + 1
		LE.FIXUP_SIZE := $ - LE.FIXUP_PAGES
		LE.TABLES_LENGTH := $ - $$
		load LE.block : $ - $$ from LE.tables : LE.TABLES
	end virtual
	store LE.block : LE.TABLES_LENGTH at LE : LE.TABLES
end postpone
