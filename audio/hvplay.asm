; Short raw PCM player. Assemble with DOS_PLAYER=1 for real DOS.
; Optional argument: one PCM WAV file. With no path play a quiet test signal.
include 'wire.inc'
if defined DOS_PLAYER
        include 'cpu/80286.inc'
        include 'macro/@@.inc'

        org 100h
        identity = 'DOS1'
else
        include 'win16.inc'
        program 'HVPLAY','Hyper-V PCM test'
        entry CODE:start
        segment CODE code preload
        identity = 'WIN1'
end if
start:
if ~ defined DOS_PLAYER
        invoke InitTask
        test ax,ax
        jz early_exit
        test si,si                   ; serialize Windows players
        jnz early_exit
        call copy_path
        push di
        invoke WaitEvent,0
        callfar InitApp
        test ax,ax
        jnz @f
early_exit:
        mov ax,4C01h
        int 21h
    @@:
else
        mov bx,81h
        call copy_path
end if
        xor di,di
        mov es,di
        mov bx,4856h
        mov ax,1684h
        int 2Fh
        mov word [driver],di
        mov word [driver+2],es
        mov ax,es
        or ax,di
        jz offline
        mov ax,9
        call far [driver]
        cmp ax,5348h
        je online
offline:
        mov dx,nohost
        jmp finish
online:
        cmp byte [filename],0
        je loaded
        call read_wave
        jnc loaded
        mov dx,badWave
        jmp finish
loaded:
        cld
        mov si,pcm
        mov cx,word [payload]
        xor bx,bx
        xor dx,dx
    .hash:
        repeat 5
                shl bx,1
                rcl dx,1
                adc bx,0
        end repeat
        lodsb
        xor ah,ah
        add bx,ax
        adc dx,0
        loop .hash
        mov word [digest],bx
        mov word [digest+2],dx
        call mark
        mov di,frameData
        mov si,word [payload]
        add si,PCM_HEADER
    .part:
        mov cx,1024
        cmp si,cx
        jae @f
        mov cx,si
    @@:
        push ds
        pop es
        push si di cx
        mov ax,7
        call far [driver]
        pop cx di si
        cmp ax,1
        je .advance
        test ax,ax
        jz @f
        jmp offline
    @@: call wait_a_bit
        jc timeout
        jmp .part
    .advance:
        add di,cx
        sub si,cx
        jnz .part
        mov si,answer
    .read:
        push si
        mov ax,8
        call far [driver]
        pop si
        cmp ax,100h
        jb .byte
        je @f
        jmp offline
    @@:
        call wait_a_bit
        jc timeout
        jmp .read
    .byte:
        mov [si],al
        inc si
        cmp si,answer+PCM_REPLY
        jb .read
        mov si,answer
        mov di,wanted
        push ds
        pop es
        cld
        mov cx,6
        repe cmpsw
        jne fail
        mov di,digest
        mov cx,2
        repe cmpsw
        jne fail
        mov dx,success
        jmp finish
fail:
        mov dx,errorText
        jmp finish
timeout:
        mov dx,expired
finish:
        mov [result],dx
if ~ defined DOS_PLAYER
        cmp [wake],0
        je @f
        invoke KillTimer,0,[wake]
    @@:
end if
if defined AUTOMATIC
        mov ah,3Ch
        xor cx,cx
        mov dx,logname
        cmp byte [filename],0
        je @f
        mov dx,wavlog
    @@:
        int 21h
        jc .quit
        mov bx,ax
        mov dx,[result]
        mov si,dx
    .size:
        lodsb
        test al,al
        jnz .size
        mov cx,si
        sub cx,dx
        dec cx
        mov ah,40h
        int 21h
        mov ah,3Eh
        int 21h
else if defined DOS_PLAYER
        mov si,dx
    .print:
        lodsb
        test al,al
        jz .quit
        mov dl,al
        mov ah,2
        int 21h
        jmp .print
else
        invoke MessageBox,0,ds:[result],far captionText,MB_OK
end if
    .quit:
        mov ax,4C01h
        cmp [result],success
        jne @f
        dec ax
    @@: int 21h

; Leaf routines share register state with the 16-bit transfer loop.
mark:
if defined DOS_PLAYER
        mov ah,0
        int 1Ah
        mov [startTick],dx
else
        invoke SetTimer,0,0,30,long 0
        mov [wake],ax
        invoke GetTickCount
        mov [startTick],ax
end if
        ret
wait_a_bit:
        push si di
if defined DOS_PLAYER
        sti
        hlt
        mov ah,0
        int 1Ah
        mov ax,dx
        sub ax,[startTick]
        cmp ax,274
else
        cmp [wake],0
        je .yield
        invoke GetMessage,far tickMessage,0,WM_TIMER,WM_TIMER
        jmp .now
    .yield:
        invoke Yield
    .now:
        invoke GetTickCount
        sub ax,[startTick]
        cmp ax,15000
end if
        cmc
        pop di si
        ret
include 'wav.inc'
if ~ defined DOS_PLAYER
        segment DATA data preload
        wake dw 0
        tickMessage MSG
end if
filename db 128 dup 0
badWave db 'Expected mono PCM WAV, 8 or 16 bits, 8000-48000 Hz, file <= 48 KiB.',13,10,0
driver dd 0
startTick dw 0
result dw 0
captionText db 'Hyper-V audio',0
success db 'PASS PCM checksum and playback completion',13,10,0
nohost db 'No Hyper-V audio connection',13,10,0
expired db 'Timeout waiting for host',13,10,0
errorText db 'Playback or response error',13,10,0
if defined DOS_PLAYER
logname db 'C:\DOSPCM.TXT',0
else
logname db 'C:\WINPCM.TXT',0
end if
wavlog db 'C:\WAVLOG.TXT',0
wanted dd PCM_ACK,identity,0
answer db PCM_REPLY dup 0
frameData dd PCM_MAGIC,identity
payload dd pcm_size
sampleRate dd 11025
bits dd 8
digest dd 0
pcm:
        include 'tone.inc'
pcm_size = $ - pcm
assert pcm_size > 0 & pcm_size <= MAX_WAVE
rb MAX_WAVE+1-pcm_size

