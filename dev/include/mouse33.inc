; Microsoft mouse API subset used by DOS text programs. Absolute coordinates
; use a 640 x 200 virtual screen until the client supplies new ranges.
M_RESET = 0
M_SHOW = 1
M_HIDE = 2
M_STATE = 3
M_POSITION = 4
M_DOWN = 5
M_UP = 6
M_XRANGE = 7
M_YRANGE = 8
M_TEXT_CURSOR = 0Ah
M_MOTION = 0Bh
M_CALLBACK = 0Ch
M_SWAP_CALLBACK = 14h
M_SOFT_RESET = 21h
M_VERSION = 24h
M_BUTTONS = 3
struct mouse_edge
	count dw ?
	x dw ?
	y dw ?
ends
struct mouse_axis
	lo dw ?
	hi dw ?
	position dw ?
	delta dw ?
ends
