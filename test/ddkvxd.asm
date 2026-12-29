; Build-only LE probe. The calls below are encoding tests, not an IRQ handler.
include 'cpu/p5.inc'
include 'include/vxd.inc'
include 'vxd31.inc'

assert DDK_Version = 30Ah & VDD_VerNum = 30Ah
assert sizeof.VxD_Desc_Block = 56 & VxD_Desc_Block.DDB_Control_Proc = 24
assert VxD_Desc_Block.DDB_Service_Table_Size = 52
assert CB_Client_Pointer = 8 & Client_Reg_Struc.Client_EAX = 28
assert Client_Reg_Struc.Client_EIP = 36 & Client_Reg_Struc.Client_EFlags = 44
assert sizeof.VPICD_IRQ_Descriptor = 28 & VPICD_IRQ_Descriptor.VID_Hw_Int_Proc = 4
assert sizeof.DMA_Descriptor_Struc = 16 & DMA_Descriptor_Struc.DDS_physical = 12
assert sizeof.VDA_Mem_State = 40 & sizeof.Real_Mode_Call_Struc = 50
assert Test_DBCS_Lead_Byte = 0D1h & Get_Crit_Status_No_Block = 0F1h
assert VDD_Check_Update_Soon = 13 & VTD_Get_Real_Time = 7
assert VSBD_Device_ID = 445h & VADLIBD_Device_ID = 446h

vxd 'DDKVXD', Undefined_Device_ID, Undefined_Init_Order, control
control:
    clc
    ret
calls:
    VMMcall Get_Cur_VM_Handle
    DDKcall Get_Crit_Status_No_Block
    DDKcall VPICD_Virtualize_IRQ
    DDKcall VDMAD_Get_Version
    DDKcall VDD_Check_Update_Soon
    DDKcall VSBD_Get_Sound_Blaster_Focus
    DDKcall VADLIBD_Install_Handler
    DDKcall _HeapAllocate, 16, HeapZeroInit
    ret
irq VPICD_IRQ_Descriptor
