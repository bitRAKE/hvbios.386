; HVWAVE.DRV - Windows 3.1 wave output over HVA1. 386 enhanced mode.
; Win16 FAR PASCAL entry points must load DGROUP and pop the DDK argument
; bytes. The toolkit's 32/64-bit proc conventions cannot describe these frames.
WIN16_386 = 1
include 'ddk16.inc'
include 'wire.inc'
library 'HVWAVE','Hyper-V PCM output'
MAX_FRAME = 32768
assert MAX_FRAME <= PCM_LIMIT

segment CODE code preload fixed
exportat MM.ord.DriverProc,DriverProc
exportat MM.ord.wodMessage,wodMessage
DriverProc:
        push bp
        mov bp,sp
        push ds si di
        mov ax,DATA
        mov ds,ax
        mov ax,[bp+14]
        cmp ax,DRV_DISABLE
        je .shutdown
        cmp ax,DRV_FREE
        je .shutdown
        cmp ax,DRV_CLOSE
        jbe .ok
        cmp ax,DRV_QUERYCONFIGURE
        je .no
        invoke DefDriverProc,word [bp+20]:word [bp+18],word [bp+16],ax,word [bp+12]:word [bp+10],word [bp+8]:word [bp+6]
        jmp .return
.shutdown:
        inc [gate]
        call stop_timer
        call flush
        mov [opened],0
        dec [gate]
.ok:
        mov ax,1
        jmp .result
.no:
        xor ax,ax
.result:
        xor dx,dx
.return:
        pop di si ds bp
        retf 16

; WODM_PREPARE and WODM_UNPREPARE deliberately delegate to MMSYSTEM.
; Its fallback locks both the application header and the huge sample array.
wodMessage:
        push bp
        mov bp,sp
        push ds si di
        mov ax,DATA
        mov ds,ax
        cld
        inc [gate]
        cmp [gate],1
        jne occupied
        mov ax,[bp+MM.message]
        cmp ax,WODM_INIT
        je success
        cmp ax,WODM_GETNUMDEVS
        je count_devices
        cmp word [bp+MM.device],0
        jne bad_device
        cmp ax,WODM_GETDEVCAPS
        je get_caps
        cmp ax,WODM_OPEN
        je open_device
        cmp [opened],0
        je bad_handle
        mov dx,[cookie]
        cmp word [bp+MM.instance],dx
        jne bad_handle
        cmp ax,WODM_CLOSE
        je close_device
        cmp ax,WODM_WRITE
        je queue_header
        cmp ax,WODM_RESET
        je reset_stream
        cmp ax,WODM_GETPOS
        je position
        cmp ax,WODM_PAUSE
        je pause_stream
        cmp ax,WODM_RESTART
        je restart_stream
        cmp ax,WODM_BREAKLOOP
        je break_loop
unsupported:
        mov ax,MMSYSERR_NOTSUPPORTED
        jmp result
bad_device:
        mov ax,MMSYSERR_BADDEVICEID
        jmp result
bad_handle:
        mov ax,MMSYSERR_INVALHANDLE
        jmp result
bad_format:
        mov ax,WAVERR_BADFORMAT
        jmp result
invalid:
        mov ax,MMSYSERR_INVALPARAM
        jmp result
occupied:
        mov ax,MMSYSERR_ALLOCATED
        jmp result
playing:
        mov ax,WAVERR_STILLPLAYING
        jmp result
unprepared:
        mov ax,WAVERR_UNPREPARED
        jmp result
offline:
        mov ax,MMSYSERR_NOTENABLED
        jmp result
no_timer:
        mov ax,MMSYSERR_NOMEM
        jmp result
success:
        xor ax,ax
result:
        dec [gate]
        xor dx,dx
        pop di si ds bp
        retf MM.argbytes

; Check the socket at enumeration and again at open. Never claim a silent
; output device on a machine with no listener.
connected:
        cmp [broken],0
        jne .no
if defined QEMU_TEST
        mov ax,5348h
else
        xor di,di
        mov es,di
        mov bx,4856h
        mov ax,1684h
        int 2Fh
        mov word [api],di
        mov word [api+2],es
        mov ax,es
        test ax,ax
        jz .no
        mov ax,9
        call far [api]
end if
        cmp ax,5348h
        ret
.no:
        xor ax,ax
        cmp ax,1
        ret
count_devices:
        call connected
        jne success
        mov ax,1
        jmp result

get_caps:
        mov cx,[bp+MM.param2]
        cmp cx,sizeof.WAVEOUTCAPS
        jbe @f
        mov cx,sizeof.WAVEOUTCAPS
    @@:
        les di,[bp+MM.param1]
        mov si,caps
        rep movsb
        jmp success

open_device:
        les di,[bp+MM.param1]
        les di,[es:di+WAVEOPENDESC.lpFormat]
        cmp word [es:di+WAVEFORMAT.wFormatTag],WAVE_FORMAT_PCM
        jne bad_format
        cmp word [es:di+WAVEFORMAT.nChannels],1
        jne bad_format
        mov eax,[es:di+WAVEFORMAT.nSamplesPerSec]
        cmp eax,8000
        jb bad_format
        cmp eax,48000
        ja bad_format
        mov cx,[es:di+PCMWAVEFORMAT.wBitsPerSample]
        cmp cx,8
        je @f
        cmp cx,16
        jne bad_format
        shl eax,1
    @@:
        cmp eax,[es:di+WAVEFORMAT.nAvgBytesPerSec]
        jne bad_format
        shr cx,3
        cmp cx,[es:di+WAVEFORMAT.nBlockAlign]
        jne bad_format
        test word [bp+MM.param2],WAVE_FORMAT_QUERY
        jnz success
        cmp [opened],0
        jne occupied
        call connected
        jne offline
        les di,[bp+MM.param1]
        mov ax,[es:di+WAVEOPENDESC.hWave]
        mov [device],ax
        mov eax,[es:di+WAVEOPENDESC.dwCallback]
        mov [cb],eax
        mov eax,[es:di+WAVEOPENDESC.dwInstance]
        mov [client],eax
        mov ax,[bp+MM.param2+2]
        and ax,DCB_TYPEMASK
        mov [cbType],ax
        les di,[es:di+WAVEOPENDESC.lpFormat]
        mov eax,[es:di+WAVEFORMAT.nSamplesPerSec]
        mov [hz],eax
        movzx eax,word [es:di+PCMWAVEFORMAT.wBitsPerSample]
        mov [widthBits],eax
        cmp [timer],0                   ; a reset record is still draining
        jne .ready
        invoke GlobalPageLock,ds
        test ax,ax
        jz no_timer
        invoke GlobalPageLock,cs
        test ax,ax
        jz .unlock_data
        invoke timeSetEvent,10,5,CODE:tick,long 0,TIME_PERIODIC
        test ax,ax
        jnz .started
        invoke GlobalPageUnlock,cs
.unlock_data:
        invoke GlobalPageUnlock,ds
        jmp no_timer
.started:
        mov [timer],ax
.ready:
        mov [opened],1
        mov [paused],0
        mov [completed],0
        inc [cookie]
        movzx eax,[cookie]
        les di,[bp+MM.instance]
        mov [es:di],eax
        mov ax,MM_WOM_OPEN
        xor edx,edx
        call notify
        jmp success

stop_timer:
        cmp [timer],0
        je .done
        invoke timeKillEvent,[timer]
        mov [timer],0
        invoke GlobalPageUnlock,cs
        invoke GlobalPageUnlock,ds
.done:
        ret

close_device:
        cmp [head],0
        jne playing
        ; Keep the locked timer while a discarded record drains. Reuse it
        ; on the next open and release on a clean close or DRV_DISABLE.
        cmp [pending],0
        jne .closed
        call stop_timer
.closed:
        mov [opened],0
        mov ax,MM_WOM_CLOSE
        xor edx,edx
        call notify
        jmp success

pause_stream:
        mov [paused],1
        jmp success
restart_stream:
        mov [paused],0
        jmp success
break_loop:
        cmp [head],0
        je success
        mov [repeats],1
        jmp success
reset_stream:
        call flush
        mov [completed],0
        mov [paused],0
        jmp success
position:
        cmp word [bp+MM.param2],sizeof.MMTIME
        jb invalid
        les di,[bp+MM.param1]
        mov eax,[completed]
        mov cx,[es:di+MMTIME.wType]
        cmp cx,TIME_BYTES
        je .save
        cmp [widthBits],16
        jne @f
        shr eax,1
    @@:
        cmp cx,TIME_SAMPLES
        je .save
        mov cx,TIME_MS
        mov edx,1000
        mul edx
        div [hz]
.save:
        mov [es:di+MMTIME.wType],cx
        mov dword [es:di+MMTIME.u],eax
        jmp success

queue_header:
        cmp [broken],0
        jne offline
        cmp word [bp+MM.param2],sizeof.WAVEHDR
        jb invalid
        les di,[bp+MM.param1]
        mov ax,word [es:di+WAVEHDR.dwFlags]
        test ax,WHDR_PREPARED
        jz unprepared
        test ax,WHDR_INQUEUE
        jnz playing
        and ax,WHDR_BEGINLOOP or WHDR_ENDLOOP
        jz .aligned
        cmp ax,WHDR_BEGINLOOP or WHDR_ENDLOOP
        jne unsupported
.aligned:
        cmp [widthBits],16
        jne .enqueue
        test byte [es:di+WAVEHDR.dwBufferLength],1
        jnz invalid
.enqueue:
        and word [es:di+WAVEHDR.dwFlags],0FFFFh-WHDR_DONE
        or word [es:di+WAVEHDR.dwFlags],WHDR_INQUEUE
        mov dword [es:di+WAVEHDR.lpNext],0
        mov eax,[bp+MM.param1]
        cmp [head],0
        jne .append
        mov [head],eax
        jmp .last
.append:
        les di,[tail]
        mov [es:di+WAVEHDR.lpNext],eax
.last:
        mov [tail],eax
        jmp success

; Callback argument 1 is a full far pointer, not just the header offset.
notify:
        cmp [cbType],DCB_NULL
        je .done
        push dword [cb]
        push [cbType]
        push [device]
        push ax
        push dword [client]
        push edx
        push dword 0
        callfar DriverCallback
.done:
        ret

finish_head:
        les di,[head]
        mov edx,[head]
        mov eax,[es:di+WAVEHDR.lpNext]
        mov [head],eax
        mov dword [es:di+WAVEHDR.lpNext],0
        and word [es:di+WAVEHDR.dwFlags],0FFFFh-WHDR_INQUEUE
        or word [es:di+WAVEHDR.dwFlags],WHDR_DONE
        mov [cursor],0
        mov [repeats],0
        mov ax,MM_WOM_DONE
        jmp notify

; The host cannot cancel a submitted HVA1 record. All its bytes are in
; private locked storage. Drain its reply without touching returned headers.
flush:
        cmp [pending],0
        je .next
        cmp [sent],0
        jne .discard
        mov [pending],0
.discard:
        mov [orphan],1
.next:
        cmp [head],0
        je .done
        call finish_head
        jmp .next
.done:
        mov [tail],0
        ret

; The multimedia timer can interrupt a client call. Do no USER, DOS or
; allocation work here. Only one staged record and one ACK can be active.
tick:
        push ds es
        pushad
        mov ax,DATA
        mov ds,ax
        cld
        cmp [gate],0
        jne .exit
        inc [gate]
        cmp [opened],0
        jne .work
        cmp [pending],0
        je .leave
.work:
        call pump
.leave:
        dec [gate]
.exit:
        popad
        pop es ds
        retf 16

pump:
        cmp [pending],0
        jne .continue
        cmp [head],0
        je .done
        cmp [paused],0
        jne .done
        les di,[head]
        cmp [repeats],0
        jne .length
        mov [repeats],1
        test byte [es:di+WAVEHDR.dwFlags],WHDR_BEGINLOOP
        jz .length
        mov eax,[es:di+WAVEHDR.dwLoops]
        test eax,eax
        jz .length
        mov [repeats],eax
.length:
        mov eax,[es:di+WAVEHDR.dwBufferLength]
        sub eax,[cursor]
        jz finish_head
        cmp eax,MAX_FRAME
        jbe @f
        mov eax,MAX_FRAME
    @@:
        mov [nbytes],eax
        mov cx,ax
        mov eax,[hz]
        mov [rate],eax
        mov eax,[widthBits]
        mov [bits],eax
        ; 386 enhanced-mode huge selectors advance by eight per 64 KiB.
        movzx eax,word [es:di+WAVEHDR.lpData]
        add eax,[cursor]
        mov si,ax
        shr eax,16
        shl ax,3
        add ax,word [es:di+WAVEHDR.lpData+2]
        mov es,ax
        mov di,samples
        xor edx,edx
.copy:
        movzx eax,byte [es:si]
        mov [di],al
        rol edx,5
        add edx,eax
        inc di
        inc si
        jnz .more
        cmp cx,1
        je .more
        mov ax,es
        add ax,8
        mov es,ax
.more:
        loop .copy
        mov [digest],edx
        inc [sequence]
        mov [sent],0
        mov [received],0
        mov [orphan],0
        mov [pending],1
        mov [budget],1500
.continue:
        dec [budget]
        jz .failed
        mov bx,8
.send:
        mov di,[sent]
        mov cx,word [nbytes]
        add cx,PCM_HEADER
        sub cx,di
        jz .read
        cmp cx,1024
        jbe @f
        mov cx,1024
    @@:
        add di,frame
        push ds
        pop es
if defined QEMU_TEST
        call test_send
else
        mov ax,7
        call far [api]
end if
        test ax,ax
        jz .done
        cmp ax,1
        jne .failed
        add [sent],cx
        dec bx
        jnz .send
.done:
        ret
.read:
if defined QEMU_TEST
        call test_receive
else
        mov ax,8
        call far [api]
end if
        cmp ax,100h
        je .done
        ja .failed
        mov si,[received]
        mov [reply+si],al
        inc [received]
        cmp [received],PCM_REPLY
        jb .read
        cmp dword [reply],PCM_ACK
        jne .failed
        mov eax,[sequence]
        cmp dword [reply+4],eax
        jne .failed
        cmp dword [reply+8],0
        jne .failed
        mov eax,[digest]
        cmp dword [reply+12],eax
        jne .failed
        mov [pending],0
        cmp [orphan],0
        jne .done
        mov eax,[nbytes]
        add [completed],eax
        add [cursor],eax
        les di,[head]
        mov eax,[cursor]
        cmp eax,[es:di+WAVEHDR.dwBufferLength]
        jb .done
        mov [cursor],0
        dec [repeats]
        jz finish_head
        ret
.failed:
        mov [pending],0
        mov [broken],1
        jmp flush

if defined QEMU_TEST
        include 'qendpoint.inc'
end if

segment DATA data preload fixed
caps:
        dw 0,1,0100h
nameText db 'Hyper-V PCM',0
        db 32-($-nameText) dup 0
        dd WAVE_FORMAT_1M08 or WAVE_FORMAT_1M16 or WAVE_FORMAT_2M08 or WAVE_FORMAT_2M16 or WAVE_FORMAT_4M08 or WAVE_FORMAT_4M16
        dw 1
        dd 0
assert $-caps = sizeof.WAVEOUTCAPS
api dd 0
gate db 0
opened db 0
paused db 0
broken db 0
orphan db 0
pending db 0
timer dw 0
cookie dw 0
cbType dw 0
device dw 0
cb dd 0
client dd 0
hz dd 0
widthBits dd 0
head dd 0
tail dd 0
cursor dd 0
repeats dd 0
completed dd 0
sent dw 0
received dw 0
budget dw 0
reply db PCM_REPLY dup 0
if defined QEMU_TEST
mockAck dd PCM_ACK,0,0,0
mockWait dw 0
end if
frame:
        dd PCM_MAGIC
sequence dd 31000000h
nbytes dd 0
rate dd 0
bits dd 0
digest dd 0
samples rb MAX_FRAME
assert samples-frame = PCM_HEADER
