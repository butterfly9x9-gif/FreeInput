import json,pathlib,math,csv,subprocess,sys
root=pathlib.Path.cwd(); base=json.loads((root/'frontend/service/filter-strength-v1.json').read_text());tables={'original':base['tables']}
changes={'window':{'observation_window':(12,25),'base_tau':(15,35)},'joint':{'observation_window':(12,25),'base_tau':(15,35),'mix_low':(.70,.60),'mix_high':(.95,.85),'peak_tau':(25,70),'brake_history':(4,16),'confirm':(4,2),'peak_min':(120,30)}}
peak={'peak_tau','brake_history','confirm','peak_min','peak_limit'}
for family,fields in changes.items():
 tables[family]={}
 for kind,rows in base['tables'].items():
  result=[]
  for n,row in enumerate(rows):
   v=dict(row); t=(15-n)/15 if n<15 else (n-15)/85
   for key,ends in fields.items():
    if kind=='wdp' and key in peak or kind=='peak' and key not in peak:continue
    d=rows[15][key];end=ends[0 if n<15 else 1];v[key]=round(d+(end-d)*t if key.startswith('mix_') else d*(end/d)**t,9)
   result.append(v)
  tables[family][kind]=result
(root/'frontend/service/filter-strength-families-v1.json').write_text(json.dumps({'version':1,'families':tables},indent=2),encoding='utf-8')
assert all(t[k][15]==base['tables'][k][15] for t in tables.values() for k in t)
print('3 families x 3 modes x 101 levels; all default anchors exact')
