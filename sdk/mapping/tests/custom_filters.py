"""Exercise installed filters via the same public SDK used by Orbit."""
import ctypes as c
import json
import tempfile
import sys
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
        assert lib("check",file=source.read_text(encoding="utf8"))["filter"]["apiVersion"]==1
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
