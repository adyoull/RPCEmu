#!/bin/sh
# Isolated experimental link. Run from the source root.
set -eu
: "${MWC_LIB:?Set MWC_LIB to an isolated directory with libunixlib.a 5.0.3.14}"
: "${MWC_CC:=arm-riscos-gnueabihf-gcc}"
expected=4f15b1719e44da7a1d32927345abf85c8a280e16c73d05dd73546a5f747ce2e1
printf '%s  %s\n' "$expected" "$MWC_LIB/libunixlib.a" | sha256sum -c -
mkdir -p build
"$MWC_CC" -static -std=gnu11 -march=armv7-a -mfpu=vfpv3-d16 -mfloat-abi=hard \
  -Wall -Wextra -O2 -DSHARED_ARMV7 -L"$MWC_LIB" -Wl,-Map=build/mwc.map \
  core/mwc_probe.c -o build/MWCProbe,e1f
grep -qF "$MWC_LIB/libunixlib.a" build/mwc.map
grep -q '__ul_mwc_aux_self' build/mwc.map
grep -q 'pthread_attr_setmwc_np' build/mwc.map
"$MWC_CC" -static -std=gnu11 -march=armv7-a -mfpu=vfpv3-d16 -mfloat-abi=hard \
  -Wall -Wextra -O2 -DSHARED_ARMV7 -L"$MWC_LIB" -Wl,-Map=build/mwcwimp.map \
  core/mwc_wimp.c core/worker.c -o build/MWCWimp,e1f
grep -qF "$MWC_LIB/libunixlib.a" build/mwcwimp.map
grep -q '__ul_mwc_aux_self' build/mwcwimp.map
grep -q 'pthread_attr_setmwc_np' build/mwcwimp.map
