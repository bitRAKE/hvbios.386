; HWWTEST.EXE - ordinary Win16 MMSYSTEM client. No private driver calls.
WIN16_386 = 1
include 'win16.inc'
include 'mmsystem.inc'
program 'HWWTEST','Native waveOut regression'
entry CODE:start
stack 8192
segment CODE code preload fixed
start:
        invoke InitTask
        test ax,ax
        jz quit
        push di
        invoke WaitEvent,0
        callfar InitApp
        call checkpoint
        invoke waveOutGetNumDevs
if defined NOHOST
        test ax,ax
        jnz fail
        jmp passed
end if
        test ax,ax
        jz fail
        inc [step]
        invoke waveOutGetDevCaps,0,far caps,sizeof.WAVEOUTCAPS
        call check
        cmp dword [caps.szPname],'Hype'
        jne fail
        cmp [caps.wChannels],1
        jne fail
        mov [fmt.wf.nChannels],2
        invoke waveOutOpen,long 0,0,far fmt,long 0,long 0,long WAVE_FORMAT_QUERY
        cmp ax,WAVERR_BADFORMAT
        jne fail
        mov [fmt.wf.nChannels],1
        call checkpoint
        ; Allow the shell's startup WAV to finish before taking the device.
        invoke timeGetTime
        mov [began],ax
.startup:
        invoke Yield
        invoke timeGetTime
        sub ax,[began]
        cmp ax,2400
        jb .startup
        call run
if defined STRESS
        jmp passed
end if
        mov [phase],'2'
        mov [fmt.wBitsPerSample],16
        mov [fmt.wf.nSamplesPerSec],22050
        mov [fmt.wf.nAvgBytesPerSec],44100
        mov [fmt.wf.nBlockAlign],2
        mov si,pcm
        mov cx,12288
.convert:
        movzx ax,byte [si]
        sub ax,128
        shl ax,8
        mov [si],ax
        add si,2
        loop .convert
        call run
passed:
        mov dword [status],'PASS'
        xor ax,ax
fail:
        mov [errorCode],ax
        call record
quit:
        mov ax,4C00h
        int 21h
check:
        test ax,ax
        jnz fail
        inc [step]
        ret
checkpoint:
        mov [errorCode],0
        call record
        ret
run:
        mov [step],'A'
        mov [events],0
        mov [closed],0
        mov [done],0
        mov [mistake],0
        invoke waveOutOpen,long 0,0,far fmt,long 0,long 0,long WAVE_FORMAT_QUERY
        call check
        invoke GetCurrentTask
        mov [task],ax
        invoke waveOutOpen,far hOut,WAVE_MAPPER,far fmt,0:[task],long 11223344h,long CALLBACK_TASK
        call check
        call collect
        cmp [events],1
        jne fail
        call checkpoint
        setptr first.lpData,pcm
if defined STRESS
        mov [first.dwBufferLength],49152
        mov [first.dwFlags],WHDR_BEGINLOOP or WHDR_ENDLOOP
        mov [first.dwLoops],2
else
        mov [first.dwBufferLength],24576
end if
        setptr second.lpData,pcm+2048
        mov [second.dwBufferLength],4096
        invoke waveOutPrepareHeader,[hOut],far first,sizeof.WAVEHDR
        call check
        invoke waveOutPrepareHeader,[hOut],far second,sizeof.WAVEHDR
        call check
        invoke waveOutPause,[hOut]
        call check
        invoke waveOutWrite,[hOut],far first,sizeof.WAVEHDR
        call check
        invoke waveOutWrite,[hOut],far second,sizeof.WAVEHDR
        call check
        test [first.dwFlags],WHDR_INQUEUE
        jz fail
        call collect
        cmp [done],0
        jne fail
        invoke waveOutClose,[hOut]
        cmp ax,WAVERR_STILLPLAYING
        jne fail
        call checkpoint
        invoke waveOutRestart,[hOut]
        call check
        invoke timeGetTime
        mov [began],ax
.wait:
        invoke Yield
        invoke timeGetTime
        sub ax,[began]
        cmp ax,18000
        jae fail
        call collect
        cmp [done],2
        jb .wait
        invoke timeGetTime
        sub ax,[began]
        mov [elapsed],ax
        call checkpoint
        mov [pos.wType],TIME_BYTES
        invoke waveOutGetPosition,[hOut],far pos,sizeof.MMTIME
        call check
        mov eax,dword [pos.u]
        mov [measured],eax
if defined STRESS
        cmp eax,102400
else
        cmp eax,28672
end if
        jne fail
        mov [pos.wType],TIME_SAMPLES
        invoke waveOutGetPosition,[hOut],far pos,sizeof.MMTIME
        call check
if defined STRESS
        mov eax,102400
else
        mov eax,28672
end if
        cmp [phase],'1'
        je @f
        shr eax,1
    @@:
        cmp eax,dword [pos.u]
        jne fail
        mov [pos.wType],TIME_MS
        invoke waveOutGetPosition,[hOut],far pos,sizeof.MMTIME
        call check
if defined STRESS
        mov eax,9287
else
        mov eax,2600
end if
        cmp [phase],'1'
        je @f
        mov eax,650
    @@:
        cmp eax,dword [pos.u]
        jne fail
        test [second.dwFlags],WHDR_DONE
        jz fail
        invoke waveOutPause,[hOut]
        call check
        invoke waveOutWrite,[hOut],far first,sizeof.WAVEHDR
        call check
        invoke waveOutReset,[hOut]
        call check
        call collect
        cmp [done],3
        jne fail
        test [first.dwFlags],WHDR_INQUEUE
        jnz fail
        invoke waveOutGetPosition,[hOut],far pos,sizeof.MMTIME
        call check
        cmp dword [pos.u],0
        jne fail
        invoke waveOutUnprepareHeader,[hOut],far first,sizeof.WAVEHDR
        call check
        invoke waveOutUnprepareHeader,[hOut],far second,sizeof.WAVEHDR
        call check
        invoke waveOutClose,[hOut]
        call check
        call collect
        cmp [closed],1
        jne fail
        cmp [mistake],0
        jne fail
        call checkpoint
        ret

; Win16 function callbacks must live in a fixed DLL segment. Exercise
; the application's ordinary task queue and verify handle and far pointer.
collect:
        invoke PeekMessage,far msg,0,MM_WOM_OPEN,MM_WOM_DONE,PM_REMOVE
        test ax,ax
        jz .leave
        mov ax,[hOut]
        cmp ax,[msg.wParam]
        jne .bad
        cmp [msg.message],MM_WOM_OPEN
        jne @f
        inc [events]
        jmp collect
    @@:
        cmp [msg.message],MM_WOM_CLOSE
        jne @f
        inc [closed]
        jmp collect
    @@:
        mov ax,first
        cmp [done],1
        jne @f
        mov ax,second
    @@:
        cmp ax,word [msg.lParam]
        jne .bad
        mov ax,ds
        cmp ax,word [msg.lParam+2]
        jne .bad
        inc [done]
        jmp collect
.bad:
        inc [mistake]
.leave:
        ret
record:
        pushad
        mov dx,logname
        xor cx,cx
        mov ah,3Ch
        int 21h
        jc .out
        mov bx,ax
        mov dx,status
        mov cx,logEnd-status
        mov ah,40h
        int 21h
        mov ah,3Eh
        int 21h
.out:
        popad
        ret

segment DATA data preload fixed
logname db 'C:\WAVETEST.LOG',0
status db 'FAIL '
phase db '1'
step db '0'
events db 0
done db 0
closed db 0
mistake db 0
errorCode dw 0
elapsed dw 0
measured dd 0
logEnd:
db 0
hOut dw 0
began dw 0
task dw 0
msg MSG
fmt PCMWAVEFORMAT <WAVE_FORMAT_PCM,1,11025,11025,1>,8
caps WAVEOUTCAPS
pos MMTIME
first WAVEHDR
second WAVEHDR
pcm:
include 'tone.inc'
if defined STRESS
include 'tone.inc'
end if
