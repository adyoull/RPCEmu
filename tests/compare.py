"""Read complete BenchData sessions and reject incorrect/incomplete comparisons.

python3 tests/compare.py --reference NativeBench.txt trialA.txt trialB.txt
Avoid comparing logs from different hosts; the user supplies the host grouping.
"""
import argparse
from pathlib import Path
from statistics import median
import re
import sys

def load_runs(path):
    current=[]
    for number,line in enumerate(Path(path).read_text('latin1').splitlines(),1):
        if not line.strip():continue
        where=f'{path}:{number}'
        field=dict(re.findall(r'([a-z][a-z0-9_]*)=([^ ]+)',line))
        what=line.split()[0]
        if what=='start':
            if current:raise ValueError(f'{where} unfinished earlier trial')
        elif not current or what not in ('run','end'):
            raise ValueError(f'{where} unexpected record {what!r}')
        if not re.fullmatch('[0-9]+K',field.get('slots','')):raise ValueError(f'{where} missing slots')
        field['slots']=int(field['slots'][:-1])*1000
        wh=re.search(r' (\d+x\d+)(?: |$)',line)
        if not wh:raise ValueError(f'{where} missing dimensions')
        field['mode']=wh.group(1)
        for k in ('elapsed_cs','polls','maxgap_cs','frames','updates','plots','errors','reads'):
            field[k]=int(field[k])
            if field[k]<0 or (current and field[k]<current[-1][k]):
                raise ValueError(f'{where} {k} regressed')
        if field['errors'] or current and field['slots']<current[-1]['slots']:
            raise ValueError(f'{where} plot error or slot regression')
        if what=='start' and field['slots']!=0:raise ValueError(f'{where} nonzero starting position')
        current.append(field)
        if what=='end':
            if not field['elapsed_cs'] or not field['polls'] or not field['plots'] or not re.fullmatch('[a-f0-9]{8}',field.get('hash','')):
                raise ValueError(f'{where} missing completion evidence')
            yield current
            current=[]
    if current:raise ValueError(f'{path} incomplete trial')

def compare(reference,trials):
    expected=list(load_runs(reference))
    if len(expected)!=1:raise ValueError('Reference file must contain exactly one session')
    ref=expected[0][-1]
    headings=('name','run','seconds','Mslots/s','polls','max_ms','p95_ms','p99_ms','work_max_ms','draw_max_ms','outside_max_ms','plots','hash')
    print(','.join(headings))
    for path in trials:
        rates=[]
        for num,run in enumerate(load_runs(path),1):
            f=run[-1]
            for key in ('slots','pc','mode','hash','frames','updates','reads'):
                if f.get(key)!=ref[key]:
                    raise ValueError(f'{path} session {num} {key} {f.get(key)} != {ref[key]}')
            rate=f['slots']/10000/f['elapsed_cs']
            rates.append(rate)
            def ms(name):return str(10*int(f[name])) if name in f else ''
            print(','.join(map(str,[Path(path).stem,num,format(f['elapsed_cs']/100,'.2f'),format(rate,'.5f'),f['polls'],
                ms('maxgap_cs'),ms('p95_cs'),ms('p99_cs'),ms('work_cs'),ms('draw_cs'),ms('outside_cs'),f['plots'],f['hash']])))
        if not rates:raise ValueError(f'{path} has no sessions')
        if len(rates)>1:
            print(f'{path}: n={len(rates)} median={median(rates):.5f} range={min(rates):.5f}..{max(rates):.5f} Mslots/s',file=sys.stderr)

if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('--reference',default='NativeBench.txt')
    parser.add_argument('trials',nargs='+')
    args=parser.parse_args()
    try:compare(args.reference,args.trials)
    except (KeyError,ValueError,OSError) as error:sys.exit(str(error))
