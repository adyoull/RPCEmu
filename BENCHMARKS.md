# Raspberry Pi 4 development measurements

These are emulated-host results. The application is a native ARM Wimp task inside Pi4-Studio's disposable RISC OS 5.31 lab. Each trial starts from a separate clean 2 GiB lab with an 800 by 600 desktop at 32 bpp, sound and host networking off. The guest uses a private 4 MiB RISC OS 5.30 Risc PC ROM, StrongARM interpreter, 32 MiB RAM, 2 MiB VRAM, 30 Hz virtual video, unrestricted speed and no hard disc unless noted. The emulator logs host RISC OS centiseconds. The physical Raspberry Pi 4 has a positive user-assisted report for the earlier ZIP only. Physical throughput, responsiveness and temperatures remain unmeasured.

## Twelve-run comparison

These trials precede the final input and IDE changes. Times run from the benchmark clock start through the last guest slot. They include guest startup and desktop execution, so they are not measurements of time to first iconbar. An interpreter slot can include a condition-failed or aborted instruction. The maximum gaps are intervals between application service calls, including time outside the task. The histogram is in centisecond bins with gaps of at least one second combined. A plot counts an OS_SpriteOp attempt, not necessarily a distinct screen refresh.

| Build | Median million slots/s | Range | Median host seconds | Median polls | Maximum gaps in the three runs |
| --- | ---: | ---: | ---: | ---: | --- |
| [Original](bench/Original.txt) | 1.390 | 1.091–1.460 | 388.58 | 13,494 | 190, 90, 130 ms |
| [New scheduler](bench/Scheduler.txt) | 1.394 | 1.155–1.642 | 387.37 | 38,251 | 130, 100, 170 ms |
| [Pi 4](bench/Pi4.txt) | 1.379 | 1.061–1.460 | 391.51 | 38,923 | 100, 120, 100 ms |
| [Pi 4 with dirty bands](bench/Pi4Bands.txt) | 1.435 | 1.069–1.509 | 376.36 | 37,436 | 170, 70, 80 ms |

Every trial ended at 540 million slots with PC fc11e240, 640 by 480 pixels, image hash a7a72a9c, 810 frame deadlines, 269 updates, 268 plots and zero errors. The Pi 4 runs had 99th-percentile gaps of 20, 10 and 10 ms. The old trace format has no percentiles. The scheduler permits more frequent polling. The throughput ranges overlap substantially. No speedup is established and full redraw remains the default. Windows workload and VM startup varied during the measurements. In particular two attempts to start the build VM timed out during the first Pi 4 run. That slow run is retained.

The [older reference](NativeBench.txt) comes from RPCEmu hosting RISC OS 5.30. It supplies expected end state only. Do not pool its timing with Pi4-Studio. To recheck the comparison, from the source root run

```sh
python3 tests/compare.py --reference NativeBench.txt bench/Original.txt bench/Scheduler.txt bench/Pi4.txt bench/Pi4Bands.txt
```

## Other trials

- [Input](bench/InputD.txt) used the Wimp application and a deterministic guest-only script, including F12, Shift, echo Pi4 and Return. Host and ARM final states agreed at 620 million slots, PC fc03cdb0, 930 frame deadlines, 287 updates and hash 0b6cc86f. The reference framebuffer shows the guest echo. Physical keyboard scanning and focus transfer are separate tests.
- [Single-core reference after the input changes](bench/ReleaseD.txt) finished with the expected desktop. The 8 MiB unformatted attachment run of this intermediate build was inconclusive for storage. It recorded zero sector reads. Later guest tracing exposed the ATA reset issue.
- [Experimental worker discovery](bench/MWCcheck.txt) reached Wimp initialisation in a clean lab on the AIF build and declined to start a worker without a provider. No MWC or graphics hardware result is inferred.

## Repeat on the target

Extract the application to a private test directory. Open !RPCEmu with Shift double-click, add your own Risc PC guest ROM named ROM, and double-click Bench with the emulator closed. Do not type into the benchmark. Save BenchData after each set of runs. Repeat three times, then perform the same trials with BenchBands. Use separate log copies for each setting. Record the board and CPU clock, host version and mode, guest ROM version, free RAM, first iconbar time, host responsiveness and the final log lines. A different ROM can change the reference state. Check that the reference and compared trials use the same ROM and configuration before interpreting results.

## Portable reference and read-only ADFS test

[The configuration matrix](bench/Configuration.txt) records the portable AddressSanitizer runs. Model 0 is ARM610, 1 is ARM710 and 2 is StrongARM. The tested RAM sizes were 16, 32, 64 and 128 MiB. Each final screen matched a7a72a9c at 540 million slots. PCs and update counts vary with the machine. [Keyboard trace](bench/guest-input.txt), [disc trace](bench/guest-disk.txt) and [long reference](bench/SoakReference.txt) are separate from native timings.

For a repeatable storage check the private fixture was Blank500MB-Clean.hdf from [Riscos Files](https://sourceforge.net/projects/riscos-files/files/BlankDiskImages/), 528,482,304 bytes, SHA256 6838bef01ce62db1b0cf7a60504168cfbcdcc30799940ff5025ea2f7f1fccd13. It is absent from the ZIPs. Use a private copy of that formatted empty drive. The portable command is `./build/probe /path/to/ROM 760 /path/to/Blank500MB-Clean.hdf 2 32 disc`. The RISC OS test uses a private ROM named ROM and that image named TestDisc inside !RPCEmu. Run !Run with -disctest from an Obey file. The guest sees a pointer movement, F12, echo Pi4 and cat adfs::4.$. The script assumes the unmodified reference desktop. It never reads the host keyboard. Check the returned sector count, final PC, pixel hash, zero plot errors and the unchanged test image digest after exit.

## Packaged ARM release

The tested RunImage SHA256 is dc2836f9d5b08fb20d0791ac1ff115f2110ece5ee86171f7b686dfe9e2ac5b1e. Trials in this section used the files extracted from NativeRPC.zip and launched through its own !Run with the 192 MiB slot. The earlier measurements used an 88 MiB lab wrapper. Keep the groups separate.

- The [formatted ADFS trial](bench/ADFS.txt) finished at 760,000,000 slots. ADFS mounted IDEDisc4, catalogued its empty root and read 77 sectors. Final PC fc03d90c, hash 079335ea, 1,140 deadlines, 312 updates, 312 plot attempts and zero plot errors matched the expected state where applicable. The image digest remained identical. The host clock recorded 642.98 seconds, 63,623 polls, a 100 ms maximum gap and a 10 ms 99th percentile. The host capture RPCEmu-Pi4-ADFS.png shows the RISC OS 5.31 desktop and the guest catalogue.
- The [long native trial](bench/Soak.txt) finished in 2,704.54 host seconds. At 5,400,000,000 slots, PC fc11e170, 8,100 deadlines, 7,559 updates and image hash a7a72a9c matched the portable reference across the 32-bit instruction-counter wrap. There were 7,558 sprite plot attempts, zero plot errors, 269,191 Wimp polls, 98 measured gaps over 20 ms and a 140 ms maximum. The 99th percentile was 10 ms. This test uses the idle guest desktop after boot. It does not assess continuous user interaction.

### Repeated packaged launchers

| Launcher | Host seconds for three runs | Median million slots/s | Largest service gaps |
| --- | --- | ---: | --- |
| [Bench](bench/PackBench.txt) | 259.15, 259.68, 258.79 | 2.084 | 70, 130, 70 ms |
| [BenchBands](bench/PackBands.txt) | 252.46, 254.98, 253.26 | 2.132 | 40, 70, 70 ms |

All six runs had the expected PC, slot count, 640 by 480 framebuffer hash and 268 plot attempts without a plot error. Median throughput was 2.3% higher with dirty bands in this small emulated-host sample. Both paths had a 10 ms 99th-percentile service gap. Compare the two groups within this table. Earlier trials used different host conditions, a wrapper and older builds. The final image hash covers the sprite source, so this alone cannot detect every on-screen clipping or redraw defect. The default stays at full redraw until physical resize and occlusion tests.

To recheck the packaged trials use `python3 tests/compare.py --reference NativeBench.txt bench/PackBench.txt bench/PackBands.txt`. The full test suite also rejects eight deliberately damaged or mismatched trace examples.

The [packaged input replay](bench/PackInput.txt) reproduced PC fc03cdb0 and image hash 0b6cc86f at 620 million slots, with 28,983 polls, 287 sprite plots, zero plot errors and a 70 ms maximum service gap. This uses the shipped !Run and a deterministic guest-only script. The host key and mouse hardware still require a physical check.
