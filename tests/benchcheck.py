"""Check the trace reader with an existing reference and broken copies."""
from compare import load_runs, compare
from contextlib import redirect_stdout
from io import StringIO
from pathlib import Path
from tempfile import TemporaryDirectory

ref=Path("NativeBench.txt")
lines=ref.read_text().splitlines()
assert lines[0].startswith("start ") and lines[-1].startswith("end ")
with TemporaryDirectory() as d:
    p=Path(d)/"sample.txt"
    for data in [[],lines[:-1],lines[1:],lines[:3]+lines,
                 lines[:-1]+[lines[-1].replace("errors=0","errors=2")],
                 lines[:-1]+[lines[-1].replace("hash=a7a72a9c","hash=00000000")],
                 lines[:-1]+[lines[-1].replace("pc=fc11e240","pc=fc11e244")],
                 lines[:-1]+[lines[-1].replace("slots=540000K","slots=540008K")]]:
        p.write_text("\n".join(data))
        with redirect_stdout(StringIO()):
            try:compare(ref,[p])
            except (ValueError,KeyError):pass
            else:raise AssertionError("accepted damaged or mismatched trial")
assert len(list(load_runs(ref)))==1
with redirect_stdout(StringIO()):
    for f in ("Original","Scheduler","Pi4","Pi4Bands","PackBench","PackBands"):
        p=Path("bench")/(f+".txt")
        assert len(list(load_runs(p)))==3
        compare(ref,[p])
print("PASS eighteen comparison traces and eight rejection cases")

from cpucompare import cpu_runs
sample=Path("tests/CPUQuick.txt").read_text()
runs=list(cpu_runs(sample.splitlines()))
assert len(runs)==2 and {r[0][-1] for r in runs}=={'cpu','cpujit'}
for invalid in ('\n'.join(sample.splitlines()[:-1]),sample.replace('result=400000','result=42'),
                sample.replace('test=cpujit','test=cpu'),sample.replace('errors=0','errors=1'),
                sample.replace('frames=0','frames=1'),sample.replace('slots=2000K','slots=3000K')):
    try:list(cpu_runs(invalid.splitlines()))
    except ValueError:pass
    else:raise AssertionError('accepted invalid CPU run')
print('PASS CPUData reference runs and six rejection cases')
