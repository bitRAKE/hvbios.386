; A diagnostic pulse train at modest amplitude, unsigned mono 11025 Hz.
; Two bursts separated by silence. Longer than one outbound ring.
repeat 24576
        i = %-1
        t = i mod 12288
        if t >= 2048 & t < 6144
                if i mod 48 < 24
                        db 116+i mod 48
                else
                        db 164-i mod 48
                end if
        else
                db 128
        end if
end repeat

