"""Small WebView transport substitute, using the packaged native editor."""
import json
from pathlib import Path
import sys

sys.path.insert(0,str(Path(__file__).resolve().parents[2]/'sdk/mapping/tests'))
import workspace


def shared_key_history():
    """M08: two gestures on X, with only the hold duration edited live."""
    doc = workspace.document()
    doc["names"] = ["M长", "M松", "其他"]
    p = workspace.profile()
    p["name"] = "原配置"
    p.pop("layout")
    doc["profiles"] = [p]
    r = workspace.start(doc, workspace.bind("aim","in","X",trigger="长按",hold=700),
                        workspace.bind("aim","out","键盘 / J"),
                        workspace.bind("use","in","X",trigger="松开",releaseMs=300),
                        workspace.bind("use","out",workspace.K))
    for ms in (700, 1100):
        slots = [dict(trigger="长按",hold=ms), dict(trigger="松开",releaseMs=300)]
        r = workspace.edit(r, view="editor", edits=[
            dict(path=["profiles","0","params",f"{i}|in|X"],
                 value=dict(editOperation=dict(id="shared",kind="gestures"),**slot))
            for i,slot in enumerate(slots)])
        r = workspace.confirm(r, update=ms==1100, view="editor")
    return r


def axis_history():
    doc=workspace.document()
    doc["names"]=["移动","侧移","向上"]
    for p in doc["profiles"]:
        p["name"]=p["profileId"]
        p.pop("layout")
        p["controller"]["ports"]+=["LS X","LS Y","L3","RS X","RS Y","R3"]
    r=workspace.start(doc,workspace.bind("use","in","LS X",axisBand=[35,90]),
                      workspace.bind("use","out",workspace.Q),
                      workspace.bind("drink","in","LS Y−",axisBand=[-95,-50]),
                      workspace.bind("drink","out",workspace.E))
    return workspace.edit(workspace.confirm(r),dict(op="select",profile="other"),
                          workspace.bind("aim","in","LS"),workspace.bind("aim","out","Xbox / LS"),
                          view="editor")


def layered_history():
    d=workspace.document()
    for p in d["profiles"]:
        p["name"]=p["profileId"]
        p.pop("layout")
    p,target=d["profiles"]
    def hold(ms):
        return dict(trigger="长按",hold=ms,editOperation=dict(id="button",kind="gestures"))
    p["bindings"]["0"]=workspace.row(["X"],[workspace.Q])
    p["params"]={"0|in|X":hold(500),"0|out|"+workspace.Q:dict(repeat=True,hz=6)}
    settings={"in|X":hold(250),"out|"+workspace.Q:dict(repeat=True,hz=12)}
    layer=dict(id="original",name="开镜",mode="hold",port="LT",rows={"aim":workspace.row(["X"],[workspace.Q],params=settings)})
    p["behaviorLayers"]=[layer]
    target["behaviorLayers"]=[dict(layer,id="new-ads",rows={})]
    remembered=workspace.confirm(workspace.start(d,view="editor"))
    return workspace.edit(remembered,dict(op="select",profile="other"),view="editor")


state = Path(sys.argv[1])
preview=False
if not state.exists():
    if state.stem.startswith("surface-"):
        import mixed_memory
        sample=json.loads((Path(workspace.__file__).parent/"fixtures/mixed-orbit.json").read_bytes())
        confirmed=workspace.confirm(mixed_memory.learned(sample))
        doc=mixed_memory.fresh(confirmed)
        r=workspace.start(doc,view="editor")
    elif state.stem=="defaults":
        doc=workspace.document()
        ports=["DSE / RS","键盘 / 方向组:W,D,S,A","鼠标 / 左键","键盘 / Q","DSE / R3",
               "键盘 / E","键盘 / K","键盘 / L","键盘 / Z","DSE / LS","DSE / RS","DSE / RS"]
        doc["names"]=["测试"+str(i) for i in range(len(ports))]
        doc["actionIds"]=["action-"+str(i) for i in range(len(ports))]
        p=doc["profiles"][0]
        p.pop("controller")
        p.pop("layout")
        p["bindings"]={str(i):workspace.row(right=[port]) for i,port in enumerate(ports)}
        r=workspace.start(doc,view="editor")
    elif state.stem=="pad":
        doc=workspace.document()
        p=doc["profiles"][0]
        p.pop("layout")
        p["name"]="手柄方案"
        p["controller"]["ports"]+=["LS X","LS Y","RS X","RS Y","L3","R3","RB","RT","LB"]
        p["behaviorLayers"]=[dict(id="shop",name="商店",mode="hold",port="X",rows={"aim":{"member":True}})]
        r=workspace.start(doc,view="editor")
    elif state.stem=="axes":
        r=axis_history()
    elif state.stem=="layer":
        r=layered_history()
    else:
        r = shared_key_history() if state.stem.startswith("m08") else workspace.shared_preset_fixture()
    reply = dict(revision=r["revision"],document=r["editor"])
else:
    req = json.load(sys.stdin)
    preview=req.get('preview',False)
    cmd = {k:req[k] for k in ('edits','commands','undo','preview','physical') if k in req}
    try:
        r = workspace.call(dict(**cmd,state=json.loads(state.read_bytes()),expected=req['revision'],
                                id=req['transaction'],view='editor'))
    except ValueError as error:
        print(json.dumps(dict(id=req['id'],type=req['type'],error=str(error))))
        sys.exit(0)
    reply = dict(id=req['id'],type=req['type'],revision=r["revision"],document=r["editor"],
                 pending=r["pending"],issues={},quickRules=r["quickRules"],padRoutes=r["padRoutes"],affected=r["affected"])
if 'state' in r and not preview:
    state.write_text(json.dumps(r["state"]),encoding='utf8')
print(json.dumps(reply))
