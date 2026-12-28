; DOS 6 real-mode interfaces and conventional interrupt numbers (80386+).
DOS_IRQ_TICK = 1Ch
DOS_IDLE = 28h
DOS_MUX = 2Fh
DOS_MOUSE = 33h
PSP_PARENT = 16h
PSP_ENV = 2Ch
WIN_START = 1605h
WIN_EXIT = 1606h
WIN_GET_API = 1684h
XMS_QUERY = 4300h
XMS_ENTRY = 4310h
XMS_ENABLE_LOCAL = 5
XMS_DISABLE_LOCAL = 6
XMS_ALLOCATE = 9
XMS_RELEASE = 10
XMS_LOCK = 12
XMS_UNLOCK = 13
macro xms? function*
	mov	ah,function
	call	far [cs:xms_entry]
end macro
macro get_vector? vector*, storage*
	mov	ax,3500h + vector
	int	21h
	mov	word [storage],bx
	mov	word [storage+2],es
end macro
macro set_vector? vector*, handler*
	mov	dx,handler
	mov	ax,2500h + vector
	int	21h
end macro
macro dos_print? message*
	mov	dx,message
	mov	ah,9
	int	21h
end macro
macro dos_exit? result*
	mov	ax,4C00h+result
	int	21h
end macro
