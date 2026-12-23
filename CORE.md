# CoreManager and !CoreTest

## What runs

CoreManager is a position-independent, 32-bit clean, read-only discovery module. No absolute branch targets or writable static state. !CoreTest works with or without it. The query uses OS_SWINumberFromString for MWC_Info and XOS_CallASWIR12, then checks for a count of at most three workers, an understood register selector and a non-zero interface level. An installed provider's count is not a reservation or a physical CPU count. CoreManager 0.02 also checks the SWI base, version and counter frequency. A missing or incompatible provider returns zero. The ARM application does not install !Cores, start threads or issue arbitrary secondary SWIs.

| Development SWI | Offset | Result |
| --- | --- | --- |
| CoreManager_Enumerate | 0 | R0 provider recognised, R1 advertised workers, R2 provider version, R3 interface level |
| CoreManager_Status | 4 | Same snapshot as Enumerate. No per-core ownership yet |
| CoreManager_Claim, Start, Stop | 1, 2, 3 | V set, execution disabled |
| CoreManager_Allocate, Signal, Release | 5, 6, 7 | V set, execution disabled |

Inputs are ignored. Query returns with V clear. R4-R12 are saved. Use names, never the provisional numbers, in clients. For an isolated test verify that every number from &5FF40 to &5FF7F is free using OS_SWINumberToString and check that no CoreManager is present. Stop on any named SWI or uncertain result. Only then RMLoad the supplied CoreManager module into a disposable emulator. Run the !CoreTest RunImage with -test. RMKill CoreManager only if this test loaded it. The module is deliberately absent from !Boot and !Run. Obtain a [ROOL allocation](https://www.riscosopen.org/content/allocate) for the name, chunk and errors before distributing as a registered module. SecondScreen's local test chunk &5FF80 is separate.

## What is needed for worker execution

[Andrew Youll's UnixLib](https://github.com/adyoull/riscos-unixlib) contains provider detection in libunixlib/pthread/mwc.c and worker management in [mwcrun.c](https://github.com/adyoull/riscos-unixlib/blob/HEAD/libunixlib/pthread/mwcrun.c). It exposes pthread_attr_setmwc_np and includes explicit park/resume around vfork. Wimp polling behaviour and application-slot lifetime must be independently verified. The supplied GCCSDK 4.7.4 UnixLib is not that runtime. A conventional pthread is not evidence of physical core placement. Check the provider's exact version, ABI and !Cores documentation before enabling it. The UnixLib source warns that 0.01 misroutes OS_CallASWIR12 on workers. Only the optional lab binaries are linked with this fork.

The first real test should use MWC from a compatible build, an isolated setup and a freestanding bounded arithmetic routine. Check stack alignment, committed pages and stack guard before launch. Verify the CPU identity using the provider's own diagnostics. Keep a persistent shared region only when mapping and cache attributes on both cores are known. Application-slot pointers cannot be assumed valid across Wimp task switches. If the provider requires parking on Wimp_Poll, measure its impact before considering a persistent RMA or dynamic-area runtime. A dynamic area's logical address is not a DMA bus address. Explicitly establish physical backing, cacheability and lifetime. Reserve memory before making the worker runnable. Neither a Wimp task nor an ordinary RMA allocation gives fault isolation from arbitrary privileged code.

core/queue.h specifies a 16-byte packet with a 32-bit request ID, operation, payload and integrity word. The two 64-entry SPSC rings are directional. Each cursor has one writer and its own 64-byte region. Host tests use C11 acquire/release. ARMv7 shared builds use DMB ISH and require aligned coherent normal shared memory. The default native test has only compiler barriers because the entire loop runs locally. Never use that build to address another core. No GPU or DMA coherency is implied.

Before RPCEmu integration require repeated start/stop on the physical board, forward progress while core 0 services the Wimp, full/empty and wrap tests in both directions, lock-free publication, stale generation rejection, cache-line tests, simulated cancellation and worker faults, parked or joined termination, clean owner exit, rejection of a second claimant, and clean reset/shutdown handling. On timeout retain any live mappings, block reuse and report failure. Do not force a reset or free a live stack. Only core 0 may service storage, Wimp, sound or network requests. The RPCEmu worker remains disabled.

## Optional MWC experiment

core/mwc_probe.c is a **separate command-line test**, outside the released !CoreTest application. No module or experimental UnixLib is installed by the build. The prototype is compiled for arm-riscos-gnueabihf and not GCCSDK 4.7.4. It is unsuitable for the emulated ARM610 and StrongARM machines. Do not enable MWC on a live Pi for this experiment.

Use a compatible hard-float cross compiler and an isolated directory containing the prebuilt libunixlib.a from [UnixLib 5.0.3.14](https://github.com/adyoull/riscos-unixlib/releases/tag/v5.0.3.14). Check the upstream licence in libunixlib/doc/UnixLib/COPYING. In this workspace GCC 16.2.0-24 was used. The toolchain's standard library must stay unchanged.

```sh
MWC_CC=/path/to/arm-riscos-gnueabihf-gcc MWC_LIB=/isolated/library/directory sh core/build-mwc.sh
```

The script validates the specific library digest and verifies two MWC symbols and the selected library in the linker map. The intermediate files are static ARM ELF executables. The lab ships static AIF files. Set ELF2AIF to the classic GCCSDK converter and run python3 core/static_aif.py after compiling. The converter checks the ELF machine, ABI, load segments and entry, then checks that every byte loaded beyond the 128-byte AIF header matches the original executable. The RISC OS launcher requires SharedUnixLibrary 1.16 and ARMEABISupport 1.04. No claim of successful execution on a board has been made. The custom library and provider are not included in the source archive.

On a disposable, verified MWC setup run without arguments first. A missing or incompatible provider must give SKIP. Only after confirming MWC 0.02 or later and the approved runtime configuration, pass -test to opt in. This performs 100 bounded pthread create/join cycles. Each batch submits 1 to 64 requests before launch, always ending in STOP. Replies never exceed ring capacity, so the worker cannot block on the producer. It reports an inconclusive result if the pinned runtime's private __ul_mwc_aux_self function identifies a primary-core fallback. The function is version-dependent and is not an ARM CPU ID. The worker uses no application SWIs. A stuck provider or join remains possible. Never force-reset it while live. The experiment does not yet test Wimp concurrency, physical CPU affinity or isolation. No integration into the emulator is authorised by a host-side pass.

### Experimental Wimp client

The isolated lab archive also contains MWCLab.!CoreTest. Keep both copies of !CoreTest in separate directories. Only this experimental copy uses the hard-float runtime. The regular CoreTest.zip runs the local protocol. The lab's !Boot registers its own MWCLab$Dir. No worker is created on launch. A valid provider must have version 0.02 or newer, 1 to 3 workers, a nonzero timer frequency, matching SWI base, register selector 0 or 1 and an interface level of at least 1. This is also the discovery policy in CoreManager 0.02. The checks are necessary but cannot prove a compatible memory map.

Each click on Start MWC requests up to 100 bounded batches. Each generation preloads 64 packets and 256 KiB of word patterns. The worker thread checks its runtime role and transforms only fixed-address blocks. It publishes progress after each block and consults a cancellation word before the next one. At most 64 replies fit without drainage. Core 0 joins after completion and checks every returned word and all untouched data. Checks include request generation, operation, integrity data, packet counts, response order and absence of extra packets. Stop and Quit wait for cancellation and validation. A failed join enters a retained state that forbids buffer reuse. There is no forced reset path. A stuck runtime, its final join and forced shutdown by the operating system remain risks. A positive progress count across a poll is a useful observation, not proof of affinity.

To build the lab ZIP, run the build-mwc.sh command and static_aif.py conversion above, then run `MWC_LIB=/isolated/library/directory python3 package_mwc.py`. Place the matching UnixLib notices from libunixlib/doc/UnixLib/COPYING beside the pinned static library under the name LICENCE. See [the lab instructions](MWCLab.txt). The special runtime is statically linked only in the lab binaries. The main source archive contains the test sources. The application and module are GPL v2 or later. No provider or runtime library archive is supplied.

### Disposable module verification

The optional source-only tests/corecheck.c target builds with `make build/LabCheck,ff8`. Its -isolated argument is for a fresh disposable RISC OS emulator only. This test is excluded from both end-user applications. Set NCore$Dir to a private staging folder with the built CoreManager module, with filetype Module. Run LabCheck from an Obey task with an 8 MiB Wimp slot. LabCheck verifies that [OS_Module 18](https://www.riscos.com/support/developers/prm/modules.html) cannot find the module, that the provider and module SWI names do not resolve, and that each of 64 SWIs translates to a generic User name. If uncertain it stops. It then temporarily loads this test's module, verifies the eight SWI names, zero enumeration and status with no provider, and disabled execution errors from the other six calls. Finally it unloads the module and repeats the preflight. It appends Report in the staging directory. Do not use this on an everyday desktop.

The module from the packaged CoreTest.zip [passed that test](bench/ModuleFinal.txt) under Pi4-Studio RISC OS 5.31. In the same fresh session the Check launcher from MWC-Lab.zip [reported no provider](bench/MWCfinal.txt). The test did not exercise any real worker.
