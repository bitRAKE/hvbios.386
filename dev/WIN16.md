# Windows 3.1 development kit for fasmg

Use the DOS build of fasmg in an MS-DOS Prompt under Windows 3.1 in 386 enhanced mode, or run fasmg on the host with its x86 packages. Keep the packages directory structure intact. The structure macros include utility/xcalm.inc by relative path.

## First program

    include 'win16.inc'
    program 'HELLO','Hello'
    entry CODE:start
    segment CODE code preload
    start:
        invoke InitTask
        test ax,ax
        jz done
        push di
        invoke WaitEvent, 0
        callfar InitApp
        invoke MessageBox, 0, far greeting, far title, MB_OK
    done:
        mov ax,4C00h
        int 21h
    segment DATA data preload
    greeting db 'Hello from Windows 3.1',0
    title db 'Example',0

From the project root on the host (cmd.exe)

    set INCLUDE=C:\src\fasmg\packages\x86\include;%CD%\dev\include
    C:\src\fasmg\core\fasmg.exe dev\sysinfo\sysinfo.asm sysinfo.exe

## Headers

Include win16.inc once. It loads NE output, 286 instructions, the toolkit structure macros and these core interfaces.

| File | Contents |
| --- | --- |
| winconst.inc | Window messages, styles, controls, graphics, memory, resources, networking and communications |
| wintypes.inc | Packed structures, handle and pointer sizes, DCB flags |
| winapi.inc | 720 imports from KERNEL, USER, GDI, KEYBOARD and SOUND |

For example, follow win16.inc with include 'commdlg.inc'. To load the whole kit with one directive use include 'winall.inc' alone. Only referenced functions enter the NE import tables.

| Optional file | Imports | Coverage |
| --- | ---: | --- |
| commdlg.inc | 9 | Common dialogs, errors, registered message strings |
| shellapi.inc | 19 | Shell, drag and drop, registry |
| ddeml.inc | 27 | DDE messages, protocol records and DDEML |
| ver.inc | 18 | Version resources, file installation, LZ expansion |
| toolhelp.inc | 34 | Tasks, modules, heaps, stack and notifications |
| mmsystem.inc | 111 | Wave, MIDI, timers, joystick, MMIO and MCI |
| ole.inc | 66 | OLE 1 client and server APIs, vtables and enums |
| print.inc | 1 | DEVMODE, printer escapes and ResetDC |

The tab-separated api.tsv lists each import's module, fasmg name, exact export, reference ordinal and C signature or startup convention. Search it by name when writing calls. Treat the ordinal as a reference to the checked binaries. Imports use export names, including USER's _WSPRINTF. Calling an optional DLL still requires it to be installed on the target system.

## ABI and syntax

* Use invoke for FAR PASCAL. Arguments are pushed left to right. Each plain argument is one word. Use far label for DS:offset, long expression for a 32-bit constant, and dx:ax or another high:low pair for a split value. Use long 0 for a null far pointer. Resource IDs such as IDC_ARROW are integers, so pass long IDC_ARROW to LoadCursor.
* Use cinvoke for wsprintf. Give the exact number of argument bytes before the function name. See sysinfo/sysinfo.asm for a call mixing WORD arguments and far pointers. Macros do not type-check the argument list.
* For exported procedures use callback and endcallback. See tour/tour.asm for the instance thunk, message loop and painting logic.
* Use field names with the spelling in the include files. For example, declare event MSG in a data segment and read [event.pt.x]. MSG.pt is a type-relative offset. sizeof.MSG is 18, sizeof.WNDCLASS is 26 and sizeof.OPENFILENAME is 72. sizeof.HWND is 2 and sizeof.LPSTR is 4.
* Uninitialized fields use ?. Clear records that require zeros. setptr dialog.lpstrFile, filename stores the offset and DS. setlong dialog.nMaxFile, 144 stores a constant in two 16-bit moves. The SYSINFO example initializes OPENFILENAME and handles selection, cancellation and extended errors.
* DCB and DDE bitfields share a flags word. Use masks such as DCB_fBinary and DDEACK_fAck. MMTIME.u is raw union storage with type-relative offsets such as MMTIME.u.smpte.frame. Arrays of records are contiguous storage. For the second RECT in an NCCALCSIZE_PARAMS use rgrc + sizeof.RECT.
* Two fields have a trailing underscore to avoid assembler names, MONHSZSTRUCT.str_ and OLECLIENTVTBL.CallBack_. Registered string constants require an explicit terminator, for example db FILEOKSTRING,0.
* MF_SEPARATOR is 0800h for menu API calls. TOUR uses the empty item with identifier zero in its version-zero menu resource.

## Reproducing the interfaces

Run from the repository root. SYSTEM must contain the 16-bit modules of a matching full Windows 3.1 installation. Use an extracted copy of that directory.

    python tools\make_win16.py --source D:\win31\win31 --system C:\work\windows\system --dosbox C:\tools\dosbox-x.exe --fasmg C:\src\fasmg

The default verifies checked-in files. Add --write to refresh the generated headers and api.tsv after all checks pass. Keep win16.inc and ne.inc under manual control. The generator uses a temporary DOSBox-X drive, the disc's 16-bit Microsoft compiler, /AS /Zp, WINVER 030Ah, USECOMM and OEMRESOURCE. It measures constants, sizes, offsets, array widths and bitfield masks in OMF objects. It resolves declarations against resident and nonresident NE export tables, assembles all layouts and validates the emitted NE import fixups. It also checks optional headers individually.

The scope is the selected Windows 3.10 interfaces. Private ordinals, debug-only entries, C expression macros, WINDOWS-X message crackers and complete DDK/VxD services are outside that set. The generator targets these source headers and fails on unexpected coverage changes.

## Local development tree

    python tools\make_dev_tree.py D:\win31\win31 C:\src\fasmg C:\work\empty-dev

Copy that directory's contents to C:\DEV on a DOS 6.22 system. Run C:\DEV\ENV.BAT to set PATH, INCLUDE and LIB for the current prompt. BUILD.BAT selects the fasmg includes. Run ENV.BAT again before using CL. FASMG\REBUILD.BAT builds NEW.EXE from the 8.3-compatible sources and compares it with the installed assembler. See C:\DEV\README.TXT. This layout is self-contained. The smaller installer floppy uses C:\FASMG for the assembler and C:\DEV for the examples.
