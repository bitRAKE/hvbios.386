; Segment descriptors for a DOS program whose protected-mode offsets are the
; same as its real-mode near offsets. No host GDT entries are borrowed.
struct descriptor
	limit_lo dw ?
	base_lo dw ?
	base_mid db ?
	access db ?
	flags db ?
	base_hi db ?
ends
struct table_ptr
	last dw ?
	address dd ?
ends
macro set_base? entry*
	mov	[entry.base_lo],ax
	mov	[entry.base_mid],dl	; caller supplies EDX = base >> 16
end macro
