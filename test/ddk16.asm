; Build-only NE driver ABI probe. Do not install.
include 'ddk16.inc'

assert sizeof.BITMAP = 14 & sizeof.DDKBITMAP = 32
assert DDKBITMAP.bmBits = 10 & DDKBITMAP.bmlpPDevice = 18
assert sizeof.GDIINFO = 110 & GDIINFO.dpHorzRes = 8 & GDIINFO.dpDEVICEsize = 26
assert GDIINFO.dpLogPixelsX = 88 & GDIINFO.dpCaps1 = 94 & GDIINFO.dpNumPalReg = 104
assert sizeof.DRAWMODE = 32 & DRAWMODE.LTextColor = 28
assert sizeof.cursorShape = 12 & sizeof.CURSORINFO = 4
assert DDI.BitBlt.argbytes = 32 & DDI.BitBlt.lpDestDev = 34 & DDI.BitBlt.Rop = 14
assert DDI.Enable.style = 18 & DDI.InquireInfo = 1 & DDI.InfoContext = 8000h
assert sizeof.WAVEHDR = 32 & sizeof.WAVEOPENDESC = 14
assert WAVEOPENDESC.lpFormat = 2 & WAVEOPENDESC.dwCallback = 6 & WAVEOPENDESC.dwInstance = 10
assert sizeof.MIDIOPENDESC = 10 & sizeof.TIMEREVENT = 14 & sizeof.JOYCALIBRATE = 12
assert sizeof.MCI_OPEN_DRIVER_PARMS = 10 & MCI_OPEN_DRIVER_PARMS.wCustomCommandTable = 6
assert WODM_WRITE = 9 & WIDM_OPEN = 52 & MM.ord.wodMessage = 2
assert MM.device = 20 & MM.message = 18 & MM.param2 = 6 & MM.argbytes = 16

library 'DDK16'
entry CODE:start
segment CODE code preload
start:
    mov ax,1
    retf
exportat DDI.ord.BitBlt, blit, BitBlt
exportat DDI.ord.Enable, enableDevice, Enable
exportat DDI.ord.Inquire, queryCursor, Inquire
exportat DDI.ord.UserRepaintDisable, repaint, UserRepaintDisable
export wodMessage

blit:
    xor ax,ax
    retf DDI.BitBlt.argbytes
enableDevice:
    push bp
    mov bp,sp
    test word [bp+DDI.Enable.style],DDI.InquireInfo
    pop bp
    xor ax,ax
    retf DDI.Enable.argbytes
queryCursor:
    xor ax,ax
    retf DDI.Inquire.argbytes
repaint:
    retf 2
wodMessage:
    push bp
    mov bp,sp
    cmp word [bp+MM.message],WODM_WRITE
    jne unsupported
    ; Check the far call and argument widths using dummy values.
    invoke DriverCallback, long 0, DCB_NULL, 0, MM_WOM_DONE, long 0, long 0, long 0
unsupported:
    mov ax,MMSYSERR_NOTSUPPORTED
    xor dx,dx
    pop bp
    retf MM.argbytes

segment DATA data preload
info GDIINFO
descriptor WAVEOPENDESC
