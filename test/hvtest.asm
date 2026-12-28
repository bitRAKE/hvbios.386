; HVTEST.COM - does in a DOS box what Hyper-V's BIOS does, and writes what happened to C:\HVTEST.TXT.
; Needs HVBIOS.386 assembled with -i "TESTING=1". Without the driver, Windows ends the DOS box or crashes.
include 'cpu/p5.inc'
include 'macro/@@.inc'
use16
org 100h
        mov     ah,3Ch
        xor     cx,cx
        mov     dx,outname
        int     21h
        mov     [handle],ax
        mov     dx,m_start
        call    say

        mov     ecx,40000020h           ; 1. the hypervisor's reference counter
        rdmsr
        mov     dx,m_rdmsr
        call    say

        mov     word [dds+8],ds         ; 2. lock a buffer, spoil the descriptor, unlock
        push    ds
        pop     es
        mov     di,dds
        mov     ax,8105h
        xor     dx,dx
        int     4Bh
        mov     dx,m_lockfail
        jc      .say
        mov     dx,m_lock
.say:   call    say
        mov     dword [dds],00023400h   ; as the ATA registers would leave it
        mov     dword [dds+4],25E00200h
        mov     ax,8106h
        xor     dx,dx
        int     4Bh
        mov     dx,m_unlockfail
        jc      .say2
        mov     dx,m_unlock
.say2:  call    say
        cmp     dword [dds+4],25E00200h ; the caller's descriptor must be left as it was
        mov     dx,m_kept
        je      .say3
        mov     dx,m_changed
.say3:  call    say
        mov     ax,4C00h
        int     21h

say:    pusha                           ; write and commit, so the text survives a crash
        mov     si,dx
        xor     cx,cx
@@:     lodsb
        inc     cx
        cmp     al,10
        jne     @b
        mov     bx,[handle]
        mov     ah,40h
        int     21h
        mov     ah,68h
        int     21h
        popa
        ret

outname      db 'C:\HVTEST.TXT',0
m_start      db 'started',13,10
m_rdmsr      db 'rdmsr ok',13,10
m_lock       db 'lock ok',13,10
m_lockfail   db 'lock FAILED',13,10
m_unlock     db 'unlock ok',13,10
m_unlockfail db 'unlock FAILED',13,10
m_kept       db 'descriptor untouched',13,10
m_changed    db 'descriptor CHANGED',13,10
        db (-$) and 3 dup 90h
dds     dd 2000h,buffer
        dw 0,0,8,0
        dd 16 dup 0
handle  dw ?
buffer  rb 2000h
