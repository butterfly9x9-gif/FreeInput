"""Offline design/search orchestrator; all filtering and shaping run in production C++."""
import argparse,csv,json,math,random,subprocess,hashlib
from pathlib import Path
NAMES='observation_window reference_speed event_window reverse_time minimum_angle base_tau mix_low mix_high rise_tau strength_limit correction_limit max_gap peak_tau brake_history confirm peak_min peak_limit stop_peak_multiplier stop_tail_low stop_tail_high stop_brake_low stop_brake_high stop_direction_cos'.split()
DEFAULT=[.02,math.pi/3,.190,.003,math.pi/180000,.025,.65,.90,.05,.25,.30,.1,.04,.008,.003,math.pi/3,.10,2,.15,.45,.15,.50,.3]
# Deliberately bounded experiments, not certified UI ranges or new defaults.
RANGES=[(.012,.025),(math.pi/6,100*math.pi/180),(.18,.20),(.002,.004),(DEFAULT[4]*.5,DEFAULT[4]*2),(.015,.035),(.60,.70),(.85,.95),(.025,.1),(.20,.35),(.30,.30),(.1,.1),(.025,.07),(.004,.016),(.002,.004),(DEFAULT[15]*.5,DEFAULT[15]*2),(.08,.15),(1.8,2.2),(.135,.165),(.405,.495),(.135,.165),(.45,.55),(.27,.33)]
LOG={0,2,3,4,5,8,12,13,14,15};VARY=[i for i,r in enumerate(RANGES) if r[0]!=r[1]]
def decode(u):
 v=DEFAULT[:]
 for i,t in zip(VARY,u):
  lo,hi=RANGES[i];v[i]=math.exp(math.log(lo)+t*math.log(hi/lo)) if i in LOG else lo+t*(hi-lo)
 return v

def summarize(rows):
 groups={}
 for r in rows:groups.setdefault((r['candidate'],r['mode']),[]).append(r)
 result=[]
 for (name,mode),rs in groups.items():
  active=[r for r in rs if float(r['intent_energy'])>0];noise=[r for r in rs if float(r['noise_energy'])>0]
  objectives=[max(float(r['active_loss_rad_s']) for r in active),max(float(r['angle_error']) for r in active),sum(float(r['error_energy']) for r in noise)/sum(float(r['noise_energy']) for r in noise),max(float(r['filter_rate_error']) for r in rs)]
  result.append(dict(candidate=name,mode=int(mode),objectives=objectives,active_min20=min(float(r['min20']) for r in active),tail=max(float(r['tail']) for r in rs),stop_time=sum(float(r['stop_time']) for r in rs)))
 return result

def pareto(rows):
 # Identical objective vectors are equivalent points, not separate front members.
 unique={}
 for r in sorted(rows,key=lambda r:r['candidate']!='default'):
  unique.setdefault(tuple(r['objectives']),r)
 rows=list(unique.values())
 return [r for r in rows if not any(all(a<=b for a,b in zip(s['objectives'],r['objectives'])) and any(a<b for a,b in zip(s['objectives'],r['objectives'])) for s in rows if s is not r)]

def main():
 a=argparse.ArgumentParser();a.add_argument('--exe',required=True);a.add_argument('--output',required=True);a.add_argument('--seed',type=int,default=20261119);a.add_argument('--samples',type=int,default=32);a.add_argument('--prepare-only',action='store_true');args=a.parse_args()
 out=Path(args.output);out.mkdir(parents=True,exist_ok=True);rng=random.Random(args.seed);configs={'default':DEFAULT};design=[]
 for i in VARY:
  for edge in [0,1]:
   v=DEFAULT[:];v[i]=RANGES[i][edge];key=f'local_{NAMES[i]}_{edge}';configs[key]=v;design.append(dict(id=key,type='local',parameter=NAMES[i]))
 # Randomized Morris paths: elementary effects at several interacting backgrounds.
 for path in range(3):
  u=[rng.choice([0.,.25,.5]) for i in VARY];order=list(range(len(VARY)));rng.shuffle(order)
  previous=f'morris_{path}_0';configs[previous]=decode(u)
  for step,k in enumerate(order,1):
   u[k]+=.5;key=f'morris_{path}_{step}';configs[key]=decode(u);design.append(dict(id=key,previous=previous,type='morris',parameter=NAMES[VARY[k]],normalized_step=.5));previous=key
 # Stratified joint search. No arbitrary weighted score; keep nondominated points.
 cols=[]
 for i in VARY:
  col=[(k+rng.random())/args.samples for k in range(args.samples)];rng.shuffle(col);cols.append(col)
 for k in range(args.samples):configs[f'lhs_{k}']=decode([c[k] for c in cols])
 with (out/'candidates.csv').open('w',newline='') as f:
  w=csv.writer(f);w.writerow(['candidate']+NAMES);w.writerows([name]+v for name,v in configs.items())
 bounds=[]
 for i,name in enumerate(NAMES):
  source='original WDP/Peak design comparison interval' if i in [0,1,2,3,5,9,12,14,16] else 'local factor-two around frozen v3 default; exploratory sensitivity only, not evidence of optimum'
  if i>=17:source='fixed Stop constant +/-10 percent local structural sensitivity; no evidence of a wider safe range'
  if i in [10,11]:source='fixed existing safety/lifecycle contract; not optimized'
  bounds.append(dict(parameter=name,current=DEFAULT[i],range=RANGES[i],scale='log' if i in LOG else 'linear',basis=source))
 meta=dict(seed=args.seed,design=design,bounds=bounds,methods=['local endpoint sensitivity','3 randomized Morris paths','Latin hypercube','unweighted nondominated Pareto selection'],engine_sha256=hashlib.sha256(Path(args.exe).read_bytes()).hexdigest(),warning='Synthetic labelled intent only. DSE has no intent labels. No automatic default replacement. Six Stop shape constants are internal experiment controls, not player Profile fields; their defaults are preserved.')
 (out/'design.json').write_text(json.dumps(meta,indent=2))
 if args.prepare_only:return
 subprocess.run([args.exe,str(out/'candidates.csv'),str(out/'screen.csv'),'screen'],check=True)
 rows=list(csv.DictReader((out/'screen.csv').open()));metrics=summarize(rows);front={str(m):pareto([r for r in metrics if r['mode']==m]) for m in [2,3,4]}
 lookup={(r['candidate'],r['mode']):r for r in metrics};effects=[]
 for d in design:
  if d['type']=='morris':
   for mode in [2,3,4]:effects.append(dict(parameter=d['parameter'],mode=mode,background=d['previous'],effects=[(b-a)/.5 for a,b in zip(lookup[d['previous'],mode]['objectives'],lookup[d['id'],mode]['objectives'])]))
 (out/'screen-summary.json').write_text(json.dumps(dict(metrics=metrics,pareto=front,morris_effects=effects),indent=2))
 # Full matrix validates all mode-specific Pareto candidates, with default as anchor.
 # Validate objective extremes of each screening front, not a weighted 'winner'.
 finalists={'default'}|{min(f,key=lambda r:r['objectives'][k])['candidate'] for f in front.values() if f for k in range(3)}
 with (out/'finalists.csv').open('w',newline='') as f:
  w=csv.writer(f);w.writerow(['candidate']+NAMES);w.writerows([n]+configs[n] for n in sorted(finalists))
 print('screen complete; full-matrix candidates:',len(finalists),flush=True)
 subprocess.run([args.exe,str(out/'finalists.csv'),str(out/'full.csv'),'full'],check=True)
 full=summarize(list(csv.DictReader((out/'full.csv').open())))
 (out/'full-summary.json').write_text(json.dumps(dict(metrics=full,pareto={str(m):pareto([r for r in full if r['mode']==m]) for m in [2,3,4]},status='Candidate evidence only; neighborhood stability and held-out validation required before recommendation'),indent=2))
if __name__=='__main__':main()
