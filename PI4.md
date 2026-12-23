# !RPCEmu Extended 2.0.0 for Raspberry Pi 4

## Machines

Select **Machine** in Choices to pick an existing setup. Choose **New...** on the Machine menu to enable **Name**. Type the name, drop the ROM onto the ROM field and choose the settings. Tick **HostFS writes** only if this guest may change and delete files. Click **New** to create the folder, then **Save** and **Start**. Either Save or Start can also create a new machine directly. Save records the selected machine for the next launch. Uncommitted changes are discarded on switching. Once started, quit and relaunch to pick another machine. Up to 63 named machines plus Default are supported. Use 1 to 10 letters, digits, hyphens or underscores.

For a machine called **RO402**, Shift-double-click !RPCEmu on the host and open **Machines.RO402**. Its files are separate from those of other machines.

| Item | Purpose |
| --- | --- |
| Choices | ROM path, optional ADFS HDD image path and read-only setting, processor, RAM, VRAM, refresh, mouse, speed, scaling, network mode and Relay IP |
| ROM | Optional local ROM file. Dropping an existing image stores its path without copying it. |
| HostFS | Private HostFS drive. Other machines and the parent directory are outside the guest's drive. |
| AllowWrite | The **HostFS writes** tick box creates this file beside HostFS on New, Save or Start. HostFS defaults to read-only. Quit and reopen to change permission after starting the guest. Unticking removes an empty flag, or preserves a non-empty flag as WriteOff if that name is free. |
| CMOS | Automatically saved 256-byte settings, seeded from built-in defaults on first use |
| Modules | Optional guest modules and their Order file |
| MachLock | Held open during use to prevent conflicting updates on filing systems supporting exclusive updates |

Default uses the same layout directly inside !RPCEmu. LastVM records the last saved machine. Timmins' 2.0.0 stores CMOS as cmos.ram in each machine directory. The native name is **CMOS**. A normal reset preserves guest settings and recalculates the checksum and hardware-dependent bytes. To reset the settings, quit, back up CMOS and move it aside. If a pending CMOSOld or CMOSNew exists, preserve all copies and restore a known complete 256-byte image before reopening.

**Upgrade** with RPCEmu closed. Back up your existing application. Keep !Run, !RunImage, !Help and Licences from the new release together. Preserve Machines, LastVM and your Default machine files. Keep your existing Shared folder. An in-place update creates Shared on first use if it is missing. The older Share directory is a private HostFS folder.

## Guest RAM

In Choices, use the RAM menu to choose from 16, 32, 64, 128 and
256 MB. Click Save, then Start. To change the RAM of a running guest,
save the choice, quit !RPCEmu and reopen it. Each machine remembers
its own RAM size. New machines still default to 32 MB.

RPCEmu allocates the selected RAM and VRAM when the machine starts.
It reuses the memory on guest reset and releases it on normal exit.
If memory is short, close other applications or choose less RAM or
VRAM. Guest ROM support can vary.

## Networking

Before Start, choose NAT from the Network menu, then click Save.
If already running, save, quit and reopen the application. Older
Choices files and new machines start with networking off. NAT? in the
title means the driver has yet to register. NAT confirms EtherRPCEm
has registered. Leave EtherRPCEm out of the Modules list.

For a quick check on a RISC OS 5.30 guest, press F12 in the guest and
enter these two commands, one at a time, without a leading star.

    DHCPExecute -e -b -w -p rpcem0
    Show Inet$*

Look for EtherType rpcem0 and EtherIPAddr matching the NAT button.
The mask is 255.192.0.0, gateway 100.64.0.1 and resolver 100.64.0.2.
A bare 5.30 ROM can do this test. A lease confirms the local link.
Press Return on an empty line to leave the prompt.

For regular use, enable Internet in the guest's !Boot configuration
and choose EtherRPCEm with DHCP. Older guests may need updated network
modules. If setting up manually with !Internet loaded and no default
route after DHCP, enter the following command in the guest.

    /Inet:bin.route -e add default 100.64.0.1

The Pi needs working IPv4 and a valid IPv4 server in Inet$Resolvers.
Try a known HTTP service by address, then by name. External ping is
unsupported. Only gateway ping is implemented.

Use NAT for trusted guests. Outbound TCP and UDP can reach the LAN
and host loopback services via 100.64.0.1. The virtual network reserves
100.64.0.0/10. No bridging, incoming port forwarding, IPv6, multicast,
general IP fragmentation or IP options. The host needs no extra module.

For Acorn Access, select NAT + ShareFS. Direct operation needs the three
Access ports free on the Pi. To keep the Pi's own shares available, run
ShareRelay on another computer and enter its address in Relay IP. Use a
trusted private LAN only. See [ShareFS setup](ShareFS.txt).

## Video memory

Click **VRAM** next to **RAM** before starting the guest. Choose **8 MB** and click **Save**. After a guest has started, quit the whole application and reopen it to apply changes to RAM or VRAM. Old Choices files and fresh installs use **2 MB**. The guest still chooses its screen mode. Older guest ROMs may limit usable memory. For the tested 4.02 image, choosing 8 MB enables a compatibility fix in guest memory only. Selecting 2 MB keeps the original code. The ROM file is always opened read-only.

## Starting other Risc PC guests

Tested in the portable interpreter using StrongARM, 32 MB RAM, no hard disc and a temporary HostFS. These steps are for the specific raw images tested. Click in the display before typing.

- 3.71 and 4.02 with 2 MB VRAM reached the Supervisor prompt. Type **Desktop** and press Return.
- The original 4.02 memory probe recognises at most 2 MB of VRAM. For the exact 4 MB image with CRC32 A761D9A3 and matching probe instructions, the 8 MB option changes the successful probe result from 2 to 8 before boot. OS_ReadDynamicArea (R0 = 130) then reports a screen maximum of 0x00800000 bytes. A test expanded the allocation from 1 MB to 5 MB. A compatible monitor definition and video driver are still required for large modes. See [the memory management reference](https://www.riscos.com/support/developers/prm/memoryman.html).
- 4.39 Adjust with 8 MB VRAM reached the boot menu. Press **X** to enter the desktop. This image already contains an 8 MB limit.
- 5.30 reached the desktop automatically. The guest reported an 8 MB screen area limit when selected. The monitor definition still controls which modes are offered.
- RISC OS 6.16 Select 5i2 with 2 MB VRAM booted directly from the compressed **Select5i2** image. Drop it on ROM as supplied. With no hard disc attached, press Space to dismiss the disc error, then X to enter the desktop. A missing !Boot warning may also appear. This image reported a 2 MB screen area limit even when 8 MB was fitted. This tests the ROM desktop and HostFS registration. A complete installed system with !Boot has not been tested.

## Start here

Use **NativeRPC.zip** on a Pi 4 with RISC OS 5. Keep the earlier working application in a separate directory. Extract the new archive with a RISC OS-aware utility that preserves filetypes. Use a 32 bpp host screen.

1. Open !RPCEmu and drop your legally obtained raw or Squash-compressed Risc PC ROM onto ROM. The reference guest uses RISC OS 5.30, 4 MB. The host's Pi firmware is unsuitable.
2. Start with StrongARM, 32 MB, 30 Hz, Timed and no disc. Press Start. The initial screen can stay dark for several minutes. Look for the guest iconbar and note the time.
3. Click in the guest to capture input. Press F12, enter `echo Pi4` and press Return. Check that the guest echoes Pi4 with the capital P. Return on an empty prompt should return to the guest desktop.
4. Test Select, Menu and Adjust inside the guest. Press Ctrl+End to release the mouse and keyboard. Alt+Enter works too. Use the host iconbar menu to pause, resume, switch to full screen and quit. Press Alt+F while the guest has focus to toggle the borderless full-screen window and keep capture.
5. Quit and reopen before changing machine or media. To test storage, drag a **copy** of a formatted Risc PC image onto **HDD Image** before Start. Use whole 512-byte sectors and a file smaller than 2 GiB. Guest sector writes go directly to the image by default, including for older Choices files. Tick **Read only** to protect it. Save records this per machine, independently of HostFS. Quit before opening the image elsewhere. Use a separate copy per running guest outside the shared folders. The emulator will not grow the image or perform an ATA low-level format. Disc boot is off. Check that ADFS shows drive 4 and lists the expected contents.

The application saves Choices in its own folder. Use trusted media. The emulator is not a security sandbox. Very short key taps can be missed. The first click captures input. Captured motion is relative and recentres at the edges. Windowed mode follows the guest pixel dimensions. Release capture to scroll if a mode exceeds the desktop. Full screen fits the display.

## Shared software

Each application has one common directory at **!RPCEmu.Shared**. Copy
applications there using the host Filer. By default, open the
**Shared** disc on the iconbar, or use `HostFS::Shared.$`. No network
connection is needed. Each machine still has its own private HostFS.
Leave boot resources and machine-specific settings on the private disc.

**Shared Drive** is ticked by default. It controls write access, separately
for each machine. Untick it and save before starting the guest to hide
its icon and keep read-only access via `HostFS::Shared.$`.
Tick it and save to restore the icon and enable writes again.
Changes and deletions affect every machine. Avoid concurrent edits to
the same file. The private HostFS writes permission is unchanged.

An empty **SharedRO** next to the selected machine's Choices records
read-only access. A non-empty marker is preserved as SharedBak when
writes are enabled. Old AllowShare and SharedOff files are left untouched.
Machines with no SharedRO start with write access, including machines
created before this option changed.

## HostFS and modules

See [the HostFS instructions](Help.txt) for the private HostFS folder, optional writes and ordered guest module list. Use HostTest to check registration and read the supplied file.

### Windows HostFS compatibility

The guest can look up names like **41[Lat1]** through the same FileSwitch wildcard mechanism as RPCEmu Extended on Windows. Native HostFS preserves RISC OS leaf names, hard spaces and file metadata directly. The host already uses a slash for a literal dot and stores filetype and timestamp in the catalogue. Windows filename suffixes such as **,fff** are unnecessary here.

Image files such as ZIP archives appear as files with the original metadata. An image filing system in the guest can handle their contents. Keep archives closed on the host before changing them from the guest. All guest paths are still confined to the selected machine's HostFS directory. Per-machine AllowWrite rules are unchanged.

For NetSurf, check **Cat Unicode:Encodings.ISO2022.G96** in the guest. **41[Lat1]** must be visible for the supplied Latin-1 table. If the files are already present on the host, reopening the guest with the updated application is sufficient to refresh HostFS. An installation copied through an older guest may be missing the tables.

## Window size

Window defaults to **1:1 pixels**, including when loading old Choices. Select **Fit window** to scale instead. Click Save to keep that preference and Start to apply it. Full screen fits the selected display.

### ScreenExt

Enable desktop extension in !ScreenExt first. To keep the iconbar off the guest screen, select **Primary screen** for the iconbar in ScreenExt. In RPCEmu Choices, use the **Full screen** menu to select a target. The control is shaded until a valid extended desktop is detected. Alt+F works on a single display. Use **Save** to retain the setting for the current machine.

| Target | Alt+F with ScreenExt active | Ctrl+End or Alt+Enter |
| --- | --- | --- |
| HDMI1 (auto), the default | Fit the guest on the second screen, left or right | Release input and keep the guest there |
| HDMI0 | Fit on the primary screen | Release input and return to a window |
| Desktop | Fit across the entire extended desktop | Release input and return to a window |

To leave HDMI1 full screen after releasing input, click the guest and press **Alt+F** again. The iconbar menu also offers **Window**. On a single display or when the layout cannot be verified, the whole desktop is used and release returns to a window. The normal Wimp window and Choices initially open on HDMI0 when the extended desktop is recognised. This uses the existing extended Wimp desktop and leaves the hardware and ScreenExt settings alone.

## Measure on the physical board

Shift double-click !RPCEmu. Put a copy of the guest ROM in that directory named ROM. Close the interactive emulator and double-click Bench. A completed run appends an end line in BenchData and exits. Save the file before changing settings. Use BenchJIT to compare the experimental native translator with Bench. Both use partial redraws. The original BenchBands name remains available. Launch !Run with -benchfull to force full redraws for comparison. For performance measurements use three runs each, the same desktop resolution and the same guest ROM. Note any input stalls or missing redraws, especially when covering or resizing the window.

The physical Pi report applies to an earlier test build. The earlier 0.9.5-based 0.2 ARM build has passed in an emulated RISC OS 5.31 host. [Test evidence and limitations](BENCHMARKS.md) include a 5.4-billion-slot run and a formatted ADFS catalogue check.

## Separate development archives

MWC-Lab.zip belongs to the original 0.9.5 test set and is optional.

- **ShareRelay.zip** contains the optional Python helper for sharing with the host Pi.
- **NativeRPC-source.zip** contains source, build scripts, licence notices, tests and the development log.
- **CoreTest.zip** contains a local queue test and optional discovery-only CoreManager. Leave the module unloaded on your everyday system.
- **MWC-Lab.zip** contains an experimental !CoreTest and command-line MWCProbe for a disposable setup. Keep it separate from the ordinary !CoreTest. It needs the runtime modules listed in [the lab guide](MWCLab.txt). It cannot run a worker without a compatible provider. The emulator does not use it.

Only the primary CPU core and software presentation are enabled in !RPCEmu. No !Cores installation, boot change, disc driver, GPU or second display is required. Secondary-core RPCEmu, GPU acceleration, direct HDMI control and sound remain unavailable.

## Speed settings in 2.0.0.61

Native trial supports data-processing operations with immediate and
register-controlled shifts, including add with carry, subtract with borrow
and logical instructions that set flags. Indexed loads and stores accept
immediate shift counts. Rotate through carry and unprivileged transfers
use the interpreter. Translated data access follows
the interpreter's full data address even with a 26-bit program counter.
Stores require a writable direct page. Bulk transfers stop at page boundaries.

Use .49 or later for Native trial. Earlier experimental builds used an
incorrect page-map offset for translated word loads. This could crash
the emulator or read the wrong data. The interpreter was unaffected.

**Timed** is the default. **Unlimited** removes the slot limit. **Timed + idle** responds to the guest Portable_Idle SWI and resumes when an interrupt is pending. It helps only when the guest issues that SWI. **Native trial** runs at Unlimited speed and compiles supported 26-bit and 32-bit arithmetic, load and store blocks after 32 visits. It also recognises counted LDMIA/STMIA copies. Development builds after 2.0.0.74 translate whole blocks in this mode, including calls, returns, stack transfers and branches between blocks. See DEVELOPMENT.md. It generates one reusable copy routine per supported transfer width. Only already mapped, aligned transfers within the checked pages use these routines. Conditional exits and branches between blocks use a dispatcher limited to the current 200-slot interval. Use disposable media for this experimental mode. Returning to Timed or Unlimited disables native translation.

Native trial compiles ordinary LDM and STM transfers of at least five words after eight eligible uses of a register list and direction. Increment and decrement, before and after, use the same routines. PC loads preserve the current mode. Transfers that cross a page or could require a device, fault or bank change go through the interpreter.

BenchData timer_wait counts idempotent timer polling slots. fill and fill_bytes count the paired native fill loop. BenchData linked counts slots in register-resident arithmetic loops and linked_calls counts entries into these routines. These are included in the native total.

BenchData counts completed native multiple-register instructions in ldm and stm. multi_words counts their 32-bit words including PC. The dedicated copy loop remains separate. BenchData records stores (executed native STR and STRB instructions, including successful writes before a later exit), direct_loads (unconditional loads in fully completed native blocks), copy_slots (guest instructions run in copy routines) and copy_bytes (bytes copied by these routines). These cumulative 32-bit counters can wrap. BenchData also includes cumulative host clock reads, partial plots, decoded slots, translated slots, compiled blocks, idle calls and host disc read requests. The time in outside_cs is the longest interval spent waiting for Wimp_Poll or Wimp_PollIdle to return. Benchmark runs do not sample the physical keyboard, use HostFS or mount a disc. Compare equal ROMs, slot counts, PCs and final frame hashes.

## Performance on the Pi 4

Tuning controls the host time budget, independently of Speed.
New machines and older Choices files start at Balanced with Frame skip Off.
Budgets are targets measured in centiseconds. The timer, instruction batch
and event timing can affect the actual duration.

| Tuning | Quiet desktop | After a long gap |
| --- | --- | --- |
| Desktop friendly | 10 ms | 10 ms |
| Balanced | 10 ms | 20 ms after 30 ms |
| Maximum | 40 ms windowed, 50 ms full screen | Same |
| Adaptive | 10 ms windowed, 20 ms full screen | 30 ms after 30 ms, 40 ms after 80 ms |

Non-null Wimp events get a 10 ms budget. Frame skip only defers presenting
the host sprite. Every second and Every third refer to guest frame intervals.
Adaptive responds to the polling gap and how recently a frame was presented.
Input events, geometry changes and a 100 ms limit take priority the next
time the emulator regains control. Guest flyback and device checks continue.
The display keeps an optional copy of presented pixels (up to 12 MB) to
calculate a changed rectangle. Allocation failure falls back to row bands.
Use -fullplot to bypass both.

## Optional Multicore in 2.0.0.72

Tick **Use multicore** in **Choices** before Start. The setting defaults to
off, including for older Choices files. Save remembers it for this machine
as the fourteenth number on the first line. The box is locked during a
session. Use Quit and relaunch to change it.

The optional provider is [Andrew Youll's MWC](https://github.com/adyoull/riscos-mwc),
build 118 or later, interface 16 or later. RPCEmu never loads it. Leave
**Use multicore** unticked to avoid probing for it. Never load two different
multicore providers on one host. If discovery, setup or thread creation
fails, the same session continues on core 0. Check the window title after
the first update for Core 0 or the worker core last reported by MWC.

One persistent worker runs the guest CPU, devices and video emulation.
The host Wimp owns input and plots the completed sprite. A pollword
wakes the Wimp for synchronous host services. The worker releases the
guest at a quantum boundary before the Wimp handles an event. A fault
after launch ends the session, since continuing could repeat a write.

The separate !RPCTrial benchmark is unnecessary for normal use.

## NEON graphics in 2.0.0.50

Launch !RPCEmu normally. Tick **Use NEON** in Choices and click
**Save** to remember it for this machine. Click **Start** to boot. The
tick also works during a session. Cancel restores the previous setting.
New machines and older Choices files default to off. An unavailable
NEON facility greys out the box.

NEON accelerates the 32-bit display copy with a linear palette. Other
palettes keep normal conversion. Speed is independent, so **Native trial**
can be selected at the same time. Tick **Use NEON** in Choices. Older
RunNEON and NeonImage files are no longer needed.

BenchCPU and CPUJIT initialise the same machine as Bench, replace only its
private ROM buffer with a five-instruction arithmetic loop, and run without
guest devices or screen plotting. They append to CPUData. A complete run
has 540000K slots, PC zero and result 108000000. CPUJIT must report nonzero
native slots. Run "python3 tests/cpucompare.py CPUData" on a copy to check
results. The optional command line argument "quick" after -benchcpu or
-cpujit runs 2000K slots for correctness checks. Only compare like workloads.
The core_cs, paint_cs and wait_cs fields are accumulated elapsed time in
hundredths of a second, with limited precision. They omit some housekeeping.
They differ from work_cs, draw_cs and outside_cs, which are maxima.

## BenchBoth on a Pi 4

Quit other copies of RPCEmu. Shift-double-click the extracted !RPCEmu
and double-click **BenchBoth**. It needs no ROM and ignores your machines,
HostFS, CMOS, drives and network. Keep its window visible and avoid other
activity. It closes automatically and appends a report to **BothData**.

Four stages use identical synthetic work. Standard runs the interpreter
and ordinary display copy. Native enables ARM translation. NEON enables
the vector display copy. Both enables the two together. Each stage executes
60 million guest instruction slots and sends 60 full 640 x 480 frames
through the 32-bit VIDC path. The guest loop and display update alternate
on one core. This measures a fixed workload, not desktop application speed.

Only use runs ending in "end status=PASS". Each phase shows elapsed_cs
in hundredths of a second. work_cs covers the guest loop and scanout,
paint_cs covers Wimp plotting and wait_cs records Wimp waits. The remaining
time includes comparison and housekeeping. The final throughput_percent
compares Standard to Both using total elapsed time. 120 means 20% higher
throughput. Repeat three times under similar conditions for a useful median.

All four results must have the same screen hash, result=12000000 and
errors=0. Both must have positive native_slots and neon_pixels=18432000.
The benchmark runs in a temporary machine. Its timing includes the first
native compilation in the Native stage, with cached code reused in Both.
