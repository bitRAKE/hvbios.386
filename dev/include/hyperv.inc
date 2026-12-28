; Hyper-V x86 MSRs, polling SynIC and VMBus wire layouts shared by DOS and Windows.
MSR_GUEST_OS_ID	= 40000000h
MSR_HYPERCALL	= 40000001h
MSR_TIME	= 40000020h		; 100 ns units
MSR_SCONTROL	= 40000080h
MSR_SIEFP	= 40000082h
MSR_SIMP	= 40000083h
MSR_EOM		= 40000084h
MSR_SINT2	= 40000092h

if defined DOS_GUEST
GUEST_OS_ID = 0001_01_06_16_00_0000h	; MS-DOS 6.22
else
; Who we are: vendor 1 (Microsoft), OS 2 (Windows 3.x), version 3.10, build 103
GUEST_OS_ID	= 0001_02_03_0A_00_0067h
end if

SINT_MASKED	= 1 shl 16
SINT_POLLING	= 1 shl 18
VMBUS_VECTOR	= 0F0h			; never raised while polling, but it has to be a valid one

HvPostMessage	= 5Ch

MSG_OFFER	= 1
MSG_REQUEST_OFFERS = 3
MSG_OFFERS_DONE	= 4
MSG_CONNECT	= 14
MSG_CONNECTED	= 15
MSG_UNLOAD	= 16
MSG_UNLOADED	= 17
MSG_TL_CONNECT_REQUEST = 21
MSG_TL_CONNECT_RESULT = 23
OFFER_TLNPI_PROVIDER = 2000h
PIPE_DATA = 1

HvSignalEvent	= 5Dh
HV_FAST		= 10000h		; parameters in registers

MSG_RESCIND	= 2
MSG_OPEN	= 5
MSG_OPENED	= 6
MSG_CLOSE	= 7
MSG_MEMORY	= 8			; share memory with the host
MSG_MEMORY_SHARED = 10
MSG_MEMORY_RETURN = 11
MSG_MEMORY_RETURNED = 12

PACKET_DATA	= 6
PACKET_REPLY	= 1			; flag: tell me when this has been processed

virtual at 0				; HvPostMessage input
  POST:
	.connection dd ?,?
	.type	dd ?
	.size	dd ?
	.data:
end virtual

virtual at 0				; message slot
  SLOT:
	.type	dd ?
	.size	db ?
	.flags	db ?
	.rsvd	dw ?
	.sender	dq ?
	.data	dd ?,?			; VMBus message: type, padding, contents
end virtual

virtual at SLOT.data			; an offer, as it lies in the slot
  OFFER:
	.header	 dd ?,?
	.class	 db 16 dup ?
	.instance db 16 dup ?
	.rsvd	 db 16 dup ?
	.flags	 dw ?
	.mmio	 dw ?			; MB
	.user	 db 120 dup ?
	.sub	 dw ?,?
	.channel dd ?
	.monitor db ?
	.flags1	 db ?
	.flags2	 dw ?
	.connection dd ?
end virtual

macro setmsr? number*, low*, high:0
	mov	ecx,number
	mov	eax,low
	mov	edx,high
	wrmsr
end macro

virtual at 0				; first page of a ring: the indexes. The others have the data
  RING:
	.write	 dd ?			; next byte to be written, next byte to be read: empty when they are equal
	.read	 dd ?
	.quiet	 dd ?			; the reader does not want to be told about new packets
	.wanted	 dd ?			; the writer waits until this many bytes are free
		 dd 12 dup ?
	.features dd ?			; bit 0: .wanted is used
	.data	 = 1000h
end virtual
