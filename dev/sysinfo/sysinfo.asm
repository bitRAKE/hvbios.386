; SYSINFO - run under Windows 3.1. No file is opened or modified.
include 'win16.inc'
include 'commdlg.inc'

program 'SYSINFO','Windows 3.1 system information'
entry CODE:start
stack 8192

segment CODE code preload
  start:
	invoke	InitTask
	test	ax,ax
	jnz	init
	jmp	exit
  init:
	push	di
	invoke	WaitEvent, 0
	callfar	InitApp
	test	ax,ax
	jnz	show
	jmp	exit
  show:
	invoke	GetDesktopWindow
	invoke	GetClientRect, ax, far bounds
	invoke	GetWindowsDirectory, far directory, 144
	; C argument bytes = two far pointers, two WORDs and a far pointer.
	cinvoke	16, wsprintf, far buffer, far report, [bounds.right], [bounds.bottom], far directory
	invoke	MessageBox, 0, far buffer, far title, MB_YESNO or MB_ICONINFORMATION
	cmp	ax,IDYES
	je	browse
	jmp	exit
  browse:
	; Common dialogs require unused fields to be zero.
	push	ds
	pop	es
	cld
	xor	ax,ax
	mov	di,dialog
	mov	cx,sizeof.OPENFILENAME
	rep	stosb
	mov	[filename],al
	setlong	dialog.lStructSize, sizeof.OPENFILENAME
	setptr	dialog.lpstrFilter, filters
	setlong	dialog.nFilterIndex, 1
	setptr	dialog.lpstrFile, filename
	setlong	dialog.nMaxFile, 144
	setlong	dialog.Flags, OFN_FILEMUSTEXIST or OFN_NOCHANGEDIR or OFN_HIDEREADONLY
	invoke	GetOpenFileName, far dialog
	test	ax,ax
	jz	cancel
	invoke	MessageBox, 0, far filename, far title, MB_OK
	jmp	exit
  cancel:
	invoke	CommDlgExtendedError
	mov	bx,dx
	or	bx,ax
	jz	exit
	cinvoke	12, wsprintf, far buffer, far problem, dx:ax
	invoke	MessageBox, 0, far buffer, far title, MB_ICONEXCLAMATION
  exit:
	mov	ax,4C00h
	int	21h

segment DATA data preload
  title		db 'Win16 SDK',0
  report	db 'Desktop: %d x %d pixels',13,10,'Windows directory: %s',13,10,13,10
		db 'Browse for a file?',0
  problem	db 'Common dialog error %lu',0
  filters	db 'All files (*.*)',0,'*.*',0,0
  bounds	RECT
  dialog	OPENFILENAME
  directory	db 144 dup 0
  filename	db 144 dup 0
  buffer	db 256 dup 0
