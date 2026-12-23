# RPCEmu for RISC OS on Raspberry Pi 4

This native port of RPCEmu Extended runs a Risc PC in a window or full screen on a Raspberry Pi 4 running RISC OS. Supply your own Risc PC ROM. The download contains no guest firmware or disc image.

[Download RPCEmu.zip](https://github.com/riscosbits/RPCEmu/releases/latest/download/RPCEmu.zip) | [Setup guide (PDF)](docs/RPCEmu-Setup-Guide.pdf) | [All releases](https://github.com/riscosbits/RPCEmu/releases)

![RPCEmu Choices on RISC OS](docs/Choices.png)

## Optional multicore support

Version 2.0.0.72 adds **Use multicore** to each machine in Choices. The default is single core. To use a worker, install [Andrew Youll's MWC](https://github.com/adyoull/riscos-mwc/releases) on the host as described on page 4 of the setup guide. This build checks for MWC 1.18 or later with interface level 16 or higher.

Select the machine before starting it, tick **Use multicore**, then click **Save** and **Start**. The window title identifies the worker core. If a worker is unavailable at startup, the emulator falls back to **Core 0**. **Use NEON** is independent. MWC is optional and the host ROM can stay unchanged.

## Port notes

[Machine selection and upgrading](PI4.md) covers per-machine ROM paths, HostFS, CMOS and modules. Rename an old Share folder to HostFS while the application is closed.

For the optional Pi 4 MWC beta benchmark, see core/MWC.txt. Build with `make mwc-trial`. It is separate from the interactive application. Both work without MWC. MWC is an optional runtime acceleration only. Preserve the core 0 path, including when thread creation fails. Never require !Cores or a boot change in the normal launcher.

The 2.0.0.69 Pi release adds the second HostFS drive from Andrew Timmins' Extended release. The guest HostFSFiler module restores its Shared icon and menu. The native backend routes the two discs separately. Copy common applications into !RPCEmu.Shared and use HostFS::Shared.$ from any machine. From 2.0.0.70, Shared Drive starts ticked. From 2.0.0.71, unticking it hides the Shared icon and keeps read-only access via HostFS::Shared.$ for this machine.

The 2.0.0.68 memory layout is retained. The 88 MB Wimp slot holds the program and its working memory. Guest RAM and VRAM are allocated separately when the machine starts. See DEVELOPMENT.md for memory tests. The licence files are in !RPCEmu.Licences. The release includes the matching RPCEmu-source.zip archive.

The experimental Native trial speed setting translates selected byte and word loads and stores in both ARM modes. For eligible arithmetic loops it keeps values in native registers across bounded iterations. It generates reusable ARM routines for common multiple-register transfers, including stack saves and ordinary returns. It recognises certain paired register fills and repeated reads of a stationary IOMD timer. It also translates counted register-block copies using guarded read and write mappings. The ordinary interpreter handles unsupported instructions and exceptions. See PI4.md for controls and DEVELOPMENT.md for the test procedure.

The VRAM selector offers 2 MB (default) and 8 MB. Selecting 8 MB enables an in-memory VRAM detection fix for the tested 4.02 ROM (CRC32 A761D9A3). See [the Pi guide](PI4.md) for the boot steps for 3.71, 4.02, 4.39 Adjust, 5.30 and 6.16 Select 5i2. The ROM field also accepts RISC OS Squash files with a 12-bit block-mode stream. The emulator decompresses directly into guest ROM memory without writing an unpacked copy. IOMD timer reads now track completed 200-slot blocks, so tight timer waits in older ROMs advance between periodic device updates. Previous timing measurements are historical.

This experimental AArch32 Wimp application combines [Andrew Timmins' v2.0.0 source](https://github.com/andrewtimmins/rpcemu-extended/tree/d5de48c52aae511a8ed160b2f25b744e2616c912) with the RISC OS front end developed for RPCEmu 0.9.5. The source archive is sufficient to rebuild the interpreter and its three guest modules. There is no required host module, ROM modification, network service or boot change.

## Start on the Pi

1. Extract RPCEmu.zip from the release using a RISC OS archive utility. Keep this copy separate from older !RPCEmu applications.
2. Double-click !RPCEmu and drop a trusted raw Risc PC ROM on the ROM field. Start with StrongARM, 32 MB, 30 Hz and no disc. The reference ROM is RISC OS 5.30. No firmware is included.
3. Look for HostFS on the guest iconbar. Shift double-click the running application's directory on the **host** and copy a file named Notes into HostFS alongside Welcome. Open or refresh HostFS on the **guest**. A text file can be checked with F12 and `Type HostFS::HostFS.$.Notes`. The full controls and restrictions are in [!Help](Help.txt).

Click inside the display to capture input. Press Alt+F to toggle full screen. Press Ctrl+End or Alt+Enter to release it. The default window tracks the guest pixel dimensions and provides scrollbars when necessary. Full screen fits the image to the selected display. With [ScreenExt](PI4.md#screenext) active, Alt+F defaults to HDMI1 and Ctrl+End leaves the guest visible there.

## Guest RAM

The native Risc PC models offer 16, 32, 64, 128 and 256 MB of RAM per machine. [Memory requirements and setup](PI4.md#guest-ram) explain the extra host allocation at 256 MB.

## Networking

Select **Network** in the machine settings before starting. Each machine starts with networking off. Select NAT and save to attach an EtherRPCEm podule and use the built-in SLiRP backend. Select **NAT + ShareFS** for Acorn Access. See [direct and helper setup](ShareFS.txt) and [guest setup and limitations](PI4.md#networking).

## Which parts come from 2.0.0

The tagged ARM interpreter, CP15 and memory management, IOMD, FPA, VIDC20, keyboard, floppy controller, Super I/O, serial, parallel and podule dispatch code supply the guest machine. Only the built-in podule path is compiled. The native front end supplies timing, Wimp display and controls, per-machine CMOS, IDE disc image access, HostFS protocol 3 backend, ROM loader and support card builder. HostFS, HostFSFiler and EtherRPCEm are assembled from the Extended sources. The Filer presents the private HostFS volume and the optional Shared drive.

The native target presents sprites from the Wimp thread. Guest execution uses core 0 by default or an optional MWC worker selected in Choices. The desktop wxWidgets application, desktop debugger, full desktop recompiler, HostCmd, network bridging, port forwarding, USB, custom graphics card, audio output, save states, Kinetic configuration and external host plugins are outside this build. Classic GCCSDK uses double-precision maths for the FPA implementation. Extended-precision accuracy has not been qualified.

## Guest extension modules

Place ordinary, trusted, unpacked modules in !RPCEmu.Modules. List their leaf names in Order, one per line. The card is assembled before the main ROM file is read and attached before any guest instructions execute. RISC OS initialises modules during its own expansion ROM scan. The list controls chunk order. The guest determines initialisation and service ordering. Relaunch after editing. The empty list supplied with the app enables only the two built-ins when HostFS exists.

The Window field defaults to **1:1 pixels**. Select **Fit window** for aspect-preserving scaling, Save to remember the choice and Start to apply it.

## Build and test

Use GNU Make, host GCC, Python 3.11+, GCCSDK GCC 4.7.4 and its binutils and elf2aif under Linux. CROSS defaults to `$HOME/gccsdk/cross/bin/arm-unknown-riscos-`. Start with a clean build directory.

```sh
make -j4 all check
python3 release.py
python3 -B tests/verify_zip.py
```

The normal tests generate a synthetic ROM. A second test uses a privately supplied 4 MB RISC OS 5.30 Risc PC ROM. It runs guest Cat and Type and checks that an optional third module makes a catalogue request before any keys are sent.

```sh
make build/podcheck.ffa
python3 tests/guestboot.py /path/to/ROM530
```

[Development notes](DEVELOPMENT.md) give the build provenance and tests. [The original benchmark history](BENCHMARKS.md) is for the older native 0.9.5 series. Run HostTest inside the new application for a fresh trace. **ADFS HDD images are writable by default**, including those in existing machine settings. Use a backup copy or tick **Read only** before starting. Leave **Allow HostFS writes** unticked until you are prepared to let the guest change and delete the contents of its HostFS folder. The tick box manages the selected machine's AllowWrite file. Only use a private local directory, free of links or mounts to other locations, with trusted guest software. The emulator is not a security sandbox.

## Licence

GPL version 2 or later. See COPYING and the individual source notices. See UnixLib.txt for the linked runtime.
