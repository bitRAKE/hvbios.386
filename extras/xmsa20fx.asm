; XMSA20FX - TSR for booting Windows 3.1 standard mode on FreeDOS + HIMEMX (fasmg)
;
; DOSX.EXE aborts if XMS function 06h (local disable A20) returns AX=0. With
; DOS=HIGH on FreeDOS the A20 lock count never reaches zero, so HIMEMX answers
; AX=0/BL=94h ("A20 still enabled"). That is harmless; report it as success.
format binary as 'com'
include 'cpu/8086.inc'
org 100h
        jmp     install

old2f   dd ?
oldxms  dd ?

int2f:  cmp     ax,4310h
        je      .get
        jmp     far [cs:old2f]
.get:   push    cs
        pop     es
        mov     bx,xmsentry
        iret

xmsentry:                               ; standard XMS hook-chain header
        jmp     short .chk
        nop
        nop
        nop
.chk:   cmp     ah,6
        je      .dis
        jmp     far [cs:oldxms]
.dis:   call    far [cs:oldxms]
        test    ax,ax
        jnz     .done
        cmp     bl,94h
        jne     .done
        mov     ax,1
        xor     bl,bl
.done:  retf
resident_end:

install:
        mov     ax,4300h
        int     2Fh
        cmp     al,80h
        jne     .noxms
        mov     ax,4310h
        int     2Fh
        mov     word [oldxms],bx
        mov     word [oldxms+2],es
        mov     ax,352Fh
        int     21h
        mov     word [old2f],bx
        mov     word [old2f+2],es
        mov     dx,int2f
        mov     ax,252Fh
        int     21h
        mov     es,[2Ch]                ; free the environment block
        mov     ah,49h
        int     21h
        mov     dx,(resident_end+15) shr 4
        mov     ax,3100h
        int     21h
.noxms: mov     dx,msg
        mov     ah,9
        int     21h
        mov     ax,4C01h
        int     21h
msg     db 'XMSA20FX: no XMS driver found',13,10,'$'
