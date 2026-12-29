; QEMU-only transport fixture. Write the complete byte stream to debugcon.
; Always delay a reply. No test code is included in the shipping driver.
test_send:
        push cx di
.loop:
        mov al,[es:di]
        out 0E9h,al
        inc di
        loop .loop
        pop di cx
        mov eax,[sequence]
        mov [mockAck+4],eax
        mov eax,[digest]
        mov [mockAck+12],eax
        mov [mockWait],6
        mov ax,1
        ret
test_receive:
        mov ax,100h
        cmp [mockWait],0
        je .ready
        dec [mockWait]
        ret
.ready:
        mov si,[received]
        movzx ax,byte [mockAck+si]
        ret
