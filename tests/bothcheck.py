"""Read complete BenchBoth sessions. Give one or more BothData paths."""
from pathlib import Path
import sys
import re
from statistics import median

def parse(lines):
    stages=None
    for line in lines:
        if not line.strip():continue
        fields=dict(re.findall(r'(\w+)=(\S+)',line))
        if line.startswith("start "):
            if stages is not None or fields["test"]!="BenchBoth" or fields["mode"]!="640x480x32":
                raise ValueError("unclosed run or unexpected workload")
            if fields['slots']!='60000000' or fields['frames']!='60':
                raise ValueError("unexpected workload size")
            stages=[]
            build=fields["build"]
            continue
        if stages is None or fields.get("status")!="PASS":
            raise ValueError("failed or missing session")
        if line.startswith("phase "):
            i=len(stages)
            if i>=4 or fields["mode"]!=("Standard","Native","NEON","Both")[i]:
                raise ValueError("incorrect phase order")
            n=int(fields["native_slots"])
            if bool(n)!=bool(i&1) or n<0 or n>60000000:
                raise ValueError("incorrect translation count")
            if int(fields["neon_pixels"])!=(18432000 if i>=2 else 0) or (int(fields["neon_copies"])>0)!=(i>=2):
                raise ValueError("incorrect NEON usage")
            if any(fields[k]!=v for k,v in (("frames","60"),("result","12000000"),("errors","0"),("hash","2d51b3c5"))):
                raise ValueError("incorrect CPU or display output")
            total=int(fields["elapsed_cs"])
            costs=[int(fields[k]) for k in ("work_cs","wait_cs","paint_cs")]
            if total<=0 or min(costs)<0 or sum(costs)>total:
                raise ValueError("invalid timings")
            stages.append(total)
        elif line.startswith("end ") and len(stages)==4:
            if (int(fields['standard_cs']),int(fields['both_cs']),int(fields['throughput_percent']))!=(
                stages[0],stages[3],(100*stages[0]+stages[3]//2)//stages[3]):
                raise ValueError("incorrect summary")
            yield build,stages
            stages=None
        else:raise ValueError("incomplete session")
    if stages is not None:raise ValueError("incomplete session")

def check():
    text=Path(__file__).with_name('BothLab.txt').read_text()
    assert len(list(parse(text.splitlines())))==1
    for old,new in [('native_slots=58500000','native_slots=0'),('neon_pixels=18432000','neon_pixels=0'),
                    ('errors=0','errors=2'),('mode=Both','mode=NEON'),('status=PASS','status=FAIL'),
                    ('hash=2d51b3c5','hash=01234567'),('end status=PASS','')]:
        changed=text.replace(old,new)
        assert changed!=text
        try:list(parse(changed.splitlines()))
        except ValueError:continue
        raise AssertionError("accepted invalid result")
    print("PASS combined benchmark and seven rejection cases")

if __name__=="__main__":
    if len(sys.argv)<2:check()
    else:
        for name in sys.argv[1:]:
            runs=list(parse(Path(name).read_text("latin1").splitlines()))
            if not runs or len(set(b for b,_ in runs))!=1:raise ValueError("empty or mixed builds")
            times=[median(col)/100 for col in zip(*(s for _,s in runs))]
            print(name,runs[0][0],len(runs),"runs. Median seconds for Standard, Native, NEON, Both",*times)
            print("Combined throughput relative to Standard %.2fx"%(times[0]/times[-1]))
