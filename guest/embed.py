"""Embed the RISC OS modules as opaque guest bytes."""
from pathlib import Path
with Path("build/modules.h").open("w") as f:
    for name in ("hostfs","hostfsfiler","hostfsprivate","etherrpcem"):
        blob=Path("build",name+".ffa").read_bytes()
        print("static const unsigned char mod_"+name+"[] = {",file=f)
        for i in range(0,len(blob),16):
            print(",".join(map(str,blob[i:i+16]))+",",file=f)
        print("};",file=f)
