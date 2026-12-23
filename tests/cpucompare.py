"""Validate CPUData. Full and short runs must be compared separately."""
import argparse
from pathlib import Path
import re
from statistics import median

def cpu_runs(lines):
    test=None
    last=None
    for i,line in enumerate(lines,1):
        if not line.strip():continue
        phase=line.split()[0]
        f=dict(re.findall(r"([a-z0-9_]+)=([^ ]+)",line.strip()))
        if phase=="start":
            if test or f.get("test") not in ("cpu","cpujit") or f["slots"]!="0K":
                raise ValueError("invalid start at line %d"%i)
            test=f["test"]
            build=f["build"]
            last=0
        elif not test or phase not in ("run","end"):
            raise ValueError("missing start at line %d"%i)
        if not re.fullmatch(r"\d+K",f["slots"]):raise ValueError("bad slot count")
        slots=int(f["slots"][:-1])*1000
        if slots<last or build!=f["build"] or any(int(f[k]) for k in ("errors","frames","reads","plots")):
            raise ValueError("unexpected work at line %d"%i)
        last=slots
        if phase!="end":continue
        if slots not in (2000000,540000000) or int(f["result"])*5!=slots or int(f["pc"],16):
            raise ValueError("incorrect guest state")
        native=int(f["native"])
        if not 0<=native<=slots or bool(native)!=(test=="cpujit"):
            raise ValueError("translator count does not match test")
        wall,core,wait=[int(f[k]) for k in ("elapsed_cs","core_cs","wait_cs")]
        if wall<=0 or min(wait,core)<0 or wait+core>wall:
            raise ValueError("incorrect timing")
        yield (build,slots,test),wall,core,wait
        test=None
    if test:raise ValueError("incomplete CPU test")

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("logs",nargs="+",type=Path)
    groups={}
    for path in p.parse_args().logs:
        for key,wall,core,wait in cpu_runs(path.read_text("latin1").splitlines()):
            groups.setdefault(key,[]).append((wall,core,wait))
    if not groups:raise ValueError("no results")
    print("build slots mode runs median_wall_s median_core_s median_wait_s")
    for key,runs in groups.items():
        print(*key,len(runs),*(median(col)/100 for col in zip(*runs)))
if __name__=="__main__":main()
