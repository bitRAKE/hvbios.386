; All fields are little-endian DWORDs. HVA1, id, byte count, rate, bits, checksum.
PCM_MAGIC = 'HVA1'
PCM_ACK = 'ACK1'
PCM_LIMIT = 65536
PCM_HEADER = 24
PCM_REPLY = 16
macro service_guid
        dd 31445541h
        dw 0FACBh,11E6h
        db 0BDh,58h,64h,0,6Ah,79h,86h,0D3h
end macro
