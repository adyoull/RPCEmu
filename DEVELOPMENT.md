## 2.0.0.74 on the Pi 4

Use Native trial for the ARM-to-ARM recompiler. Enable Use NEON for supported 32-bit scanouts. Enable Use multicore before starting a guest to request MWC workers. No custom ROM is required. Without MWC, the same CPU and video paths run on core 0.

### Execution and timing

* Native caches 1,024 decoded entries, with up to 64 instructions per entry. The long-loop hint is a guest address range. A fresh lookup checks the mapping, instruction words, execution mode and remaining instruction budget. Fall-through links never cross a page without another fetch. This is bounded dispatch, with fallback to the interpreter.
* Register-resident straight-line code can use an invariant aligned word. Both memory maps must permit the access before any write. An alias of the instructions being executed exits to the checked decoder. The next block is validated again. Plain MUL supports predicates. Other multiply forms and legacy register hazards stay in the interpreter.
* The compilation worker reads a private decoded snapshot. A completed job is installed only into the corresponding generation of the cache. Instruction synchronisation is performed on the executing thread. The guest can continue decoding while one job is in progress.
* The video worker and the guest split sufficiently large 8-bit or identity-palette 32-bit frames. The compiler can take a second group of scanlines while idle. DMA and palette sources stay fixed until both workers finish. Cursor composition, Wimp drawing and HostFS operations cannot race a frame conversion. MWC chooses worker placement. Jobs can migrate and low activity need not engage all cores.
* Unlimited and Native use elapsed monotonic time with a short interpolation interval. IOMD receives file wait time separately with an opportunity to acknowledge each interrupt. Very long stalls can be dropped. Timed and Timed + idle retain their fixed scheduling. Pausing, resuming and switching speeds rebase the clock.

### Verification

Run `make check pi4 core` with GCCSDK installed. `build/probe ROM 1 - 2 32 loops` tests the portable decoder. The same arguments with the Pi Probe exercise generated A32 instructions. The desktop application contains no embedded ROM or ROMark copy. Its benchmark logs include core masks (bit n represents core n), helper jobs, split frames, installed background blocks, straight-line slots and host/guest time. Counts describe work, not CPU utilisation.

# Extended 2.0.0 native trial

The upstream tag v2.0.0 resolves to d5de48c52aae511a8ed160b2f25b744e2616c912. The selected upstream source blobs from the tar archive matched their Git tree object IDs. The Wimp application uses NRPX$Dir to avoid changing the earlier NRPC$Dir binding. The podule loader builds one EASI card and retains the native 0.9.5 port's IOC hooks. Desktop dynamic module loading is excluded. Guest firmware and disc files are not packaged.

The 920-million-slot Linux interpreter run registered HostFS and made 12 calls with 61 bytes read, zero writes and zero errors. The portable 5.30 capture matched the 0.9.5 native HostFS framebuffer hash f56bceb8. An initial two-volume Filer displayed an unbacked Shared icon. The packaged guest module creates only HostFS. A separate boot added PodCheck as the third module. Its initialiser requested catalogue data and the counters showed three HostFS calls before keyboard replay began. make check also covers reset, invalid guest addresses, stream handles, padded reads, directory traversal, links and malformed module entries.

## Native memory transfers in 2.0.0.54

The RISC OS target emits A32 operations from decoded fields. A load can use a positive or negative 12-bit immediate and pre-index without writeback or normal post-index. The transfer is checked before modifying the base or destination. A fallback returns the completed prefix length and NZCV. Privileged translation variants, PC operands, writeback conflicts, unaligned words, out-of-range legacy addresses and tagged read mappings remain with the interpreter.

The separate transfer path accepts an unconditional increment-after load and store with writeback, followed by SUBS of a small positive immediate and BNE back to the load. It requires one to eight contiguous registers with distinct bases and counter, outside the register list. The first iteration runs normally. A taken branch checks the current guest words, live privilege maps, page bounds, overlapping code and remaining instruction budget. Each iteration reads all the words before writing them, including in overlapping copies. The last register values, flags, counter and PC must match normal dispatch. Other stores still use ordinary emulation.

Run make check on the host. On the Pi run Probe with a ROM followed by 1 - 2 32 loops. The native test checks generated loads, copies, fallbacks and instruction state against the ordinary 26-bit interpreter. The portable probe uses a C implementation of the same checked copy operation. Both paths also run the previous instruction, cache and branch tests.

## Native 0.3 HostFS trial

Rebuilt both 0.9.5 guest modules byte for byte. The podule is prepared before loadroms and attached on every reset. Guest startup on 5.30 in the portable interpreter registered protocol 3, displayed HostFS, catalogued Welcome and read 61 bytes with 12 calls and no errors at 920M slots. The first trial rejected a rounded final read. Retesting after zero filling its suffix passed. The native write option is experimental. Hardware testing of this checkpoint is pending.

 ## Pi 4 editing key update
 
 Initial hardware tests showed missing cursor and delete actions. Corrected Backspace from internal number 46 to 47 after measuring it inside the guest. Use OS_Byte 121 for individual key polling and consume Wimp Key_Pressed navigation events if the matrix missed them. A rapid press stays down for at least 100,000 slots on the fallback path. The controller must leave unread data alone until the guest consumes it. References are the [character input](https://riscos.com/support/developers/prm/charinput.html) and [Wimp](https://riscos.com/support/developers/prm/wimp.html) PRM chapters.
 
 For the optional 5.30 test, assemble build/keyscan.ffa, copy it to a temporary Modules/KeyScan and put KeyScan on a line in Modules/Order. In that temporary directory create build and run DUMP_FRAME=1 /path/to/build/probe /path/to/ROM530 746 - 2 32 scan. The guest *RPCScan command printed 19 79 39 29 2F 59 69 3E 3F 4E 3D in hexadecimal, corresponding to Left, Right, Up, Down, Backspace, Delete, End, Home, Page Up, Page Down and Insert. The portable test injects Wimp key codes and matrix samples. Testing a physical keyboard on the Pi is still required. The earlier native HostTest screenshots predate this input update.
 
 ## Presentation and host pointer
 
 A Wimp_ForceRedraw for every frame caused Wimp_RedrawWindow to clear the background before painting. Wimp_UpdateWindow preserves the displayed pixels while the next sprite is plotted. Keep normal redraws for exposure and guest mode changes. Pointer mode 2 selects a transparent private shape 2 only while captured and inside the display. Release selects shape 1 without changing the palette. Older choices retain their previous pointer setting. See the [Window Manager PRM](https://www.riscos.com/support/developers/prm/wimp.html) and [OS_SpriteOp 36](https://www.riscos.com/support/developers/prm/sprites.html). Check flicker, title bar and host pointer visibility on physical hardware.
 
 ## Mouse capture and window size
 
 Clicking the display starts relative input. OS_Word 21,1 confines the mouse to the visible work area. OS_Word 21,3 recentres near the edges and 21,4 supplies unbuffered positions. The input baseline is reset after warps. Restore desktop bounds on Ctrl+End, pause, loss of focus, closing or exit. The original 0.9.5 Windows handler checks Ctrl+End in qt5/main_window.cpp. The Extended variant also accepts its upstream Alt+Enter binding from gui/input_helpers.cpp.
 
 Use the guest framebuffer dimensions and desktop eigen factors to set the Wimp work extent. The scroll offsets determine the plotted sprite origin. The optional Fit window and full-screen views retain aspect fitting. Choices gains a sixth integer, defaulting to 0 for native size when absent. The -grabcheck command is intended only for the disposable lab. It changes the pointer position and tests four mode transitions. References include the [VDU PRM](https://riscos.com/support/developers/prm/vdu.html) and [Window Manager PRM](https://www.riscos.com/support/developers/prm/wimp.html).
 
 Pi4-Studio test on an 800 by 600 RISC OS 5.31 desktop, using the native binaries and generated frames. The -grabcheck run reported matching 320 by 256, 640 by 480 and 400 by 300 visible areas, with a 768 by 544 viewport at 1024 by 768. All four retained their native pixel scale. An out-of-bounds mouse request stayed inside the capture rectangle. Four alternating near-edge moves per size recentred successfully. A synthetic Ctrl+End Wimp event released capture. A separate fitted window reduced the larger image to fit. No plotting errors occurred. Physical pointer travel, shortcut recognition on the actual keyboard and visual results still need confirmation.
 

## VRAM and timer regression checks

The seventh integer in Choices records VRAM in MiB. Missing and unsupported values select 2. Test both sizes with make check. The banks test checks aperture mirroring and dirty pages. The scanout test renders a full 32 bpp buffer and updates its last pixel after both dirty buffers have been consumed. The removed lastblock scan was unused and could read beyond the 8 MiB dirty map.

Use a disposable working directory with empty build and HostFS subdirectories. Run DUMP_FRAME=1 /path/to/build/probe ROM 720 - 2 32 desktopfs 2 for 3.71, 400 - 2 32 desktop402 2 for 4.02, or 530 - 2 32 adjust 8 for the 4.39 Adjust boot menu. Each script sends its keys on a fixed schedule. Inspect build/last.ppm and the HostFS registration log. The test files contain no ROM.

The Select 5i2 test uses 700 - 2 32 six 2. It sends Space at 440 million slots to acknowledge the missing ADFS boot disc and X at 470 million to enter the desktop. The 20-byte SQSH header supplies only the expanded length. See https://www.riscos.com/support/developers/prm/fileformats.html for the file layout. The supplied 6 MiB image decoded byte-for-byte identically to gzip -dc on the stream after the header. The regression suite builds a synthetic compressed ROM and checks dictionary reset, width changes, truncation, invalid codes and excess output.

## Machine selection

The reference is Andrew Timmins' v2.0.0 machines/README.txt, docs/multi-machine.md and src/cmos.c. The native application retains one emulated machine per task. The picker enumerates named directories in Machines and maps Default to the legacy application root. A validated leaf fixes the HostFS, Modules, settings and CMOS paths together. The guest cannot select a machine or set AllowWrite. Normal startup locks MachLock and validates the 256-byte CMOS file before running the core. The guest checksum write and clean exit save changed NVRAM. The elapsed-time registers are ignored when testing for changes. Temporary and backup files protect the last complete image during replacement. The MachLock file remains after closing and the handle is released. Probes and unattended benchmarks never enable persistent guest state.

make check covers profile names, directory boundaries, duplicate rejection, locking, malformed CMOS, reload and host file isolation. The optional RunImage -machinecheck diagnostic is only for an empty disposable application with a valid TestROM and no Machines or LastVM. It creates test profiles and a write flag in one test profile. Never run it on an installation in use.

## 21 December 2026 — Extended 2.0.0 networking

The native interpreter has a per-machine NAT option. Choices field eight is 0 or 1 and defaults to 0. The private SWI &56AC4 exchanges DCI mbufs through guest memory. The Ethernet podule owns its own IRQ, separate from the HostFS card. Socket polling uses zero timeout on the emulation thread. The 32-frame queue is discarded on reset along with sockets and timers. No custom ROM, extra host module or forwarding rules are used.

The EtherRPCEm binary assembled from the tagged source matched the 4636-byte reference driver byte for byte. The SLiRP sources and guest subnet code come from that release. Native additions include nonblocking socket checks, RISC OS time and resolver handling, shutdown cleanup, packet validation and disabling automatic protocol helpers. See NetLicence.txt for notices.

- Run **make check** for the synthetic podule, packet and machine tests. The network check uses local TCP and UDP peers only.
- **make build/NetCheck,ff8** produces the separate native test. With a private 192 MiB application slot, run NetCheck with a synthetic ROM. In the isolated Pi4-Studio 5.31 lab, a loopback-only DNS peer was also tested with Inet$Resolvers set to 127.0.0.1 inside that disposable lab and the optional second argument localdns. DHCP offer and ACK, ARP, IRQ, TCP and UDP replies, DNS query and response, invalid requests and reset passed. The Wimp machine test passed per-machine NAT retention alongside CMOS, HostFS and Squash.
- **python3 tests/netguest.py /path/to/ROM530** runs the optional 5.30 Risc PC ROM in the portable interpreter. Inspect build/dhcp.ppm for the actual address, interface, gateway and resolver. This test uses the guest's own DHCPExecute. Its extra RPCScan command is test-only.
- No external connection, physical Pi network test or older guest networking result is assumed.

## 21 December 2026 — 256 MiB option

The normal 192 MiB Wimp slot stays the same. The existing Risc PC 256 MiB layout has two 64 MiB banks on SIMM 0 and a single 128 MiB region on SIMM 1. On the native host only SIMM 1 uses an extra OS dynamic area. Reset clears and reuses it. Normal exit or returning to a smaller memory configuration releases it. The RAM selector and Choices loader accept 16, 32, 64, 128 and 256 MiB. HostFS and EtherRPCEm now check the presence of the upper SIMM before accessing it.

- The portable regression suite includes Probe's ramcheck, a unique pattern on all 65,536 pages with independent CPU, physical and DMA reads. It checks the final byte, reset, removal and remapping. Test sizes 192 and 512 MiB are rejected. HostFS and NAT transfer across the boundary and check out-of-range requests.
- The packaged Wimp executable in a disposable Pi4-Studio RISC OS 5.31 lab saved a named 256 MiB machine, reloaded it, and started it with 8 MiB VRAM, HostFS and NAT using a synthetic ROM. The native Probe passed the page and reset tests. Native HostCheck completed the write, rename and reload trial on a disposable HostFS drive with AllowWrite. NetCheck passed DHCP, ARP, DNS, TCP and UDP using the upper SIMM.
- Run **python3 tests/netguest.py /path/to/ROM530 256 8** on the portable build. The RISC OS 5.30 StrongARM guest reached the desktop, acquired a lease, and reported 256 MiB DRAM and 8 MiB VRAM separately via [OS_Memory 8](https://riscos.com/support/developers/prm/memman.html). This diagnostic is compiled only for the test.
- Physical Pi operation and the memory limits of older guest ROMs at 256 MiB have not been verified.

## 21 December 2026 — HostFS filename and archive compatibility

RPCEmu Extended v2.0.0 on Windows converts host leaf names to RISC OS spelling, then passes directory entries to FileSwitch. Both ports return -1 for FSEntry_Func 24 to let the guest expand wildcards. The native version used to drop names containing square brackets. It now accepts the literal punctuation in the NetSurf Unicode tables, hard spaces and high bytes. Host path syntax is still restricted. RISC OS already provides load, exec, filetype and attribute metadata in its catalogue. Windows host filename suffix encoding is unnecessary on the Pi.

Native OS_File 17 and OS_GBPB 10 results both map image objects (type 3) to files (type 1). The guest sees the original bytes, type and timestamp. Directory operations and native intermediate path checks reject descent through an image on the host. Read-only profiles keep their protection. The Linux regression fixture converts dots and spaces when comparing leaf names, still opening only enumerated entries relative to pinned directories.

- **make check** tests directory formats 14, 15 and 19, single-entry offsets, file data, invalid paths and object type conversion with catalogue metadata intact.
- Native **HostCheck TestROM names** in an isolated lab uses the 192-byte 41[Lat1] table and a 22-byte empty Data/zip with type &DDC in the test HostFS root. It checks the raw host object type, then the guest catalogue, ordinary file access and the directory boundary.
- **python3 tests/iconv.py /path/to/ROM530 /path/to/NetSurf.zip** uses a local Risc PC ROM, the Iconv module and !Unicode resources from the user's NetSurf archive. Only the test podule embeds the module. Inspect build/iconv.ppm. With build 7466 of NetSurf, the previous emulator failed the 41* lookup with an access error. The updated RISC OS 5.30 guest found 41[Lat1] and converted UTF-8 to Latin-1 using Iconv 0.12 with transliteration. This checks the menu encoding path. It does not exercise the complete browser.

## 21 December 2026 - ShareFS and Alt+F

The native adapter in src/access.c follows the Access UDP port selection in Timmins' Extended 2.0.0 broadcast_relay.c. See [ShareFS setup and references](ShareFS.txt). Direct sockets are exclusive. With a helper on another LAN machine the emulator binds only UDP 49280 on the Pi. The guest uses the helper address on the LAN, which allows the Pi host to participate. SFS1 carries the LAN peer address and both ports in network order. Only Access traffic passes through. Treat both endpoints and the local network as trusted.

- **make check** exercises the packet path on loopback, both Alt keys, repeat suppression and modifier release. The Python tests cover relay forwarding, restrictions and expiry.
- **make build/AccessTest,ff8** builds the ARM loopback test. The isolated RISC OS 5.31 lab passed Access discovery, management, host peer, fragmented data, socket conflict fallback and cleanup. The native -grabcheck exercised the same full-screen transition as the shortcut on an 800 by 600 desktop and checked capture on return to native and scaled windows. Physical keyboard delivery is a separate hardware test.
- **make build/shareprobe** followed by **python3 tests/sharepair.py /path/to/ROM530** runs two temporary RISC OS 5.30 guests. Only the server has a ReadMe file. The script checks the file payload delivered to the client socket through the Python relay. Inspect build/client.ppm for the Type command output. This test uses a simulated LAN with a gateway alias and loopback sockets. It does not exercise a physical interface, the firewall or the guest's default route. Run separately from make check since both reserve the same test port.

## 21 December 2026 - ScreenExt

The interface here comes from !ScreenExt 0.5.7. ScreenTwo$PrimaryWidth is in OS units. ScreenTwo$SecondaryLeft is 1 for HDMI1 on the left and 0 for the right. Only accept two equal viewports that account for the whole current mode. A cleared variable, incomplete transition or single display falls back to the full desktop. The ninth number in the first Choices line selects HDMI1 (0), HDMI0 (1) or Desktop (2). Old files default to HDMI1 when extended.

The full-screen Wimp window uses a local work area and a desktop origin at the selected screen's edge. Its sprite and mouse use the actual visible bounds. Message_ModeChange refreshes the mode. A once-per-second check also catches side changes without a mode change. The code reads the layout without loading drivers or changing ScreenExt.

- **make check** covers all seven 0.5.7 resolutions, both orders, three pixel scales, capture limits and rejection of absent or inconsistent layouts.
- For a disposable 800 by 600 lab with 1600 OS units across, set ScreenTwo$PrimaryWidth to 800. With ScreenTwo$SecondaryLeft set to 0 run RunImage -screenright. Set it to 1 for -screenleft. These checks use the actual Wimp and a generated 320 by 256 frame. Check placement, sprite updates, pointer lock, release while full screen and restoration of the primary window. Use the lab only, not a live ScreenExt session, for simulated variables. Run -grabcheck with the split disabled for the single-display controls.
- Physical validation needs two connected monitors with an extended desktop. Check both sides with the iconbar on the primary, switch guest modes and release input while the guest stays visible on HDMI1. No ScreenExt files are distributed with this build.

## 21 December 2026 - R33 single-core performance

Three changes target the native Pi 4 application. The build removes empty debugger calls and checks from the interpreter and memory access paths. ARM multiple-register loads and stores visit only set bits in register order. The first store and the PC still use separate writeback and exception handling. The VIDC renderer skips unchanged VRAM frames after flyback, buffer handoff and write tracking. It compares cursor DMA bytes as well as the position and mode. DRAM displays, unusual shapes and host-side pointer handling retain the normal rendering path. Wimp redraw requests still use the retained sprite.

The PC reference used a private 5.30 Risc PC ROM, 32 MiB RAM, 2 MiB VRAM, StrongARM, 30 Hz, 540 million slots, no disc and no live network. A sampled profile of R32 attributed 86.55% of measured CPU time to arm_exec. These timings are CPU seconds for the portable WSL probe and exclude Wimp plotting. Each set used three runs of each build, interleaved. Timing varies with the host. The two comparisons used separate baselines and their percentages cannot be combined.

| Comparison | R32 CPU seconds | Candidate CPU seconds | Median throughput change |
| --- | --- | --- | --- |
| Remove debugger overhead only | 9.361, 10.102, 10.280 | 7.819, 9.015, 8.167 | +23.7% |
| R33 combined | 9.084, 9.043, 8.045 | 8.279, 8.236, 7.210 | +9.8% |

The combined timing ranges overlap. Actual Pi 4 speed is unmeasured. To repeat, run **python3 tests/speed.py /path/to/R32/build/probe build/probe /path/to/ROM530** after building both probes. On the real Pi, compare BenchData from separate R32 and R33 folders using the same ROM, host display and clock settings. Run Bench with the emulator closed, alternating folders three times each. Compare elapsed_cs, plots and errors for runs with matching slot count, PC and framebuffer hash. Update counts should fall on static screens.

### Display verification

Each row compares the same ROM, scripted inputs, interval and memory settings in R32 and R33. Updates count calls delivering pixels, not virtual vertical syncs or physical display scans. The probe compared PC, R0, video deadline count, size, disc reads and pixel hash at the first million, every 25 million and the final checkpoint.

| Guest and trial | Million slots | R32 updates | R33 updates | Matching final pixel hash |
| --- | ---: | ---: | ---: | --- |
| 5.30 standard | 540 | 649 | 22 | a7a72a9c |
| 5.30 keyboard, 8 MiB VRAM | 620 | 667 | 42 | 0b6cc86f |
| 3.71 | 620 | 169 | 95 | 435001e9 |
| 4.02 | 500 | 417 | 33 | c6130ff2 |
| 4.39 Adjust | 560 | 377 | 52 | 68168430 |
| Select 5i2 | 620 | 225 | 64 | 1b356908 |

A separate instrumented comparison after every drawscr deadline matched all 930 framebuffer hashes in the 5.30 keyboard run. make check exercises every register mask on the three CPU models, banked stores, normal loads, user loads without exception return, page crossing and base writeback. The 2 and 8 MiB scanout checks cover the last VRAM page, stationary and moving cursors, cursor shape changes in the same memory, recolouring and disappearance. The native ARM 8 MiB scanout test passed in an isolated RISC OS 5.31 lab. Both simulated ScreenExt sides passed placement, plotting, capture and release. A short synthetic 10-million-slot ARM probe took 184 versus 150 centiseconds in this lab. One synthetic pair cannot predict a physical Pi result.


## 21 December 2026 - R34 desktop controls

Use Machine > New... for a blank draft. Name and New are enabled only for a draft. The existing machine remains selected internally until the host creates a fresh directory. A draft has its own default choices and starts with writes off. The Allow HostFS writes option acts on the machine's AllowWrite marker while the profile lock is held. The flag remains independent of the settings file for compatibility. Non-empty flags are preserved as WriteOff on revocation. The running guest's permission cannot be changed through Choices.

The native -machinecheck diagnostic requires a disposable copy with TestROM and the matching initial Choices. It creates Classic, Select and Writable and checks popup ticks, single-screen shading, the Name field, cancelling edits, HostFS enable and disable, isolation, CMOS, 256 MiB RAM and NAT. Do not run it against a working machine collection. The -screenleft and -screenright diagnostics use simulated ScreenTwo variables for placement and pointer bounds. A physical dual-display check remains separate.

The tenth number on the first Choices line records ADFS image protection. Zero or an absent field means writable. The front end opens the selected image before starting the guest and retains the handle across reset. The separate Probe tool and unattended disc benchmarks still open images read-only. The ATA write path checks the full request against the fixed extent, handles CHS and LBA addressing, flushes completed sectors and rejects incomplete transfers. Low-level FORMAT remains unsupported. The native machine test uses its own scratch disc in Select, and saves a separate DraftSave profile to check the protection setting.

On 21 December the native ARM run on a RISC OS 5.31 test host wrote sector 15 of an 8 KiB temporary image and read it after reset. Reading the file back on Windows verified the exact 512 bytes and the unmodified prefix. In a separate interpreter test, RISC OS 5.30 created adfs::4.$.rwrite on a private copy of a formatted image. A new read-only session catalogued it. User-facing memory labels use MB for the original binary sizes.

## Native release numbering

Use four numbers in VERSION. The first three identify the upstream release. Increment the final number for each new native build. Set the date in make_info in src/wimp.c to the release day, abbreviated English month and four-digit year, for example **2.0.0.35 (21 Dec 2026)**. The title bar uses the same number. Run tests/verify_zip.py after packaging to check the release text.

## 21 December 2026 - 2.0.0.55 native stores

Native trial now translates immediate-offset STR and STRB, including ordinary
post-indexed accesses. Pre-indexed writeback, T transfers, register offsets,
R15 and shared base/data registers still use the interpreter. Only the active
privilege level's direct write map is used. Both low tag bits must be clear.
An initial store with no usable write mapping bypasses block lookup.
Unaligned words, out-of-range 26-bit addresses and writes to any alias of the
active code page exit before the store. Other code pages are rechecked on
entry. Post-index writeback follows a successful store. The returned low
byte holds the completed instruction count and branch flag. Higher bits count
committed stores, including conditional ones, for BenchData.

The loops probe compares both ARM modes against ordinary store dispatch.
It checks memory, registers, flags, writeback, predicates, the last byte and
word of a page, map tags, an aliased code page and partial progress. Run
build/probe ROM 1 - 2 32 loops on the build host, then use the same arguments
with the Pi Probe on RISC OS to execute the generated A32 instructions.

## 21 December 2026 - 2.0.0.56 multiple-register transfers

Native trial now handles ordinary LDM/STM in the instruction dispatcher.
The existing address calculation supplies the low address, byte count and
writeback value for IA, IB, DA and DB. The guest predicate is checked before
entry. A direct index keyed by direction and R0-R14 mask points into a bounded
1024-entry code cache with round-robin replacement. A routine never embeds guest code, PC or memory
addresses. The first seven eligible visits use the interpreter. Code is
synchronised before the entry is callable. R2-R9 hold data in groups of up
to eight words. The emitter preserves the callee-saved registers it uses.
Contiguous lists use paired block transfers. Sparse lists use fixed offsets
in the guest register file and block transfers on the memory side.

A transfer requires at least two general registers and one already mapped
page. Reject tagged maps, alignment and 26-bit address exceptions, events,
S-bit operations, PC bases and writeback with the base in the list before
touching any guest state. The optional final PC word uses the interpreter's
pipeline convention. No cached block continues across this instruction.
The separate counted copy loop retains its own page and alias checks.

The loops probe compares 1024 transfers against the ordinary helpers,
checks conditional stack operations and returns by executing two guest
programs, and checks 12 rejected cases. Run the probe on RISC OS for A32
execution. The host probe runs the same cases through a portable model.

## 21 December 2026 - 2.0.0.57 arithmetic loops

Native trial can link arithmetic loops back to their own entry. A single
invocation holds up to eight guest registers, restores the condition flags
when needed, and runs at most the whole iterations left in the current
200-slot interval. An untaken branch ends the sequence immediately. The
routine returns the number of iterations left and the final branch state.
The ordinary dispatcher still accounts for the final instruction and PC.
No memory instruction, exception, bank change or PC write is eligible.
The loops probe compares all 15 predicates, 16 initial NZCV combinations,
two execution modes, five register/flag patterns and 20 iteration budgets.

## 21 December 2026 - 2.0.0.58 repeated stores and timer waits

Two common loops stood out in a dispatch sample on the physical Pi 4.
A pair of conditional STMIA transfers followed by SUBS and BCS can run
in a single routine. Its source list must be contiguous, stable across
iterations and distinct from the base and counter. Stop before a page
crossing, write to the active instructions, single-store tail or borrow.
Ordinary instruction dispatch handles the remaining operations.

The IOMD T0 timer only advances between arm_exec intervals. Skip complete
repetitions of a taken STRB/LDRB/TEQ/BEQ poll only when the current latch
matches the counter, the time base is current, the compared values and
flags already match and both byte mappings still resolve to the timer.
No other device or generic MMIO polling is eligible. The skipped slots
remain in virtual time. The first sample in a new slice uses normal I/O.
The loops probe checks 128 fills, 24 rejected cases and 26/32-bit waits
followed by observed timer changes.

## 2.0.0.68 - guest memory on RISC OS (22 December 2026)

The launcher uses an 88 MB Wimp slot. The guest's first SIMM has two
equal banks in one dynamic area of up to 128 MB. The optional second
SIMM adds another 128 MB. VRAM uses a separate 2 or 8 MB area. Normal
guest reset clears RAM and retains the installed VRAM contents. A change
of memory size drops the old area before requesting a replacement.
Normal exit, including fatal() through exit(), runs the cleanup handler.
An external task kill or OS crash may bypass exit handlers.

The slot reduction is 104 MB. Count the dynamic areas separately when
sizing a machine. For example 32 MB RAM and 2 MB VRAM require a combined
122 MB in the launcher request and these areas. This is an allocation
budget, not a measurement of total physical memory usage.

Build the normal targets and then run make -f tests/areas.mk areas.
Use an empty disposable folder with HostFS and Modules subdirectories
and a synthetic 2 MB ROM. Run build/areas on Linux, or AreaTest on
RISC OS with the same slot as !Run. Pass the synthetic ROM as argument.
The test checks each guest memory combination and transitions back to
the smallest and largest settings, both RAM bank edges, the VRAM mirror,
reset stability and clearing, maximum frame reallocation with 8 MB spare,
and cleanup. On RISC OS it queries the OS for each area size and base,
then queries the saved IDs from a callback after the cleanup handler.

The changes were tested in the isolated Pi4-Studio lab with AreaTest,
Probe ramcheck, loops and neonscan, HostCheck, NetCheck and the Wimp
machine and pointer checks. Use real hardware for speed comparisons.

### RISC OS 5 installer

The Pi application links the inflate components of zlib 1.4. On first
build, prepare_zlib.py retrieves the source archive and checks its SHA-256
value. For an offline build set RPCEMU_ZLIB_ARCHIVE to a local tar.gz
path. The installer uses the RISC OS host's Internet stack and its
AcornSSL module for TLS. Guest NAT is independent.

src/os5https.c opens the connection with UnixLib and hands the socket to
AcornSSL_CreateSession. It sets the host name, without which AcornSSL
would not check whose certificate it was given, and a prompt time of zero,
so that a bad certificate is refused without a question. The authorities
come from AcornSSL's own list (InetDBase:CertData). A certificate the user
has told AcornSSL to accept always is accepted here too. If the module is
not loaded, the installer loads it from System:Modules.Network.URL the
first time it is needed. AcornSSL does not say whether a connection was
closed properly, so a reply with neither a length nor chunks is refused.

Run `make check-os5` on Linux with the zlib development package installed.
The test generates synthetic files and performs no downloads. It also runs
the downloader against a stand-in for AcornSSL and a server on the same
machine, which covers its replies and failures but not TLS itself. To test
official archives in a disposable working directory, run the absolute
path to build/os5check with a fixture directory and 0 (stable) or 1
(development). The directory needs riscpc.html, common.html and the ZIPs
those pages advertise. The test creates a machine named Five. Never run
it in an existing application directory.

On RISC OS, use a disposable new machine first. Check the file type of
HostFS.!Boot.!Run, try a ROM-only update with a marker in HostFS and
then install HardDisc4 and check the marker in OS5SaveNN.HostFS. Test
cancellation and an unavailable network before using a personal machine.

### Screen conversion

src/raster.h converts guest pixels to 32 bpp in spans, which the video
worker can share. 4, 8, 16 and unmodified 32 bpp all use spans. With Use
NEON, 16 bpp looks colours up through VTBL tables that deep_tables makes
from the guest palette. That needs each component of the palette to depend
only on its own five bits. If a program sets any other palette, the plain
ARM code draws it.

frame_resize starts the pixels on a cache line. Their place in the sprite
is 60 bytes in, so without this every multiple store straddles two lines.

Milliseconds to convert a whole 800x600 frame on core 0 of a Pi 4, built
with GCCSDK GCC 4.7.4:

| Guest depth | 2.0.0.98 | Now, plain ARM | Now, NEON |
| --- | --- | --- | --- |
| 4 bpp | 0.90 | 0.70-0.75 | as plain |
| 8 bpp | 1.25-1.30 | 1.10-1.15 | as plain |
| 16 bpp | 2.85 | 1.85-1.90 | 1.35-1.40 |
| 32 bpp | 4.65-4.70 (NEON 1.70-1.75) | 1.35-1.40 | 1.60 |

Memory limits all of these, so instruction counts are a poor guide. NEON
for 4 bpp and for comparing rows before a plot was tried and made no
useful difference on the Pi 4.

**Probe ROM 1 - 2 32 neonscan** checks every pixel of a random picture at
each depth, with four kinds of palette, with and without NEON.

## Native trial block translator

Integrated in 2.0.0.97 from Andrew Youll's contributions to riscosbits/RPCEmu.
PR #1 corrects signed multiply-accumulate on GCCSDK 4.7.4. PR #2 reduces the
cost of TLB maintenance and timer reads. PR #3 adds the translator below.

src/translate.h replaces loop entry with whole basic blocks. A block starts
wherever control arrives, or after an instruction the interpreter handled,
and is translated once it has been visited a few times. It covers up to 32 instructions of
one guest page: data processing, multiplies, word, byte and halfword
transfers, LDM and STM, B, BL, computed jumps and returns, and MRS and MSR
in 32-bit modes when the mode stays the same. SWI, exception returns,
coprocessor instructions, S-bit transfers and unusual forms stop the block
before that instruction, and the interpreter runs it.

The timing model is unchanged. A block runs only if all of it fits the rest
of the 200-slot interval, so devices see the same slots as before and a
Native trial run must match the interpreter exactly.

- Guest register changes are written to arm.reg at once. An access that is
  unaligned, crosses a page in LDM or STM, or has no direct mapping leaves
  the block with exact state, before the instruction.
- A RAM page that holds translated code has no direct write mapping at any
  virtual address. vwadd() asks tr_may_map() first. Every other write goes
  through mem_phys_write32 or mem_phys_write8, which call tr_written(). Data
  beside code stays writable. Changing a translated word drops the page.
- Blocks link directly only within one page. Jumps between pages use a small
  table that is emptied by any TLB flush or purge.
- Linking changes a data word that the block jumps through, never code. Each
  block needs one OS_SynchroniseCodeAreas call.
- The copy, fill and timer loops keep their own handling. Older loop blocks
  run only in the self-tests, which clear tr_enabled, so BenchData no longer
  counts loads, stores and linked loops separately. native still counts all.
- The tables and a 2 MB code cache add about 3.4 MB to the 88 MB slot.

The emitted code is plain ARM with no VFP or NEON. The source is C99 for
GCCSDK GCC 4.7.4.

**Probe ROM 1 - 2 32 loops** also compares random programs with the
interpreter: every translated class, 26-bit and 32-bit modes, page crossings
and programs that change their own code. **Probe ROM 300 - 2 32 native** boots
a ROM through the translator. Its checkpoints must equal those of
**Probe ROM 300 - 2 32**.

## 2.0.0.101 - MWC 1.24

The Pi build discovers MWC at runtime. On 1.24 or later with interface
level 17, the Wimp task registers a fault word in application memory and
shares its existing RMA poll word with MWC_SetForwardWord. A pending fault
stops the guest before another slice. Normal host calls can also wake the
Wimp task. Stop unregisters both words before releasing the poll word.
The calls predate 1.24. This build opts in with the task-local futex fixes
and the corrected fault notification ordering.

If the module refuses either registration, the existing periodic checks
and watchdog remain in place. The same checks support 1.18 to 1.21.
A new machine can request a worker again after a previous refusal.
Keep using ranged OS_SynchroniseCodeAreas for generated code.
See [Andrew Youll's release notes](https://github.com/adyoull/riscos-mwc/blob/v1.24-beta/RELEASE-NOTES-1.24-beta.md).

## 2.0.0.100 - switching guests

Stop ends a session in the existing Wimp task. The event loop parks the CPU
before the confirmation. On OK, save CMOS under the current lock, stop all
workers before releasing memory, close guest files and network connections,
unlock the profile and reopen Choices. Pause and close-to-pause remain
independent of Stop. A failed CMOS save keeps the current machine open.

The full development tree includes a Pi test built with
`make build/pi4/Switch,ff8`. Give it a disposable NRPX$Dir with !Sprites
loaded, a SwitchTest marker, a 64 KiB blank Scratch file, and no Machines
directory. Run the test image in an 88 MB WimpSlot with two read-only ROM
paths as arguments. It expects MWC and NEON. SwitchLog records six sessions
and the Wimp task handle. Only the test build supplies confirmation answers.

## 2.0.0.99 - display, downloads and pause

Andrew Youll's PR #4 aligns the pixel buffer and shares 4 and 16 bpp
spans between workers. The 16 bpp NEON path checks the palette before
using component tables. PR #5 moves installer HTTPS to AcornSSL.
RPCEmu requires the module to accept the host name and disable certificate
prompts before it sends a request. A missing option stops the download.
Closing a running guest pauses it until reopened. A manual pause or stop
survives reopening (RB-000011).

## 2.0.0.98 - stores to data beside translated instructions

The direct page mapping remains disabled. After a permitted store to a
non-code word in RAM, the translator can remember that one aligned virtual
address and host offset for STR. The four runtime tags preserve the original
user and privileged write permissions. No entry is granted for a translated
instruction, unaligned address, device or DRAM scanout configuration.
Map changes, resets, and invalidations discard the entry. When compiling
another block the translator also checks the physical host word for overlap
so a second virtual mapping cannot bypass code protection.

Run Probe with the loops option to check same-page stores, privilege tags,
purges, aliases and a code change. The random interpreter comparison
runs after this test.
