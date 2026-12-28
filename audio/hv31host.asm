; HV31HOST - Win64 Hyper-V socket PCM receiver. Pass the guest VM ID in braces.
include 'win64w.inc'
format PE64 console 6.0
entry start
include 'wire.inc'
AF_HV = 34
HV_RAW = 1
struct HvAddress
  family dw ?
  reserved dw ?
  vm db 16 dup ?
  service db 16 dup ?
ends
struct AudioHeader
  dataPtr dq ?
  length dd ?
  recorded dd ?
  user dq ?
  flags dd ?
  loops dd ?
  nextPtr dq ?
  reserved dq ?
ends
section '.text' code readable executable
start:
        sub rsp,8
        invoke GetStdHandle,-11
        mov [stdout],rax
        invoke GetCommandLineW
        invoke CommandLineToArgvW,rax,argc
        test rax,rax
        jz usage
        cmp [argc],2
        jne usage
        mov rcx,[rax+8]
        invoke CLSIDFromString,rcx,allowed
        test eax,eax
        jnz usage
        invoke WSAStartup,202h,wsadata
        test eax,eax
        jnz failed
        invoke socket,AF_HV,1,HV_RAW
        cmp rax,-1
        je failed
        mov [listener],rax
        invoke bind,rax,address,sizeof.HvAddress
        test eax,eax
        jnz failed
        invoke listen,[listener],2
        test eax,eax
        jnz failed
        fastcall report,ready,0
again:
        mov [addrsize],sizeof.HvAddress
        invoke accept,[listener],peer,addrsize
        cmp rax,-1
        je failed
        mov [client],rax
        cmp [addrsize],sizeof.HvAddress
        jne refuse
        mov rax,qword [peer.vm]
        xor rax,[allowed]
        mov rdx,qword [peer.vm+8]
        xor rdx,[allowed+8]
        or rax,rdx
        jnz refuse
        fastcall report,connected,0
        invoke setsockopt,[client],0FFFFh,1005h,timeout,4
        test eax,eax
        jnz close_peer
        fastcall session
        jmp close_peer
refuse:
        fastcall report,denied,dword [peer.vm]
close_peer:
        invoke closesocket,[client]
        fastcall report,disconnected,0
        jmp again
usage:
        fastcall report,syntax,0
        invoke ExitProcess,2
failed:
        invoke WSAGetLastError
        fastcall report,errorText,eax
        invoke ExitProcess,1

; Format strings are internal and accept one 32-bit argument.
proc report
        mov r8d,edx
        mov rdx,rcx
        invoke wsprintfA,linebuf,rdx,r8
        invoke WriteFile,[stdout],linebuf,eax,written,0
        ret
endp

; AF_HYPERV is a byte stream. A single recv may span part of one frame.
proc transfer uses rsi rdi rbx
        mov rsi,rcx
        mov edi,edx
        mov rbx,r8
    .more:
        fastcall rbx,[client],rsi,edi,0
        test eax,eax
        jle .bad
        add rsi,rax
        sub edi,eax
        jnz .more
        mov eax,1
        ret
    .bad:
        xor eax,eax
        ret
endp

proc session uses rsi
    .header:
        ; A guest may be idle for hours. Bound partial frames only.
        invoke setsockopt,[client],0FFFFh,1006h,noTimeout,4
        test eax,eax
        jnz .end
        fastcall transfer,request,1,[recv]
        test eax,eax
        jz .end
        invoke setsockopt,[client],0FFFFh,1006h,timeout,4
        test eax,eax
        jnz .end
        fastcall transfer,request+1,PCM_HEADER-1,[recv]
        test eax,eax
        jz .end
        cmp [request],PCM_MAGIC
        jne .bad
        mov eax,[nbytes]
        dec eax
        cmp eax,PCM_LIMIT
        jae .bad
        mov eax,[rate]
        cmp eax,8000
        jb .bad
        cmp eax,48000
        ja .bad
        mov [fmtRate],eax
        cmp [sampleBits],8
        je .format
        cmp [sampleBits],16
        jne .bad
        test [nbytes],1
        jnz .bad
        add eax,eax
    .format:
        mov [fmtAvg],eax
        mov eax,[sampleBits]
        mov [fmtBits],ax
        shr eax,3
        mov [fmtBlock],ax
        fastcall transfer,samples,[nbytes],[recv]
        test eax,eax
        jz .end
        mov ecx,[nbytes]
        mov rsi,samples
        xor eax,eax
    .sum:
        movzx edx,byte [rsi]
        inc rsi
        rol eax,5
        add eax,edx
        dec ecx
        jnz .sum
        mov [replySum],eax
        cmp eax,[expected]
        jne .bad
        fastcall report,labelId,[seqno]
        fastcall report,labelSize,[nbytes]
        fastcall report,labelRate,[rate]
        fastcall report,labelBits,[sampleBits]
        fastcall report,labelSum,[replySum]
        fastcall playback
        mov [status],eax
        fastcall report,labelDone,eax
        mov eax,[seqno]
        mov [replyId],eax
        fastcall transfer,response,PCM_REPLY,[send]
        test eax,eax
        jnz .header
    .end:
        ret
    .bad:
        fastcall report,malformed,0
        ret
endp

; Serialized short clips. Keep the buffer owned until WHDR_DONE or reset.
proc playback uses rbx rdi
        invoke waveOutOpen,device,0FFFFFFFFh,fmt,0,0,0
        test eax,eax
        jnz .return
        xor eax,eax
        mov rdi,hdr
        mov ecx,sizeof.AudioHeader/8
        rep stosq
        mov qword [hdr.dataPtr],samples
        mov eax,[nbytes]
        mov [hdr.length],eax
        invoke waveOutPrepareHeader,[device],hdr,sizeof.AudioHeader
        mov ebx,eax
        test eax,eax
        jnz .close
        invoke waveOutWrite,[device],hdr,sizeof.AudioHeader
        mov ebx,eax
        test eax,eax
        jnz .skipTime
        invoke GetTickCount64
        mov [started],rax
        mov [progress],0
        lea rdi,[rax+12000]
    .wait:
        test [hdr.flags],1
        jnz .unprepare
        mov [position],4            ; TIME_BYTES
        invoke waveOutGetPosition,[device],position,12
        test eax,eax
        jnz .sleep
        cmp [position],4
        jne .sleep
        mov eax,[position+4]
        cmp eax,[progress]
        jbe .sleep
        mov [progress],eax
    .sleep:
        invoke Sleep,5
        invoke GetTickCount64
        cmp rax,rdi
        jb .wait
        invoke waveOutReset,[device]
        mov ebx,0FFFFh
    .unprepare:
        invoke GetTickCount64
        sub rax,[started]
        fastcall report,labelElapsed,eax
        fastcall report,labelPosition,[progress]
    .skipTime:
        invoke waveOutUnprepareHeader,[device],hdr,sizeof.AudioHeader
        test eax,eax
        jnz .fatal
    .close:
        invoke waveOutClose,[device]
        mov eax,ebx
    .return:
        ret
    .fatal:
        invoke ExitProcess,3
endp

section '.data' data readable writeable
address:
        dw AF_HV,0
        dd 4 dup 0
        service_guid
peer HvAddress
allowed dq 0,0
addrsize dd ?
argc dd ?
timeout dd 15000
noTimeout dd 0
align 8
listener dq ?
client dq ?
stdout dq ?
written dd ?
wsadata db 512 dup ?
linebuf db 256 dup ?
syntax db 'Usage: HV31HOST.exe {guest-VM-GUID}',13,10,0
ready db 'LISTEN HVA1',13,10,0
connected db 'ACCEPT VM matched',13,10,0
denied db 'REFUSED peer %08X',13,10,0
disconnected db 'CLOSE',13,10,0
errorText db 'Winsock error %u',13,10,0
malformed db 'Malformed PCM frame',13,10,0
labelId db 'Clip %08X',13,10,0
labelSize db 'Bytes %u',13,10,0
labelSum db 'Checksum %08X',13,10,0
labelRate db 'Hz %u',13,10,0
labelBits db 'Bits %u',13,10,0
labelElapsed db 'Playback ms %u',13,10,0
labelPosition db 'Position before completion (bytes) %u',13,10,0
labelDone db 'waveOut completion %u',13,10,0
align 8
request dd ?
seqno dd ?
nbytes dd ?
rate dd ?
sampleBits dd ?
expected dd ?
response dd PCM_ACK
replyId dd ?
status dd ?
replySum dd ?
fmt dw 1,1
fmtRate dd ?
fmtAvg dd ?
fmtBlock dw ?
fmtBits dw ?
dw 0
align 8
hdr AudioHeader
device dq ?
started dq ?
position dd 3 dup ?
progress dd ?
samples db PCM_LIMIT dup ?
section '.idata' import data readable
library k,'KERNEL32.DLL',u,'USER32.DLL',s,'SHELL32.DLL',o,'OLE32.DLL',w,'WS2_32.DLL',m,'WINMM.DLL'
import k,GetCommandLineW,'GetCommandLineW',GetStdHandle,'GetStdHandle',WriteFile,'WriteFile',Sleep,'Sleep',GetTickCount64,'GetTickCount64',ExitProcess,'ExitProcess'
import u,wsprintfA,'wsprintfA'
import s,CommandLineToArgvW,'CommandLineToArgvW'
import o,CLSIDFromString,'CLSIDFromString'
import w,WSAStartup,'WSAStartup',WSAGetLastError,'WSAGetLastError',socket,'socket',bind,'bind',listen,'listen',accept,'accept',closesocket,'closesocket',recv,'recv',send,'send',setsockopt,'setsockopt'
import m,waveOutGetPosition,'waveOutGetPosition',waveOutOpen,'waveOutOpen',waveOutPrepareHeader,'waveOutPrepareHeader',waveOutWrite,'waveOutWrite',waveOutReset,'waveOutReset',waveOutUnprepareHeader,'waveOutUnprepareHeader',waveOutClose,'waveOutClose'
section '.reloc' fixups data readable discardable

