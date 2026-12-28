; Optional path from the DOS PSP or Windows InitTask. This parser handles
; one unquoted 8.3 path and bounded little-endian RIFF PCM files.
MAX_WAVE = 49152

copy_path:
        xor si,si
    .space:
        cmp byte [es:bx],' '
        jne .next
        inc bx
        jmp .space
    .next:
        mov al,[es:bx]
        inc bx
        cmp al,20h
        jbe .done
        cmp si,126
        jae .done
        mov [filename+si],al
        inc si
        jmp .next
    .done:
        mov byte [filename+si],0
        ret

read_wave:
        mov dx,filename
        mov ax,3D00h
        int 21h
        jnc @f
        ret
    @@:
        mov bx,ax
        mov cx,MAX_WAVE+1
        mov dx,pcm
        mov ah,3Fh
        int 21h
        pushf
        push ax
        mov ah,3Eh
        int 21h
        pop ax
        popf
        jc .invalid
        cmp ax,44
        jb .invalid
        cmp ax,MAX_WAVE
        ja .invalid
        cmp word [pcm],'RI'
        jne .invalid
        cmp word [pcm+2],'FF'
        jne .invalid
        cmp word [pcm+6],0
        jne .invalid
        mov dx,[pcm+4]
        add dx,8
        jc .invalid
        cmp dx,ax
        ja .invalid
        cmp word [pcm+8],'WA'
        jne .invalid
        cmp word [pcm+10],'VE'
        jne .invalid
        jmp .valid
    .invalid:
        stc
        ret
    .valid:
        mov si,pcm+12
        add dx,pcm
        xor bx,bx                      ; have format
    .chunk:
        mov cx,dx
        sub cx,si
        jc .bad
        cmp cx,8
        jb .bad
        sub cx,8
        cmp word [si+6],0
        jne .bad
        mov ax,[si+4]
        cmp ax,cx
        ja .bad
        mov cx,ax
        add si,8
        cmp word [si-8],'fm'
        jne .data
        cmp word [si-6],'t '
        jne .skip
        cmp cx,16
        jb .bad
        cmp word [si],1
        jne .bad
        cmp word [si+2],1
        jne .bad
        cmp word [si+6],0
        jne .bad
        jmp .format
    .bad:
        stc
        ret
    .format:
        mov ax,[si+4]
        cmp ax,8000
        jb .bad
        cmp ax,48000
        ja .bad
        mov word [sampleRate],ax
        mov ax,[si+14]
        cmp ax,8
        je @f
        cmp ax,16
        jne .bad
    @@:
        mov word [bits],ax
        shr ax,3
        cmp ax,[si+12]
        jne .bad
        mov bx,ax
        jmp .skip
    .data:
        cmp word [si-8],'da'
        jne .skip
        cmp word [si-6],'ta'
        jne .skip
        test bx,bx
        jz .bad
        jcxz .bad
        dec bx
        test bx,cx
        jnz .bad
        mov word [payload],cx
        push ds
        pop es
        mov di,pcm
        cld
        rep movsb
        clc
        ret
    .skip:
        inc cx
        and cx,0FFFEh
        add si,cx
        jmp .chunk
