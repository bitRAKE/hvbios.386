; HELLO - the smallest well-behaved Windows 3.1 program.
;	fasmg hello.asm hello.exe

include 'win16.inc'

program	'HELLO','Hello from 1992'
entry	CODE:start

segment CODE code preload

  start:
	invoke	InitTask		; sets up the task; DI = our instance handle
	test	ax,ax
	jz	exit
	push	di
	invoke	WaitEvent, 0		; let the program that started us continue
	callfar InitApp 		; create the message queue (its argument, DI, is already pushed)
	invoke	MessageBox, 0, far text, far title, MB_OK or MB_ICONINFORMATION
  exit:
	mov	ax,4C00h		; DOS is still underneath: programs end with INT 21h
	int	21h

segment DATA data preload

  title db 'Hello',0
  text	db 'Hello from flat assembler g!',13,10
	db 'This is a 16-bit Windows program.',0
