# RPCEmu for RISC OS on Raspberry Pi 4

This native port of RPCEmu Extended runs a Risc PC in a window or full screen on a Raspberry Pi 4 running RISC OS. Use the built-in RISC OS 5 installer or supply a Risc PC ROM. The download contains no guest firmware or disc image.

[Download RPCEmu.zip](https://github.com/riscosbits/RPCEmu/releases/latest/download/RPCEmu.zip) | [Setup guide (PDF)](docs/RPCEmu-Setup-Guide.pdf) | [All releases](https://github.com/riscosbits/RPCEmu/releases)

![RPCEmu Choices on RISC OS](docs/Choices.png)

## Optional multicore support

**Use multicore** lets MWC schedule the guest, background compilation and graphics conversion across three workers. The RISC OS desktop and host file operations stay on core 0. The default is single core. We recommend [Andrew Youll's MWC 1.24 beta](https://github.com/adyoull/riscos-mwc/releases/tag/v1.24-beta) or later for its memory and wake-up fixes. See page 4 of the Setup Guide. RPCEmu enables worker notifications on build 124 or later with interface level 17 or higher. Older installations from 1.18 and level 16 retain periodic checks. Inspector shows the active module version under **Guest core**.

Select the machine before starting it, tick **Use multicore**, then click **Save** and **Start**. The window title identifies the worker core. If a worker is unavailable at startup, the emulator falls back to **Core 0**. **Use NEON** is independent. MWC is optional and the host ROM can stay unchanged.

## Port notes

[Machine selection and upgrading](https://github.com/riscosbits/RPCEmu/blob/main/PI4.md) covers per-machine ROM paths, HostFS, CMOS and modules. Rename an old Share folder to HostFS while the application is closed.

The 2.0.0.69 Pi release adds the second HostFS drive from Andrew Timmins' Extended release. The guest HostFSFiler module restores its Shared icon and menu. The native backend routes the two discs separately. Copy common applications into !RPCEmu.Shared and use HostFS::Shared.$ from any machine. From 2.0.0.70, Shared Drive starts ticked. From 2.0.0.71, unticking it hides the Shared icon and keeps read-only access via HostFS::Shared.$ for this machine.

The 2.0.0.68 memory layout is retained. The 88 MB Wimp slot holds the program and its working memory. Guest RAM and VRAM are allocated separately when the machine starts. The licence files are in !RPCEmu.Licences. The release includes the matching RPCEmu-source.zip archive.

The experimental Native trial speed setting translates frequently used blocks of up to 32 guest instructions into ARM code. It works in 26-bit and 32-bit modes and handles arithmetic, multiplication, memory transfers, calls and returns. It can link blocks on the same page. The interpreter handles exceptions, device accesses and unsupported instructions. Native trial and Unlimited use the host clock. Timed modes keep their fixed schedules.

The VRAM selector offers 2 MB (default) and 8 MB. Selecting 8 MB enables an in-memory VRAM detection fix for the tested 4.02 ROM (CRC32 A761D9A3). See [the Pi guide](https://github.com/riscosbits/RPCEmu/blob/main/PI4.md) for the boot steps for 3.71, 4.02, 4.39 Adjust, 5.30 and 6.16 Select 5i2. The ROM field also accepts RISC OS Squash files with a 12-bit block-mode stream. The emulator decompresses directly into guest ROM memory without writing an unpacked copy. IOMD timer reads now track completed 200-slot blocks, so tight timer waits in older ROMs advance between periodic device updates. Previous timing measurements are historical.

This experimental AArch32 Wimp application combines [Andrew Timmins' v2.0.0 source](https://github.com/andrewtimmins/rpcemu-extended/tree/d5de48c52aae511a8ed160b2f25b744e2616c912) with the RISC OS front end developed for RPCEmu 0.9.5. The source archive is sufficient to rebuild the interpreter and its three guest modules. There is no required host module, ROM modification, network service or boot change.

## Start on the Pi

When updating from an older release, quit RPCEmu and keep **!Run** and **!RunImage** together. The launcher now starts **!RunImage**. Preserve your Machines, CMOS, Modules, HostFS and Shared folders and your LastVM file. Use the NEON and multicore options in Choices.

To switch machines, save your work and shut down the guest. Choose **Stop** from the RPCEmu iconbar menu and confirm with **OK**. In **Choices**, select a machine and click **Start**. Use **Pause** if you want to resume the same session later.

1. Extract RPCEmu.zip from the release using a RISC OS archive utility. Keep this copy separate from older !RPCEmu applications.
2. Double-click !RPCEmu. In Choices, select a machine or choose **New...** and give it a name. Use **Install OS 5...** or drop a trusted Risc PC ROM on the ROM field. **Install HardDisc4** replaces the private HostFS drive, so untick it to keep existing files in place.
3. Look for HostFS on the guest iconbar. On the **host**, open !RPCEmu with Shift-double-click. Copy a file named Notes into Machines.MyRPC.HostFS, substituting your machine name for MyRPC. For Default, use the top-level HostFS folder. Open or refresh HostFS on the **guest**. A text file can be checked with F12 and `Type HostFS::HostFS.$.Notes`. The full controls and restrictions are in [!Help](Help.txt).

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

## Build the application

Use GNU Make, Python 3.11+, GCCSDK GCC 4.7.4, its binutils and elf2aif under Linux. CROSS defaults to `$HOME/gccsdk/cross/bin/arm-unknown-riscos-`. Run `make -j4 app` from a clean source directory. The build downloads and verifies zlib. For offline builds, point `RPCEMU_ZLIB_ARCHIVE` at the archive specified in prepare_zlib.py. Extract `build/NativeRPC.zip` on RISC OS to preserve file types.

**ADFS HDD images are writable by default**, including those in existing machine settings. Use a backup copy or tick **Read only** before starting. Leave **Allow HostFS writes** unticked until you are prepared to let the guest change and delete the contents of its HostFS folder. The tick box manages the selected machine's AllowWrite file. Only use a private local directory, free of links or mounts to other locations, with trusted guest software. The emulator is not a security sandbox.

## Licence

GPL version 2 or later. See COPYING and the individual source notices. See UnixLib.txt for the linked runtime.
