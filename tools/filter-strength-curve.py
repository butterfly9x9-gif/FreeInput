"""Reproducible bounded v4 strength curve; production engine only."""
import csv,json,math,subprocess,sys,importlib
from pathlib import Path
m=importlib.import_module('filter-parameter-search')
root=Path(__file__).resolve().parents[1];out=root/'build/filter-strength-v03';out.mkdir(exist_ok=True)
scales=[1000,180/math.pi,1000,1000,180/math.pi,1000,1,1,1000,1,1,1000,1000,1000,1000,180/math.pi,1]
visible=[0,1,2,3,4,5,6,7,8,9,12,13,14,15,16]
baseline={m.NAMES[i]:round(m.DEFAULT[i]*scales[i],9) for i in visible}
def study(exe):
 """Bounded anchored alternatives; never writes the shipped strength table."""
 import hashlib,gzip
 dest=root/'build/filter-strength-study';dest.mkdir(parents=True,exist_ok=True)
 shipped=root/'frontend/service/filter-strength-v1.json'
 original=shipped.read_bytes(); table=json.loads(original)['tables']['combined']
 # Endpoints are inside prior production-search ranges; all paths meet at 15.
 groups={
  'original':{},
  'window':{0:(.012,.025),5:(.015,.035)},
  'mix':{6:(.70,.60),7:(.95,.85)},
  'stop':{12:(.025,.070),13:(.004,.016),14:(.004,.002),15:(2*m.DEFAULT[15],.5*m.DEFAULT[15])},
 }
 groups['joint']={**groups['window'],**groups['mix'],**groups['stop']}
 levels=[0,7,14,15,16,30,50,75,100]
 with (dest/'candidates.csv').open('w',newline='') as f:
  w=csv.writer(f);w.writerow(['candidate']+m.NAMES)
  for family,changes in groups.items():
   for n in levels:
    v=m.DEFAULT[:]
    for i in visible:v[i]=table[n][m.NAMES[i]]/scales[i]
    t=(15-n)/15 if n<15 else (n-15)/85
    for i,ends in changes.items():
     end=ends[0 if n<15 else 1]
     v[i]=m.DEFAULT[i]*(end/m.DEFAULT[i])**t if i in m.LOG else m.DEFAULT[i]+t*(end-m.DEFAULT[i])
     v[i]=round(v[i]*scales[i],9)/scales[i]
    if n==15:
     assert all(abs(v[i]-table[15][m.NAMES[i]]/scales[i])<1e-12 for i in visible)
    w.writerow([f'{family}_{n}']+v)
 subprocess.run([exe,str(dest/'candidates.csv'),str(dest/'full.csv'),'full'],check=True)
 rows=list(csv.DictReader((dest/'full.csv').open()))
 summary=m.summarize(rows)
 for r in summary:
  active=[x for x in rows if x['candidate']==r['candidate'] and int(x['mode'])==r['mode'] and float(x['intent_energy'])>0]
  r['response_min']={k:min(float(x[k]) for x in active) for k in ['retain1','retain5','retain10','retain20']}
 lookup={(r['candidate'],r['mode']):r for r in summary}
 comparisons=[]
 for r in summary:
  family,n=r['candidate'].rsplit('_',1)
  if family=='original':continue
  b=lookup['original_'+n,r['mode']]
  comparisons.append(dict(candidate=r['candidate'],mode=r['mode'],delta=[x-y for x,y in zip(r['objectives'],b['objectives'])],
   dominates=all(x<=y+1e-12 for x,y in zip(r['objectives'],b['objectives'])) and any(x<y-1e-12 for x,y in zip(r['objectives'],b['objectives']))))
 assert shipped.read_bytes()==original
 report=dict(rows=len(rows),levels=levels,groups=groups,metrics=summary,comparisons=comparisons,
  engine_sha256=hashlib.sha256(Path(exe).read_bytes()).hexdigest(),table_sha256=hashlib.sha256(original).hexdigest(),
  scenes=len({r['scene'] for r in rows}),rates=sorted({r['hz'] for r in rows}),
  max_tail=max(float(r['tail']) for r in rows),max_cap=max(float(r['cap']) for r in rows),max_noamp=max(float(r['noamp']) for r in rows))
 (dest/'summary.json').write_text(json.dumps(report,indent=2))
 evidence=dest/'filter-strength-study-evidence.json.gz'
 with gzip.open(evidence,'wt',encoding='utf-8') as f:
  json.dump(dict(report=report,files={n:(dest/n).read_text() for n in ['candidates.csv','full.csv']}),f)
 print(json.dumps({k:report[k] for k in ['rows','scenes','rates','max_tail']}))

if len(sys.argv)>1 and sys.argv[1]=='--study':
 study(sys.argv[2])
 sys.exit(0)

tables={k:[] for k in ['wdp','peak','combined']}
with (out/'candidates.csv').open('w',newline='') as f:
 w=csv.writer(f);w.writerow(['candidate']+m.NAMES)
 for n in range(101):
  v=m.DEFAULT[:]
  if n<=15:
   t=n/15;v[1]=math.radians(30)*2**t;v[8]=.1*(.5**t);v[9]=.001+(.25-.001)*t;v[16]=.001+(.1-.001)*t
  else:
   t=(n-15)/85;v[1]=math.radians(60)*(100/60)**t;v[8]=.05*(.5**t);v[9]=min(.35,.25+.1*t);v[16]=min(.15,.1+.05*t)
  display={m.NAMES[i]:round(v[i]*scales[i],9) for i in visible}
  if n==15:display=baseline.copy()
  # Replay exactly the quantized values shipped to the UI/compiler.
  for i in visible:v[i]=display[m.NAMES[i]]/scales[i]
  w.writerow(['level_'+str(n)]+v)
  for kind in tables:
   tables[kind].append({k:(display[k] if kind=='combined' or (kind=='peak')==(k in ['peak_tau','brake_history','confirm','peak_min','peak_limit']) else baseline[k]) for k in baseline})
(root/'frontend/service/filter-strength-v1.json').write_text(json.dumps(dict(version=1,defaultLevel=15,zero='minimum; select Raw for bypass',tables=tables),indent=2),encoding='utf-8')
if len(sys.argv)>1:
 exe=sys.argv[1];stage=sys.argv[2] if len(sys.argv)>2 else 'full'
 subprocess.run([exe,str(out/'candidates.csv'),str(out/(stage+'.csv')),stage],check=True,stdout=subprocess.DEVNULL)
 rows=list(csv.DictReader((out/(stage+'.csv')).open()));summary=m.summarize(rows)
 (out/(stage+'-summary.json')).write_text(json.dumps(summary,indent=2))

 # Aggregate ordering is not a claim of pointwise or perceptual monotonicity.
 from collections import defaultdict
 curves=defaultdict(list)
 for r in rows:
  if float(r['noise_energy'])>0:curves[(r['mode'],r['scene'],r['hz'],r['variant'])].append((int(r['candidate'][6:]),float(r['error_energy'])/float(r['noise_energy'])))
 modes={}
 for mode in (2,3,4):
  q=sorted((r for r in summary if r['mode']==mode),key=lambda r:int(r['candidate'][6:]))
  individual=[sorted(v) for k,v in curves.items() if k[0]==str(mode)]
  modes[mode]=dict(anchors=[r for r in q if r['candidate'] in ['level_0','level_15','level_50','level_100']],aggregate_energy_increases=sum(b['objectives'][2]>a['objectives'][2]+1e-12 for a,b in zip(q,q[1:])),individual_curves_with_any_increase=sum(any(b[1]>a[1]+1e-12 for a,b in zip(v,v[1:])) for v in individual),individual_noise_curves=len(individual))
 import hashlib
 analysis=dict(rows=len(rows),scenes=len({r['scene'] for r in rows}),rates=sorted({r['hz'] for r in rows}),variants=sorted({r['variant'] for r in rows}),maximum_cap_activation_count=max(float(r['cap']) for r in rows),maximum_noamp_activation_count=max(float(r['noamp']) for r in rows),max_tail=max(float(r['tail']) for r in rows),modes=modes,engine_sha256=hashlib.sha256(Path(exe).read_bytes()).hexdigest(),table_sha256=hashlib.sha256((root/'frontend/service/filter-strength-v1.json').read_bytes()).hexdigest(),note='cap/noamp are safety clamp activation counts, not violations; executable throws on actual safety violation. Synthetic intent, not device/game qualification.')
 (out/(stage+'-analysis.json')).write_text(json.dumps(analysis,indent=2),encoding='utf-8')
