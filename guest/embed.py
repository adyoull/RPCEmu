"""Embed the RISC OS modules as opaque guest bytes.

Each guest byte is held in its own 16-bit element, so every 32-bit word of
the arrays has a zero top byte. Such a word can never be an ARM instruction
that writes or reads a PSR, so a host that rewrites privileged instructions
in a program's image (RISC OS on Linux's NativeSupport patches MRS/MSR to
UDF when it runs natively) leaves the guest code alone. Copy a module out
with module_bytes()."""
from pathlib import Path
with Path("build/modules.h").open("w") as f:
    print("#include <stddef.h>\n#include <stdint.h>",file=f)
    print("#define MODULE_SIZE(m) (sizeof (m)/sizeof *(m))",file=f)
    print("static inline void module_bytes(uint8_t *dst,const uint16_t *src,size_t n){while(n--)*dst++=(uint8_t)*src++;}",file=f)
    for name in ("hostfs","hostfsfiler","hostfsprivate","etherrpcem"):
        blob=Path("build",name+".ffa").read_bytes()
        print("static const uint16_t mod_"+name+"[] = {",file=f)
        for i in range(0,len(blob),16):
            print(",".join(map(str,blob[i:i+16]))+",",file=f)
        print("};",file=f)
