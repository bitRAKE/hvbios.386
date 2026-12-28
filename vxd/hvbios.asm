; HVBIOS.386 - lets Windows 3.1x run in 386 enhanced mode under Hyper-V (generation 1 VM).
; Assemble with flat assembler g:  fasmg hvbios.asm hvbios.386
; Install: copy to WINDOWS\SYSTEM and add  device=hvbios.386  to [386Enh] in SYSTEM.INI.
;
; Hyper-V's BIOS does two things that the enhanced-mode kernel does not survive:
;
; 1. It times delays with RDMSR on the hypervisor's reference counter (MSR 40000020h). BIOS code runs
;    in V86 mode, where RDMSR faults, and the kernel does not know the instruction.
;    -> a V86 GP fault hook does the RDMSR for MSRs 40000000h-400000FFh.
;
; 2. It locks disk buffers with the Virtual DMA Services (INT 4Bh, AX=8105h), overwrites the DMA
;    descriptor (DDS) with the ATA result registers, and then unlocks through it (AX=8106h). Windows
;    then touches unmapped memory.
;    -> an INT 4Bh hook keeps a copy of the DDS at lock time. If the DDS has changed when the ROM
;       unlocks, the call is pointed at the copy. Only calls made from ROM (CS >= E000h) are looked at.

; fasmg -i "TESTING=1" also serves callers outside ROM, which test\hvtest.asm needs.

format binary as '386'
include 'cpu/p5.inc'
use32

Device_Init                     = 1
VMM                             = 1
Hook_V86_Int_Chain              = 41h
Hook_V86_Fault                  = 7Fh
_Allocate_Global_V86_Data_Area  = 0A8h
GVDAParaAlign                   = 4

virtual at ebp                  ; client registers
  c_edi dd ?,?,?,?
  c_ebx dd ?
  c_edx dd ?
  c_ecx dd ?
  c_eax dd ?,?
  c_eip dd ?
  c_cs  dd ?,?,?,?
  c_es  dd ?
end virtual

macro VMMcall service
        int     20h
        dw      service, VMM
end macro

; ---- MZ stub ------------------------------------------------------------------------------------
org 0
mz:     db 'MZ'
        dw 80h, 1, 0, 4, 0, 0FFFFh, 0, 0B8h, 0, 0, 0, 40h
        db 3Ch-($-mz) dup 0
        dd le-mz
        use16
        push    cs
        pop     ds
        mov     dx,stubmsg-40h
        mov     ah,9
        int     21h
        mov     ax,4C01h
        int     21h
stubmsg db 'Windows 3.1x device driver.',13,10,'$'
        db 80h-($-mz) dup 0
        use32

; ---- LE header ----------------------------------------------------------------------------------
le:     db 'LE',0,0
        dd 0                    ; format level
        dw 2,4                  ; 386, Windows 386
        dd 0                    ; module version
        dd 8020h                ; module flags
        dd 1                    ; pages
        dd 0,0,0,0              ; no entry point or stack
        dd 1000h                ; page size
        dd image_size           ; bytes on last page
        dd fix_end-fix_pages,0  ; fixup section size, checksum
        dd fix_pages-objects,0  ; loader section size, checksum
        dd objects-le,1         ; object table, count
        dd pagemap-le,0         ; page map, iterated data
        dd 0,0                  ; resources
        dd resnames-le,entries-le
        dd 0,0                  ; module directives
        dd fix_pages-le,fix_records-le
        dd fix_end-le,0         ; import modules, count
        dd fix_end-le,0         ; import procedures, page checksums
        dd image-mz             ; data pages (from start of file)
        dd 1                    ; preload pages
        dd 0,0,0                ; non-resident names
        dd 0                    ; automatic data object
        db 0C0h-($-le) dup 0
        dw 0,30Ah               ; device ID (none), DDK version

objects dd image_size, 0, 2045h, 1, 1, 0        ; readable, executable, preload, 32-bit
pagemap db 0,0,1,0
resnames db 6,'HVBIOS'
        dw 0
        db 0
entries db 1,3                  ; one 32-bit entry
        dw 1                    ; object
        db 3                    ; exported, shared
        dd ddb
        db 0
fix_pages dd 0, fix_end-1-fix_records

macro fixups list&
        iterate <at,target>, list
                db 7,0                  ; 32-bit offset, internal
                dw at
                db 1
                dw target
        end iterate
end macro
fix_records:
        fixups f_ddb,control, f1,data_base, f2,on_gp, f3,on_int4b, f4,data_base, f5,old_gp
        db 0
fix_end:
        db 200h-($-mz) dup 0

; ---- the driver ---------------------------------------------------------------------------------
image:
org 0
ddb:    dd 0                    ; next
        dw 30Ah,0               ; SDK version, device number (none)
        db 1,0                  ; driver version
        dw 0
        db 'HVBIOS  '
        dd 1                    ; init order: right after the VMM, before anything uses the disk
f_ddb   dd control
        dd 0,0,0,0,0,0,0

control:
        cmp     eax,Device_Init
        jne     .done
        pushad
        mov     edi,data_base
f1 = $-4
        push    GVDAParaAlign
        push    16
        VMMcall _Allocate_Global_V86_Data_Area
        add     esp,8
        mov     [edi+v86_copy-data_base],eax
        mov     esi,on_gp
f2 = $-4
        mov     eax,0Dh
        VMMcall Hook_V86_Fault
        mov     [edi+old_gp-data_base],esi
        cmp     dword [edi+v86_copy-data_base],0
        je      .no_copy        ; no room for a copy: leave INT 4Bh alone
        mov     esi,on_int4b
f3 = $-4
        mov     eax,4Bh
        VMMcall Hook_V86_Int_Chain
.no_copy:
        popad
.done:  clc
        ret

; V86 general protection fault. EBX = VM, EBP -> client registers. Must preserve everything if it chains.
on_gp:  pushad
        movzx   esi,word [c_cs]
        shl     esi,4
        add     esi,[c_eip]
        cmp     word [esi],320Fh                ; RDMSR
        jne     .chain
        mov     ecx,[c_ecx]
        mov     eax,ecx
        and     eax,0FFFFFF00h
        cmp     eax,40000000h
        jne     .chain
        rdmsr
        mov     [c_eax],eax
        mov     [c_edx],edx
        add     dword [c_eip],2
        popad
        ret
.chain: popad
        jmp     dword [old_gp]
f5 = $-4

; INT 4Bh in V86 mode. EBX = VM, EBP -> client registers. Always returns carry set: pass it on.
on_int4b:
        pushad
        mov     ax,word [c_eax]
        cmp     ax,8105h
        je      .ours
        cmp     ax,8106h
        jne     .pass
.ours:
if ~ defined TESTING
        cmp     word [c_cs],0E000h
        jb      .pass
end if
        mov     edx,data_base
f4 = $-4
        movzx   esi,word [c_es]                 ; ESI = linear address of the caller's DDS
        shl     esi,4
        movzx   ecx,word [c_edi]
        add     esi,ecx
        cld
        cmp     ax,8106h
        je      .unlock

        mov     [edx+lock_vm-data_base],ebx     ; lock: remember the DDS
        mov     [edx+lock_dds-data_base],esi
        lea     edi,[edx+lock_copy-data_base]
        movsd
        movsd
        movsd
        movsd
        jmp     .pass

.unlock:
        cmp     [edx+lock_vm-data_base],ebx
        jne     .pass
        cmp     [edx+lock_dds-data_base],esi
        jne     .pass
        mov     dword [edx+lock_vm-data_base],0
        lea     edi,[edx+lock_copy-data_base]
        mov     ecx,10                          ; size, linear offset, segment
        repe    cmpsb
        je      .pass                           ; not damaged
        lea     esi,[edx+lock_copy-data_base]
        mov     eax,[edx+v86_copy-data_base]
        mov     edi,eax
        movsd
        movsd
        movsd
        movsd
        shr     eax,4                           ; the ROM saves and restores ES:DI around the call
        mov     word [c_es],ax
        mov     word [c_edi],0
.pass:  popad
        stc
        ret

        db (-$) and 3 dup 90h
data_base:
old_gp    dd 0
v86_copy  dd 0                  ; linear address of 16 bytes that V86 code can see
lock_vm   dd 0                  ; last lock: VM, address and contents of the DDS
lock_dds  dd 0
lock_copy dd 0,0,0,0
image_size = $
