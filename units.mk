SLIRP = $(patsubst src/%.c,%,$(wildcard src/slirp/*.c))
UNITS = $(SLIRP) guest_subnet net access arm arm_common cp15 codegen_null cmos disc disc_adf disc_hfe disc_mfm_common fdc fpa i8042 ide iomd keyboard mem openbus serial parallel native_hooks podules podulerom hostfs share profile sound superio vidc20 cdrom-iso rpcemu
