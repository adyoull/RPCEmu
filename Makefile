include units.mk
CROSS ?= $(HOME)/gccsdk/cross/bin/arm-unknown-riscos-
OPTIONS = -DRPCEMU_NO_DEBUGGER -DCONFIG_SLIRP -std=gnu99 -O2 -DNDEBUG -fno-strict-aliasing -fwrapv -ffunction-sections -fdata-sections -Isrc -Ibuild -MMD -MP
HOST = $(addprefix build/host/,$(addsuffix .o,$(UNITS) platform probe))
# The Pi 4 Cortex-A72 runs AArch32. GCCSDK 4 predates the Cortex-A72
# tune name. Use an ARMv7-A instruction target with the classic soft ABI.
PI_FLAGS = -march=armv7-a -mtune=cortex-a15 -marm -mfloat-abi=soft -mfpu=fpa -mno-unaligned-access
PI_UNITS = build/pi4/neon.o $(addprefix build/pi4/,$(addsuffix .o,$(UNITS) platform))
ARM = $(addprefix build/arm/,$(addsuffix .o,$(UNITS) platform))
.PHONY: all host native pi4
# The application source archive omits standalone development tools.
ifeq ($(wildcard src/probe.c),)
all: app
else
all: host pi4 core
endif
.PHONY: app
app: build/pi4/!RunImage,ff8
	python3 -B package.py
host: build/probe

# RPCEmu Extended 2.0.0 guest modules. Link at zero and strip the ELF container.
build/%.ffa: guest/%.s
	@mkdir -p build
	$(CROSS)as -o build/$*.o $<
	$(CROSS)ld -e 0 --section-start .text=0 -o build/$*.elf build/$*.o
	$(CROSS)objcopy -O binary -j .text build/$*.elf $@
# The same Filer module can also present only the private icon.
build/hostfsprivate.ffa: guest/hostfsfiler.s
	@mkdir -p build
	$(CROSS)as --defsym HOSTFS_PRIVATE_ONLY=1 -o build/hostfsprivate.o $<
	$(CROSS)ld -e 0 --section-start .text=0 -o build/hostfsprivate.elf build/hostfsprivate.o
	$(CROSS)objcopy -O binary -j .text build/hostfsprivate.elf $@
build/hostfs.ffa build/hostfsfiler.ffa build/hostfsprivate.ffa: guest/label_errors.s
build/version.inc: guest/EtherVersion.txt guest/version.py
	@mkdir -p build
	python3 guest/version.py
build/etherrpcem.ffa: build/version.inc guest/autosense.s
build/modules.h: build/etherrpcem.ffa build/hostfs.ffa build/hostfsfiler.ffa build/hostfsprivate.ffa guest/embed.py
	python3 guest/embed.py
build/host/podulerom.o build/arm/podulerom.o build/pi4/podulerom.o build/host/net.o build/arm/net.o build/pi4/net.o: build/modules.h
# Both Wimp frontends use the native release number, including the build.
build/pi4/wimp.o build/arm/wimp.o: VERSION
build/pi4/switch.o: src/wimp.c tests/switch.h VERSION
	@mkdir -p build/pi4
	$(CROSS)gcc $(OPTIONS) $(PI_FLAGS) -DRPCEMU_NEON_SWITCH -DRPCEMU_SWITCH_TEST -DRPCEMU_VERSION='"$(strip $(file <VERSION))"' -Wall -c $< -o $@
build/pi4/wimp.o build/arm/wimp.o: OPTIONS += -DRPCEMU_VERSION='"$(strip $(file <VERSION))"'
native: build/Probe,ff8 build/!RunImage,ff8
pi4: build/pi4/Probe,ff8 build/pi4/!RunImage,ff8
build/pi4/neon.o: src/neon.s
	@mkdir -p $(@D)
	$(CROSS)gcc $(PI_FLAGS) -c $< -o $@
build/pi4/%.o: src/%.c Makefile
	@mkdir -p $(@D)
	@$(CROSS)gcc $(OPTIONS) $(PI_FLAGS) -DRPCEMU_NEON_SWITCH -Wall -c $< -o $@
# The host downloader is linked only into the Pi 4 desktop application.
ZLIB = build/zlib-1.4
INFLATE = adler32 crc32 inflate inftrees inffast zutil
ZOBJECTS = $(addprefix $(ZLIB)/,$(addsuffix .o,$(INFLATE)))
$(ZLIB)/.ready: prepare_zlib.py
	python3 -B prepare_zlib.py
	touch $@
$(ZOBJECTS): $(ZLIB)/%.o: $(ZLIB)/.ready
	$(CROSS)gcc $(PI_FLAGS) -O2 -std=gnu99 -ffunction-sections -fdata-sections -I$(ZLIB) -c $(ZLIB)/$*.c -o $@
build/pi4/os5.o: OPTIONS += -I$(ZLIB)
build/pi4/os5.o: $(ZLIB)/.ready
build/pi4/Switch,ff8: $(PI_UNITS) build/pi4/switch.o build/pi4/os5.o build/pi4/os5https.o $(ZOBJECTS)
build/pi4/!RunImage,ff8: $(PI_UNITS) build/pi4/wimp.o build/pi4/os5.o build/pi4/os5https.o $(ZOBJECTS)
build/pi4/!RunImage,ff8 build/pi4/Switch,ff8:
	$(CROSS)gcc $(PI_FLAGS) -static -Wl,--gc-sections -o $@.elf $^ -lm
	$(dir $(CROSS))elf2aif $@.elf $@
# Standalone, bounded trials. These objects never enter the normal app.
build/mwc/%.o: src/%.c Makefile
	@mkdir -p $(@D)
	@$(CROSS)gcc $(OPTIONS) $(PI_FLAGS) -DRPCEMU_NEON_SWITCH -DRPCEMU_MWC_TRIAL -Wall -c $< -o $@
.PHONY: mwc-trial
mwc-trial: build/pi4/CoreBench,ff8
	python3 -B package_trial.py
build/pi4/CoreBench,ff8: $(filter-out build/pi4/cmos.o build/pi4/platform.o,$(PI_UNITS)) build/mwc/cmos.o build/mwc/platform.o build/pi4/corebench.o
	$(CROSS)gcc $(PI_FLAGS) -static -Wl,--gc-sections -o $@.elf $^ -lm
	$(dir $(CROSS))elf2aif $@.elf $@
build/pi4/Probe,ff8: $(PI_UNITS) build/pi4/probe.o
	$(CROSS)gcc $(PI_FLAGS) -static -Wl,--gc-sections -o $@.elf $^ -lm
	$(dir $(CROSS))elf2aif $@.elf $@
.PHONY: core check zip
core: build/CoreTest,ff8 build/CoreManager,ffa
build/CoreTest,ff8: core/test.c core/queue.h core/provider.h
	@mkdir -p build
	$(CROSS)gcc -std=gnu99 -Wall -O2 -static $< -o $@.elf
	$(dir $(CROSS))elf2aif $@.elf $@
build/CoreManager,ffa: core/manager.s
	@mkdir -p build
	$(CROSS)as -o build/manager.o $<
	$(CROSS)objcopy -O binary -j .text build/manager.o $@
build/LabCheck,ff8: tests/corecheck.c
	@mkdir -p build
	$(CROSS)gcc -std=gnu99 -Wall -O2 -static $< -o $@.elf
	$(dir $(CROSS))elf2aif $@.elf $@
build/stress: core/stress.c core/queue.h
	@mkdir -p build
	gcc -std=c11 -O2 -Wall -Wextra -pedantic -pthread $< -o $@
build/threadprobe: core/mwc_probe.c core/queue.h core/provider.h
	@mkdir -p build
	gcc -std=gnu11 -O2 -Wall -Wextra -pthread $< -o $@
build/vram402: tests/vram402.c src/vram402.h
	@mkdir -p build
	gcc -std=c99 -O2 -Wall -Wextra -Werror -Isrc $< -o $@
build/geometry: tests/geometry.c src/present.h src/performance.h
	@mkdir -p build
	gcc -std=c99 -O2 -Wall -Wextra -Werror -Isrc $< -o $@
build/worker: tests/worker.c core/worker.c core/worker.h core/queue.h core/provider.h
	@mkdir -p build
	gcc -std=c11 -O2 -Wall -Wextra -Werror -pedantic -pthread $< -o $@
build/input: tests/input.c src/input.h src/keyboard.h
	@mkdir -p build
	gcc -std=c99 -O2 -Wall -Wextra -Werror -Isrc $< -o $@
build/cdcheck: tests/cdcheck.c $(filter-out build/host/probe.o,$(HOST))
	gcc -std=gnu99 -O2 -Wall -DRPCEMU_NO_DEBUGGER -Isrc -Wl,--gc-sections -o $@ $^ -lm
build/idewrite: tests/idewrite.c $(filter-out build/host/probe.o,$(HOST))
	gcc -std=gnu99 -O2 -Wall -DRPCEMU_NO_DEBUGGER -Isrc -Wl,--gc-sections -o $@ $^ -lm
build/reglist: tests/reglist.c $(filter-out build/host/probe.o,$(HOST))
	gcc -std=gnu99 -O2 -Wall -DRPCEMU_NO_DEBUGGER -Isrc -Wl,--gc-sections -o $@ $^ -lm
build/hostcheck: tests/hostcheck.c $(filter-out build/host/probe.o,$(HOST))
	gcc -std=gnu99 -O2 -Wall -DRPCEMU_NO_DEBUGGER -Isrc -Wl,--gc-sections -o $@ $^ -lm
build/HostCheck,ff8: tests/hostcheck.c $(PI_UNITS)
	$(CROSS)gcc -std=gnu99 -O2 -DRPCEMU_NO_DEBUGGER -Isrc $(PI_FLAGS) -static -Wl,--gc-sections -o $@.elf $^ -lm
	$(dir $(CROSS))elf2aif $@.elf $@
build/netcheck: tests/netcheck.c $(filter-out build/host/probe.o,$(HOST))
	gcc -std=gnu99 -O2 -Wall -DRPCEMU_NO_DEBUGGER -Isrc -Wl,--gc-sections -o $@ $^ -lm
build/NetCheck,ff8: tests/netcheck.c $(PI_UNITS)
	$(CROSS)gcc -std=gnu99 -O2 -DRPCEMU_NO_DEBUGGER -Isrc $(PI_FLAGS) -static -Wl,--gc-sections -o $@.elf $^ -lm
	$(dir $(CROSS))elf2aif $@.elf $@
build/accesscheck: tests/netcheck.c tests/accesscheck.c src/access.c $(filter-out build/host/probe.o build/host/access.o,$(HOST))
	gcc -std=gnu99 -DACCESS_LOOP_TEST -O2 -Wall -DRPCEMU_NO_DEBUGGER -Isrc -Wl,--gc-sections -o $@ $(filter-out tests/accesscheck.c,$^) -lm
build/AccessTest,ff8: tests/netcheck.c tests/accesscheck.c src/access.c $(filter-out build/pi4/access.o,$(PI_UNITS))
	$(CROSS)gcc -std=gnu99 -DACCESS_LOOP_TEST -O2 -DRPCEMU_NO_DEBUGGER -Isrc $(PI_FLAGS) -static -Wl,--gc-sections -o $@.elf $(filter-out tests/accesscheck.c,$^) -lm
	$(dir $(CROSS))elf2aif $@.elf $@
build/shareprobe: src/probe.c src/access.c $(filter-out build/host/probe.o build/host/access.o,$(HOST))
	gcc -std=gnu99 -DACCESS_LOOP_TEST -DACCESS_PAIR_TEST -O2 -Wall -DRPCEMU_NO_DEBUGGER -Isrc -Wl,--gc-sections -o $@ $^ -lm
build/profiles: tests/profiles.c src/profile.h src/profile.c src/share.h src/share.c
	@mkdir -p build
	gcc -std=gnu99 -Wall -Wextra -Werror -Wno-unused-parameter -Isrc tests/profiles.c src/profile.c src/share.c -o $@
build/coreselect: tests/coreselect.c src/mwc_job.h core/provider.h
	@mkdir -p build
	gcc -std=gnu99 -Wall -Wno-pointer-to-int-cast -O2 $< -o $@
build/exchange: tests/exchange.c src/exchange.h src/lanes.h
	@mkdir -p build
	gcc -std=gnu11 -Wall -Wextra -O2 -pthread $< -o $@
build/clockcheck: tests/clockcheck.c src/clock_follow.h
	@mkdir -p build
	gcc -std=gnu11 -O2 -Isrc $< -o $@
.PHONY: check-os5
HOST_ZLIB ?= -lz
check-os5: build/os5check build/os5https
	python3 -B tests/os5check.py $<
	./build/os5https
build/os5https: tests/os5https.c tests/os5https_host.h src/os5https.c src/os5.h
	@mkdir -p build
	gcc -std=gnu11 -O2 -Wall -Wextra -Werror -Isrc -Itests $(filter %.c,$^) -o $@
build/os5check: tests/os5.c src/os5.c src/profile.c src/os5.h src/profile.h
	@mkdir -p build
	gcc -std=gnu11 -O2 -Wall -Wextra -Werror -Isrc $(filter %.c,$^) -Wl,--wrap=rename $(HOST_ZLIB) -o $@
build/inspector: tests/inspector.c src/inspector.h
	@mkdir -p build
	gcc -std=c99 -O2 -Wall -Wextra -Werror -Isrc $< -o $@
check: build/cdcheck build/inspector build/clockcheck build/exchange build/coreselect build/vram402 build/idewrite build/reglist build/accesscheck build/netcheck build/profiles build/hostcheck build/stress build/threadprobe build/geometry build/worker build/input host
	python3 -B tests/iso.py build/cdcheck
	./build/inspector
	./build/clockcheck
	timeout 40 ./build/exchange
	@for scenario in absent old level none refused fault legacy notify nofaultword noforward retry; do ./build/coreselect $$scenario || exit 1; done
	@echo PASS optional MWC discovery, fallback and exclusive guest ownership
	./build/input
	python3 -c "import tempfile,subprocess,pathlib; d=tempfile.TemporaryDirectory(); subprocess.run([pathlib.Path('build/profiles').resolve()],cwd=d.name,check=True); d.cleanup()"
	timeout 40 ./build/worker 1000
	timeout 40 ./build/worker 1000 stale
	./build/vram402
	./build/geometry
	timeout 40 ./build/threadprobe
	timeout 40 ./build/stress
	python3 -B tests/relay.py
	python3 tests/check.py
	python3 tests/hostcheck.py
	python3 -B tests/benchcheck.py
	python3 -B tests/bothcheck.py
zip: pi4 core
	python3 package.py
build/host/%.o: src/%.c
	@mkdir -p $(@D)
	@gcc $(OPTIONS) -Wall -c $< -o $@
build/arm/%.o: src/%.c
	@mkdir -p $(@D)
	@$(CROSS)gcc $(OPTIONS) -Wall -c $< -o $@
build/probe: $(HOST)
	gcc -Wl,--gc-sections -o $@ $^ -lm
build/Probe,ff8: $(ARM) build/arm/probe.o
	$(CROSS)gcc -static -Wl,--gc-sections -o $@.elf $^ -lm
	$(dir $(CROSS))elf2aif $@.elf $@
build/!RunImage,ff8: $(ARM) build/arm/wimp.o
	$(CROSS)gcc -static -Wl,--gc-sections -o $@.elf $^ -lm
	$(dir $(CROSS))elf2aif $@.elf $@
-include $(wildcard build/mwc/*.d build/arm/*.d build/pi4/*.d build/host/*.d)
