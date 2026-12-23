"""Alternate two portable probes with a private ROM. No live HostFS or LAN."""
from pathlib import Path
import argparse
import re
import statistics
import subprocess
import tempfile

def trial(program, rom, mode):
    with tempfile.TemporaryDirectory() as directory:
        result = subprocess.run([program, rom, '620' if mode=='input' else '540',
                                 '-', '2', '32', mode, '8' if mode=='input' else '2'],
                                cwd=directory, capture_output=True, check=True, timeout=300)
    rows = [line for line in result.stdout.splitlines() if line.startswith(b'slots=')]
    count = 26 if mode=='input' else 23
    if len(rows)!=count:
        raise ValueError('Incomplete probe run')
    states = [re.sub(rb' updates=\d+', b'', line) for line in rows]
    updates = int(re.search(rb' updates=(\d+)', rows[-1])[1])
    ticks, rate = re.search(rb'CPU clock ticks (\d+) at (\d+)/s',result.stdout).groups()
    return states, updates, int(ticks)/int(rate)

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    for field in ('reference','candidate','rom'):
        parser.add_argument(field,type=lambda name: Path(name).resolve(strict=True))
    args=parser.parse_args()
    paths=(args.reference,args.candidate)
    for mode,order in [('-',[1,0,0,1,1,0]),('input',[0,1])]:
        reference=None
        times=[[],[]]
        for i in order:
            states, updates, elapsed=trial(paths[i],args.rom,mode)
            if reference is None:
                reference=states
            if states!=reference:
                first=next(n for n,(a,b) in enumerate(zip(states,reference)) if a!=b)
                raise ValueError((mode,first,states[first],reference[first]))
            times[i].append(elapsed)
            print(mode,paths[i],elapsed,'CPU seconds',updates,'updates',flush=True)
        print('PASS',len(reference),'checkpoints per run',reference[-1].decode())
        if mode=='-':
            old,new=map(statistics.median,times)
            print('Median CPU seconds',old,new,'throughput ratio',old/new)

if __name__=='__main__':
    main()
