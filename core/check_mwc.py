"""Check completed RPCEmu worker measurements and summarise matched trials."""
import sys,re,statistics
from pathlib import Path
def parse(line):
    return dict(re.findall(r'(\w+)=([^\s]+)',line))
def verify(row):
    if int(row['aux']):
        assert int(row.get('requested','1'))==1
        core=int(row['core'])
        times=list(map(int,row['ticks'].split(',')))
        assert 1<=core<=3 and times[core-1]>0
    else:
        assert row['core']=='0' and row['ticks']=='0,0,0'
    assert int(row['cs']) and int(row['native'])
def summary(rows,keys):
    for row in rows: verify(row)
    for k in keys:
        assert len(set(r[k] for r in rows))==1,k
    timings=[[int(r['cs']) for r in rows if int(r['aux'])==a] for a in (0,1)]
    if not all(timings) or len(timings[0])!=len(timings[1]) or any(
        r.get('requested',r['aux'])!=r['aux'] for r in rows):
        print('Unpaired results, no speed comparison. Core 0 and worker counts:',*map(len,timings))
        return
    x,y=map(statistics.median,timings)
    print('serial, worker (centiseconds)',timings)
    print(f'medians {x/100:.3f}s and {y/100:.3f}s, throughput {x/y:.3f}x, elapsed change {(y/x-1)*100:+.2f}%')
if __name__=='__main__':
    s=Path(sys.argv[1]).read_text().splitlines()
    if 'END PASS' in s:
        end=max(i for i,x in enumerate(s) if x=='END PASS')
        start=max(i for i,x in enumerate(s[:end]) if x.startswith('Start test'))
        tests=[parse(x) for x in s[start:end] if x.startswith('PASS pass=')]
        modes=range(1 if 'single=1' in s[start] else 2)
        assert len(tests)==6*len(modes)
        for video in (0,1):
            rows=[r for r in tests if int(r['video'])==video]
            assert {(int(r['pass']),int(r.get('requested',r['aux']))) for r in rows}=={(p,a) for p in range(3) for a in modes}
            assert all(int(r['result'])==24000000 and int(r['neon'])==video*36864000 for r in rows)
            print('Native + NEON' if video else 'Native CPU only')
            summary(rows,['hash','result','native','neon'])
    boots=[parse(x) for x in s if x.startswith('Boot aux=')]
    if boots:
        assert sum(x=='BOOT PASS' for x in s)==len(boots)
        print('ROM boot')
        summary(boots,['hash','native','pc','slots','frames','updates','w','h','neon'])
    assert boots or 'END PASS' in s
