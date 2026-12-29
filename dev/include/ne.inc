; NE.INC - "new executable" output for flat assembler g: the format of 16-bit Windows programs.
;
;	include 'ne.inc'
;	program 'HELLO','Description'		; module name (= file name) and description
;	entry	CODE:start
;	heap	1024				; local heap and stack both live in the data segment
;	stack	8192
;
;	segment CODE code preload discardable
;	(fixed instead of discardable: for whatever may be called by an interrupt)
;	segment DATA data preload		; the first data segment becomes DS and SS of the program
;	resource RT_MENU, 1			; data that follows is a resource
;	import	USER, MessageBox, wsprintf='_WSPRINTF', GetTickCount=13
;	export	WndProc
;
; For a DLL or a driver, use  library  in place of  program ; entry, stack and data segment are optional then.
; Up to 64 KB per segment. Import and segment names become fixups that Windows fills in
; when it loads the program:
;	dw CODE			the selector that segment CODE got
;	dd MessageBox		far pointer to an imported function

format binary as 'exe'

NE.SHIFT = 4				; file positions are stored in units of 16 bytes
NE.BASE = 80h
NE.TABLES = NE.BASE + 40h

org 0
NE::
	; what DOS sees
	db	'MZ'
	dw	NE.BASE, 1, 0, 4, 10h, 0FFFFh, 0, 0B8h, 0, 0, 0, 40h, 0
	db	3Ch-$ dup 0
	dd	NE.BASE
	db	0Eh, 1Fh, 0BAh,0Eh,0, 0B4h,9, 0CDh,21h, 0B8h,1,4Ch, 0CDh,21h
	db	'This program requires Microsoft Windows.',13,10,'$'
	db	NE.BASE-$ dup 0
	; what Windows sees
	db	'NE', 5, 10
	dw	NE.ENTRY_TABLE, NE.ENTRY_LENGTH
	dd	0
	dw	NE.KIND_FLAGS
	dw	NE.AUTODATA, NE.HEAP_SIZE, NE.STACK_SIZE
	dw	NE.IP, NE.CS, 0, NE.AUTODATA
	dw	NE.SEGMENTS_TOTAL, NE.MODULES_TOTAL, NE.DESCRIPTION_LENGTH
	dw	NE.SEGMENT_TABLE, NE.RESOURCE_TABLE, NE.NAME_TABLE, NE.MODULE_TABLE, NE.IMPORT_TABLE
	dd	NE.BASE + NE.DESCRIPTION
	dw	NE.EXPORTS_TOTAL, NE.SHIFT, 0
	db	2, 0
	dw	0, 0, 0, 30Ah		; made for Windows 3.10
	assert $ = NE.TABLES
	db	NE.TABLES_LENGTH dup 0	; filled in at the end

element NE.segment
element NE.import

NE.SEGMENTS = 0
NE.RESOURCES = 0
NE.MODULES = 0
NE.EXPORTS = 0
NE.lastordinal = 0
NE.DATA_SEGMENT = 0
NE.HEAP = 1024
NE.STACK = 8192
NE.LIBRARY = 0
NE.ENTRIES = 0
NE.OPEN = 0				; 1 = inside a segment, 2 = inside a resource

virtual at 0
	NE.modules::
end virtual
virtual at 0
	NE.names:: db 0
end virtual

macro program? name*, description:'Assembled with flat assembler g'
	NE.NAME := name
	NE.TITLE := description
end macro

macro library? name*, description:'Assembled with flat assembler g'
	program name, description
	NE.LIBRARY = 1
	NE.HEAP = 0
	NE.STACK = 0
end macro

macro entry? address*
	NE.ENTRIES = NE.ENTRIES + 1
	match seg:offs, address
		NE.CS := seg - NE.segment
		NE.IP := offs
	else
		err 'use  entry SEGMENT:label'
	end match
end macro

macro heap? size*
	NE.HEAP = size
end macro

macro stack? size*
	NE.STACK = size
end macro

; ---- segments and resources ---------------------------------------------------------------------

macro NE.close
	if NE.OPEN = 1
		NE.length = $
		if NE.length > 10000h
			err 'segment is larger than 64 KB'
		end if
		NE.fixups = sizeof NE.relocations
		if NE.fixups
			emit 2: NE.fixups shr 3
			load NE.block : NE.fixups from NE.relocations:0
			emit NE.fixups: NE.block
			NE.flags = NE.flags or 100h
		end if
		repeat 1, n:NE.SEGMENTS
			NE.seg#n.length := NE.length and 0FFFFh
			NE.seg#n.flags := NE.flags
		end repeat
	else if NE.OPEN = 2
		db (-$) and (1 shl NE.SHIFT - 1) dup 0
		repeat 1, n:NE.RESOURCES
			NE.res#n.length := $ shr NE.SHIFT
		end repeat
	end if
	NE.OPEN = 0
	db (-$%) and (1 shl NE.SHIFT - 1) dup 0
end macro

macro segment? definition*
	NE.close
	NE.SEGMENTS = NE.SEGMENTS + 1
	NE.OPEN = 1
	NE.flags = 0C10h				; movable, application privilege
	NE.kind = -1
	local	fixups
	redefine NE.relocations fixups
	match name attributes, definition
		name := NE.segment + NE.SEGMENTS
		NE.setflags attributes
	else
		err 'use  segment NAME code|data [preload] [discardable] [fixed]'
	end match
	repeat 1, n:NE.SEGMENTS
		NE.seg#n.start := $% shr NE.SHIFT
	end repeat
	virtual at 0
		fixups::
	end virtual
	org 0
	if defined use16	; only 80386 and later instruction sets have it
		use16
	end if
	if NE.kind = 1 & NE.DATA_SEGMENT = 0
		NE.DATA_SEGMENT = NE.SEGMENTS
		db 16 dup 0				; Windows keeps its own notes about heap and stack here
	end if
end macro

macro NE.setflags words&
	local	list
	define list words :
	while 1
		match =code? more, list
			NE.kind = 0
			redefine list more
		else match =data? more, list
			NE.kind = 1
			NE.flags = NE.flags or 1
			redefine list more
		else match =preload? more, list
			NE.flags = NE.flags or 40h
			redefine list more
		else match =discardable? more, list
			NE.flags = NE.flags or 1000h
			redefine list more
		else match =fixed? more, list
			NE.flags = NE.flags and not 10h
			redefine list more
		else match :, list
			break
		else
			err 'segment attributes are: code data preload discardable fixed'
			break
		end match
	end while
end macro

macro resource? kind*, number*
	NE.close
	NE.RESOURCES = NE.RESOURCES + 1
	NE.OPEN = 2
	repeat 1, n:NE.RESOURCES
		NE.res#n.type := kind
		NE.res#n.id := number
		NE.res#n.start := $% shr NE.SHIFT
	end repeat
	org 0
end macro

macro align? boundary*, filler:0
	db (-$) and (boundary-1) dup filler
end macro

; ---- exports and imports ------------------------------------------------------------------------

; Driver exports can leave gaps. Declare them in ascending ordinal order.
; publicname lets an internal label differ from the resident name.
macro exportat? number*, item*, publicname
	NE.nextordinal = number
	if NE.nextordinal <= NE.lastordinal | NE.nextordinal > 65535
		err 'export ordinals must increase and fit in 1..65535'
	end if
	NE.lastordinal = NE.nextordinal
	NE.EXPORTS = NE.EXPORTS + 1
	repeat 1, n:NE.EXPORTS
		match name, publicname
			NE.uppercase name
		else
			NE.uppercase item
		end match
		NE.exp#n.name := NE.text
		NE.exp#n.ordinal := NE.lastordinal
		NE.exp#n.segment := NE.SEGMENTS
		NE.exp#n.offset := item
	end repeat
end macro

macro export? names*&
	iterate item, names
		exportat NE.lastordinal+1, item
	end iterate
end macro

calminstruction NE.uppercase name*
	local	text, i, c
	arrange text, name
	stringify text
	compute i, lengthof text
    next:
	check	i
	jno	done
	compute i, i - 1
	compute c, (text shr (8*i)) and 0FFh
	check	c >= 'a' & c <= 'z'
	jno	next
	compute text, string (text - 20h shl (8*i))
	jump	next
    done:
	arrange name, =NE.=text
	publish name, text
end calminstruction

; Only functions that the program really uses end up in the file.
macro import? module*, functions*&
	NE.index = 0
	iterate item, functions
		match name == target, item
			NE.one module, name, target
		else
			NE.one module, item
		end match
	end iterate
end macro

macro NE.one module, name, target
	if used name
		if NE.index = 0
			NE.MODULES = NE.MODULES + 1
			NE.index = NE.MODULES
			NE.uppercase module
			virtual NE.modules
				emit 2: sizeof NE.names
			end virtual
			virtual NE.names
				db lengthof NE.text, NE.text
			end virtual
		end if
		match , target
			NE.uppercase name
		else
			NE.text = target
		end match
		if NE.text eqtype ''
			name := NE.import + 2 shl 32 + (sizeof NE.names) shl 16 + NE.index
			virtual NE.names
				db lengthof NE.text, NE.text
			end virtual
		else
			name := NE.import + 1 shl 32 + NE.text shl 16 + NE.index
		end if
	end if
end macro

; ---- fixups -------------------------------------------------------------------------------------

calminstruction NE.fixup type*, flags*, offset*, first*, second*
	local	cmd
	arrange cmd, =NE.=relocations
	transform cmd
	arrange cmd, =virtual cmd
	assemble cmd
	emit	1, type
	emit	1, flags
	emit	2, offset
	emit	2, first
	emit	2, second
	arrange cmd, =end =virtual
	assemble cmd
end calminstruction

calminstruction word? value*
	local	at, type, flags, zero
	compute value, value
	check	value relativeto NE.segment & ~ value relativeto 0
	jyes	selector
	emit	2, value
	exit
    selector:
	compute at, $
	emit	2, 0FFFFh
	compute value, value - NE.segment
	compute type, 2
	compute zero, 0
	call	NE.fixup, type, zero, at, value, zero
end calminstruction

calminstruction dword? value*
	local	at, type, flags, module, target
	compute value, value
	check	value relativeto NE.import & ~ value relativeto 0
	jyes	pointer
	emit	4, value
	exit
    pointer:
	compute at, $
	emit	4, 0FFFFh
	compute value, value - NE.import
	compute type, 3
	compute flags, value shr 32
	compute module, value and 0FFFFh
	compute target, (value shr 16) and 0FFFFh
	call	NE.fixup, type, flags, at, module, target
end calminstruction

iterate <dw,word>, dw,word, dd,dword

	calminstruction dw? definitions&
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
		call	word, value
	    next:
		match	, definitions
		jno	start
		take	, definitions
		take	definitions, definitions
		jyes	next
		exit
	    reserve:
		emit	word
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

	calminstruction (label) dw? definitions&
		local	cmd
		arrange cmd, =label label : =word
		assemble cmd
		arrange cmd, =dw definitions
		assemble cmd
	end calminstruction

end iterate

; ---- header tables, once everything is known ----------------------------------------------------

postpone
	NE.close
	NE.SEGMENTS_TOTAL := NE.SEGMENTS
	NE.MODULES_TOTAL := NE.MODULES
	NE.EXPORTS_TOTAL := NE.EXPORTS
	NE.AUTODATA := NE.DATA_SEGMENT
	if NE.LIBRARY & NE.DATA_SEGMENT
		NE.KIND_FLAGS := 8301h		; library, one data segment for everyone
	else if NE.LIBRARY
		NE.KIND_FLAGS := 8300h		; library without data
	else
		NE.KIND_FLAGS := 302h		; program, separate data for every copy
	end if
	if NE.LIBRARY & ~ NE.ENTRIES
		NE.CS := 0			; nothing to call when it is loaded
		NE.IP := 0
	end if
	NE.HEAP_SIZE := NE.HEAP
	NE.STACK_SIZE := NE.STACK
	virtual at NE.TABLES
		NE.image::
		NE.SEGMENT_TABLE := $ - NE.BASE
		repeat NE.SEGMENTS, n:1
			dw NE.seg#n.start, NE.seg#n.length, NE.seg#n.flags, NE.seg#n.length
		end repeat

		NE.RESOURCE_TABLE := $ - NE.BASE
		if NE.RESOURCES
			dw NE.SHIFT
			repeat NE.RESOURCES, n:1		; Windows wants them grouped by type
				NE.before = 0
				NE.count = 0
				repeat NE.RESOURCES, k:1
					if NE.res#k.type = NE.res#n.type
						NE.count = NE.count + 1
						if k < n
							NE.before = 1
						end if
					end if
				end repeat
				if ~ NE.before
					dw 8000h + NE.res#n.type, NE.count, 0, 0
					repeat NE.RESOURCES, k:1
						if NE.res#k.type = NE.res#n.type
							dw NE.res#k.start, NE.res#k.length, 1C30h, 8000h + NE.res#k.id, 0, 0
						end if
					end repeat
				end if
			end repeat
			dw 0
			db 0
		end if

		NE.NAME_TABLE := $ - NE.BASE
		db lengthof NE.NAME, NE.NAME
		dw 0
		repeat NE.EXPORTS, n:1
			db lengthof NE.exp#n.name, NE.exp#n.name
			dw NE.exp#n.ordinal
		end repeat
		db 0

		NE.MODULE_TABLE := $ - NE.BASE
		if NE.MODULES
			load NE.block : sizeof NE.modules from NE.modules:0
			emit sizeof NE.modules: NE.block
		end if
		NE.IMPORT_TABLE := $ - NE.BASE
		load NE.block : sizeof NE.names from NE.names:0
		emit sizeof NE.names: NE.block

		NE.ENTRY_TABLE := $ - NE.BASE
		; Each bundle holds up to 255 entries. Type zero skips unused
		; ordinals, FFh holds movable entries. Count only real exports.
		NE.previous = 0
		NE.left = 0
		repeat NE.EXPORTS, n:1
			if NE.left = 0
				NE.gap = NE.exp#n.ordinal - NE.previous - 1
				while NE.gap > 255
					db 255, 0
					NE.gap = NE.gap - 255
				end while
				if NE.gap
					db NE.gap, 0
				end if
				NE.left = 1
				repeat NE.EXPORTS-n, m:n+1
					if NE.left = 255 | NE.exp#m.ordinal <> NE.exp#n.ordinal + NE.left
						break
					end if
					NE.left = NE.left + 1
				end repeat
				db NE.left, 0FFh
			end if
			db 1, 0CDh,3Fh, NE.exp#n.segment
			dw NE.exp#n.offset
			NE.previous = NE.exp#n.ordinal
			NE.left = NE.left - 1
		end repeat
		db 0
		NE.ENTRY_LENGTH := $ - NE.BASE - NE.ENTRY_TABLE

		NE.DESCRIPTION := $ - NE.BASE
		db lengthof NE.TITLE, NE.TITLE
		dw 0
		db 0
		NE.DESCRIPTION_LENGTH := $ - NE.BASE - NE.DESCRIPTION

		db (-$) and (1 shl NE.SHIFT - 1) dup 0
		NE.TABLES_LENGTH := $ - $$
		load NE.block : $ - $$ from NE.image:NE.TABLES
	end virtual
	store NE.block : NE.TABLES_LENGTH at NE:NE.TABLES
end postpone
