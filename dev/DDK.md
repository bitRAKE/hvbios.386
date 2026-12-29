# Windows 3.1 DDK interfaces for fasmg

The headers are opt-in. Existing application and VxD projects can keep their current include lists. The generated files work without the Microsoft kit at assembly time. Keep the local kit for the API descriptions, examples and regeneration.

## Win16 display and multimedia

```asm
include 'ddk16.inc'
```

This pulls in the complete Win16 SDK, then `display.inc` and `mmddk.inc`. A display-only build needs `win16.inc` and `display.inc`. A multimedia build needs `win16.inc`, `mmsystem.inc` and `mmddk.inc` in that order.

* `display.inc` provides 247 DDI constants, ten packed layouts, 33 ordinals from the four-plane VGA sample and 24 parameter layouts. The latter use the DDK's parameter spelling. For example, `[bp+DDI.Enable.style]` is the style word at BP+18 after a far call, PUSH BP and MOV BP,SP. The corresponding return is `retf DDI.Enable.argbytes`. The names under `DDI.ord` include private and optional sample exports. Check your target driver's DEF file.
* Use `DDKBITMAP` for the 32-byte physical descriptor in GDIDEFS.INC. `BITMAP` remains the SDK's 14-byte application structure. `GDIINFO` occupies 110 bytes. `dpDEVICEsize` is the driver's private device size. A pointer to a physical device can refer to driver-specific storage.
* `mmddk.inc` adds 128 constants, seven layouts including OFFSEL and LOHI, and 14 on-demand MMSYSTEM imports. It covers wave input/output, MIDI, auxiliary, timer, joystick, MCI and task interfaces. The five `MM.ord` assignments come from SNDBLST.DEF. Match the entry point names for the driver class.
* For SOUNDDEVMSGPROC, use the same BP setup. `MM.device`, `MM.message`, `MM.instance`, `MM.param1` and `MM.param2` are offsets 20, 18, 14, 10 and 6. Return a DWORD in DX:AX and use `retf MM.argbytes`. DriverCallback takes the DCB flags. Use the appropriate low-word DCB type when converting wave open callback flags.
* MMDDK.INC declares the MCI open parameter string as a word. MMDDK.H uses LPCSTR. The 16-bit C compiler confirms a four-byte far pointer and a **10-byte** `MCI_OPEN_DRIVER_PARMS` with `wCustomCommandTable` at 6 and `wType` at 8. The fasmg layout follows the C header.

Declare NE exports in the code segment that contains their targets. `exportat` takes an ordinal, a label and an optional public name. This lets a driver export BitBlt without redefining the GDI import symbol.

```asm
exportat DDI.ord.BitBlt, driverBlit, BitBlt
exportat DDI.ord.Enable, driverEnable, Enable
exportat DDI.ord.Inquire, driverInquire, Inquire
```

Use strictly increasing ordinals in 1..65535. Plain `export` and `callback` take the next ordinal. A gap occupies empty NE entries. A sample DEF's segment layout, data sharing and initialization requirements still need separate consideration.

## 386 enhanced mode

```asm
include 'cpu/p5.inc'
include 'include/vxd.inc'
include 'vxd31.inc'

vxd 'QUERY', Undefined_Device_ID, Undefined_Init_Order, control
control:
    cmp eax,Device_Init
    jne done
    DDKcall Get_VMM_Version
done:
    clc
    ret
```

The LE module uses the existing single 32-bit segment. The supplement covers 242 VMM services and 174 services on 22 other devices including VDD, VPICD, VDMAD, VTD, VSBD and VADLIBD. It selects Windows 3.1 VGA definitions. The 26 packed layouts include the DDB, client register views, IRQ and DMA descriptors, VGA state, real-mode calls and startup data. They describe storage. Initialize each field required by the service, including timeouts. See the original headers for register inputs, outputs and carry conventions.

* `DDKcall VPICD_Get_Version` pairs the service ordinal with its device automatically. The equivalent explicit form is `VxDcall VPICD_Device_ID, VPICD_Get_Version`. Plain service symbols hold the **low word**. `DDKdevice.VPICD_Get_Version` holds the high word.
* Supply stack arguments only for C-style services. For example, `DDKcall _HeapAllocate, 16, HeapZeroInit` pushes the flags before the size and removes eight bytes after the call. Register services require the caller to prepare the documented registers.
* Services marked VMM_ICODE or VxD_ICODE reside in initialization code. Avoid those calls after initialization. A declaration does not establish that a particular optional VxD is loaded.
* These are selected fixed layouts, constants and service tables. The kit's MASM macro language, alternate adapter layouts, device implementations and driver installation procedures remain separate.

## Rebuild and verify

Use a PowerShell prompt at the repository root. Adjust the two local paths for your checkout.

```powershell
$kit = 'C:\_0\win31\DDK'
$fg = 'C:\git\~tgrysztar\fasmg'
python tools\make_ddk.py $kit --check
python test\check_ddk.py $fg $kit
python tools\make_devkit.py $fg devkit.vfd
```

Omit `--check` to regenerate the three DDK headers from the English tree. The inputs are 286/INC, 286/DISPLAY/4PLANE, 386/INCLUDE, MULTIMED/INC and MULTIMED/SNDBLST. The international tree and supplemental maps/help metadata are preserved separately. The generation step does not execute kit tools.

The reference table `test/ddk_abi.tsv` holds 159 display, 222 VxD and 27 multimedia measurements. MASM 5.10B assembled SIZE and named field displacements into initialized words for the DDK's layouts. Microsoft 16-bit C compiled sizeof and field offsets from MMDDK.H with byte packing. The table contains the values read from OMF data records. The test also inspects the NE bundles, checks LE call bytes against the raw DDK tables and exercises rejection of bad ordinals.

`test/ddk16.asm` and `test/ddkvxd.asm` are **build-only probes**. They deliberately combine unrelated interfaces. Do not install the resulting DDK16.DRV or DDKVXD.386. Both the floppy builder and full development tree builder include these sources.
