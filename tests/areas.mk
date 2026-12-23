# Additional memory checks. Run make -f tests/areas.mk areas from the source root.
include Makefile
.PHONY: areas
areas: build/AreaTest,ff8 build/areas
build/AreaTest,ff8: tests/areas.c $(filter-out build/pi4/mem.o,$(PI_UNITS)) src/mem.c
	$(CROSS)gcc -std=gnu99 -ffunction-sections -fdata-sections -O2 -DNDEBUG -fno-strict-aliasing -DRPCEMU_NO_DEBUGGER -Isrc $(PI_FLAGS) -static -Wl,--gc-sections -o $@.elf $(filter-out src/mem.c,$^) -lm
	$(dir $(CROSS))elf2aif $@.elf $@
build/areas: tests/areas.c $(filter-out build/host/mem.o build/host/probe.o,$(HOST)) src/mem.c
	gcc -std=gnu99 -ffunction-sections -fdata-sections -O2 -DNDEBUG -fno-strict-aliasing -DRPCEMU_NO_DEBUGGER -Isrc -Wl,--gc-sections -o $@ $(filter-out src/mem.c,$^) -lm
