"""Exercise installed filters via the same public SDK used by Orbit."""
import ctypes as c
import json
import tempfile
import sys
from math import isclose
from pathlib import Path

dll = c.CDLL(str(Path(sys.argv[1]).resolve()))
P, S, N = c.c_void_p, c.c_char_p, c.c_uint32
def fn(name, result, *args):
    func = getattr(dll, 'fi_'+name+'_v1')
    func.restype, func.argtypes = result, args
    return func

request=fn('filters',P,S,N,S,S,N)
report=fn('review_json',S,P)
close=fn('review_close',None,P)
preview=fn('preview_open',P,S,N,S,N)
step=fn('preview_step',P,P,S,N,S,N)
finish=fn('preview_close',None,P)
example=Path(__file__).resolve().parents[1]/"examples/low-speed.fifilter"
def call(api,data,*args,handle=None):
    b=json.dumps(data,ensure_ascii=False).encode()
    error=c.create_string_buffer(2048)
    h=api(*([handle] if handle else []),b,len(b),*args,error,len(error))
    if not h: raise ValueError(error.value.decode())
    if api==preview: return h
    try: return json.loads(report(h))
    finally: close(h)

def lib(action,**args):
    return call(request,dict(action=action,**args),root.encode())
def package(code, name="test"):
    m=dict(id=name,name=name,apiVersion=1,version="1",dimensions=[1,2,3])
    return "--[["+json.dumps(m)+"]]\nfunction process(input,state,params)\n"+code+"\nend"
def chain(*keys):
    return dict(on=True,customFilters=[dict(key=k+"@1",enabled=True) for k in keys])
def open_preview(space=None,flat=None,mode="简单"):
    motion=dict(mode=mode,stages=dict(space=space or {},flat=flat or {}))
    if mode=="姿态": motion["gestures"]={"0":{"threshold":40}}
    observe=dict(port="陀螺仪",settings=dict(motion=motion),profile=dict(controller=dict(kind="DSE",ports=["陀螺仪"])))
    return call(preview,dict(observe=observe))
def tick(h,i,x=8,segment=1,measurement=None):
    f=dict(atNs=i*1000000,preview=True,measurementNs=measurement or i*1000000,imuSegment=segment,gyroDps=[x,2,3],accel=[0,9.81,0])
    return next(iter(call(step,f,handle=h)['processors'].values()))

def reject(fn):
    try: fn()
    except ValueError: return
    raise AssertionError("unsafe or invalid filter accepted")

with tempfile.TemporaryDirectory() as root:
    sample=example.read_text(encoding="utf8")
    for source in example.parent.glob("*.fifilter"):
        assert lib("check",file=source.read_text(encoding="utf8"))["filter"]["apiVersion"] in (1,2,3)
    key=lib("check",file=sample)["filter"]["key"]
    assert lib("list")["filters"]==[]
    for code in ["while true do end","local t={};for i=1,100 do t[i]={} end;return {}",
                 "return {x=0/0}","return {x=math.huge}", "return {x=1e12}",
                 "return {x=1}","if os or io or load or debug or require or pcall or package or string or coroutine then return {} end",
                 "local a='A';for i=1,25 do a=a..a end;return input"]:
        reject(lambda:lib("check",file=package(code)))
    reject(lambda:lib("check",file=sample.replace('"apiVersion": 1','"apiVersion": 9')))
    reject(lambda:lib("check",file=package("return input","../outside")))
    reject(lambda:lib("check",file=package("return input").split("function")[0]+"while true do end"))
    reject(lambda:lib("check",file=sample.replace('"tau"','"__proto__"')))
    lib("install",file=sample)
    reject(lambda:lib("install",file=sample))
    lib("install",file=sample.replace("1.0.0","1.0.1"))
    assert len(lib("load")["filters"])==2 and lib("export",key=key)["file"]==sample
    lib("remove",key="freeinput.smooth@1.0.1")
    assert len(lib("load")["filters"])==1
    for name,body in {
        "gain":"input.x=input.x*2;return input",
        "sum":"input.x=input.x+1;return input",
        "memory":"state.n=(state.n or 0)+1;input.x=state.n;return input",
        "bad":"if input.x==42 then return {x=0/0} end;return input",
        "hang":"if input.x==42 then while true do end end;return input",
        "depth":"if input.dimension==1 then input.x=12 end;return input",
        "strict":"if os or io or load or debug or require or pcall or package or string or coroutine then return {} end;return input"
    }.items():
        lib("install",file=package(body,name))
    a=open_preview(chain("gain","sum"),chain("gain"))
    b=open_preview(chain("sum","gain"))
    assert tick(a,1)["spaceDps"]==[8,2,3]
    tick(b,1)
    assert tick(a,2)["planeDps"]==[4,17] and tick(b,2)["spaceDps"]==[18,2,3]
    finish(a);finish(b)
    for mode in ["姿态","穿透"]:
        h=open_preview(chain("gain"),chain("depth"),mode)
        tick(h,1);r=tick(h,2);finish(h)
        if mode=="姿态": assert r["postureDps"]==[16,2,12],r
        else: assert r["spaceDps"]==[8,2,3]
    a=open_preview(chain("memory"));b=open_preview(chain("memory"))
    tick(a,1);tick(b,1)
    assert [tick(a,i)["spaceDps"][0] for i in [2,3,4]]==[1,2,3]
    assert tick(a,5,measurement=4000000)["samples"]==4
    assert tick(b,6)["spaceDps"][0]==1
    assert tick(a,6)["spaceDps"][0]==4
    tick(a,7,segment=2)
    assert tick(a,8,segment=2)["spaceDps"][0]==1
    tick(a,300,segment=2)
    assert tick(a,301,segment=2)["spaceDps"][0]==1
    finish(a);finish(b)
    for fault in ("bad","hang"):
        h=open_preview(chain(fault,"gain"))
        tick(h,1)
        assert tick(h,2,42)["spaceDps"]==[84,2,3]
        assert fault in lib("issues")["issues"][0]
        assert tick(h,3,42)["spaceDps"]==[84,2,3]
        assert not lib("issues")["issues"]
        finish(h)
    h=open_preview(chain("gain"))
    tick(h,1)
    lib("remove",key="gain@1")
    assert tick(h,2)["spaceDps"][0]==16  # running snapshot still owns version
    finish(h)
    h=open_preview(chain("gain"));tick(h,1)
    assert tick(h,2)["spaceDps"][0]==8 and lib("issues")["issues"]
    finish(h)
    print("filter SDK: validation, isolation, chaining, stages, resets, failure bypass, lifecycle OK")
    # The compiled execution graph, including two pose slots and a mouse, must
    # see the same catalog as a single-instrument preview.
    sys.argv[1:]=[dll._name,"unused-replay"]
    import execution as ex
    mixed=ex.profile(ex.aim,ex.left,ex.right)
    frames=[ex.gyro(0)]+[ex.gyro(i*10,y=40,z=550 if i<=5 else -550) for i in range(1,13)]
    baseline=ex.run(mixed,frames)
    lib("install",file=package("input.x=0;input.y=0;return input","mute"))
    stage=mixed["profiles"][0]["params"]["0|in|陀螺仪"]["motion"]["stages"]["flat"]
    stage.update(chain("mute"))
    filtered=ex.run(mixed,frames)
    assert ex.events(baseline,"mouse/move") and not ex.events(filtered,"mouse/move")
    for k in ("keyboard/20","keyboard/8"):
        assert ex.events(baseline,k)==ex.events(filtered,k) and ex.events(filtered,k)
    stage["customFilters"][0]["enabled"]=False
    assert ex.run(mixed,frames)==baseline
    sys.argv[1:]=[dll._name]
    import workspace as w
    m={"mode":"简单","stages":{"space":chain("memory"),"flat":{"on":True,
        "customFilters":[dict(key=key,enabled=True,params=dict(tau=13,speed=31,curve=0))]}}}
    r=w.start(w.document(),w.bind("aim","in",w.GYRO,motion=m),w.bind("aim","out",w.MOVE,**ex.mouse(counts=12000)))
    assert not r["document"]["history"].get("0",{}).get("settings")
    r=w.confirm(r)
    tag="0|in|陀螺仪"
    assert r["document"]["history"]["0"]["settings"][tag]["motion"]==m
    d=w.document()
    d["history"]=r["document"]["history"]
    r=w.start(d,w.bind("aim","out",w.MOVE,**ex.mouse(counts=12000)))
    assert w.active(r)["params"][tag]["motion"]==m
    print("mixed mapping, bypass, activation-only memory and auto-restore OK")

    examples={}
    for name in ('opposite-aim','stick-precision'):
        text=(example.parent/(name+'.fifilter')).read_text('utf-8')
        examples[name]=lib('check',file=text)['filter']['key']
        lib('install',file=text)
    source=(example.parent/'opposite-aim.fifilter').read_text('utf-8')
    manifest,code=source[4:].split(']]',1)
    def variant(**changes):
        m=json.loads(manifest)
        if 'nodes' in changes:m['parameters'][-1]['default'].update(changes.pop('nodes'))
        if 'visual' in changes:m['visualization'].update(changes.pop('visual'))
        m.update(changes)
        return '--[['+json.dumps(m)+']]'+code
    for bad in [dict(apiVersion=2),dict(visual=dict(parameter='max_gain')),dict(visual=dict(start='mode')),
                dict(visual=dict(scale=95)),dict(visual=dict(type='html')),dict(visual=dict(maximum='threshold')),
                dict(nodes=dict(nodes=[dict(x=.8,y=.2),dict(x=.2,y=.8)])),
                dict(nodes=dict(inverse=True,nodes=[dict(x=.2,y=.8),dict(x=.8,y=.4)])),
                dict(nodes=dict(nodes=[dict(x=n/14,y=.5) for n in range(1,14)]))]:
        reject(lambda:lib('check',file=variant(**bad)))
    def applied(name,**params):return dict(on=True,customFilters=[dict(key=examples[name],enabled=True,params=params)])
    doc=ex.workspace(('view','陀螺仪',ex.motion('简单',0),'鼠标 / 移动',ex.mouse(counts=36000)),('walk','LS',dict(stickShape=applied('stick-precision')),'Xbox / LS',{}))
    p=doc['profiles'][0]
    p['controller'].update(ports=['LS','LS X','LS Y','陀螺仪','LT'],gyro=True)
    p['params']['0|in|陀螺仪']['motion']['stages']['flat']=applied('opposite-aim')
    frames=[ex.gyro(i*10,y=100,axes=[v,0,0,0,32767 if i==2 else -32768,-32768]) for i,v in enumerate([0,0,-24000,24000,0])]
    r=ex.run(doc,frames,preview=False)
    actual=[a['value'][0] for a in ex.events(r,'mouse/move')]
    assert actual==[100,124,100,100],actual  # 73.24% physical travel, independent of LT precision on LS
    assert ex.events(r,'pad/xbox/LS')[0]['value']==[-12000/32768,0]
    assert not lib('issues')['issues']
    # Neither a wrong target nor an old gyro-only manifest can run on a stick.
    for entry in [chain('memory'),applied('opposite-aim')]:
        p['params']['1|in|LS']['stickShape']=entry
        assert ex.events(ex.run(doc,frames,preview=False),'pad/xbox/LS')[0]['value']==[-24000/32768,0]
        assert lib('issues')['issues']
    p['params']['1|in|LS']['stickShape']=dict(applied('stick-precision'),on=False)
    assert ex.events(ex.run(doc,frames,preview=False),'pad/xbox/LS')[0]['value']==[-24000/32768,0]
    pair=dict(id='preview-pair',shape='pair',members=['HidAxis7','HidAxis8'])
    observe=dict(port='preview-pair',settings={'stickShape':applied('stick-precision')},profile=dict(controller=dict(kind='DSE',ports=pair['members']),layout=dict(boards={'DSE':dict(bundles=[pair])})))
    def process(probe,frames):
        h=call(preview,dict(observe=probe))
        try:return [next(iter(call(step,dict(f,preview=True),handle=h)['processors'].values())) for f in frames]
        finally:finish(h)
    f=dict(atNs=1,axes=[0,0,0,0,32767,0,16384,0],keys=[],touch=[],hats=[0])
    assert abs(process(observe,[f])[0]['level'][0]-.25)<.0001
    # Changing the trigger on the same physical stick takes effect before deadzone and sectors.
    observe['settings']['stickShape']['dead']=[30,30]
    assert process(observe,[f])[0]['position']==[0,0]
    for code in ['input.controls.sticks.left.x=1','input.controls.buttons.A=true','input.controls.touch.count=2',
                 'input.controls.triggers.right=1','input.controls.touch.contacts[1]={}']:
        reject(lambda:lib('check',file=package(code+';return input')))
    ctx="""local c=input.controls
    local old=state.previous
    state.previous=c
    if old and old.sticks.left.x==-1 and c.sticks.right.y==1 and c.triggers.right==1 and
      c.buttons.A and c.buttons[2] and not c.buttons.B and c.buttons.up and c.touch.pressed and
      c.touch.count==3 and #c.touch.contacts==3 and c.touch.contacts[3].id==7 then input.x=73 end
    return input"""
    lib('install',file=package(ctx,'context'))
    gyro=dict(port='陀螺仪',settings=dict(motion=dict(mode='简单',stages=dict(space=chain('context')))),
              profile=dict(controller=dict(kind='DSE',ports=['B','A','触摸板','陀螺仪'])))
    seq=[dict(atNs=i*10000000,gyroDps=[8,2,3],axes=[-32768 if i==2 else 0,0,0,32767,0,32767],
              keys=[0,1,1],hats=[1],touch=[[.1,.1,1],[.3,.7,3],[.4,.5,7]]) for i in range(1,4)]
    assert [v['spaceDps'][0] for v in process(gyro,seq)]==[8,8,73]
    # Multiple IMU measurements from one report advance a stateful stick script only once.
    source=package("state.n=(state.n or 0)+1;return {x=state.n/10,y=0}",'counter')
    source=source.replace('"dimensions": [1, 2, 3]','"dimensions": [2], "targets": ["stick"]')
    lib("install",file=source)
    observe['settings']['stickShape']=chain('counter')
    seq=[dict(f,atNs=i*1000000,gyroDps=[8,2,3],reportNs=t*1000000) for i,t in enumerate([1,1,2],1)]
    assert [round(v['position'][0],2) for v in process(observe,seq)]==[.1,.1,.2]
    assert abs(process(observe,[f])[0]['position'][0]-.1)<1e-8
    print("read-only report snapshots, mixed gyro/stick, pair, target guards, report clock OK")

    def script(name,stages,code,target='gyro',dims=(2,)):
        manifest=dict(apiVersion=2,id=name,version='1',name=name,targets=[target],dimensions=dims,stages=stages)
        return '--[['+json.dumps(manifest)+']]\nfunction process(input,state,params)\n'+code+'\nreturn input\nend'
    def install(name,stages,code,**options):
        lib('install',file=script(name,stages,code,**options))
        return chain(name)
    for stages,body,target in [
        ([], '', 'gyro'), (['fake'], '', 'gyro'), (['filter','filter'], '', 'gyro'),
        (['acceleration'], '', 'stick'), (['filter'], '', 'stick'),
        (['output'], 'input.skip=true', 'gyro'),
        (['reduction'], 'input.skip={z=true}', 'gyro'),
        (['deadzone'], 'input.skip={x=1}', 'gyro'),
        (['acceleration'], 'input.skip="x"', 'gyro'),
        (['deadzone','filter'], 'if input.stage=="filter" then input.y=0/0 end', 'gyro')]:
        reject(lambda:lib('check',file=script('invalid',stages,body,target)))
    def motion_samples(frames,flat=None,space=None,mode='简单',**extra):
        probe=dict(gyro,settings=dict(motion=dict(mode=mode,stages=dict(space=space or {},flat=flat or {}),**extra)))
        return process(probe,frames)
    def turn(i,x=100,y=20,lx=-32768,ly=0):
        return dict(atNs=i*1000000,gyroDps=[y,x,3],axes=[lx,ly,0,0,-32768,-32768])
    def vec(actual,expected):
        assert len(actual)==len(expected) and all(isclose(a,b,abs_tol=1e-7) for a,b in zip(actual,expected)),(actual,expected)
    twice=dict(accel=True,startGain22=2,gain=2)
    def opposite(frames,acceleration=twice,**params):
        stage=dict(applied('opposite-aim',**params),**acceleration)
        return [v['planeDps'] for v in motion_samples([turn(1),*frames],stage)[1:]]
    moves=[turn(2),turn(3,lx=-16384),turn(4,lx=-3276),turn(5,lx=32767),turn(6,lx=0,ly=32767),
           turn(7,lx=-23171,ly=23171),turn(8,x=-100,lx=32767),turn(9,x=0),turn(10,lx=-512,ly=-32768)]
    expected=[150,100*(1+.5*.4/.9),200,200,200,150,-150,0,200]
    linear=dict(nodes=[],smooth=False)
    for actual,x in zip(opposite(moves,response=linear),expected):vec(actual,[x,40])
    # Use the actual analog codes, including the final 1% where a flat
    # endpoint tangent would incorrectly reduce the incremental gain.
    travel=[round(i*32768/100) for i in range(101)]
    seq=[turn(i+2,lx=-u) for i,u in enumerate(travel)]
    previewed=motion_samples([turn(1),*seq],applied('opposite-aim'))[1:]
    for sample,u in zip(previewed,travel):
        t=max(0,(u/32768-.1)/.9)
        factor=1+.5*t*t
        vec(sample['planeDps'],[100*factor,20])
        monitor=sample['monitors']['2'][examples['opposite-aim']]
        vec([monitor['x'],monitor['y']],[u/32768*100,factor])
        assert monitor['active']==(factor>1)
    for sample in motion_samples([turn(1),turn(2,lx=32767),turn(3,lx=0)],applied('opposite-aim'))[1:]:
        signal=sample['monitors']['2'][examples['opposite-aim']]
        assert not signal['active'] and signal['y']==1
    edited=dict(nodes=[dict(x=.5,y=.75)],smooth=False)
    vec(opposite([turn(2,lx=-16384)],threshold=0,response=edited,max_gain=2)[0],[175,40])
    inverse=dict(nodes=[dict(x=.0625,y=.25),dict(x=.25,y=.5),dict(x=.5625,y=.75)],smooth=True,inverse=True)
    actual=opposite([turn(2,lx=-16384)],threshold=0,response=inverse)[0]
    assert isclose(actual[0],100*(1+.5*.5**.5),abs_tol=2e-6) and actual[1]==40
    # With zero lift at this node the built-in gain must still run.
    flat=dict(nodes=[dict(x=.5,y=0)],smooth=True)
    vec(opposite([turn(2,lx=-16384)],threshold=0,response=flat)[0],[200,40])
    print('editable curves: validation, 101 analog samples, inverse, flat interval and monitor OK')
    vec(opposite([turn(2)],suppress_accel=0)[0],[300,40])
    vec(opposite([turn(2)],max_gain=1)[0],[200,40])
    vec(opposite([turn(2)],acceleration={})[0],[150,20])
    vec(opposite([turn(2,lx=-16384)],threshold=50)[0],[200,40])
    vec(opposite([turn(2,lx=-23171,ly=23171)],mode=1,response=linear)[0],[100*(1+.5*(23171/32768-.1)/.9),40])
    # A joint acceleration curve must still calculate Y using the full, original speed.
    vec(opposite([turn(2,x=30,y=40)],dict(accel=True,accelMin=0,accelMax=100,gain=2))[0],[45,60])
    split=dict(twice,accelAxis='X',otherAccelCurves={'Y':dict(startGain22=3,gain=3)})
    vec(opposite([turn(2)],split)[0],[150,60])
    vec(motion_samples([turn(1),turn(2)],dict(applied('opposite-aim'),**twice),
                       dict(on=True,**twice))[-1]['planeDps'],[300,80])
    vec(motion_samples([turn(1),turn(2)],dict(applied('opposite-aim'),**twice),
                       horizontalSign18='反向')[-1]['planeDps'],[-200,40])
    # Verify the real mixed route, not only the observer. Y retains its own gain.
    p['params']['0|in|陀螺仪']['motion']['stages']['flat']=dict(applied('opposite-aim'),**twice)
    mixed_frames=[ex.gyro(i*10,y=100,x=20,axes=[v,0,0,0,-32768,-32768]) for i,v in enumerate([0,-32768,32767])]
    assert [a['value'][:2] for a in ex.events(ex.run(doc,mixed_frames,preview=False),'mouse/move')]==[[150,40],[200,40]]
    stage=applied('opposite-aim',threshold=0,response=edited,max_gain=2)
    p['params']['0|in|陀螺仪']['motion']['stages']['flat']=stage
    mid=[ex.gyro(i*10,y=100,x=20,axes=[-16384,0,0,0,-32768,-32768]) for i in range(3)]
    assert [a['value'][:2] for a in ex.events(ex.run(doc,mid,preview=False),'mouse/move')]==[[175,20],[175,20]]
    # A remembered edit must not alter the library default for a new instance.
    m=dict(mode='简单',stages=dict(flat=stage))
    r=w.confirm(w.start(w.document(),w.bind('aim','in',w.GYRO,motion=m),w.bind('aim','out',w.MOVE,**ex.mouse(counts=12000))))
    d=w.document()
    d['history']=r['document']['history']
    recalled=w.start(d,w.bind('aim','out',w.MOVE,**ex.mouse(counts=12000)))
    assert w.active(recalled)['params'][tag]['motion']==m
    vec(opposite([turn(2,lx=-16384)],threshold=0)[0],[112.5,40])
    print('opposite aim: progressive gain, angle, split and joint acceleration, real output route OK')

    all_stages=['output','filter','acceleration','reduction','deadzone']
    ordered=install('ordered',all_stages,'''
        local order={deadzone=1,reduction=2,acceleration=3,filter=4,output=5}
        state.n=(state.n or 0)*10+order[input.stage]
        if input.stage=="output" then input.x=state.n; state.n=0 end''',dims=[1,2,3])
    for sample in motion_samples([turn(1),turn(2),turn(3)],ordered,ordered)[1:]:
        assert sample['planeDps'][0]==sample['spaceDps'][0]==12345
    off=dict(ordered,on=False)
    vec(motion_samples([turn(1),turn(2)],off,off)[1]['planeDps'],[100,20])
    vec(motion_samples([turn(1),turn(2)],ordered,ordered,mode='穿透')[1]['spaceDps'],[20,100,3])
    h=open_preview(flat=ordered,mode='姿态')
    tick(h,1);vec(tick(h,2)['postureDps'],[8,12345,12345]);finish(h)
    install('skipX',['acceleration'],'input.skip={x=true}',dims=[2,3])
    install('skipZ',['acceleration'],'input.skip={x=false,z=true}',dims=[3])
    triple=dict(chain('skipX','skipZ'),**twice)
    vec(motion_samples([turn(1),turn(2)],space=triple)[1]['spaceDps'],[20,200,3])
    gates=install('gates',['deadzone','reduction'],'''
        if input.stage=="deadzone" then input.skip={x=true} else input.skip={y=true} end''')
    shaped=dict(gates,shape='逐轴',dead=10,y=10,end=20,endY=40)
    vec(motion_samples([turn(1),turn(2,x=5,y=20)],shaped)[1]['planeDps'],[1.25,20])
    # A failed callback may not leave behind a partial value or skip flag.
    install('fault',['acceleration'],'if input.x==100 then input.skip={x=true};input.x=0/0 end')
    fault=dict(chain('fault','sum'),**twice)
    vec(motion_samples([turn(1),turn(2)],fault)[1]['planeDps'],[201,40])
    assert any('fault' in issue for issue in lib('issues')['issues'])
    # Keep the filter warm while its output is bypassed. On resume the
    # filtered result must match the uninterrupted reference sample for sample.
    gated=install('bypass',['filter'],'input.skip=input.controls.sticks.left.x<0')
    stream=[turn(i,x=12 if (i//8)%2 else -12,y=0,lx=-32768 if i<160 else 0) for i in range(1,221)]
    base=motion_samples(stream,dict(on=True,filter=True))
    actual=motion_samples(stream,dict(gated,filter=True))
    assert any(a['planeDps']!=b['planeDps'] for a,b in zip(base[1:159],actual[1:159]))
    for frame,a in zip(stream[:159],actual[:159]):vec(a['planeDps'],[frame['gyroDps'][1],0])
    assert [a['planeDps'] for a in base[159:]]==[a['planeDps'] for a in actual[159:]]
    print('stage order, shared state, bypass merging, failure isolation, filter history OK')

    stick_gates=install('stick_gates',['output','reduction','deadzone'],'''
        if input.stage=="deadzone" then input.skip=input.controls.triggers.left>.5
        elseif input.stage=="reduction" then input.skip={x=true}
        else input.y=input.y/2 end''',target='stick')
    observe['settings']['stickShape']=dict(stick_gates,form='逐轴',dead=[20,20],end=[80,80])
    frames=[dict(f,atNs=i*1000000,axes=[0,0,0,0,lt,0,-16384,-16384]) for i,lt in enumerate([32767,-32768],1)]
    a,b=process(observe,frames)
    vec(a['position'],[-.5,-.5]);vec(a['level'],[-.5,-.15625])
    vec(b['position'],[-.375,-.375]);vec(b['level'],[-.375,-.09375])
    # The desktop preview uses calibrated synthetic axes, in up/left/right/down order.
    pair.update(shape='stick',members=['HidAxis8','HidAxis7','HidAxis7','HidAxis8'])
    full=process(observe,frames)
    assert [v['level'] for v in full]==[a['level'],b['level']]
    pair['members']=['HidAxis8','HidAxis7',None,None]
    quarter=process(observe,[dict(f,axes=[0,0,0,0,32767,0,16384,16384])])[0]
    half=16384/32767
    vec(quarter['position'],[-half,-half])
    vec(quarter['level'],[-half,-half*half/.8/2])
    assert not lib('issues')['issues']
    print('stick stages: physical trigger, position independent of reduction and output OK')

    # Public documentation example also runs on a composite pair.
    guide=example.parents[3]/'docs'/'CUSTOM_FILTERS.zh-CN.md'
    if guide.is_file():
        demo=guide.read_text('utf-8').split('### API 3 曲线与实时监看')[1].split('```lua\n')[1].split('```')[0]
        lib('install',file=demo)
        pair.update(shape='pair',members=['HidAxis7','HidAxis8'])
        observe['settings']['stickShape']=dict(on=True,customFilters=[dict(key='demo.travel@1.0.0',enabled=True)])
        result=process(observe,[dict(f,axes=[0]*6+[-16384,0])])[0]
        vec(result['level'],[-.25,0])
        assert result['monitors']['2']['demo.travel@1.0.0']==dict(x=.5,y=.25,z=0,active=True)
        print('documented travel curve and composite stick readings OK')

    # An installed script owns its parameter namespace. Run two separate sessions,
    # then retune the second one, without manufacturing editor history.
    from workspace_api import editor
    edit=editor(dll)
    trace=fn('orbit_trace',P,S,N,S,N)
    # Layer identity is the name, even if the new profile uses a new layer id.
    # Binding the output must recall the correct input without a manual choice.
    def check_layer_recall(doc,input_binding,output,name):
        p=doc['profiles'][0]
        p['bindings']={'0':{'in':['陀螺仪'],'out':['鼠标 / 移动']}}
        p['params']={'0|in|陀螺仪':input_binding(1)['settings'],'0|out|鼠标 / 移动':output['settings']}
        def layer(id,rows):
            return dict(id=id,name='开镜',conditions=[dict(system='cursor',state='visible',event='hold')],rows=rows)
        p['behaviorLayers']=[layer('ads',{'aim':{**p['bindings']['0'],'params':{
            'in|陀螺仪':input_binding(2)['settings'],'out|鼠标 / 移动':output['settings']}}})]
        doc['profiles'].append(dict(profileId='fresh',bindings={},params={},behaviorLayers=[layer('new',{})]))
        r=edit(dict(id='setup',expected=0,document=doc,commands=[]))
        r=edit(dict(state=r['state'],id='start',expected=r['revision'],session='test',started='p'))
        assert r['document']['history']['0']['layerSources']['in|陀螺仪']==[[''],['开镜']]
        r=edit(dict(state=r['state'],id='select',expected=r['revision'],commands=[dict(op='select',profile='fresh')]))
        for scope in ['','new']:
            op=dict(op='bind',layer=scope,action='aim',side='out',port='鼠标 / 移动')
            r=edit(dict(state=r['state'],id='bind'+scope,expected=r['revision'],commands=[op]))
        profile=r['document']['profiles'][1]
        a=profile['params']['0|in|陀螺仪']
        b=profile['behaviorLayers'][0]['rows']['aim']['params']['in|陀螺仪']
        assert [v['motion']['stages']['flat']['customFilters'][0]['params'][name] for v in (a,b)]==[1,2]

    for name in ['amount','focus','camera','expanded','panelOpen','viewport','selected','editAxis']:
        meta=dict(id='test'+name,name='Scale',version='1',dimensions=[2],apiVersion=1,
                  parameters=[dict(key=name,label='Scale',min=1,max=3,default=1)])
        source='--[['+json.dumps(meta)+']]\nfunction process(input,state,params) input.x=input.x*params.'+name+';return input end'
        key=lib('check',file=source)['filter']['key']
        lib('install',file=source)
        def input_binding(n):
            stage=dict(on=True,customFilters=[dict(key=key,enabled=True,params={name:n})])
            return dict(op='bind',action='aim',side='in',port='陀螺仪',
                        settings=dict(motion=dict(mode='简单',stages=dict(flat=stage))))
        output=dict(op='bind',action='aim',side='out',port='鼠标 / 移动',
                    settings=dict(analogOutput=dict(route='xy',paths=dict(xy=dict(mode='angle',counts=36000)))))
        doc=dict(names=['瞄准'],actionIds=['aim'],profile=0,history={},profiles=[
            dict(profileId='p',bindings={},params={},controller=dict(kind='DSE',gyro=True,ports=['陀螺仪']))])
        r=edit(dict(id='begin',expected=0,document=doc,commands=[input_binding(1),output]))
        for n in [1,2,3]:
            if n>1:
                r=edit(dict(state=r['state'],id='edit'+str(n),expected=r['revision'],commands=[input_binding(n)]))
                assert r['executionChanged'], ('script parameter treated as editor state',name)
            frames=[dict(atNs=t,gyroDps=[0,100,0]) for t in [0,10_000_000]]
            result=call(trace,dict(document=r['document'],frames=frames,preview=False))
            assert [e['value'] for f in result['frames'] for e in f['events']]==[[100*n,0]],name
            ack={'applied' if n==3 else 'started':'p'}
            r=edit(dict(state=r['state'],id='ack'+str(n),expected=r['revision'],session='a' if n==1 else 'b',**ack))
            h=r['document']['history']['0']
            values=[h['settings']['0|in|陀螺仪']]+h.get('variants',{}).get('in|陀螺仪',[])
            assert [v['motion']['stages']['flat']['customFilters'][0]['params'][name] for v in values]==(
                [1] if n==1 else [n,1]),(name,n,values)
        check_layer_recall(doc,input_binding,output,name)
    print('script parameters, actual output, receipts, retune and layer recall OK')

