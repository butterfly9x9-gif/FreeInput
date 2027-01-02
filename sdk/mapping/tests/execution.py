"""Public ABI regression with desktop exports and deterministic report clocks."""
import copy
import ctypes as c
import json
import math
import subprocess
import tempfile
import unittest
from pathlib import Path

from orbit_review import aim, exe, left, lib, motion, mouse, profile, right, workspace

lib.fi_orbit_trace_v1.argtypes = lib.fi_orbit_inspect_v1.argtypes
lib.fi_orbit_trace_v1.restype = c.c_void_p


def run(doc, frames, preview=True, issues=False):
    data = json.dumps(dict(document=doc, frames=frames, preview=preview), ensure_ascii=False).encode()
    error = c.create_string_buffer(512)
    handle = lib.fi_orbit_trace_v1(data, len(data), error, len(error))
    if not handle:
        raise ValueError(error.value)
    try:
        report = json.loads(lib.fi_review_json_v1(handle))
        if not issues and report["inspection"]["issues"]:
            raise AssertionError(report["inspection"]["issues"])
        return report if issues else report["frames"]
    finally:
        lib.fi_review_close_v1(handle)


def frame(ms, **kwargs):
    return dict(atNs=ms * 1_000_000, **kwargs)


def gyro(ms, x=0, y=0, z=0, **kwargs):
    return frame(ms, gyroDps=[x, y, z], **kwargs)


def events(frames, key=None):
    return [e for f in frames for e in f["events"] if key is None or e["target"] == key]


def edges(frames, key=None):
    return [(e["atNs"] // 1_000_000, e["down"]) for e in events(frames, key)]


def only(frame, name="outputs"):
    v, = frame[name].values()
    return v


def one(src="A", dst="键盘 / Q", inp=None, out=None):
    doc = workspace(("a", src, inp or {}, dst, out or {}))
    if src in ["A", "B"]:
        doc["profiles"][0]["controller"]["ports"] = ["A", "B"]
    return doc


def shared_row(profile,index):
    """An explicit independent copy of the selected action, including its local operations."""
    key=str(index)
    result=copy.deepcopy(profile["bindings"][key])
    params=result["params"]={}
    for path,value in profile["params"].items():
        if path.startswith(key+"|"):
            settings=copy.deepcopy(value)
            if "instanceId" in settings:
                settings["operationTemplate"]=copy.deepcopy(profile["operationInstances"][settings["instanceId"]])
            params[path.split("|",1)[1]]=settings
    return result


class PadDefaults(unittest.TestCase):
    def make(self,*models):
        doc=one()
        p=doc["profiles"][0]
        p.update(bindings={},params={},padDefaults={m:{} for m in models})
        p["controller"]["ports"]=["A","B","BackL","R3","RS","LT","RT","陀螺仪","触摸板"]
        return doc,p

    def test_position_and_full_travel_at_the_virtual_device_boundary(self):
        doc,p=self.make("Xbox","DS4","Switch 1","Switch 2","DSE")
        data=[frame(i,keys=[int(i==1),0,0,0],axes=[0,0,1000,0,t,-32768])
              for i,t in enumerate([-32768,-26000,15000,-32768])]
        trace=run(doc,data)
        for pad,button in [("xbox","a"),("ds4","a"),("switch1","b"),("switch2","b"),("dse","a")]:
            self.assertEqual(edges(trace,f"pad/{pad}/{button}"),[(1,True),(2,False)])
            self.assertAlmostEqual(events(trace,f"pad/{pad}/RS")[0]["value"][0],1000/32767)
        self.assertAlmostEqual(events(trace,"pad/dse/LT")[0]["value"][0],6768/65535)
        self.assertEqual(edges(trace,"pad/switch1/zl"),[(2,True),(3,False)])
        self.assertEqual(events(trace),events(stream(dict(document=doc),data)))

    def test_override_claims_physical_input_only_and_unbind_restores(self):
        doc,p=self.make("Xbox")
        p["bindings"]["0"]={"in":["A"],"out":["Xbox / B"]}
        data=[frame(i,keys=keys) for i,keys in enumerate(([0,0],[1,0],[1,1],[0,1],[0,0]))]
        trace=run(doc,data)
        self.assertEqual(edges(trace,"pad/xbox/b"),[(1,True),(4,False)])
        self.assertFalse(events(trace,"pad/xbox/a"))
        p["bindings"]["0"]={"in":["BackL"],"out":["Xbox / A"]}
        trace=run(doc,data)
        self.assertEqual(edges(trace,"pad/xbox/a"),[(1,True),(3,False)])
        p["padDefaults"]["Xbox"]["disabled"]=["A"]
        self.assertFalse(events(run(doc,data),"pad/xbox/a"))

    def test_raw_sensors_ignore_unbound_editor_drafts_and_yield_to_gyro_override(self):
        doc,p=self.make("DSE")
        p["touchBoard"]={"raw":False,"zones":[]}
        data=[gyro(0,y=12,touch=[[.3,.6,1]],keys=[0,0,0,0,1]),gyro(3,y=97,touch=[[.1,.2,1]])]
        trace=run(doc,data)
        self.assertAlmostEqual(events(trace,"pad/dse/imu")[1]["gyroRadS"][1],math.radians(97))
        first,last=events(trace,"pad/dse/touch")
        self.assertTrue(first["touchClick"])
        self.assertFalse(last["touchClick"])
        self.assertEqual(last["touch"][0]["x"],.1)
        p["bindings"]["0"]={"in":["陀螺仪"],"out":["DSE / RS"]}
        p["params"]["0|in|陀螺仪"]={"motion":{"mode":"简单"}}
        report=run(doc,data,issues=True)["inspection"]
        self.assertFalse(report["issues"])
        self.assertNotIn("pad/dse/imu",report["targets"])
        self.assertTrue(any(a.get("implicit") and a["name"].endswith("RS") for a in report["actions"]))

    def test_split_axis_claims_vector_without_claiming_press(self):
        doc,p=self.make("DSE")
        p["bindings"]["0"]={"in":["RS X+"],"out":["键盘 / Q"]}
        trace=run(doc,[frame(0),frame(4,keys=[0,0,0,1],axes=[0,0,25000,0])])
        self.assertFalse(events(trace,"pad/dse/RS"))
        self.assertTrue(events(trace,"pad/dse/r3"))
        self.assertTrue(any("key" in item["target"] for item in events(trace)))

    def test_layer_switch_release_and_parallel_routes(self):
        doc,p=self.make("Xbox")
        p["behaviorLayers"]=[
            dict(id="shop",name="商店",mode="hold",port="LT",rows={},padDefaults={"DS4":{}}),
            dict(id="map",name="地图",mode="hold",port="RT",rows={"a":{"in":["A"],"out":["DSE / ○"]}})]
        # Existing down buttons release on suspension. Only a fresh press
        # belongs to the incoming layer(s), even when the control is the same.
        data=[BehaviorLayers.tick(i,a=a,b=0,lt=lt,rt=rt)
              for i,(a,lt,rt) in enumerate([(1,0,0),(1,90,0),(0,90,90),(1,90,90),
                                            (1,0,90),(1,0,0),(0,0,0),(1,0,0)])]
        data.append(frame(8,stop=True))
        trace=run(doc,data)
        self.assertEqual(edges(trace,"pad/xbox/a"),[(0,True),(1,False),(7,True),(8,False)])
        self.assertEqual(edges(trace,"pad/ds4/a"),[(3,True),(4,False)])
        self.assertEqual(edges(trace,"pad/dse/b"),[(3,True),(5,False)])
        self.assertEqual(events(trace),events(stream(dict(document=doc),data)))


class PadWorkspace(unittest.TestCase):
    """Exercise the editor protocol, stored data and actual per-frame outputs together."""
    def setUp(self):
        from workspace_api import editor
        self.send=editor(lib)
        self.profile=dict(profileId="main",name="测试",bindings={},params={},controller=dict(
            kind="DSE",key="a",signature="b",accel=True,gyro=True,
            ports=["A","B","X","Y","FnL","LT","LS","RS","陀螺仪","触摸板"]))
        self.doc=dict(profile=0,names=["瞄准","交互"],actionIds=["aim","use"],history={},profiles=[self.profile])

    def start(self,*ops,**kw):
        return self.send(dict(document=self.doc,commands=ops,view="editor",expected=0,id="start",**kw))

    def follow(self,r,**kw):
        return self.send(dict(state=r["state"],view="editor",expected=r["revision"],id=str(r["revision"]+1),**kw))

    def remembered(self,r):
        self.assertEqual(r["document"]["history"],{})
        return self.follow(r,started="main",session="game")["document"]["history"]

    @staticmethod
    def travel(keys=None):
        return [frame(i,axes=[0,0,0,0,int(v*65535/100)-32768,-32768],keys=keys or [])
                for i,v in enumerate((0,1,10,19,21,50,100,0))]

    def test_quick_and_completion_use_same_trigger_travel_but_keep_manual_band(self):
        quick=dict(op="quick",input="LT",output="DSE / R2")
        fresh=self.start(quick)
        self.profile["bindings"]["0"]={"in":[],"out":["DSE / R2"]}
        completed=self.start(quick)
        traces=[]
        for result,index in ((fresh,"2"),(completed,"0")):
            h=self.remembered(result)[index]
            self.assertEqual(h["settings"][index+"|in|LT"]["axisBand"],[0,100])
            traces.append(events(run(result["document"],self.travel()),"pad/dse/RT"))
        self.assertEqual(traces[0],traces[1])
        self.assertAlmostEqual(traces[0][0]["value"][0],.01,places=4)
        self.profile["bindings"]["0"]={"in":["LT"],"out":[]}
        self.profile["params"]["0|in|LT"]=dict(axisBand=[40,100])
        manual=self.start(quick)
        saved=self.remembered(manual)["0"]["settings"]
        self.assertEqual(saved["0|in|LT"]["axisBand"],[40,100])
        analog=events(run(manual["document"],self.travel()),"pad/dse/RT")
        self.assertEqual(analog[0]["atNs"],5_000_000)
        self.assertAlmostEqual(analog[0]["value"][0],1/6,places=4)

    def test_edit_one_default_keeps_other_device_threshold_and_layer_memory(self):
        defaults={"DSE":{},"Switch 1":{}}
        self.profile.update(padDefaults=defaults,behaviorLayers=[
            dict(id="shop",name="商店",mode="hold",port="B",rows={},padDefaults=defaults)])
        op=dict(op="promotePad",input="LT",output="DSE / L2",side="out")
        initial=self.start(dict(op,settings={}))
        self.assertFalse(initial["affected"])
        settings=dict(analogOutput=dict(type="trigger",route="x",paths=dict(x=dict(mode="continuous",limit=90))))
        for layer,name in [("",""),("shop","商店")]:
            edited=self.follow(initial,commands=[dict(op,settings=settings,layer=layer)])
            h,=self.remembered(edited).values()
            self.assertEqual(h["out"],["DSE / L2"])
            self.assertEqual(h["layerSources"]["in|LT"],[[name]])
            self.assertEqual(h["settings"]["2|out|DSE / L2"],settings)
            for shop in (0,1):
                data=self.travel([0,shop])
                result=run(edited["document"],data)
                self.assertEqual(edges(result,"pad/switch1/zl"),[(4,True),(7,False)])
                expected=.9 if bool(shop)==bool(layer) else 1
                self.assertAlmostEqual(events(result,"pad/dse/LT")[-2]["value"][0],expected)
                self.assertEqual(events(result),events(stream(dict(document=edited["document"]),data)))
            undone=self.follow(edited,undo=str(initial["revision"]+1))
            self.assertEqual(undone["document"]["names"],self.doc["names"])
            self.assertEqual(undone["padRoutes"],initial["padRoutes"])

    def test_quick_capture_gate_thresholds_duplicate_and_ambiguity(self):
        self.profile["behaviorLayers"]=[dict(id="shop",name="商店",mode="hold",port="LT",
                                            rows={},padDefaults={"DSE":{}})]
        direct=dict(op="quick",layer="shop",input="A",output="DSE / ×")
        same=self.start(direct)
        self.assertFalse(same["affected"])
        self.assertEqual(self.remembered(same),{})
        with self.assertRaisesRegex(ValueError,"held layer"):
            self.start(dict(direct,input="LT"))
        sample=dict(down=["LT"],held=[],sticks={"RS":.7},travel={"LT":.9})
        pick=dict(op="quick",layer="shop",output="DSE / LS",padSample=sample)
        for value,held in ((.7,[]),(.39,["RS"])):
            r=self.start(dict(pick,padSample=dict(sample,held=held,sticks={"RS":value})))
            h,=self.remembered(r).values()
            self.assertEqual(h["in"],["RS"])
            self.assertEqual(h["layerSources"]["in|RS"],[["商店"]])
        for override in (dict(down=["LT","A"]),dict(sticks={"RS":.39}),dict(held=["RS"],sticks={"RS":.37})):
            with self.assertRaisesRegex(ValueError,"ambiguous"):
                self.start(dict(pick,padSample=dict(sample,**override)))
        with self.assertRaisesRegex(ValueError,"quick input changed"):
            self.start(dict(pick,input="A"))

    def test_only_executable_bindings_claim_inputs_and_disabled_stays_disabled(self):
        data=[frame(0),frame(5,axes=[0,0,26000,0])]
        self.profile["padDefaults"]={"DSE":{}}
        for outputs,reason in [([],"incomplete"),(["DSE / 陀螺仪"],"incompatible")]:
            self.profile["bindings"]={"0":{"in":["RS"],"out":outputs}}
            self.profile["params"]={"0|out|DSE / 陀螺仪":dict(analogOutput=dict(type="imu",imuMode="raw"))} if outputs else {}
            for muted in (False,True):
                self.profile["padDefaults"]["DSE"]["disabled"]=["RS"] if muted else []
                result=self.start()
                route,=[p for p in result["padRoutes"][""] if p["input"]=="RS"]
                self.assertFalse(route["occupied"])
                self.assertEqual(route["disabled"],muted)
                trace=run(result["document"],data,issues=True)
                self.assertIn(reason,[i["code"] for i in trace["inspection"]["issues"]])
                self.assertEqual(bool(events(trace["frames"],"pad/dse/RS")),not muted)

    def test_explicit_motion_wins_even_with_a_parallel_layer_and_returns_on_exit(self):
        dst="DSE / 陀螺仪"
        settings=dict(analogOutput=dict(type="imu",imuMode="match",space="world"))
        self.profile["padDefaults"]={"DSE":{}}
        row={"in":["RS"],"out":[dst]}
        self.profile.update(bindings={"0":row},params={"0|out|"+dst:settings})
        for multi in (False,True):
            if multi:
                self.profile.update(bindings={},params={},behaviorLayers=[
                    dict(id="shop",name="商店",mode="hold",port="A",rows={},padDefaults={"DSE":{}}),
                    dict(id="map",name="地图",mode="hold",port="B",
                         rows={"aim":dict(row,params={"out|"+dst:settings})})])
            session=self.start()
            if not multi:
                route,=[p for p in session["padRoutes"][""] if p["output"]==dst]
                self.assertTrue(route["targetOccupied"])
            data=[gyro(i,y=12,keys=[int(i>0),int(0<i<64)],axes=[0,0,26000,0,-32768,-32768])
                  for i in range(0,84,4)]
            out=run(session["document"],data)
            imu=events(out,"pad/dse/imu")
            self.assertAlmostEqual(next(e for e in imu if e["atNs"]==60_000_000)["gyroRadS"][1],
                                   math.pi*26000/32767,places=4)
            if multi:
                self.assertAlmostEqual(imu[-1]["gyroRadS"][1],math.radians(12),places=4)
            self.assertEqual(events(out),events(stream(dict(document=session["document"]),data)))

    def test_every_pad_pair_can_become_explicit_without_claiming_other_models(self):
        self.profile["padDefaults"]={m:{} for m in ("DSE","DS4","Xbox","Switch 1","Switch 2")}
        ports="A B X Y LB RB LT RT LS RS L3 R3 View Menu ↑ ↓ ← → M1 Capture BackL BackR FnL FnR Mute 陀螺仪 触摸板"
        self.profile["controller"].update(contacts=2,ports=ports.split())
        routes=self.start()["padRoutes"][""]
        self.assertGreaterEqual(len(routes),109)
        for route in routes:
            i,o=route["input"],route["output"]
            with self.subTest(source=i,target=o):
                self.profile["bindings"]={"0":{"in":[i],"out":[o]}}
                self.profile["params"]={"0|in|"+i:route["source"],"0|out|"+o:route["target"]}
                result=self.start()
                self.assertFalse(result["inspection"]["issues"])
                self.assertEqual([x["output"] for x in result["padRoutes"][""] if x["occupied"]],[o])

    def test_manual_raw_touch_and_second_pad_default_have_distinct_owners(self):
        self.profile.update(padDefaults={"DS4":{},"DSE":{}},
            bindings={"0":{"in":["触摸板"],"out":["DSE / 触摸板"]}},
            params={"0|in|触摸板":dict(passTouch=True,touchMode="raw"),
                    "0|out|DSE / 触摸板":dict(touchOutput=dict(mode="raw"))})
        result=self.start()
        data=[frame(0,touch=[[.3,.6,1]]),frame(4,touch=[[.2,.7,1]]),frame(8,touch=[])]
        trace=run(result["document"],data)
        for model in ("dse","ds4"):
            contact=events(trace,"pad/"+model+"/touch")
            self.assertEqual([e["touch"][0]["x"] for e in contact[:-1]],[.3,.2])
            self.assertEqual(contact[-1]["touch"],[])
        self.assertEqual(events(trace),events(stream(dict(document=result["document"]),data)))
        h,=self.remembered(result).values()
        self.assertEqual(h["out"],["DSE / 触摸板"])

    def test_touch_quick_position_does_not_inherit_raw_sensor(self):
        self.profile["padDefaults"]={"DSE":{}}
        dst="DSE / 触摸板"
        result=self.start(dict(op="quick",input="A",output=dst))
        h,=self.remembered(result).values()
        self.assertEqual(h["settings"]["2|out|"+dst],{})
        trace=run(result["document"],[frame(i,keys=[int(i==1)],touch=[[.1,.7,1]]) for i in range(3)])
        touch=events(trace,"pad/dse/touch")
        self.assertEqual([(p["x"],p["y"]) for p in touch[0]["touch"]],[(.5,.5)])
        self.assertEqual(touch[-1]["touch"],[])

    def test_axis_focus_does_not_retune_duplicate_history_or_block_completion(self):
        dst="DSE / RS"
        key="0|out|"+dst
        self.profile["bindings"]={"0":{"in":["RS"],"out":[dst]}}
        axes=dict(type="stick",route="split",editAxis="x",
                  paths={k:dict(mode="continuous",limit=85,full=360) for k in "xy"})
        self.profile["params"]={key:dict(analogOutput=axes)}
        first=self.follow(self.start(),started="main",session="first")
        path=["profiles","0","params",key,"analogOutput"]
        viewed=self.follow(first,edits=[dict(path=path+["editAxis"],value="y")])
        self.assertFalse(viewed["executionChanged"])
        again=self.follow(viewed,started="main",session="second")
        data=[frame(i,axes=[0,0,10000*i,3000*i]) for i in range(4)]
        out=events(run(first["document"],data))
        self.assertTrue(out)
        self.assertEqual(out,events(run(again["document"],data)))
        h=again["document"]["history"]["0"]
        self.assertNotIn("editAxis",h["settings"][key]["analogOutput"])
        self.assertFalse(h.get("variants",{}).get("out|"+dst))
        self.doc["history"]=histo=copy.deepcopy(again["document"]["history"])
        # A document saved by a previous editor can already contain both views.
        old=copy.deepcopy(h["settings"][key])
        old["analogOutput"]["editAxis"]="x"
        histo["0"]["variants"]={"out|"+dst:[old]}
        histo["0"]["layerSources"]["out|"+dst]=[[""],["商店"]]
        self.profile.update(bindings={},params={})
        auto=self.start(dict(op="bind",action="aim",side="in",port="RS"))
        self.assertEqual(auto["document"]["profiles"][0]["bindings"]["0"]["out"],[dst])
        self.assertEqual(set(auto["document"]["history"]["0"]["layerSources"]["out|"+dst][0]),{"","商店"})
        self.assertEqual(events(run(auto["document"],data)),out)
        changed=self.follow(again,edits=[dict(path=path+["paths","y","limit"],value=35)])
        self.assertTrue(changed["executionChanged"])
        third=self.follow(changed,started="main",session="third")
        self.assertEqual(len(third["document"]["history"]["0"]["variants"]["out|"+dst]),1)
        self.assertNotEqual(out,events(run(third["document"],data)))

    def test_quick_ranks_only_compatible_presets_and_matches_automatic_output(self):
        dst="DSE / 触摸板"
        key="0|out|"+dst
        fixed=dict(touchOutput=dict(mode="fixed",x=29,y=40))
        for source,settings in [("A",{key:fixed}),("触摸板",{
                "0|in|触摸板":dict(passTouch=True,touchMode="raw"),key:dict(touchOutput=dict(mode="raw"))})]:
            self.profile.update(bindings={"0":{"in":[source],"out":[dst]}},params=settings)
            self.doc["history"]=self.follow(self.start(),started="main",session=source)["document"]["history"]
        self.assertEqual(len(self.doc["history"]["0"]["variants"]["out|"+dst]),1)
        self.profile.update(bindings={},params={})
        cmd=dict(op="quick",input="A",output=dst)
        sample=[frame(i,keys=[int(i==1)]) for i in range(3)]
        for result in (self.start(cmd,preview=True),self.start(cmd),
                       self.start(dict(op="bind",action="aim",side="in",port="A"))):
            self.assertFalse(result["pending"])
            self.assertEqual(result["document"]["profiles"][0]["params"][key],fixed)
            self.assertEqual(result["document"]["history"],self.doc["history"])
            touch=events(run(result["document"],sample),"pad/dse/touch")
            self.assertEqual([(p["x"],p["y"]) for p in touch[0]["touch"]],[(.29,.4)])
            self.assertEqual(touch[-1]["touch"],[])

        # An incompatible higher-ranked, one-ended action must not mask
        # the viable historical pair at the next priority.
        self.profile["bindings"]["1"]={"in":["A"],"out":[]}
        self.doc["history"]["1"]={"in":[],"out":[dst],
            "settings":{"1|out|"+dst:dict(touchOutput=dict(mode="raw"))}}
        self.assertEqual(self.start(cmd,preview=True)["affected"],["aim"])

    def test_replacement_reservations_are_local_and_apply_to_actual_output(self):
        self.profile["bindings"]={"0":{"in":["X"],"out":["键盘 / Q"]}}
        layer=dict(id="shop",name="商店",mode="hold",port="B",
                   rows={"use":{"in":["FnL"],"out":["键盘 / E"]}})
        self.profile["behaviorLayers"]=[layer]
        cmd=dict(op="device",controller=dict(kind="DS4",key="new",signature="ds4",ports=["A","B","X","Y"]),
                 map={"FnL":"X"})
        plan,=self.start(dict(cmd,review=True),preview=True)["pending"]
        self.assertFalse(plan["missing"])
        doc=self.start(cmd)["document"]
        frames=[frame(i*20,keys=[0,b,x]) for i,(b,x) in enumerate(
            [(0,0),(0,1),(0,0),(1,0),(1,1),(1,0),(0,0)])]
        trace=run(doc,frames)
        self.assertEqual(edges(trace,"keyboard/20"),[(20,True),(40,False)])
        self.assertEqual(edges(trace,"keyboard/8"),[(80,True),(100,False)])
        self.assertEqual(events(trace),events(stream(dict(document=doc),frames)))
        layer["rows"]["aim"]={"in":["X"],"out":["键盘 / Q"]}
        plan,=self.start(dict(cmd,review=True),preview=True)["pending"]
        self.assertEqual(plan["missing"][0]["reason"],"duplicate replacement")
        with self.assertRaises(ValueError):self.start(cmd)

    def test_device_review_copy_and_remove_broken_local_drafts_without_inheritance(self):
        move="鼠标 / 移动"
        settings=dict(analogOutput=dict(type="mouse",route="xy",paths={"xy":dict(mode="angle",counts=6000)}))
        broken=dict(touchInput=[dict(area=dict(id="gone"),op=dict(id="press",type="contact"))])
        rows={"use":{"in":["RS","LT"],"out":[move],"params":{"out|"+move:settings}},
              "aim":{"in":["触摸板"],"out":["键盘 / Q"],"params":{"in|触摸板":broken}}}
        self.profile.update(bindings={"0":{"in":["A"],"out":["键盘 / E"]}},
                            behaviorLayers=[dict(id="s",name="菜单",mode="hold",port="B",rows=rows)])
        cmd=dict(op="device",controller=dict(kind="DS4",key="new",signature="ds4",ports=["A","B","RS","LT","触摸板"]))
        plan,=self.start(dict(cmd,review=True),preview=True)["pending"]
        self.assertEqual({(i["layer"],i["action"],i["code"]) for i in plan["drafts"]},
                         {("s","aim","unresolved-region"),("s","use","incompatible")})
        result=self.start(cmd)
        self.assertEqual(result["inspection"]["layers"],[dict(id="s",name="菜单",available=True,actions=0)])
        self.assertEqual(result["document"]["history"],{})
        for p in result["document"]["profiles"]:
            self.assertEqual(p["behaviorLayers"][0]["rows"],rows)
        data=[frame(i*20,keys=[a,b]) for i,(a,b) in enumerate([(0,0),(1,0),(0,0),(0,1),(1,1),(0,0)])]
        self.assertEqual(edges(run(result["document"],data),"keyboard/8"),[(20,True),(40,False)])
        removed=self.follow(result,commands=[{"op":"assign","mode":"remove","from":"s","actions":["aim"]}])
        old,new=removed["document"]["profiles"]
        self.assertIn("aim",old["behaviorLayers"][0]["rows"])
        self.assertNotIn("aim",new["behaviorLayers"][0]["rows"])
        self.assertEqual(new["bindings"]["0"]["in"],["A"])

        # Share membership only, or consult the recipient's own receipts.
        # A broken source endpoint is required only for an actual transfer.
        self.profile["behaviorLayers"].append(dict(id="target",name="背包",mode="hold",port="A",rows={}))
        share={"op":"assign","mode":"share","from":"s","targets":["target"],"actions":["aim"]}
        def target(carry):
            r=self.start(dict(share,carry=carry))
            return r["document"]["profiles"][0]["behaviorLayers"][1]["rows"]["aim"]
        self.assertEqual(target(False)["in"],[])
        with self.assertRaisesRegex(ValueError,"unresolved-region"):target(True)
        self.doc["history"]["0"]={"in":["X"],"out":["键盘 / Q"],"settings":{"0|in|X":{},"0|out|键盘 / Q":{}},
            "layerSources":{"in|X":[["背包"]],"out|键盘 / Q":[["背包"]]}}
        self.assertEqual(target(True)["in"],["X"])

    def test_gyro_output_edit_converts_the_source_and_records_one_matching_pair(self):
        self.profile["padDefaults"]={"DSE":{}}
        output="DSE / 陀螺仪"
        settings=dict(analogOutput=dict(type="imu",imuMode="match",space="world"))
        r=self.start(dict(op="promotePad",side="out",input="陀螺仪",output=output,settings=settings))
        h,=self.remembered(r).values()
        self.assertEqual(h["settings"]["2|in|陀螺仪"]["motion"]["mode"],"简单")
        self.assertEqual(h["settings"]["2|out|"+output],settings)
        self.assertTrue(events(run(r["document"],[gyro(i,y=65) for i in range(0,20,4)]),"pad/dse/imu"))

    def test_device_copy_remaps_layer_gate_chord_activation_and_base_atomically(self):
        self.profile["bindings"]={"0":{"in":["FnL"],"out":["键盘 / Q"]}}
        motion=dict(mode="四元数",activation=dict(key="FnL",members=["FnL"]))
        rows={"aim":{"in":["B"],"out":["键盘 / Q"],"params":{"in|B":dict(trigger="组合键",members=["FnL"])}},
              "use":{"in":["陀螺仪"],"out":["DSE / RS"],"params":{"in|陀螺仪":dict(motion=motion)}}}
        self.profile["behaviorLayers"]=[dict(id="shop",name="商店",mode="hold",port="FnL",rows=rows)]
        controller=dict(kind="DS4",key="second",signature="ds4",gyro=True,accel=True,
                        ports=["A","B","X","Y","LT","LS","RS","陀螺仪","触摸板"])
        cmd=dict(op="device",controller=controller)
        preview=self.start(dict(cmd,controller=dict(controller,accel=False),review=True),preview=True)
        review,=preview["pending"]
        missing,=review["missing"]
        self.assertEqual(missing["port"],"FnL")
        self.assertIn("X",missing["options"])
        self.assertEqual(missing["scopes"],["","商店"])
        self.assertEqual(missing["gates"],["商店"])
        self.assertEqual(review["withoutGravity"],["商店 · 交互"])
        doc=self.start(dict(cmd,map={"FnL":"X"}))["document"]
        before,after=doc["profiles"]
        self.assertEqual(before["behaviorLayers"][0]["port"],"FnL")
        self.assertEqual(after["bindings"]["0"]["in"],["X"])
        layer,=after["behaviorLayers"]
        self.assertEqual(layer["port"],"X")
        self.assertEqual(layer["rows"]["aim"]["params"]["in|B"]["members"],["X"])
        actual=layer["rows"]["use"]["params"]["in|陀螺仪"]["motion"]
        self.assertEqual(actual["activation"],dict(key="X",members=["X"]))
        self.assertEqual(doc["history"],{})
        run(doc,[gyro(0),gyro(4,keys=[0,1,1])])
        omitted=self.start(dict(cmd,map={"FnL":""}))["document"]
        notes=run(omitted,[frame(0)],issues=True)["inspection"]["notes"]
        self.assertIn(("shop","layer-unavailable"),[(n.get("layer"),n["code"]) for n in notes])

    def test_recall_same_pair_by_layer_reuses_only_the_accepted_local_settings(self):
        dst="DSE / R2"
        pair={"in":["LT"],"out":[dst]}
        shop=dict(id="shop",name="商店",mode="hold",port="B",
                  rows={"aim":dict(pair,params={"in|LT":dict(axisBand=[55,100])})})
        self.profile.update(bindings={"0":pair},params={"0|in|LT":dict(axisBand=[40,100])},behaviorLayers=[shop])
        history=self.remembered(self.start())
        self.doc["history"]=history
        self.profile.update(bindings={},params={})
        shop["rows"]={}
        for op in (dict(op="quick",input="LT",output=dst),dict(op="bind",action="aim",side="out",port=dst,settings={})):
            for layer,start in [("",40),("shop",55)]:
                r=self.start(dict(op,layer=layer))
                self.assertFalse(r["pending"])
                self.assertEqual(r["document"]["history"],history)
                trace=run(r["document"],self.travel([0,int(bool(layer))]))
                first=events(trace,"pad/dse/RT")[0]
                self.assertEqual(first["atNs"],(5 if start==40 else 6)*1_000_000)
                self.assertAlmostEqual(first["value"][0],1/6 if start==40 else 1,places=4)

    def test_input_edit_groups_only_identical_sources_and_revalidates_on_save(self):
        self.profile["padDefaults"]={"DSE":{},"Xbox":{},"Switch 1":{}}
        edit=dict(op="promotePad",side="in",input="LT",output="DSE / L2",settings=dict(axisBand=[40,100]))
        r=self.start(edit)
        h,=self.remembered(r).values()
        self.assertCountEqual(h["out"],["Xbox / LT","DSE / L2"])
        self.assertEqual(h["settings"]["2|in|LT"]["axisBand"],[40,100])
        trace=run(r["document"],self.travel())
        for target in ("pad/dse/LT","pad/xbox/LT"):
            self.assertEqual(events(trace,target)[0]["atNs"],5_000_000)
        self.assertEqual(edges(trace,"pad/switch1/zl"),[(4,True),(7,False)])
        with self.assertRaisesRegex(ValueError,"default mapping changed"):
            self.follow(r,commands=[edit])

    def test_device_copy_rewrites_surface_chord_and_separate_exit_condition(self):
        chord=dict(id="chord",type="contact",trigger="组合键",members=["FnL"])
        board=dict(version=6,zones=[dict(id="left",input=dict(type="contact",gestures={"组合键":chord}))])
        contact=dict(touchInput=[dict(area=dict(id="left"),op=chord)])
        row={"in":["触摸板"],"out":["键盘 / Q"],"params":{"in|触摸板":contact}}
        self.profile["behaviorLayers"]=[dict(id="shop",name="商店",touchBoard=board,rows={"aim":row},
            conditions=[dict(port="LT",event="hold"),dict(port="FnL",event="press",exit=True)])]
        target=dict(kind="DS4",key="second",signature="ds4",ports=["LT","触摸板","X"])
        cmd=dict(op="device",controller=target)
        doc=self.start(dict(cmd,map={"FnL":"X"}))["document"]
        layer=doc["profiles"][1]["behaviorLayers"][0]
        self.assertEqual(layer["conditions"][1],dict(port="X",event="press",exit=True))
        surface=layer["touchBoard"]["zones"][0]["input"]["gestures"]["组合键"]
        self.assertEqual(surface["members"],["X"])
        assigned=layer["rows"]["aim"]["params"]["in|触摸板"]["touchInput"][0]
        self.assertEqual(assigned["op"]["members"],["X"])
        data=[frame(0,axes=[0,0,0,0,-32768,-32768]),frame(1,axes=[0,0,0,0,32000,-32768])]
        self.assertEqual(run(doc,data)[-1]["activeLayers"],["shop"])
        removed=self.start(dict(cmd,map={"FnL":""}))["document"]
        trace=run(removed,data,issues=True)
        self.assertNotIn("shop",trace["frames"][-1].get("activeLayers",[]))
        self.assertIn("layer-unavailable",[n["code"] for n in trace["inspection"]["notes"]])


class BehaviorLayers(unittest.TestCase):
    @staticmethod
    def make():
        doc=workspace(("shoot","A",{},"键盘 / Q",{}),("walk","B",{},"键盘 / W",{}))
        p=doc["profiles"][0]
        p["controller"]["ports"]=["A","B","LT","RT"]
        p["behaviorLayers"]=[dict(id="scope",name="开镜",port="LT",mode="hold",threshold=20,
                                  rows={"shoot":{"in":["A"],"out":["键盘 / E"]}})]
        return doc,p

    @staticmethod
    def tick(ms,a=0,lt=0,rt=0,b=1,**kw):
        return frame(ms,keys=[a,b],axes=[0,0,0,0,lt*65535//100-32768,rt*65535//100-32768],**kw)

    def shop(self):
        doc,p=self.make()
        doc["actionIds"].append("buy")
        doc["names"].append("购买物品")
        layer=p["behaviorLayers"][0]
        layer["rows"]={"buy":{"in":["A"],"out":["键盘 / E"]}}
        return doc,p,layer

    def conditions(self,*conditions):
        doc,p=self.make()
        p["behaviorLayers"][0]=dict(id="scope",name="开镜",conditions=list(conditions),
                                   rows={"shoot":{"in":["A"],"out":["键盘 / E"]}})
        return doc,p

    def check_layers(self,doc,data,expected):
        trace=run(doc,data)
        self.assertEqual([f["activeLayers"] for f in trace],[["scope"] if on else [] for on in expected])
        self.assertEqual(events(trace),events(stream(dict(document=doc),data)))
        return trace

    def test_alternative_holds_explicit_exit_and_rearm(self):
        doc,p=self.conditions(dict(port="LT",event="hold"),dict(port="RT",event="hold"),
                              dict(port="B",event="press",exit=True))
        t=self.tick
        frames=[t(i,0,l,r,b) for i,(l,r,b) in enumerate([
            (40,0,0),(40,40,0),(0,40,0),(0,40,1),(0,40,0),(0,0,0),
            (40,40,1),(40,40,0),(0,0,0),(0,40,0),(0,0,0)])]
        self.check_layers(doc,frames,[1,1,1,0,0,0,0,0,0,1,0])

    def test_cursor_and_hold_layers_both_run_regardless_of_order(self):
        doc,p=self.make()
        p["behaviorLayers"].insert(0,dict(id="menu",name="菜单",conditions=[
            dict(system="cursor",state="visible",event="hold")],rows={"shoot":{"in":["A"],"out":["键盘 / F"]}}))
        t=self.tick
        data=[t(0,lt=45,cursor="hidden"),t(1,1,45),frame(10,timer=True,cursor="visible"),
              t(11,1,45),t(12,0,45),t(13,1,45),t(14,0,45),frame(20,timer=True,cursor="hidden"),
              t(21,1,45),t(22,0,45),frame(30,timer=True,cursor="visible"),t(31),
              frame(40,timer=True,cursor="hidden"),t(41,1),frame(45,stop=True)]
        trace=run(doc,data)
        self.assertEqual([f["activeLayers"] for f in trace],
                         [["scope"]]*2+[["menu","scope"]]*5+[["scope"]]*3+[["menu","scope"],["menu"],[],[],[]])
        self.assertEqual(edges(trace,"keyboard/8"),[(1,True),(12,False),(13,True),(14,False),(21,True),(22,False)])
        self.assertEqual(edges(trace,"keyboard/9"),[(13,True),(14,False)])
        self.assertEqual(edges(trace,"keyboard/20"),[(41,True),(45,False)])
        self.assertEqual(edges(trace,"keyboard/26"),[])
        self.assertEqual(events(trace),events(stream(dict(document=doc),data)))
        p["behaviorLayers"].reverse()
        reverse=run(doc,data)
        for key in ("keyboard/8","keyboard/9","keyboard/20","keyboard/26"):
            self.assertEqual(edges(reverse,key),edges(trace,key))

    def test_global_cursor_edges_across_windows_keep_other_layers(self):
        doc,p=self.make()
        p["behaviorLayers"].insert(0,dict(id="menu",name="菜单",conditions=[
            dict(system="cursor",state="visible",event="press"),
            dict(system="cursor",state="hidden",event="press",exit=True),
            dict(port="B",event="press",exit=True)],rows={"shoot":{"in":["A"],"out":["键盘 / F"]}}))
        # The host sends global levels, never window identities. Start in a
        # visible app, enter a game, then Alt+Tab to the desktop and back.
        t=self.tick
        def switch(ms,state):
            return frame(ms,timer=True,cursor=state)
        data=[t(0,lt=45,b=0,cursor="visible"),switch(50,"hidden"),switch(100,"visible"),
              t(110,1,45,b=0),t(120,0,45,b=0),t(130,0,45,b=1),
              t(140,0,45,b=0),switch(200,"visible"),switch(250,"hidden"),
              switch(300,"visible"),switch(350,"hidden"),t(360,1,45,b=0),frame(400,stop=True),
              switch(450,"visible"),switch(500,"hidden"),switch(550,"visible")]
        trace=run(doc,data)
        scope=["scope"]
        both=["menu","scope"]
        self.assertEqual([f["activeLayers"] for f in trace],
                         [scope,scope,both,both,both,scope,scope,scope,scope,both,scope,scope,[],[],[],["menu"]])
        self.assertEqual(edges(trace,"keyboard/9"),[(110,True),(120,False)])
        self.assertEqual(edges(trace,"keyboard/8"),[(110,True),(120,False),(360,True),(400,False)])
        self.assertEqual(events(trace),events(stream(dict(document=doc),data)))

    def test_cursor_edge_baseline_unavailable_and_physical_latch(self):
        doc,_=self.conditions(dict(system="cursor",state="visible",event="press"),
                              dict(port="A",event="press"),
                              dict(system="cursor",state="hidden",event="press",exit=True))
        t=self.tick
        data=[t(0,cursor="visible"),t(1,cursor="hidden"),t(2,cursor="visible"),
              t(3,cursor="unavailable"),t(4,cursor="visible"),t(5,1),
              t(6,cursor="unavailable"),t(7,cursor="hidden"),t(8,cursor="visible"),
              t(9,1,cursor="hidden"),t(10,cursor="visible"),t(11,cursor="hidden",segment=2)]
        self.check_layers(doc,data,[0,0,1,0,0,1,1,1,1,0,1,0])

    def test_cursor_hold_mixed_exits_and_no_hid_activity(self):
        doc,_=self.conditions(dict(system="cursor",state="hidden",event="hold"),
                              dict(port="LT",event="hold"),dict(port="B",event="press",exit=True))
        t=self.tick
        data=[t(0,b=0),frame(10,timer=True,cursor="hidden"),t(20),t(30,b=0,cursor="hidden"),
              t(40,b=0,cursor="visible"),t(45,lt=50,b=0,cursor="hidden"),t(50,lt=50,b=0,cursor="unavailable"),
              t(60,b=0),t(70,b=0,cursor="hidden"),frame(80,stop=True),frame(90,timer=True)]
        self.check_layers(doc,data,[0,1,0,0,0,1,1,0,1,0,0])
        with self.assertRaises(ValueError):
            run(doc,[frame(0,timer=True,cursor="invalid")])

    def test_cursor_switch_during_silence_reuses_axis_without_a_report(self):
        doc,p=self.conditions(dict(system="cursor",state="visible",event="hold"))
        p["controller"]["ports"].append("LS")
        p["bindings"]["0"]={"in":["LS"],"out":["Xbox / LS"]}
        p["behaviorLayers"][0]["rows"]["shoot"]={"in":["LS"],"out":["Xbox / RS"]}
        data=[frame(0,axes=[21000,0],cursor="hidden"),frame(50,timer=True,cursor="visible"),
              frame(100,timer=True,cursor="unavailable"),frame(150,stop=True)]
        trace=self.check_layers(doc,data,[0,1,0,0])
        self.assertEqual(edges(trace,"pad/xbox/LS"),[(0,True),(50,False),(100,True),(150,False)])
        self.assertEqual(edges(trace,"pad/xbox/RS"),[(50,True),(100,False)])

    def test_latched_long_double_and_mixed_exits(self):
        doc,p=self.conditions(dict(port="B",event="long",ms=300),dict(port="A",event="double",ms=200),
                              dict(port="LT",event="release",exit=True),dict(port="RT",event="long",ms=50,exit=True))
        t=self.tick
        frames=[t(0),frame(299,timer=True),frame(300,timer=True),t(301,b=0),t(310,0,60,b=0),
                t(320,b=0),t(330,1,b=0),t(350,b=0),t(550,1,b=0),t(560,rt=50,b=0),
                frame(610,timer=True),t(620,b=0),t(640,1,b=0),t(650,b=0),t(851,1,b=0)]
        trace=self.check_layers(doc,frames,[0,0,1,1,1,0,0,0,1,1,0,0,0,0,0])
        self.assertEqual(trace[0]["nextNs"],300_000_000)
        self.assertEqual(trace[7]["nextNs"],550_000_000)
        self.assertEqual(trace[9]["nextNs"],610_000_000)
        self.assertEqual(edges(trace,"keyboard/20"),[(330,True),(350,False),(640,True),(650,False),(851,True)])

    def test_long_transition_reuses_held_axes_and_releases_superseded_outputs(self):
        doc,p=self.conditions(dict(port="B",event="hold",ms=300))
        p["controller"]["ports"].append("LS")
        p["bindings"]["0"]={"in":["LS"],"out":["Xbox / LS"]}
        p["behaviorLayers"][0]["rows"]["shoot"]={"in":["LS"],"out":["Xbox / RS"]}
        frames=[frame(0,keys=[0,1],axes=[22222,0]),frame(300,timer=True),
                frame(500,keys=[0,0],axes=[22222,0]),frame(550,stop=True)]
        trace=self.check_layers(doc,frames,[0,1,0,0])
        self.assertEqual(edges(trace,"pad/xbox/LS"),[(0,True),(300,False),(500,True),(550,False)])
        self.assertEqual(edges(trace,"pad/xbox/RS"),[(300,True),(500,False)])
        self.assertEqual(events(trace,"pad/xbox/RS")[0]["value"],events(trace,"pad/xbox/LS")[0]["value"])

    def test_touch_sector_axis_and_release(self):
        doc,p=self.conditions(dict(port="LS",direction="right",threshold=50,max=80,event="hold"),
                              dict(port="RS Y",direction="negative",threshold=60,event="hold"),
                              dict(port="触摸板",event="hold"))
        p["controller"].update(ports=["A","B","LS","RS","触摸板"],contacts=2)
        data=[frame(i,axes=v) for i,v in enumerate([[17000,0],[17000,17000],[31000,0],
              [-22000,0],[0,0,0,25000],[0,0,0,-25000],[]])]
        data.extend([frame(7,touch=[[.4,.7,1],[.2,.2,2]]),frame(8,touch=[[.2,.2,2]]),frame(9)])
        self.check_layers(doc,data,[1,0,0,0,0,1,0,1,1,0])

    def test_touch_click_is_distinct_and_two_toggles_share_one_edge(self):
        doc,p=self.conditions(dict(port="触摸板",event="toggle",click=True),dict(port="A",event="toggle"),
                              dict(port="B",event="double",ms=200,exit=True))
        p["controller"].update(ports=["A","B","触摸板"],contacts=2)
        frames=[frame(0,touch=[[.3,.4,1]]),frame(20,keys=[1,0,1]),frame(30),frame(40,keys=[0,0,1]),
                frame(50),frame(60,keys=[1]),frame(70,keys=[0,1]),frame(80),frame(280,keys=[0,1])]
        self.check_layers(doc,frames,[0,1,1,0,0,1,1,1,0])

    def test_gyro_condition_follows_base_activation_even_while_overridden(self):
        doc=workspace(("aim","陀螺仪",dict(motion=dict(mode="简单",activation=dict(mode="toggle",members=["A"]))),
                       "鼠标 / 移动",mouse()),("shoot","B",{},"键盘 / Q",{}))
        p=doc["profiles"][0]
        p["controller"].update(ports=["A","B","陀螺仪"],gyro=True)
        p["behaviorLayers"]=[dict(id="scope",name="开镜",conditions=[dict(port="陀螺仪",action="aim",event="hold")],
                                rows={"shoot":{"in":["B"],"out":["键盘 / E"]},"aim":{"in":[],"out":[]}})]
        # Stationary but enabled. A duplicate sample does not renew the sensor.
        data=[gyro(t,keys=[a]) for t,a in enumerate([0,1,1,0,1,0,1])]
        data.extend([gyro(100,keys=[0],measurementNs=6000000),frame(256,timer=True),
                     gyro(300,keys=[0]),gyro(320,keys=[0],segment=5)])
        self.check_layers(doc,data,[0,1,1,1,0,0,1,1,0,1,0])

    def test_stop_and_connection_clear_pending_gestures(self):
        doc,p=self.conditions(dict(port="B",event="double",ms=250),dict(port="A",event="long",ms=300),
                              dict(port="LT",event="toggle"))
        t=self.tick
        frames=[t(0,1),t(30,1,b=0),t(40,1,segment=5),t(45,1,segment=5),
                frame(290,stop=True),frame(350,timer=True),t(400,lt=80),t(405,lt=80),frame(406,stop=True)]
        trace=self.check_layers(doc,frames,[0,0,0,0,0,0,1,1,0])
        self.assertEqual(trace[-1]["nextNs"],0)

    def test_bad_conditions_never_leave_a_partial_layer_without_a_way_out(self):
        for conditions in ([],[dict(port="B",event="press")],[dict(port="B",event="long",ms=0)],
                           [dict(system="cursor",event="hold",state="visible",port="A")],
                           [dict(system="cursor",event="hold",state="absent")],
                           [dict(system="cursor",event="toggle",state="hidden")],
                           [dict(system="unknown",event="hold",state="visible")],
                           [dict(port="B",event="hold",exit=True)],[dict(port="B",event="hold",direction="up")],
                           [dict(port="A",event="press"),dict(port="Missing",event="press",exit=True)]):
            doc,_=self.conditions(*conditions)
            report=run(doc,[self.tick(0,1)],issues=True)
            self.assertIn("layer-unavailable",[n["code"] for n in report["inspection"]["notes"]])
            self.assertEqual(edges(report["frames"],"keyboard/20"),[(0,True)])

    def test_different_action_suspends_all_base_inputs_and_waits_for_release(self):
        doc,p,_=self.shop()
        p["bindings"]["0"]["in"].append("B")
        t=self.tick
        data=[t(0,1,b=0),t(10,1,30,b=0),t(20,0,30),t(30,1,30),t(40,1,b=0),
              t(50,b=0),t(60,1,b=0),frame(70,stop=True)]
        trace=run(doc,data)
        self.assertEqual(edges(trace,"keyboard/20"),[(0,True),(10,False),(60,True),(70,False)])
        self.assertEqual(edges(trace,"keyboard/26"),[])
        self.assertEqual(edges(trace,"keyboard/8"),[(30,True),(40,False)])
        self.assertEqual(events(trace),events(stream(dict(document=doc),data)))

    def test_table_to_quick_to_history_and_replay(self):
        from workspace_api import editor
        submit=editor(lib)
        doc,p=self.make()
        p["behaviorLayers"]=[]
        shop=dict(id="shop",name="商店",conditions=[dict(system="cursor",event="hold",state="visible"),
                  dict(port="LT",event="hold",threshold=20),
                  dict(port="RT",event="hold"),dict(port="B",event="double",exit=True,ms=200)],rows={})
        table=dict(op="table",layers=[shop],rows=[dict(name="购买物品",key="E",layer="shop")])
        a=submit(dict(document=doc,commands=[table],expected=0,id="import"))
        self.assertEqual(a["document"]["profiles"][0]["behaviorLayers"][0]["conditions"],shop["conditions"])
        samples=[dict(ms=t,down=["A"],travel={"LT":.6,"RT":.6},outputs=["键盘 / E"]) for t in (0,70)]
        b=submit(dict(state=a["state"],expected=a["revision"],id="pair",
                      commands=[dict(op="quick",layer="shop",samples=samples)]))
        self.assertFalse(b["document"]["history"])
        result=submit(dict(state=b["state"],expected=b["revision"],id="run",session="demo",
                           started=b["document"]["profiles"][0]["profileId"]))["document"]
        self.assertEqual(result["history"]["2"]["in"],["A"])
        self.assertEqual(result["history"]["2"]["out"],["键盘 / E"])
        t=self.tick
        data=[t(0,1,b=0),t(10,1,30,b=0),t(20,0,30,b=0),t(30,1,30,b=0),t(40,1,b=0),
              t(50,b=0),t(60,1,b=0),frame(70,stop=True)]
        trace=run(result,data)
        self.assertEqual(events(trace),events(stream(dict(document=result),data)))
        self.assertEqual(edges(trace,"keyboard/20"),[(0,True),(10,False),(60,True),(70,False)])
        self.assertEqual(edges(trace,"keyboard/8"),[(30,True),(40,False)])

    def test_same_instance_id_keeps_layer_gestures_independent(self):
        saved,p,layer=self.shop()
        op=dict(common={},endpoint="A",kind="gestures")
        p["operationInstances"]={"key-a":dict(**op,slots={"shoot/0":dict(trigger="长按",hold=200)})}
        p["params"]["0|in|A"]=dict(instanceId="key-a",slotIds=["shoot/0"])
        layer["rows"]["buy"]["params"]={"in|A":dict(instanceId="key-a",slotIds=["buy/0"],
            operationTemplate=dict(**op,slots={"buy/0":dict(trigger="按下")}))}
        t=self.tick
        trace=run(saved,[t(0,1,30),t(270,1,30),t(300,0,30),frame(350,stop=True)])
        self.assertEqual(edges(trace,"keyboard/20"),[])
        self.assertEqual(edges(trace,"keyboard/8"),[(0,True),(300,False)])

        # A suspended long press is cancelled and the held key cannot
        # fabricate a fresh press in the newly active layer.
        trace=run(saved,[t(0,1),t(50,1,30),t(320,1,30),t(400,0,30)])
        self.assertEqual(edges(trace,"keyboard/20"),[])
        self.assertEqual(edges(trace,"keyboard/8"),[])

    def test_stick_and_axis_bindings_survive_board_changes_and_layer_switch(self):
        doc=workspace(("walk","LS",{},"Xbox / LS",{}),
                      ("lean","LS X",dict(axisBand=[50,100]),"键盘 / Q",{}),
                      ("up","LS Y−",dict(axisBand=[-100,-45]),"键盘 / E",{}))
        p=doc["profiles"][0]
        p["controller"]["ports"]=["LS","LS X","LS Y","L3","LT"]
        samples=[frame(i,axes=[x,y,0,0,t,-32768]) for i,(x,y,t) in enumerate([
            (0,0,-32768),(21000,-18000,-32768),(21000,-18000,32767),
            (21000,-18000,-32768),(0,19000,-32768),(0,0,-32768)])]
        def replay_all():
            traces=[]
            for state in ({},{"open":["LS"]},{"open":["LS"],"halves":["LS Y"]}):
                board=dict(open=[],labels={},offsets={})
                board.update(state)
                p["layout"]=dict(device="DSE",boards={"DSE":board})
                traces.append(run(doc,samples))
            self.assertEqual(traces[0],traces[1])
            self.assertEqual(traces[0],traces[2])
            return traces[0]
        same=replay_all()
        self.assertEqual(edges(same,"keyboard/20"),[(1,True),(4,False)])
        self.assertEqual(edges(same,"keyboard/8"),[(1,True),(4,False)])
        stick=events(same,"pad/xbox/LS")
        self.assertAlmostEqual(stick[0]["value"][0],21000/32767)
        self.assertAlmostEqual(stick[0]["value"][1],-18000/32768,places=4)
        self.assertFalse(stick[-1]["down"])
        # The active layer owns only the half-axis. Other split and whole bindings stop.
        up=p["bindings"].pop("2")
        up["params"]={"in|LS Y−":p["params"].pop("2|in|LS Y−"),"out|键盘 / E":p["params"].pop("2|out|键盘 / E")}
        p["behaviorLayers"]=[dict(id="scope",name="开镜",port="LT",mode="hold",threshold=20,rows={"up":up})]
        layered=replay_all()
        self.assertEqual(edges(layered,"pad/xbox/LS"),[(1,True),(2,False),(3,True),(4,True),(5,False)])
        self.assertEqual(edges(layered,"keyboard/20"),[(1,True),(2,False),(3,True),(4,False)])
        self.assertEqual(edges(layered,"keyboard/8"),[(2,True),(3,False)])

    def test_stick_outside_active_region_does_not_reactivate_base(self):
        doc,p,layer=self.shop()
        p["bindings"]["0"]["in"]=["LS"]
        p["controller"]["ports"].extend(["LS","LS X","LS Y"])
        p["params"]["0|in|LS"]={"stickRanges":[dict(kind="outer",lo=35)]}
        layer["rows"]["buy"].update({"in":["LS"],"params":{"in|LS":{"stickRanges":[dict(kind="outer",lo=80)]}}})
        data=[frame(i,keys=[0,0],axes=[v,0,0,0,0,-32768]) for i,v in enumerate([0,18000,31000,17000,0])]
        trace=run(doc,data)
        self.assertEqual(edges(trace,"keyboard/20"),[])
        self.assertEqual(edges(trace,"keyboard/8"),[(2,True),(3,False)])

    def test_dynamic_range_resets_when_layer_relinquishes_the_stick(self):
        doc,p,layer=self.shop()
        p["controller"]["ports"].extend(["LS","LS X","LS Y"])
        rule=dict(kind="outer",lo=90,hi=100,holdBand=[70,100])
        layer["rows"]["buy"].update({"in":["LS"],"params":{"in|LS":{"stickRanges":[rule]}}})
        data=[frame(i,keys=[0,0],axes=[v,0,0,0,lt,-32768]) for i,(v,lt) in enumerate(
            [(0,0),(31000,0),(26000,0),(26000,-32768),(26000,0),(31000,0),(0,0)])]
        self.assertEqual(edges(run(doc,data),"keyboard/8"),[(1,True),(3,False),(5,True),(6,False)])

    def test_gesture_identity_excludes_timing_and_action_name(self):
        doc,p,layer=self.shop()
        p["params"]["0|in|A"]=dict(trigger="长按",hold=200)
        layer["rows"]["buy"]["params"]={"in|A":dict(trigger="长按",hold=400)}
        t=self.tick
        trace=run(doc,[t(0,1,30),t(500,1,30),t(510),t(530,1),t(775),frame(780,stop=True)])
        self.assertEqual(edges(trace,"keyboard/20"),[(730,True),(775,False)])
        self.assertEqual(edges(trace,"keyboard/8"),[(400,True),(510,False)])

    def test_two_layers_parallel_and_same_layer_fanout(self):
        doc,p,layer=self.shop()
        doc["actionIds"].extend(["drive","talk"])
        doc["names"].extend(["开车","交谈"])
        p["behaviorLayers"].append(dict(id="car",name="载具",port="RT",mode="toggle",
                                         rows={"drive":{"in":["A"],"out":["键盘 / F"]}}))
        layer["rows"]["talk"]={"in":["A"],"out":["键盘 / W"]}
        t=self.tick
        data=[t(0,1,0,40,0),t(5,0,b=0),t(10,1,30,b=0),t(20,0,b=0),t(30,1,b=0),
              t(40,0,0,40,0),t(50,1,b=0),frame(60,stop=True)]
        trace=run(doc,data)
        self.assertEqual(edges(trace,"keyboard/20"),[(50,True),(60,False)])
        self.assertEqual(edges(trace,"keyboard/9"),[(0,True),(5,False),(10,True),(20,False),(30,True),(40,False)])
        for key in ["keyboard/8","keyboard/26"]:
            self.assertEqual(edges(trace,key),[(10,True),(20,False)])
        self.assertEqual(events(trace),events(stream(dict(document=doc),data)))

    def test_two_holds_same_button_and_shared_target_release_only_last_owner(self):
        doc,p,shop=self.shop()
        doc["names"].append("跳跃")
        doc["actionIds"].append("jump")
        jump={"in":["A"],"out":["键盘 / Space"]}
        p["behaviorLayers"].append(dict(id="jumping",name="跳跃层",port="RT",mode="hold",
                                         threshold=20,rows={"jump":jump}))
        t=self.tick
        data=[t(0,0,40,40),t(10,1,40,40),t(20,1,0,40),t(30,0,0,40),
              t(40,0),t(50,1),t(60,0,b=0),t(70,0),frame(80,stop=True)]
        for same_target in (False,True):
            jump["out"]=["键盘 / E" if same_target else "键盘 / Space"]
            for reverse in (False,True):
                with self.subTest(shared=same_target,reverse=reverse):
                    if reverse:p["behaviorLayers"].reverse()
                    trace=run(doc,data)
                    self.assertCountEqual(trace[0]["activeLayers"],["scope","jumping"])
                    self.assertEqual(trace[2]["activeLayers"],["jumping"])
                    self.assertEqual(edges(trace,"keyboard/8"),[(10,True),(30 if same_target else 20,False)])
                    self.assertEqual(edges(trace,"keyboard/44"),[] if same_target else [(10,True),(30,False)])
                    self.assertEqual(edges(trace,"keyboard/20"),[(50,True),(60,False)])
                    self.assertEqual(edges(trace,"keyboard/26"),[(70,True),(80,False)])
                    self.assertEqual(events(trace),events(stream(dict(document=doc),data)))

    def test_identical_conditions_empty_layer_and_overlapping_trigger_bands(self):
        doc,p,shop=self.shop()
        p["bindings"]["0"]={"in":["LT"],"out":["鼠标 / 左键"]}
        p["params"]["0|in|LT"]={"axisBand":[20,100]}
        shop["rows"]["buy"]={"in":["LT"],"out":["鼠标 / 右键"],"params":{"in|LT":{"axisBand":[20,72.7]}}}
        empty=dict(shop,id="empty",name="空白层",rows={})
        second=dict(shop,id="other",name="第二层",rows={"shoot":{
            "in":["LT"],"out":["键盘 / E"],"params":{"in|LT":{"axisBand":[40,60]}}}})
        data=[self.tick(i,lt=x,b=0) for i,x in enumerate([0,25,50,65,85,50,10,0])]
        for layers in ([empty],[shop],[shop,empty,second]):
            p["behaviorLayers"]=layers
            trace=run(doc,data)
            self.assertCountEqual(trace[4]["activeLayers"],[layer["id"] for layer in layers])
            self.assertFalse(events(trace,"mouse/1"))
            self.assertEqual(edges(trace,"mouse/2"),[(1,True),(4,False),(5,True),(6,False)] if shop in layers else [])
            self.assertEqual(edges(trace,"keyboard/8"),[(2,True),(3,False),(5,True),(6,False)] if second in layers else [])
            self.assertEqual(events(trace),events(stream(dict(document=doc),data)))

    def test_takeover_releases_latch_and_does_not_restore_it(self):
        doc,p,_=self.shop()
        p["params"]["0|out|键盘 / Q"]=dict(latch=True)
        t=self.tick
        data=[t(0,1),t(5),t(10,lt=30),t(15,1,30),t(20,0),t(30,1),t(35),frame(40,stop=True)]
        trace=run(doc,data)
        self.assertEqual(edges(trace,"keyboard/20"),[(0,True),(10,False),(30,True),(40,False)])
        self.assertEqual(edges(trace,"keyboard/8"),[(15,True),(20,False)])

    def test_trigger_gaps_stay_empty_until_last_layer_exits(self):
        doc,p,layer=self.shop()
        p["bindings"]["0"]["in"]=["RT"]
        p["params"]["0|in|RT"]={"axisBand":[10,100]}
        layer["rows"]["buy"].update({"in":["RT"],"params":{"in|RT":{"axisBand":[60,90]}}})
        t=self.tick
        data=[t(0,lt=30,rt=35),t(1,lt=30,rt=75),t(2,lt=30,rt=98),t(3,lt=30,rt=20),
              t(4,rt=80),frame(5,stop=True)]
        trace=run(doc,data)
        self.assertEqual(edges(trace,"keyboard/20"),[(4,True),(5,False)])
        self.assertEqual(edges(trace,"keyboard/8"),[(1,True),(2,False)])

    def test_draft_and_incomplete_layer_do_not_borrow_base(self):
        doc,p,layer=self.shop()
        layer["rows"]={"buy":{"member":True,"in":["A"]},"shoot":{"params":{"in|B":{"hold":300}}}}
        t=self.tick
        trace=run(doc,[t(0,1,30),t(1,0,30),frame(2,stop=True)])
        self.assertEqual(edges(trace,"keyboard/20"),[])

    def test_press_cycle_release_and_other_owners(self):
        doc,p=self.make()
        t=self.tick
        data=[t(0),t(10,1),t(20,1,25),t(30,0,25),t(40,1,25),t(50,0),t(60,1),frame(70,stop=True)]
        trace=run(doc,data)
        self.assertEqual(edges(trace,"keyboard/26"),[(0,True),(20,False)])
        self.assertEqual(edges(trace,"keyboard/20"),[(10,True),(20,False),(60,True),(70,False)])
        self.assertEqual(edges(trace,"keyboard/8"),[(40,True),(50,False)])
        self.assertEqual(events(trace),events(stream(dict(document=doc),data)))
        p["behaviorLayers"][0]["rows"]["shoot"]={"in":[],"out":[]}
        self.assertEqual(edges(run(doc,data),"keyboard/8"),[])

    def test_toggle_concurrency_hysteresis_and_disconnect(self):
        doc,p=self.make()
        p["behaviorLayers"].append(dict(id="alt",name="载具",port="RT",mode="toggle",
                                         rows={"shoot":{"in":["A"],"out":["键盘 / F"]}}))
        t=self.tick
        data=[t(0,1,0,30),t(1,0,0,40),t(2,1,21),t(3,1,19),t(4,0,16),t(5,1),
              t(6,0,0,40),t(7,0),t(8,1,0,30),t(9,0,segment=2),t(10,1,segment=2),frame(11,stop=True)]
        trace=run(doc,data)
        self.assertEqual([f["activeLayers"] for f in trace],
                         [["alt"],["alt"],["scope","alt"],["scope","alt"],["alt"],["alt"],
                          [],[],["alt"],[],[],[]])
        self.assertEqual(edges(trace,"keyboard/8"),[(2,True),(4,False)])
        self.assertEqual(edges(trace,"keyboard/9"),[(0,True),(1,False),(2,True),(4,False),(5,True),(6,False),(8,True),(9,False)])
        self.assertEqual(edges(trace,"keyboard/20"),[(10,True),(11,False)])

    def test_signed_axis_and_button_gates_do_not_consume_inputs(self):
        doc,p=self.make()
        p["controller"]["ports"]+=["LS","LS X","LS Y"]
        rule=p["behaviorLayers"][0]
        rule.update(port="LS X",threshold=60)
        data=[frame(i*10,keys=[i%2,0],axes=[x,0,0,0,-32768,-32768])
              for i,x in enumerate([0,-24000,-18000,24500,0])]
        trace=run(doc,data)
        self.assertEqual([f["activeLayers"] for f in trace],[[],["scope"],[],["scope"],[]])
        self.assertEqual(edges(trace,"keyboard/8"),[(10,True),(20,False),(30,True),(40,False)])
        rule.update(port="B")
        rule["rows"]["walk"]=copy.deepcopy(p["bindings"]["1"])
        t=self.tick
        trace=run(doc,[t(0,b=0),t(10,b=1),t(20,a=1,b=1),t(30,b=0),frame(40,stop=True)])
        self.assertEqual(edges(trace,"keyboard/26"),[(10,True),(30,False)])
        self.assertEqual(edges(trace,"keyboard/8"),[(20,True),(30,False)])

    def test_action_present_only_in_layer(self):
        doc,p=self.make()
        p["behaviorLayers"][0]["rows"]["shoot"]=p["bindings"].pop("0")
        t=self.tick
        data=[t(0,1),t(10,0,30),t(20,1,30),t(30,1),t(40,0)]
        self.assertEqual(edges(run(doc,data),"keyboard/20"),[(20,True),(30,False)])

    def test_trigger_range_and_activation_binding_together(self):
        doc,p=self.make()
        p["bindings"]["0"]["in"]=["RT"]
        p["params"]["0|in|RT"]={"axisBand":[60,100]}
        p["bindings"]["1"]["in"]=["LT"]
        p["params"]["1|in|LT"]={"axisBand":[20,100]}
        p["behaviorLayers"][0]["rows"]["shoot"]={"in":["RT"],"out":["键盘 / Q"],"params":{"in|RT":{"axisBand":[20,100]}}}
        p["behaviorLayers"][0]["rows"]["walk"]={"in":["LT"],"out":["键盘 / W"],"params":{"in|LT":{"axisBand":[20,100]}}}
        t=self.tick
        data=[t(0,rt=40),t(1,lt=25,rt=40),t(2,lt=0,rt=40),t(3,rt=80),frame(4,stop=True)]
        trace=run(doc,data)
        self.assertEqual(edges(trace,"keyboard/26"),[(1,True),(2,False)])
        self.assertEqual(edges(trace,"keyboard/20"),[(1,True),(2,False),(3,True),(4,False)])

    def test_timing_does_not_cross_switch(self):
        doc,p=self.make()
        p["params"]["0|in|A"]={"trigger":"长按","hold":500}
        p["behaviorLayers"][0]["rows"]["shoot"]={"in":["A"],"out":["键盘 / Q"],"params":{"in|A":{"trigger":"长按","hold":200}}}
        t=self.tick
        data=[t(0,1),t(130,1,40),t(700,0,40),t(720,1,40),frame(930,timer=True),t(970),t(980,1),t(1500)]
        self.assertEqual(edges(run(doc,data),"keyboard/20"),[(920,True),(970,False),(1480,True),(1500,False)])

    def test_independent_gyro_clocks_reset_at_each_layer_entry(self):
        doc=workspace(("view","陀螺仪",motion("简单",0),"鼠标 / 移动",mouse(counts=36000)),
                      ("walk","A",{},"键盘 / W",{}))
        p=doc["profiles"][0]
        p["controller"].update(ports=["A","LT","陀螺仪"],gyro=True)
        p["behaviorLayers"]=[dict(id="one",name="开镜",port="LT",mode="hold",threshold=20,
            rows={"view":{"in":["陀螺仪"],"out":["鼠标 / 移动"],"params":{"in|陀螺仪":motion("简单",0),"out|鼠标 / 移动":mouse(counts=18000)}}})]
        data=[gyro(i*10,y=100,keys=[1],axes=[0,0,0,0,t,-32768])
              for i,t in enumerate([-32768,-32768,32767,32767,32767,-32768,-32768])]+[frame(70,stop=True)]
        trace=run(doc,data)
        self.assertEqual([e["value"][0] for e in events(trace,"mouse/move")],[100,50,50,100])
        self.assertEqual(edges(trace,"keyboard/26"),[(0,True),(20,False)])
        self.assertEqual(events(trace),events(stream(dict(document=doc),data)))

    def test_empty_menu_does_not_interrupt_scoped_gyro(self):
        doc=workspace(("view","陀螺仪",motion("简单",0),"鼠标 / 移动",mouse(counts=36000)),
                      ("walk","A",{},"键盘 / W",{}))
        p=doc["profiles"][0]
        p["controller"].update(ports=["A","LT","陀螺仪"],gyro=True)
        p["behaviorLayers"]=[
            dict(id="menu",name="菜单",conditions=[dict(system="cursor",state="visible",event="hold")],
                 rows={"view":{"in":[],"out":[]}}),
            dict(id="scope",name="开镜",port="LT",mode="hold",threshold=20,
                 rows={"view":{"in":["陀螺仪"],"out":["鼠标 / 移动"],"params":{"in|陀螺仪":motion("简单",0),"out|鼠标 / 移动":mouse(counts=18000)}}})]
        def sample(ms,lt=32767):
            return gyro(ms,y=100,keys=[1],axes=[0,0,0,0,lt,-32768])
        data=[sample(0),sample(10),frame(15,timer=True,cursor="visible"),sample(20),
              frame(25,timer=True,cursor="hidden"),sample(30),sample(40),sample(50,-32768),frame(60,stop=True)]
        trace=run(doc,data)
        self.assertEqual([f["activeLayers"] for f in trace],
                         [["scope"]]*2+[["menu","scope"]]*2+[["scope"]]*3+[[],[]])
        # The concurrent menu leaves the scope clock untouched.

        self.assertEqual([(e["atNs"]//1000000,e["value"][0]) for e in events(trace,"mouse/move")],
                         [(10,50),(20,50),(30,50),(40,50)])
        self.assertEqual(edges(trace,"keyboard/26"),[])
        self.assertEqual(events(trace),events(stream(dict(document=doc),data)))

    def test_gyro_layer_uses_its_own_input_deadzone(self):
        doc=workspace(("view","陀螺仪",motion("简单",0),"鼠标 / 移动",mouse(counts=36000)))
        p=doc["profiles"][0]
        p["controller"].update(ports=["LT","陀螺仪"],gyro=True)
        p["behaviorLayers"]=[dict(id="one",name="开镜",port="LT",mode="hold",threshold=20,
            rows={"view":{"in":["陀螺仪"],"out":["鼠标 / 移动"],"params":{"out|鼠标 / 移动":mouse(counts=36000),"in|陀螺仪":motion("简单",150)}}})]
        data=[gyro(i*10,y=v,axes=[0,0,0,0,t,-32768]) for i,(t,v) in enumerate(
            [(-32768,100),(-32768,100),(32767,100),(32767,100),(32767,500),(-32768,100),(-32768,100)])]
        trace=run(doc,data)
        moves=events(trace,"mouse/move")
        self.assertEqual([v["atNs"]//1000000 for v in moves],[10,40,60])
        self.assertEqual(moves[0]["value"],moves[-1]["value"])
        self.assertEqual(events(trace),events(stream(dict(document=doc),data)))

class Ownership(unittest.TestCase):
    def test_missing_accel_keeps_other_inputs_of_the_same_action(self):
        doc=profile(aim,left,right,("jump","A",{},"键盘 / Space",{}))
        p=doc["profiles"][0]
        p["controller"].update(gyro=True,accel=False)
        p["params"]["0|in|LS"]={}
        data=[gyro(0,axes=[0,0],keys=[0]),gyro(50,z=600,axes=[32767,0],keys=[1]),
              frame(100,keys=[0],axes=[0,0]),frame(150,timer=True),frame(500,stop=True)]
        for order in (["LS","陀螺仪"],["陀螺仪","LS"]):
            p["bindings"]["0"]["in"]=order
            result=run(doc,data,issues=True)
            report=result["inspection"]
            self.assertEqual(report["issues"],[])
            self.assertEqual({a["id"] for a in report["actions"]},{"aim","left","right","jump"})
            self.assertEqual([n["action"] for n in report["notes"] if n["code"]=="input-skipped"],["aim"])
            trace=result["frames"]
            self.assertEqual(events(trace),events(stream(dict(document=doc),data)))
            self.assertEqual([e["value"] for e in events(trace,"mouse/move")],[[6750,0],[2250,0]])
            self.assertEqual(edges(trace,"keyboard/20"),[(50,True),(500,False)])
            self.assertEqual(edges(trace,"keyboard/44"),[(50,True),(100,False)])
        p["controller"]["accel"]=True
        restored=run(doc,data,issues=True)["inspection"]
        self.assertEqual(len(next(a for a in restored["actions"] if a["id"]=="aim")["inputs"]),2)
        self.assertFalse(any(n["code"]=="input-skipped" for n in restored["notes"]))

    def test_gyro_only_keeps_both_posture_slots(self):
        frames = [gyro(0)] + [gyro(i*10, y=40, z=550 if i <= 5 else -550) for i in range(1, 13)]
        doc = profile(aim, left, right)
        p = doc["profiles"][0]
        p["controller"].update(gyro=True, accel=False)
        mixed = run(doc, frames, issues=True)
        issue, = mixed["inspection"]["issues"]
        self.assertEqual((issue["action"], issue["code"], issue["field"]),
                         ("aim", "missing-sensor", "controller.accel"))
        self.assertEqual(edges(mixed["frames"], "keyboard/20"), [(40, True), (90, False)])
        self.assertEqual(edges(mixed["frames"], "keyboard/8"), [(100, True)])
        self.assertFalse(events(mixed["frames"], "mouse/move"))
        p["params"]["0|in|陀螺仪"] = motion("简单", 5)
        simple = run(doc, frames)
        self.assertTrue(events(simple, "mouse/move"))
        for key in ("keyboard/20", "keyboard/8"):
            self.assertEqual(events(simple, key), events(mixed["frames"], key))
        raw = one("陀螺仪", "DSE / 陀螺仪", motion("穿透", 0))
        raw["profiles"][0]["controller"].update(gyro=True, accel=False)
        packet, = events(run(raw, [gyro(1, x=90, accel=[0, 0, 0])]))
        self.assertEqual(packet["accel"], [0, 0, 0])
        self.assertAlmostEqual(packet["gyroRadS"][0], math.pi/2)

    def test_pose_and_aim(self):
        frames = [gyro(0)] + [gyro(i*10, y=40, z=550 if i <= 5 else -550) for i in range(1, 13)]
        doc = profile(aim, left, right)
        baseline = run(doc, frames)
        self.assertEqual(baseline, run(profile(right, left, aim), frames))
        lean = "instance/lean"
        direct, = set(baseline[0]["processors"]) - {lean}
        for index, f in enumerate(baseline):
            self.assertEqual(f["processors"][lean]["samples"], index+1)
            self.assertEqual(f["processors"][direct]["samples"], index+1)
        self.assertEqual(edges(baseline, "keyboard/20"), [(40, True), (90, False)])
        self.assertEqual(edges(baseline, "keyboard/8"), [(100, True)])
        self.assertTrue(events(baseline, "mouse/move"))
        # Starting with equal parameters must not intern two independent filters.
        a = copy.deepcopy(doc)
        a["profiles"][0]["params"]["0|in|陀螺仪"] = motion("四元数", 900)
        no_aim = run(a, frames)
        self.assertFalse(events(no_aim, "mouse/move"))
        for port in ("keyboard/20", "keyboard/8"):
            self.assertEqual(events(baseline, port), events(no_aim, port))
        b = copy.deepcopy(doc)
        b["profiles"][0]["operationInstances"]["lean"]["common"] = motion("姿态", 900)
        no_lean = run(b, frames)
        self.assertEqual(events(baseline, "mouse/move"), events(no_lean))
        c = copy.deepcopy(doc)
        c["profiles"][0]["operationInstances"]["lean"]["slots"]["4"]["threshold"] = 60
        for candidate in [c, profile(aim, right)]:
            changed = run(candidate, frames)
            self.assertFalse(events(changed, "keyboard/20"))
            self.assertEqual(events(changed, "keyboard/8"), events(baseline, "keyboard/8"))
            self.assertEqual([f["processors"] for f in baseline], [f["processors"] for f in changed])
        self.assertEqual(run(doc, frames), baseline)

    def test_same_sensor_filter_and_gate(self):
        m = motion("简单", 0)
        m["motion"]["stages"]["flat"]["filter"] = True
        a = ("a", "陀螺仪", dict(**m, bindingId="a"), "鼠标 / 移动", dict(**mouse(), bindingId="out-a"))
        b = ("b", "陀螺仪", dict(**copy.deepcopy(m), bindingId="b"), "鼠标 / 移动", dict(**mouse(), bindingId="out-b"))
        doc = workspace(a, b)
        p = doc["profiles"][0]
        p["controller"]["ports"] = ["A", "陀螺仪"]
        frames = [gyro(0, keys=[1]), gyro(10, y=90, keys=[1]), frame(15, keys=[0]),
                  gyro(20, y=100), gyro(30, y=80, keys=[1]), gyro(40, y=75, keys=[1])]
        both = run(doc, frames)
        self.assertEqual([f["outputs"]["out-a"] for f in both], [f["outputs"]["out-b"] for f in both])
        p["params"]["1|in|陀螺仪"]["motion"]["activation"] = {"key": "A"}
        gated = run(doc, frames)
        self.assertEqual([f["processors"]["direct/a"] for f in both],
                         [f["processors"]["direct/a"] for f in gated])
        self.assertFalse(gated[2]["processors"]["direct/b"]["enabled"])
        self.assertEqual(gated[4]["processors"]["direct/b"]["dt"], 0)
        self.assertEqual(gated[4]["processors"]["direct/a"]["dt"], .01)
        self.assertNotEqual(gated[4]["outputs"]["out-a"], gated[4]["outputs"]["out-b"])

    def test_pointer_parameters(self):
        doc = workspace(("a", "LS", {}, "鼠标 / 移动", dict(**mouse("speed", speed=500), bindingId="a")),
                        ("b", "RS", {}, "鼠标 / 移动", dict(**mouse("speed", speed=700), bindingId="b")))
        frames = [frame(0, axes=[32767, 0, 0, 32767]), frame(10, timer=True)]
        first = run(doc, frames)
        self.assertEqual(events(first)[0]["value"], [5, 7])
        doc["profiles"][0]["params"]["0|out|鼠标 / 移动"]["analogOutput"]["paths"]["xy"]["speed"] = 1000
        second = run(doc, frames)
        self.assertEqual(events(second)[0]["value"], [10, 7])
        self.assertEqual([f["outputs"]["b"] for f in first], [f["outputs"]["b"] for f in second])

    def test_preview_is_a_tap(self):
        sample = Path(__file__).parents[1] / "examples/trace.json"
        data = json.loads(sample.read_text(encoding="utf8"))
        trace = json.loads(subprocess.check_output([exe, "--trace", str(sample)]))
        frames = run(data["document"], data["frames"], False)
        self.assertEqual(events(trace["frames"]), events(frames))
        self.assertNotIn("inputs", frames[0])
        self.assertEqual(trace["frames"], run(data["document"], data["frames"]))


class Motion(unittest.TestCase):
    def test_pointer_modes_never_use_virtual_stick_calibration(self):
        for full in (1,360,36000):
            data=[gyro(0),gyro(10,y=90),frame(90,keys=[1]),frame(5010,timer=True)]
            def sample(mode):
                doc=one("陀螺仪","鼠标 / 移动",motion("简单",0),mouse(mode,counts=36000,full=full))
                return run(doc,data,issues=True)
            rejected=sample("speed")
            issue,=rejected["inspection"]["issues"]
            self.assertEqual((issue["code"],issue["reason"]),("incompatible","angle-required"))
            self.assertEqual(events(rejected["frames"]),[])
            view=sample("angle")
            self.assertEqual(view["inspection"]["issues"],[])
            self.assertEqual([e["value"] for e in events(view["frames"],"mouse/move")],[[90,0]])

    def test_gap_expires_rates_without_replaying_or_releasing_the_stick(self):
        doc=workspace(("aim","陀螺仪",motion("简单",0),"鼠标 / 移动",mouse(counts=36000)),
                      ("pad","陀螺仪",motion("简单",0),"Xbox / LS",{}),
                      ("walk","LS",{},"鼠标 / 移动",mouse("speed",speed=1000)))
        for epoch in (0,1):
            data=[gyro(0),gyro(10,y=90),frame(90,keys=[1]),
                  gyro(140,y=90,measurementNs=10000000,reportNs=140000000),
                  frame(1000,keys=[0]),frame(5000,timer=True),
                  gyro(5010,y=90,imuSegment=epoch),gyro(5020,y=90,imuSegment=epoch),frame(5030,stop=True)]
            trace=run(doc,data)
            self.assertEqual(events(trace),events(stream(dict(document=doc),data)))
            self.assertEqual([(e["atNs"]//1000000,e["value"]) for e in events(trace,"mouse/move")],
                             [(10,[90,0]),(5020,[90,0])])
            # A new report may repeat the current value. Only a fresh IMU
            # sample may keep it alive or reactivate it after expiry.
            transitions=[]
            for entry in edges(trace,"pad/xbox/LS"):
                if not transitions or transitions[-1][1]!=entry[1]:
                    transitions.append(entry)
            self.assertEqual(transitions,[(10,True),(260,False),(5010,True),(5030,False)])
        # The same mouse endpoint can still be driven by a held physical axis.
        data=[gyro(0,axes=[32767,0]),gyro(10,y=90,axes=[32767,0]),frame(1010,timer=True)]
        trace=run(doc,data)
        self.assertEqual(sum(e["value"][0] for e in events(trace,"mouse/move")),1100)
        self.assertEqual(edges(trace,"pad/xbox/LS")[-1],(260,False))

    def test_large_device_gap_even_if_host_is_not_idle(self):
        doc=profile(left)
        data=[gyro(0),gyro(10,z=90,measurementNs=5_000_000_000),frame(20,stop=True)]
        self.assertEqual(events(run(doc,data)),[])

    def test_three_algorithms_and_vertical_migration(self):
        for algo in ["Gravity-Ray", "AxisSpace", "AxisRay"]:
            doc = one("陀螺仪", "鼠标 / 移动", dict(motion=dict(mode="四元数", algorithm=algo)),
                      mouse(counts=36000, verticalPercent=50))
            for x, y, counts in [(180, 0, [0, 90]), (-180, 0, [0, -90]),
                                 (0, 90, [-90, 0]), (0, -90, [90, 0])]:
                frames = [gyro(0), gyro(10, x, y), frame(11, keys=[]), frame(15, timer=True),
                          gyro(20, x, y), gyro(21, x, y, measurementNs=20_000_000)]
                result = run(doc, frames)
                self.assertEqual([e["value"] for e in events(result)], [counts]*2, (algo, x, y))
                self.assertEqual(events(result), events(run(doc, frames, False)))
                self.assertEqual(only(result[-1], "processors")["samples"], 3)

    def test_measurement_interval_is_not_the_host_interval(self):
        doc = one("陀螺仪", "鼠标 / 移动", motion("简单", 0), mouse(counts=36000))
        frames = [gyro(0, measurementNs=0), gyro(120, y=90, measurementNs=80_000_000),
                  frame(121, timer=True), gyro(150, y=90, measurementNs=0, segment=1)]
        result = run(doc, frames)
        self.assertEqual([e["value"] for e in events(result)], [[720, 0]])
        self.assertEqual(only(result[-1], "processors")["dt"], 0)

    def test_pulse_deadline_and_independent_clocks(self):
        doc = profile(left)
        doc["profiles"][0]["operationInstances"]["lean"]["slots"]["4"]["hold"] = False
        frames = [gyro(0), gyro(100, z=600, measurementNs=40_000_000), frame(200, timer=True)]
        self.assertEqual(edges(run(doc, frames)), [(100, True), (140, False)])

    def test_stationary_pose_never_integrates_another_controllers_offset(self):
        doc=profile(left,right)
        op=doc["profiles"][0]["operationInstances"]["lean"]
        op["common"]=dict(motion=dict(mode="姿态",bias=[0,0,4]))
        for slot in op["slots"].values():
            slot.update(threshold=10,release=5,window=3,hold=True)
        self.assertFalse(edges(run(doc,[gyro(i*10) for i in range(401)],False)))
        frames=[gyro(i*10,z=4,gyroBiasDps=[0,0,4]) for i in range(401)]
        self.assertFalse(edges(run(doc,frames,False)))
        self.assertTrue(edges(run(doc,[gyro(i*10,z=4) for i in range(401)],False)))

    def test_sensor_chord_and_trigger_threshold(self):
        for member,values in (("陀螺仪",[(5,False),(6,True),(10,True)]),("LT",[(-200,False),(-1,False),(0,True)])):
            doc=one("A","键盘 / Q",dict(trigger="组合键",members=[member],order="held"))
            doc["profiles"][0]["controller"].update(ports=["A","B",member],gyro=True,accel=True)
            for value,expected in values:
                with self.subTest(member=member,value=value):
                    def sample(t,down):
                        args=dict(keys=[down,0])
                        if member=="LT":
                            return frame(t,axes=[0,0,0,0,value,-32768],**args)
                        return gyro(t,y=value,**args)
                    result=run(doc,[sample(0,0),sample(20,1),sample(40,0)],False)
                    self.assertEqual(edges(result),[(20,True),(40,False)] if expected else [])

    def test_bias_and_overrange(self):
        m = dict(mode="简单", bias=[0, 5, 0], stages=dict(space=dict(on=True, accel=True, gain=10)))
        doc = one("陀螺仪", "鼠标 / 移动", dict(motion=m), mouse(counts=36000))
        self.assertAlmostEqual(only(run(doc, [gyro(0, y=5)])[0], "processors")["planeDps"][0], 5)
        result = run(doc, [gyro(0,gyroBiasDps=[0,5,0]), gyro(10, y=2005,gyroBiasDps=[0,5,0])])
        self.assertAlmostEqual(only(result[1], "processors")["planeDps"][0], 20000)
        self.assertEqual(events(result)[0]["value"], [20000, 0])

    def test_raw_and_matched(self):
        doc = one("陀螺仪", "DSE / 陀螺仪", dict(motion=dict(mode="穿透", bias=[1, 2, 3])))
        raw = run(doc, [gyro(0, x=90, gyroBiasDps=[4, 0, 0], accel=[1, 2, 3]), frame(5, keys=[1]), frame(10, timer=True), frame(20, stop=True)])
        self.assertEqual(edges(raw), [(0, True), (20, False)])
        self.assertEqual(events(raw)[0]["accel"], [1, 2, 3])
        self.assertAlmostEqual(events(raw)[0]["gyroRadS"][0], math.pi/2)
        target = dict(analogOutput=dict(imuMode="match", space="world"))
        matched = run(one("LS", "DSE / 陀螺仪", out=target),
                      [frame(0, axes=[0, 0]), frame(10, axes=[32767, 0]), frame(15, timer=True)])
        self.assertEqual(len(events(matched)), 1)
        self.assertAlmostEqual(math.hypot(*events(matched)[0]["gyroRadS"]), math.pi, places=4)
        self.assertAlmostEqual(math.hypot(*events(matched)[0]["accel"]), 9.80665, places=4)



class Gestures(unittest.TestCase):
    def test_dedicated_arrows_as_keys_and_as_a_direction_group(self):
        names = ["↑", "→", "↓", "←"]
        usages = [82, 79, 81, 80]
        for name, usage in zip(names, usages):
            trace = run(one(dst="键盘 / "+name),
                        [frame(0,keys=[1]),frame(5,keys=[0]),frame(10,keys=[1]),frame(15,stop=True)])
            self.assertEqual(edges(trace,"keyboard/"+str(usage)),
                             [(0,True),(5,False),(10,True),(15,False)])
        doc = one("LS","键盘 / 方向组:%E2%86%91,%E2%86%92,%E2%86%93,%E2%86%90",
                  out=dict(keyDirections=names))
        axes = [[0,-32768],[32767,0],[0,32767],[-32768,0]]
        trace = run(doc,[frame(i*10,axes=v) for i,v in enumerate(axes)]+[frame(40,stop=True)])
        for i,usage in enumerate(usages):
            self.assertEqual(edges(trace,"keyboard/"+str(usage)),[(i*10,True),((i+1)*10,False)])

    def test_release_does_not_borrow_the_next_press(self):
        doc = one(inp=dict(trigger="松开", releaseMs=100))
        p = doc["profiles"][0]
        p["bindings"]["0"]["out"] += ["Xbox / LS", "鼠标 / 移动"]
        p["params"]["0|out|鼠标 / 移动"] = mouse("fixed", x=13, y=-2)
        result = run(doc, [frame(0, keys=[1]), frame(20, keys=[0]), frame(40, keys=[1]),
                           frame(120, timer=True), frame(130, stop=True)])
        self.assertEqual(edges(result, "keyboard/20"), [(20, True), (120, False)])
        self.assertEqual([e["value"] for e in events(result, "pad/xbox/LS")], [[1, 0], [1, 0], [0, 0]])
        self.assertEqual([e["value"] for e in events(result, "mouse/move")], [[13, -2]])
        self.assertTrue(only(result[1], "inputs")["rise"])
        self.assertFalse(only(result[2], "inputs")["rise"])
        self.assertTrue(only(result[3], "inputs")["fall"])

    def test_shared_gestures_and_chord(self):
        def mapping(slot, key):
            return slot, "A", dict(instanceId="hand", slotIds=[slot]), "键盘 / "+key, {}
        doc = workspace(mapping("tap", "Q"), mapping("long", "E"), mapping("pair", "R"))
        p = doc["profiles"][0]
        p["controller"]["ports"] = ["A", "B"]
        p["operationInstances"] = dict(hand=dict(kind="gestures", endpoint="A", common={},
            slots=dict(tap=dict(trigger="按下"), long=dict(trigger="长按", hold=300),
                       pair=dict(trigger="组合键", members=["B"], order="held"))))
        frames = [frame(0, keys=[1, 0]), frame(20, keys=[1, 1]), frame(40, keys=[1, 0]),
                  frame(450, keys=[0, 0])]
        result = run(doc, frames)
        self.assertEqual(edges(result, "keyboard/20"), [(0, True), (450, False)])
        self.assertEqual(edges(result, "keyboard/8"), [(300, True), (450, False)])
        self.assertEqual(edges(result, "keyboard/21"), [(20, True), (40, False)])
        self.assertEqual(only(result[-1], "processors")["samples"], 4)
        p["operationInstances"]["hand"]["common"]["exclusive"] = True
        self.assertFalse(events(run(doc, frames), "keyboard/20"))

    def test_double_click_and_repeat(self):
        clicks = [frame(i*30, keys=[v]) for i, v in enumerate([1, 0, 1, 0])]
        pulse = run(one(inp=dict(trigger="双击", doubleMs=150)), clicks)
        self.assertEqual(len(events(pulse)), 2)
        self.assertEqual(edges(pulse)[1][0]-edges(pulse)[0][0], 1)
        repeat = run(one(out=dict(repeat=True, hz=10)), [frame(0, keys=[1]), frame(150, keys=[0])])
        self.assertEqual(edges(repeat), [(0, True), (50, False), (100, True), (150, False)])
        wheel = run(one(dst="鼠标 / 滚轮下", out=dict(repeat=True, hz=10, notches=2)),
                    [frame(0, keys=[1]), frame(200, keys=[0])])
        self.assertEqual([e["notches"] for e in events(wheel)], [-2, -2])

    def test_last_owner_releases_and_one_toggle(self):
        doc = workspace(("one", "A", {}, "键盘 / Q", {}), ("two", "B", {}, "键盘 / Q", {}))
        p = doc["profiles"][0]
        p["controller"]["ports"] = ["A", "B"]
        frames = [frame(i, keys=keys) for i, keys in enumerate([[1,0],[1,1],[0,1],[0,0]])]
        self.assertEqual(edges(run(doc, frames)), [(0, True), (3, False)])
        doc = one(out=dict(latch=True))
        doc["profiles"][0]["bindings"]["0"]["in"].append("B")
        result = run(doc, frames + [frame(4, keys=[1,1]), frame(5, keys=[0,0]),
                                    frame(6, keys=[1,1]), frame(7, stop=True)])
        self.assertEqual(edges(result), [(0, True), (4, False), (6, True), (7, False)])


class Geometry(unittest.TestCase):
    def test_direction_button_to_unipolar_travel(self):
        for port in ("DSE / R2","Xbox / LT","DS4 / L2"):
            for i,key in enumerate("↑→↓←"):
                for mode in ("continuous","fixed"):
                    with self.subTest(key=key,port=port,mode=mode):
                        path = dict(mode=mode,x=100,limit=100)
                        settings = dict(analogOutput=dict(type="trigger",route="x",paths=dict(x=path)))
                        frames = [frame(0,hats=[1<<i]),frame(50,hats=[1<<i]),
                                  frame(80,hats=[0]),frame(90,stop=True)]
                        report = run(one(key,port,out=settings),frames)
                        self.assertEqual([e["value"] for e in events(report)],[[1,0],[1,0],[0,0]])

    def test_explicit_scalar_projection_and_reverse(self):
        frames = [frame(i, axes=v) for i, v in enumerate([[32767,0],[0,32767],[-32768,0],[0,-32768],[0,0]])]
        for route, rev, expected in [("x", False, 0), ("y", False, 1), ("x", True, 2), ("y", True, 3)]:
            path = dict(reverseX=rev, reverseY=rev)
            out = dict(analogOutput=dict(route=route, paths={route: path}))
            docs = [one("LS", "DSE / R2", out=out), one("→", "DSE / R2", out=out)]
            result = run(docs[0], frames)
            self.assertEqual([e["value"] for e in events(result)], [[int(i==expected),0] for i in range(5)])
            result = run(docs[1], [frame(0, hats=[2]), frame(10, hats=[0])])
            self.assertEqual(events(result)[0]["value"], [1, 0])
            self.assertEqual(events(result)[-1]["value"], [0, 0])
        report = run(one("LS", "DSE / R2"), frames, issues=True)
        self.assertEqual(report["inspection"]["issues"][0]["code"], "projection-required")
        self.assertFalse(events(report["frames"]))

    def test_overlap_custom_order_and_single_stick_sample(self):
        doc = one("LS", "键盘 / 方向组:H,J,K,L", dict(instanceId="move", slotIds=["up","right"]),
                  dict(keyDirections=["J","L","K","H"]))
        doc["profiles"][0]["operationInstances"] = dict(move=dict(kind="regions", endpoint="LS",
            common=dict(stickShape=dict(dead=[20], end=[75])),
            slots=dict(up=dict(kind="sector", start=300, width=120, direction=0),
                       right=dict(kind="sector", start=30, width=120, direction=2))))
        frames = [frame(0, axes=[1000,0]), frame(1, axes=[12000,-12000]),
                  frame(2, axes=[32767,0]), frame(3, axes=[0,0])]
        result = run(doc, frames)
        self.assertEqual(edges(result, "keyboard/13"), [(1, True),(2, False)])
        self.assertEqual(edges(result, "keyboard/15"), [(1, True),(3, False)])
        self.assertEqual(only(result[1])["directions"], 3)
        sample = only(result[1], "processors")
        self.assertLess(math.hypot(*sample["level"]), math.hypot(*sample["position"]))
        self.assertEqual(only(result[3], "processors")["samples"], 4)

    def test_disjoint_bands_and_stable_arbitration(self):
        doc = workspace(("first", "LS X", dict(instanceId="rail", slotIds=["low"]), "键盘 / Q", {}),
                        ("next", "LS X", dict(instanceId="rail", slotIds=["high"]), "键盘 / E", {}))
        doc["profiles"][0]["operationInstances"] = dict(rail=dict(kind="ranges", endpoint="LS X",
            common={}, slots=dict(low=dict(axisBand=[0,50]), high=dict(axisBand=[50,100]))))
        result = run(doc, [frame(i, axes=[n]) for i,n in enumerate([0,8192,16384,32767,0])])
        self.assertEqual(edges(result, "keyboard/20"), [(1, True), (2, False)])
        self.assertEqual(edges(result, "keyboard/8"), [(2, True), (4, False)])
        a = ("a", "A", {}, "Xbox / LS", mouse("fixed", x=50))
        b = ("b", "B", {}, "Xbox / LS", mouse("fixed", x=-50))
        for order in [(a,b),(b,a)]:
            doc = workspace(*order)
            doc["profiles"][0]["controller"]["ports"] = ["A","B"]
            result = run(doc, [frame(0, keys=[1,1]), frame(1, keys=[0,1]), frame(2, stop=True)])
            self.assertEqual([e["value"] for e in events(result)], [[.5,0],[-.5,0],[0,0]])

    def test_convert_before_comparing_mixed_sources(self):
        doc = one("LS", "Xbox / RS", out=dict(analogOutput=dict(route="x", paths=dict(x=dict(full=180)))))
        p = doc["profiles"][0]
        p["bindings"]["0"]["in"] += ["RS", "陀螺仪"]
        p["params"]["0|in|陀螺仪"] = motion("简单", 0)
        result = run(doc, [gyro(0, y=90, axes=[0,32767,24576,0]), gyro(10, y=90, axes=[0,32767,8192,0])])
        self.assertAlmostEqual(events(result)[0]["value"][0], 24576/32767)
        self.assertAlmostEqual(events(result)[1]["value"][0], .5)

    def test_angular_rate_never_uses_a_hidden_scalar_calibration(self):
        for port in ("Xbox / RT","DSE / L2","DS4 / R2"):
            for route in ("xy","x","y"):
                for full in (180,360,720):
                    out=dict(analogOutput=dict(type="trigger",route=route,paths={route:dict(full=full)}))
                    doc=one("陀螺仪",port,motion("简单",0),out)
                    report=run(doc,[gyro(0),gyro(10,y=90)],preview=False,issues=True)
                    self.assertEqual(report["inspection"]["issues"][0]["code"],"incompatible")
                    self.assertFalse(events(report["frames"]))

    def test_flick_counts_and_fractional_speed(self):
        turn = one("LS", "鼠标 / 移动", out=mouse(counts=3600,angleFlags=dict(turnMs=0)))
        result = run(turn, [frame(0, axes=[32767,0]), frame(10, axes=[32767,0]), frame(20, axes=[0,0])])
        self.assertEqual([e["value"] for e in events(result)], [[900,0]])
        speed = one(dst="鼠标 / 移动", out=mouse("speed", speed=100))
        frames = [frame(0,keys=[1])] + [frame(i, timer=True) for i in range(1,11)]
        result = run(speed, frames)
        self.assertEqual(result[0]["nextNs"], 4_000_000)
        self.assertEqual([e["value"] for e in events(result)], [[1,0]])


class DynamicRanges(unittest.TestCase):
    def test_flick_latches_without_restarting_and_does_not_change_travel(self):
        zone=dict(kind="ring",lo=90,hi=100,holdBand=[82.5,100])
        steps=[(85,0),(95,0),(85,0),(0,85),(0,79),(85,0),(95,0)]
        trace=run(DirectionTurn.doc(zone,turnMs=0),
                  [DirectionTurn.stick(i,round(x*327.67),round(y*327.67)) for i,(x,y) in enumerate(steps)],preview=False)
        self.assertEqual(DirectionTurn.moves(trace),[(1,900,0),(3,900,0),(6,900,0)])
        doc=one("LS","Xbox / LS",dict(stickRanges=[zone]))
        events_=events(run(doc,[frame(i,axes=[x,0]) for i,x in enumerate([31000,27200,27000,28000])]))
        self.assertEqual([e["down"] for e in events_],[True,True,False])
        self.assertAlmostEqual(events_[1]["value"][0],27200/32767)

    def test_segment_and_neutral_require_a_fresh_entry(self):
        docs=[one("LS","键盘 / E",dict(stickRanges=[dict(kind="ring",lo=90,hi=100,holdBand=[0,100])])),
              one("LS X","键盘 / E",dict(axisBand=[90,100],holdBand=[0,100]))]
        for doc in docs:
            data=[frame(i,axes=[x,0],segment=1 if i<2 else 2)
                  for i,x in enumerate([32000,28000,28000,32000,0,28000,32000,0])]
            self.assertEqual(edges(run(doc,data),"keyboard/8"),
                             [(0,True),(2,False),(3,True),(4,False),(6,True),(7,False)])

    def test_sector_requires_a_fresh_entry_after_leaving_its_angle(self):
        sector=dict(kind="sector",start=45,width=90,lo=90,hi=100,holdBand=[70,100])
        doc=one("LS","键盘 / E",dict(stickRanges=[sector]))
        steps=[[31000,0],[26000,0],[0,-26000],[26000,0],[31000,0],[0,0]]
        self.assertEqual(edges(run(doc,[frame(i,axes=v) for i,v in enumerate(steps)]),"keyboard/8"),
                         [(0,True),(2,False),(4,True),(5,False)])

    def test_overlap_each_slot_owns_its_latch_and_upper_boundary(self):
        doc=workspace(*[(slot,"LS",dict(instanceId="r",slotIds=[slot]),"键盘 / "+key,{})
                        for slot,key in [("one","Q"),("two","E")]])
        doc["profiles"][0]["operationInstances"]=dict(r=dict(kind="regions",endpoint="LS",common={},
            slots=dict(one=dict(kind="ring",lo=30,hi=60,holdBand=[20,85]),
                       two=dict(kind="ring",lo=70,hi=80,holdBand=[10,100]))))
        trace=run(doc,[frame(i,axes=[round(x*327.67),0]) for i,x in enumerate([25,40,65,72,88,55,15,0])])
        self.assertEqual(edges(trace,"keyboard/20"),[(1,True),(4,False),(5,True),(6,False)])
        self.assertEqual(edges(trace,"keyboard/8"),[(3,True),(7,False)])

    def test_scalar_signed_and_trigger(self):
        for name,sign in [("LS X",-1),("LT",1)]:
            doc=one(name,"键盘 / E",dict(axisBand=sorted([sign*90,sign*100]),holdBand=sorted([sign*82.5,sign*100])))
            steps=[frame(i,axes=[-round(x*327.67),0,0,0,round(x*655.35)-32768])
                   for i,x in enumerate([0,85,91,83,82,85,95,0])]
            self.assertEqual(edges(run(doc,steps),"keyboard/8"),[(2,True),(4,False),(6,True),(7,False)])

    def test_board_contact_handoff_rearms(self):
        doc=one("触摸板","Xbox / LS",dict(touchInput=[dict(area=dict(id="x"),op=dict(type="stick",id="s"))]))
        slot=dict(id="s",range=dict(kind="whole",lo=90,hi=100,holdBand=[70,100]))
        doc["profiles"][0]["touchBoard"]=dict(version=6,zones=[dict(id="x",input=dict(
            type="stick",slots=[slot],origin="fixed",reach="edge",dead=0))])
        data=[frame(i,touch=f) for i,f in enumerate([[[.98,.5,1]],[[.9,.5,1],[.9,.5,2]],
            [[.9,.5,2]],[[.97,.5,2]],[],[[.9,.5,2]]])]
        self.assertEqual(edges(run(doc,data),"pad/xbox/LS"),[(0,True),(1,True),(2,False),(3,True),(4,False)])

    def test_invalid_hold_never_becomes_a_static_range(self):
        for pair in ([45,95],[15,79],[-1,90],[0,101],[0],["x",100]):
            for doc in (one("LT","键盘 / Q",dict(axisBand=[40,80],holdBand=pair)),
                        DirectionTurn.doc(dict(kind="ring",lo=40,hi=80,holdBand=pair))):
                self.assertTrue(run(doc,[],issues=True)["inspection"]["issues"])


class DirectionTurn(unittest.TestCase):
    @staticmethod
    def doc(zone=None,counts=3600,**flags):
        settings=dict(stickRanges=[zone]) if zone else {}
        return one("RS","鼠标 / 移动",settings,mouse(counts=counts,angleFlags=flags))

    @staticmethod
    def stick(t,x=0,y=0,**kw):
        return frame(t,axes=[0,0,x,y],**kw)

    @staticmethod
    def moves(trace):
        return [(e["atNs"]//1_000_000,*e["value"]) for e in events(trace,"mouse/move")]

    @staticmethod
    def polar(t,r,deg,**kw):
        # Clockwise angle relative to right. One degree is ten counts.
        a=math.radians(deg)
        return DirectionTurn.stick(t,round(32767*r*math.cos(a)),round(32767*r*math.sin(a)),**kw)

    outer=dict(kind="ring",lo=90,hi=100,holdBand=[82.5,100])

    def test_inward_and_outward_follow_do_not_wait_for_confirmation(self):
        doc=self.doc(self.outer,turnMs=0)
        for ms in (1,4,8,16):
            for angle in (5,-5):
                with self.subTest(ms=ms,angle=angle):
                    path=[self.polar(0,1,0),self.polar(ms,.85,angle),self.polar(ms*2,1,0)]
                    trace=run(doc,path+[self.polar(ms*3,.8,angle),frame(120,timer=True)],preview=False)
                    moves=self.moves(trace)
                    self.assertEqual([t for t,_,_ in moves],[0,ms,ms*2])
                    self.assertAlmostEqual(moves[1][1],10*angle,delta=1)
                    self.assertEqual(sum(dx for _,dx,_ in moves),900)
                    self.assertEqual(trace[1]["nextNs"],0)
                    self.assertEqual(trace[3]["nextNs"],0)

    def test_follow_at_each_report_without_rearming(self):
        doc=self.doc(self.outer,turnMs=0)
        data=[self.polar(0,1,0),self.polar(4,.85,5),self.polar(5,.85,10),
              self.polar(9,.8,20),self.polar(10,.85,20),self.polar(14,1,0)]
        trace=run(doc,data)
        self.assertEqual(events(trace),events(stream(dict(document=doc),data)))
        moves=self.moves(trace)
        self.assertEqual([t for t,_,_ in moves],[0,4,5,14])
        for _,dx,_ in moves[1:3]:
            self.assertAlmostEqual(dx,50,delta=1)
        self.assertEqual(moves[-1][1],900)

    def test_deliberate_follow_preserves_unwrapped_angle_and_output_time(self):
        doc=self.doc(self.outer,turnMs=0)
        for start,end,ms,angle in ((1,1,4,5),(.93,1,4,-5),(1,.85,100,5),
                                   (1,.85,4,-45),(1,.997,1,5),(1,.85,4,160),(1,.85,4,15)):
            with self.subTest(start=start,end=end,ms=ms,angle=angle):
                moves=self.moves(run(doc,[self.polar(0,start,0),self.polar(ms,end,angle)]))
                self.assertEqual([t for t,_,_ in moves],[0,ms])
                self.assertAlmostEqual(moves[1][1],10*angle,delta=1)
        # A gradual clockwise crossing of up must not become a full spin.
        data=[self.polar(i*4,1-i*.0005,-100+i) for i in range(21)]
        moves=self.moves(run(doc,data+[frame(150,timer=True)]))
        self.assertAlmostEqual(sum(x for _,x,_ in moves),100,delta=1)

    def test_return_does_not_cancel_in_flight_flick_or_rearm_inside_hold_band(self):
        doc=self.doc(self.outer,turnMs=100)
        trace=run(doc,[self.polar(0,1,0),self.stick(4,27800,0),
                       self.stick(9),frame(100,timer=True)])
        self.assertEqual(sum(x for _,x,_ in self.moves(trace)),900)
        self.assertEqual(trace[-1]["nextNs"],0)

    def test_follow_conserves_angles_and_stops_on_release_at_different_report_rates(self):
        doc=self.doc(self.outer,turnMs=0)
        for step_us in (125,250,500,1000,2000,4000,8000,16000):
            with self.subTest(step_us=step_us):
                # The same 16 ms path from full deflection to 85%, drifting 5°.
                path=[dict(self.polar(0,1-.15*t/16000,5*t/16000),atNs=t*1000)
                      for t in range(0,16001,step_us)]
                # A real exit drops only the remaining smoothing tail.
                exit_frame=dict(self.stick(0),atNs=(16000+step_us)*1000)
                released=run(doc,path+[exit_frame,frame(100,timer=True)])
                self.assertEqual(released[-2]["nextNs"],0)
                self.assertEqual(only(released[-1])["counts"][0],0)
                self.assertTrue(all(e["atNs"]<=exit_frame["atNs"] for e in events(released,"mouse/move")))
                held=run(doc,path+[frame(100,timer=True)])
                self.assertAlmostEqual(sum(x for _,x,_ in self.moves(held)),950,delta=1)

    def test_signed_noise_does_not_integrate_while_active(self):
        # One step of a Cartesian stick at an oblique bearing. Vary the
        # control-report clock, not the number of IMU samples or timer wakes.
        for x,y,lo,step,us in [(109,31,89,1,1000),(109,-31,89,1,1000),(74,20,60,1,1000),
                               (109,31,82.5,3,4000),(109,31,82.5,1,125),(109,31,82.5,1,2000)]:
            with self.subTest(x=x,y=y,interval=us):
                doc=self.doc(dict(self.outer,holdBand=[lo,100]))
                def read(t,k):
                    return dict(self.stick(0,round(k*32767/127),round(y*32767/127)),atNs=t*1000)
                path=[read(0,120),read(110000,x),read(190000,x)]
                for i in range(30):
                    t=200000+i*25000
                    path.extend([read(t,x),read(t+us,x+step),read(t+2*us,x+step),read(t+3*us,x)])
                path.extend([read(960000,x),frame(1050,timer=True)])
                trace=run(doc,path)
                self.assertTrue(all(only(q,"inputs")["active"] for q in trace))
                self.assertAlmostEqual(sum(only(q)["counts"][0] for q in trace[3:]),0,delta=.0001)
                self.assertLessEqual(abs(sum(dx for t,dx,_ in self.moves(trace) if t>=200)),1)
                self.assertEqual(trace[-1]["nextNs"],0)

    def test_small_follow_has_no_extra_delay_or_tail_after_release(self):
        doc=self.doc(self.outer,turnMs=0)
        for deg in (1,-1):
            path=[self.polar(0,1,0),self.polar(4,.85,deg)]
            dense=run(doc,path+[frame(t,timer=True) for t in range(5,101)])
            sparse=run(doc,path+[frame(100,timer=True)])
            value=lambda tr:sum(only(q)["counts"][0] for q in tr[1:])
            self.assertAlmostEqual(only(dense[2])["counts"][0],10*deg/64,delta=.001)
            self.assertAlmostEqual(value(dense),10*deg,delta=.05)
            self.assertAlmostEqual(value(sparse),value(dense),delta=.0001)
            self.assertEqual(dense[65]["nextNs"],0)
            for stop in (self.stick(6),frame(6,stop=True),self.stick(6,segment=2)):
                tr=run(doc,path+[stop,frame(100,timer=True)])
                self.assertEqual(self.moves(tr),[(0,900,0)])
                self.assertEqual(tr[-1]["nextNs"],0)

    def test_hold_band_does_not_repeat_a_flick_and_quick_reentry_still_works(self):
        doc=self.doc(self.outer)
        data=[self.polar(0,.95,0),frame(100,timer=True)]
        data+=[self.polar(t,r,0) for t,r in enumerate((.889,.901,.824,.826,.824,.899,.91,.81),101)]
        trace=run(doc,data+[frame(240,timer=True)])
        self.assertEqual([q["atNs"]//1_000_000 for q in trace if only(q,"inputs")["rise"]],[0,107])
        self.assertEqual(sum(dx for _,dx,_ in self.moves(trace)),1800)

    def test_smoothing_cannot_cross_layers(self):
        doc=self.doc(self.outer,turnMs=0)
        p=doc["profiles"][0]
        p["controller"]["ports"]=["RS","LT"]
        p["behaviorLayers"]=[dict(id="scope",name="开镜",port="LT",mode="hold",threshold=20,
            rows={"a":{"in":["RS"],"out":["Xbox / LS"]}})]
        data=[frame(t,axes=[0,0,x,y,lt]) for t,x,y,lt in
              [(0,32767,0,-32768),(4,27800,300,-32768),(6,27800,300,32767)]]
        trace=run(doc,data+[frame(150,timer=True)])
        self.assertEqual(self.moves(trace),[(0,900,0)])
        self.assertTrue(events(trace,"pad/xbox/LS"))

    def test_direction_changes_once_per_report_and_keeps_every_imu_sample(self):
        doc=self.doc(self.outer,turnMs=0)
        p=doc["profiles"][0]
        p["bindings"]["0"]["in"].append("陀螺仪")
        p["params"]["0|in|陀螺仪"]=motion("简单",0)
        p["controller"].update(ports=["RS","陀螺仪"],gyro=True)
        # Two gyro samples per report. Host timing deliberately contradicts
        # the two hardware clocks, and a timer is inserted between reports.
        for arrival,gap in ((100,4),(4,100)):
            samples=[(0,1,0,0),(1,1,0,0),(arrival,.85,5,gap),(arrival+1,.85,5,gap)]
            data=[self.polar(t,r,a,reportNs=(125+report)*1_000_000,
                             measurementNs=(200+2*i)*1_000_000,gyroDps=[100,100,0])
                  for i,(t,r,a,report) in enumerate(samples)]
            data.insert(2,frame(2,timer=True))
            self.assertEqual(self.moves(run(doc,data)),[(0,900,0),(1,2,2),(arrival,51,2),(arrival+1,2,2)])

    def test_switching_direction_source_preserves_one_angular_path(self):
        doc=self.doc(turnMs=0)
        p=doc["profiles"][0]
        p["bindings"]["0"]["in"].append("LS")
        p["controller"]["ports"]=["RS","LS"]
        data=[frame(0,axes=[20000,0,32767,0]),frame(4,axes=[27800,2500,19000,0])]
        self.assertEqual(self.moves(run(doc,data)),[(0,900,0),(4,51,0)])

        # Switching the dominant input at the same angle cannot double-count it.
        switch=[frame(0,axes=[0,0,32767,0]),frame(4,axes=[0,0,27800,2780]),
                frame(5,axes=[30000,3000,0,0]),frame(100,timer=True)]
        self.assertEqual(self.moves(run(doc,switch)),[(0,900,0),(4,57,0)])

    def test_long_inward_path_wraps_smoothing_window_without_lost_angles(self):
        doc=self.doc(dict(self.outer,holdBand=[40,100]),turnMs=0)
        # Four control reports per ms for 80 ms, then let the timer catch up.
        path=[dict(self.polar(0,1-i*.0015,i*.025),atNs=i*250000) for i in range(321)]
        trace=run(doc,path+[frame(200,timer=True)])
        self.assertGreater(sum(x for t,x,_ in self.moves(trace) if 0<t<=80),0)
        self.assertAlmostEqual(sum(only(f)["counts"][0] for f in trace),980,delta=.1)
        self.assertEqual(trace[-1]["nextNs"],0)

    def test_touch_stick_follows_immediately_and_stops_on_lift(self):
        doc=one("触摸板","鼠标 / 移动",dict(touchInput=[dict(area=dict(id="x"),op=dict(type="stick",id="s"))]),
                mouse(counts=3600,angleFlags=dict(turnMs=0)))
        slot=dict(id="s",range=self.outer)
        doc["profiles"][0]["touchBoard"]=dict(version=6,zones=[dict(id="x",input=dict(
            type="stick",slots=[slot],origin="fixed",reach="edge",dead=0))])
        data=[frame(i*4,touch=[[x,y,1]]) for i,(x,y) in enumerate([(.99,.5),(.925,.54),(.925,.615)])]
        self.assertEqual(self.moves(run(doc,data+[frame(90,timer=True)])),[(0,900,0),(4,30,0),(8,56,0)])
        release=data[:2]+[frame(8,touch=[]),frame(90,timer=True)]
        self.assertEqual(self.moves(run(doc,release)),[(0,900,0),(4,30,0)])

    def test_range_owns_both_edges_and_reentry(self):
        t=self.stick
        frames=[t(0,10000),t(10,20000),t(20,24000),t(25,32767),t(30,20000),t(40),t(45,23000)]
        for kind in ("whole","ring","inner","outer"):
            doc=self.doc(dict(kind=kind,lo=50,hi=75),turnMs=0)
            self.assertEqual(self.moves(run(doc,frames)),[(10,900,0),(30,900,0),(45,900,0)])
        for zone in (None,dict(kind="whole"),dict(kind="ring",lo=0,hi=100)):
            doc=self.doc(zone,turnMs=0)
            self.assertEqual(self.moves(run(doc,[t(0),t(1,3000),t(2,15000)])),[(1,900,0)])

    def test_default_progress_release_and_sparse_wake(self):
        doc=one("RS","鼠标 / 移动",out=mouse(counts=3600))
        steps=[self.stick(0,30000),self.stick(50),frame(100,timer=True),frame(200,timer=True)]
        trace=run(doc,steps,preview=False)
        self.assertEqual(self.moves(trace),[(50,675,0),(100,225,0)])
        self.assertEqual([f["nextNs"] for f in trace],[4_000_000,54_000_000,0,0])
        self.assertEqual(events(stream(dict(document=doc),steps)),events(trace))
        for duration,gap in ((9,1),(50,4),(70,4),(123,19),(123,123),(300,7)):
            trace=run(self.doc(turnMs=duration),[steps[0]]+[frame(t,timer=True) for t in range(gap,duration,gap)]+[frame(duration,timer=True)])
            self.assertEqual(sum(x for _,x,_ in self.moves(trace)),900)
            self.assertEqual(trace[-1]["nextNs"],0)

    def test_exponent_times_the_first_bearing(self):
        t=self.stick
        for x,y,exponent,ms,counts in ((32767,0,1,50,900),(-32768,0,1,50,-900),
                                       (32767,-32768,1,25,450),(32767,0,2,25,900),
                                       (0,32767,2,100,1800)):
            with self.subTest(x=x,y=y,exponent=exponent):
                doc=self.doc(timeExponent=exponent)
                trace=run(doc,[t(0,x,y),frame(ms,timer=True),frame(300,timer=True)])
                self.assertEqual(self.moves(trace),[(ms,counts,0)])
                self.assertEqual(trace[1]["nextNs"],0)
        self.assertEqual(run(self.doc(timeExponent=1),[t(0,0,-32768)])[0]["nextNs"],0)
        self.assertEqual(self.moves(run(self.doc(turnMs=0,timeExponent=2),[t(0,32767)])),[(0,900,0)])

    def test_fractional_turn_deadline_and_validation(self):
        doc=self.doc(timeExponent=.5)
        trace=run(doc,[self.stick(0,32767),frame(70,timer=True),frame(71,timer=True)])
        self.assertEqual(trace[1]["nextNs"],70_710_678)
        self.assertEqual(trace[2]["nextNs"],0)
        self.assertEqual(sum(x for _,x,_ in self.moves(trace)),900)
        inspection=run(doc,[],issues=True)["inspection"]
        self.assertEqual(inspection["actions"][0]["outputs"][0]["timeExponent"],.5)
        for value in (-.01,2.01,"1",None):
            self.assertTrue(run(self.doc(timeExponent=value),[],issues=True)["inspection"]["issues"])

    def test_exponent_is_independent_of_follow_and_gain(self):
        t=self.stick
        steps=[t(0,32767),t(25,0,32767),frame(50,timer=True)]
        doc=self.doc(timeExponent=1)
        self.assertEqual(self.moves(run(doc,steps)),[(25,1575,0),(50,225,0)])
        self.assertEqual(self.moves(run(self.doc(timeExponent=1,followTurn=False),steps)),[(25,675,0),(50,225,0)])
        path=doc["profiles"][0]["params"]["0|out|鼠标 / 移动"]["analogOutput"]["paths"]["xy"]
        path.update(viewRoute="split",scaleX=200,scaleY=50)
        steps=[t(0,32767),t(25),frame(50,timer=True)]
        self.assertEqual(self.moves(run(doc,steps)),[(25,1350,0),(50,450,0)])

    def test_range_gates_shaped_travel_without_rescaling(self):
        for kind in ("whole","ring"):
            zone=dict(kind=kind,lo=50,hi=75)
            doc=one("LS","Xbox / LS",dict(stickRanges=[zone]))
            trace=run(doc,[frame(t,axes=[v,0]) for t,v in enumerate([10000,19660,32767])])
            self.assertEqual(edges(trace),[(1,True),(2,False)])
            self.assertAlmostEqual(events(trace)[0]["value"][0],19660/32767)
            doc=self.doc(zone,turnMs=0)
            doc["profiles"][0]["params"]["0|in|RS"]["stickShape"]=dict(on=True,form="圆形",dead=[20,0],end=[95,0])
            trace=run(doc,[self.stick(t,v) for t,v in enumerate([18000,20000,30000,21000])])
            self.assertEqual(self.moves(trace),[(1,900,0),(3,900,0)])

    def test_restart_follow_and_no_snap(self):
        t=self.stick
        frames=[t(0,32767),t(50,0,32767),frame(100,timer=True)]
        self.assertEqual(self.moves(run(self.doc(),frames)),[(50,1575,0),(100,225,0)])
        self.assertEqual(self.moves(run(self.doc(followTurn=False),frames)),[(50,675,0),(100,225,0)])
        frames=[t(0,32767),t(25),t(50,-32768),frame(150,timer=True)]
        # The earlier 0.75 count remains in the shared mouse accumulator.
        self.assertEqual(self.moves(run(self.doc(),frames)),[(25,393,0),(150,-899,0)])
        frames=[t(0,-5000,-30000),t(8,5000,-30000)]
        initial,sweep=self.moves(run(self.doc(turnMs=0),frames))
        self.assertAlmostEqual(initial[1],-94.62,delta=1)
        # Whole counts retain a signed remainder from the first movement.
        self.assertEqual(initial[1]+sweep[1],94)

    def test_reentry_replaces_unfinished_turn_before_advancing_it(self):
        # Only the previous report's position is visible when the next
        # flick starts. Do not complete another interval in the old direction.
        for period in (1,2,3,4,8):
            for sign in (1,-1):
                with self.subTest(period=period,sign=sign):
                    doc=self.doc(self.outer,turnMs=100)
                    frames=[self.stick(t,sign*32767 if t<30 else 0) for t in range(0,48,period)]
                    frames.extend([self.stick(48,-sign*32767),frame(148,timer=True)])
                    trace=run(doc,frames)
                    self.assertEqual(events(trace),events(run(doc,frames,preview=False)))
                    self.assertEqual(events(trace),events(stream(dict(document=doc),frames)))
                    dx=[only(q)["counts"][0] for q in trace]
                    self.assertAlmostEqual(sum(dx[:-2]),sign*900*(1-((52+period)/100)**2))
                    self.assertEqual(dx[-2],0)
                    self.assertEqual(dx[-1],-sign*900)
                    self.assertEqual(trace[-1]["nextNs"],0)

    def test_reentry_keeps_emitted_timer_ticks_but_not_the_unsent_tail(self):
        # With exponent 1 a 90 degree flick lasts 50 ms. A second flick
        # can arrive exactly at that deadline, including a zero-degree one.
        doc=self.doc(self.outer,followTurn=False,timeExponent=1)
        for x,y,expected in [(32767,0,900),(0,-32768,0),(-32768,0,-900)]:
            path=[self.stick(0,32767),self.stick(20),frame(40,timer=True),
                  self.stick(50,x,y),frame(100,timer=True)]
            trace=run(doc,path)
            dx=[only(q)["counts"][0] for q in trace]
            self.assertAlmostEqual(sum(dx[:3]),864)
            self.assertEqual(dx[3],0)
            self.assertEqual(dx[4],expected)
            self.assertEqual(trace[-1]["nextNs"],0)

    def test_reentry_preserves_gyro_on_the_same_mouse_route(self):
        doc=self.doc(self.outer)
        p=doc["profiles"][0]
        p["bindings"]["0"]["in"].append("陀螺仪")
        p["params"]["0|in|陀螺仪"]=motion("简单",0)
        p["controller"].update(ports=["RS","陀螺仪"],gyro=True)
        data=[gyro(t,y=100,axes=[0,0,x,0]) for t,x in
              [(0,32767),(30,0),(45,0),(48,-32768)]]
        tr=run(doc,data+[frame(148,timer=True)])
        self.assertAlmostEqual(only(tr[3])["counts"][0],3)
        self.assertAlmostEqual(only(tr[4])["counts"][0],-900)

    def test_small_sweeps_use_elapsed_time_even_with_extra_samples(self):
        t=self.stick
        frames=[t(0,0,-30000),t(8,500,-30000)]
        for extra in ([],[t(8,500,-30000),frame(16,timer=True),t(20,500,-30000)]):
            trace=run(self.doc(counts=36000),frames+extra+[frame(40,timer=True),frame(72,timer=True)])
            self.assertEqual(sum(x for at,x,_ in self.moves(trace) if at<=40),47)
            self.assertEqual(sum(x for _,x,_ in self.moves(trace)),95)
            self.assertEqual(trace[-1]["nextNs"],0)

    def test_imu_keeps_its_own_clock_in_same_action(self):
        doc=self.doc()
        p=doc["profiles"][0]
        p["bindings"]["0"]["in"].append("陀螺仪")
        p["params"]["0|in|陀螺仪"]=motion("简单",0)
        p["controller"].update(ports=["RS","陀螺仪"],gyro=True)
        frames=[gyro(t,y=100,axes=[0,0,32767,0]) for t in (0,10)]+[frame(t,timer=True) for t in (50,100)]
        self.assertEqual(self.moves(run(doc,frames)),[(10,181,0),(50,504,0),(100,225,0)])
        # Only RS is configured on the other layer. Both the old flick tail
        # and the old gyro must stop at the switch.
        doc["actionIds"].append("walk")
        doc["names"].append("移动")
        p["controller"]["ports"].append("LT")
        p["behaviorLayers"]=[dict(id="scope",name="开镜",port="LT",mode="hold",threshold=20,
            rows={"walk":{"in":["RS"],"out":["Xbox / LS"]}})]
        frames=[gyro(t,y=100,axes=[0,0,32767,0,32767 if t else -32768]) for t in (0,10,20)]
        trace=run(doc,frames+[frame(100,timer=True)])
        self.assertEqual(self.moves(trace),[])
        self.assertTrue(events(trace,"pad/xbox/LS"))

    def test_cancellation_and_invalid_duration(self):
        doc=self.doc()
        for stop in (frame(5,stop=True),self.stick(5,segment=8)):
            trace=run(doc,[self.stick(0,32767),stop,frame(150,timer=True)])
            self.assertFalse(events(trace))
            self.assertEqual(trace[1]["nextNs"],0)
        p=doc["profiles"][0]
        p["controller"]["ports"]=["RS","LT"]
        p["behaviorLayers"]=[dict(id="scope",name="开镜",port="LT",mode="hold",threshold=20,
            rows={"a":{"in":["RS"],"out":["Xbox / LS"]}})]
        trace=run(doc,[frame(0,axes=[0,0,32767,0,-32768]),frame(10,axes=[0,0,32767,0,32767]),frame(100,timer=True)])
        self.assertFalse(self.moves(trace))
        self.assertEqual(trace[1]["nextNs"],0)
        for ms in (-1,301,"100",1.5):
            self.assertTrue(run(self.doc(turnMs=ms),[],issues=True)["inspection"]["issues"])


class Boundaries(unittest.TestCase):
    def test_segment_change_resets_latch_and_clocks(self):
        doc = one(out=dict(latch=True))
        result = run(doc,[frame(0,keys=[1],segment=1), frame(5,keys=[0]),
                          frame(8,keys=[0],measurementNs=0,segment=2), frame(9,stop=True)])
        self.assertEqual(edges(result), [(0,True), (8,False)])
        with self.assertRaises(ValueError):
            run(doc, [frame(5),frame(4)])
        with self.assertRaises(ValueError):
            run(doc, [frame(5),frame(6,measurementNs=0)])
        with self.assertRaises(ValueError):
            run(doc, [frame(5,axes=[32768])])

    def test_native_touch_and_keyboard_share_one_action(self):
        doc = one()
        doc["profiles"][0]["bindings"]["0"]["out"].append("DSE / 触摸板")
        result = run(doc, [frame(0, keys=[1])], issues=True)
        self.assertFalse(result["inspection"]["issues"])
        emitted = result["frames"][0]["events"]
        self.assertEqual(len(emitted), 2)
        panel = next(e for e in emitted if e["target"] == "pad/dse/touch")
        self.assertEqual(panel["touch"], [dict(id=0, slot=0, x=.5, y=.5)])



class EditedWorkspace(unittest.TestCase):
    def edit(self, **request):
        with tempfile.TemporaryDirectory() as d:
            path = Path(d) / "request.json"
            path.write_text(json.dumps(request, ensure_ascii=False), encoding="utf8")
            return json.loads(subprocess.check_output([exe, "--edit", str(path)]))

    def test_edit_undo_and_recompile(self):
        request = json.loads((Path(__file__).parents[1]/"examples/trace.json").read_bytes())
        doc, frames = request["document"], request["frames"]
        before = run(doc, frames)
        result = self.edit(id="setup", expected=0, document=doc, commands=[
            dict(op="instance", instance="lean", slot="4", settings={"threshold": 80})])
        after = run(result["document"], frames)
        self.assertTrue(events(before, "keyboard/20"))
        self.assertFalse(events(after, "keyboard/20"))
        self.assertEqual(events(before, "keyboard/8"), events(after, "keyboard/8"))
        self.assertEqual(events(before, "mouse/move"), events(after, "mouse/move"))
        self.assertEqual(result["affected"], [doc["actionIds"][1]])
        undo = self.edit(id="back", expected=result["revision"], state=result["state"], undo="setup")
        self.assertEqual(run(undo["document"], frames), before)

    def test_history_and_unique_choice_execute_after_edit(self):
        data = json.loads((Path(__file__).parents[1]/"examples/edit.json").read_bytes())
        result = self.edit(**data)
        doc = result["document"]
        self.assertEqual(len(result["pending"]), 2)
        doc["profiles"][0]["controller"]["ports"] = ["A", "B", "X", "Y"]
        report = run(doc,[frame(0, keys=[1,1,1,1]),frame(714,timer=True),frame(715,timer=True),
                          frame(800,stop=True)], issues=True)
        self.assertEqual(edges(report["frames"], "keyboard/14"), [(715,True),(800,False)])
        self.assertEqual(edges(report["frames"], "mouse/1"), [(0,True),(800,False)])
        self.assertFalse(events(report["frames"], "keyboard/8"))


class Isolation(unittest.TestCase):
    def test_motion_curves_and_flat_axis_do_not_leak(self):
        doc = profile(aim, left, right)
        params = doc["profiles"][0]
        params["operationInstances"]["lean"]["common"]["motion"]["stages"]["flat"] = dict(
            on=True, shape="逐轴", dead=5, y=10, accel=True, accelAxis="X", startGain22=2,
            gain=2, otherAccelCurves=dict(Y=dict(startGain22=3, gain=3)))
        frames = [gyro(0), gyro(10, x=8, y=15, z=-40), gyro(20, x=20, y=2, z=40)]
        trace = run(doc, frames)
        for i, expect in enumerate([[0,30,-80],[60,0,80]],1):
            rates = trace[i]["processors"]["instance/lean"]["postureDps"]
            for rate, expected in zip(rates, expect):
                self.assertAlmostEqual(rate, expected)
        self.assertEqual(events(trace, "mouse/move"), events(run(profile(aim),frames), "mouse/move"))

    def test_distinct_response_curves_on_same_stick(self):
        a = ("a", "LS", {}, "Xbox / RS", dict(**mouse("continuous", nodes=[dict(x=.5,y=.25)]),
                                               bindingId="low"))
        b = ("b", "LS", {}, "Xbox / RS", dict(**mouse("continuous", nodes=[dict(x=.5,y=.75)]),
                                               bindingId="high"))
        frames = [frame(0,axes=[-16384,0]),frame(10,stop=True)]
        report = run(workspace(a,b),frames)
        self.assertEqual(2, len(report[0]["processors"]))
        self.assertEqual(report[0]["outputs"]["low"]["pad"]["value"], [-.25,0])
        self.assertEqual(report[0]["outputs"]["high"]["pad"]["value"], [-.75,0])
        self.assertEqual([e["value"] for e in events(report)], [[-.75,0],[0,0]])
        self.assertEqual(events(report),events(run(workspace(b,a),frames)))


def desktop_document():
    # Native edit(view=editor) of the real WebView self-test's mixed-orbit.json.
    # Keep all six profiles and the history, including inactive touch siblings.
    return json.loads((Path(__file__).parent/"fixtures/mixed-orbit.json").read_bytes())


def stream(request,frames):
    # Exercise the same public handle used by both desktop instruments and
    # the no-injection recorder, without loading the official frontend.
    args=[c.c_void_p,c.c_uint32,c.c_void_p,c.c_uint32]
    lib.fi_preview_open_v1.argtypes=args
    lib.fi_preview_open_v1.restype=c.c_void_p
    lib.fi_preview_step_v1.argtypes=[c.c_void_p,*args]
    lib.fi_preview_step_v1.restype=c.c_void_p
    lib.fi_preview_close_v1.argtypes=[c.c_void_p]
    lib.fi_preview_close_v1.restype=None

    def call(fn,doc,*prior):
        data=json.dumps(doc,ensure_ascii=False).encode()
        error=c.create_string_buffer(1024)
        value=fn(*prior,data,len(data),error,len(error))
        if not value:
            raise ValueError(error.value.decode())
        return value

    handle=call(lib.fi_preview_open_v1,request)
    results=[]
    try:
        for step in frames:
            reply=call(lib.fi_preview_step_v1,dict(step,preview=True),handle)
            try:
                results.append(json.loads(lib.fi_review_json_v1(reply)))
            finally:
                lib.fi_review_close_v1(reply)
    finally:
        lib.fi_preview_close_v1(handle)
    return results


class Instruments(unittest.TestCase):
    def test_stage_meter_matches_executing_graph(self):
        frames=[gyro(0),gyro(10,y=2005),gyro(25,x=30,z=300),gyro(25,x=10),gyro(50)]
        for mode in ["简单","四元数","穿透","姿态"]:
            raw=mode=="穿透"
            m=dict(mode=mode,bias=[0,5,0],stages=dict(space=dict(on=True,accel=True,gain=10),
                                                     flat=dict(on=True,dead=4)))
            if mode=="姿态":
                m["gestures"]={"4":dict(hold=True,threshold=4,release=1,window=3)}
            settings={"motion":m}
            trace=stream(dict(observe=dict(port="陀螺仪",settings=settings)),frames)
            doc=one("陀螺仪","DSE / 陀螺仪" if raw else "键盘 / Q" if mode=="姿态" else "鼠标 / 移动",
                    settings,{} if raw or mode=="姿态" else mouse(counts=36000))
            for sample,live in zip(trace,run(doc,frames),strict=True):
                self.assertFalse(sample["events"] or sample["outputs"])
                self.assertEqual(only(sample,"processors"),only(live,"processors"))
                a,b=only(sample,"inputs"),only(live,"inputs")
                a.pop("owner")
                b.pop("owner")
                self.assertEqual(a,b)
            if raw:
                self.assertEqual(only(trace[1],"processors")["spaceDps"],[0,2005,0])
            if mode=="姿态":
                self.assertTrue(only(trace[2],"inputs")["held"])

    def test_gated_preview(self):
        params=dict(motion=dict(mode="简单",activation=dict(mode="hold",members=["HidButton1"])))
        observe=dict(port="陀螺仪",settings=params,profile=dict(controller=dict(ports=["陀螺仪","HidButton1"])))
        trace=stream(dict(observe=observe),[gyro(t,y=55,keys=[down]) for t,down in enumerate([0,1,1,0])])
        self.assertEqual([only(f,"processors")["enabled"] for f in trace],[False,True,True,False])
        self.assertFalse(events(trace))


class ContinuousContacts(unittest.TestCase):
    def test_overlapping_regions_choose_independently(self):
        rows=[("left","LS",0),("right","RS",40)]
        doc=workspace(*[(name,"触摸板",dict(touchInput=[dict(area=dict(id=name),
            op=dict(type="position",id=name))]),"Xbox / "+port,{}) for name,port,_ in rows])
        doc["profiles"][0]["touchBoard"]=dict(version=6,overlap=True,zones=[
            dict(id=name,x=x,w=60,input=dict(id=name,type="position",outside="stop")) for name,_,x in rows])
        # Both owners move into the overlap. Stop on leaving releases only the
        # left owner. The remaining finger can then control both zones.
        frames=[frame(0,touch=[[.12,.5,7],[.88,.5,3]]),
                frame(50,touch=[[.56,.5,3],[.44,.5,7]]),
                frame(100,touch=[[.80,.5,7],[.56,.5,3]]),
                frame(150,touch=[]),frame(200,stop=True)]
        trace=run(doc,frames)
        self.assertEqual(events(trace),events(stream(dict(document=doc),frames)))
        for name,expected in (("LS",[-.6,7/15,13/15]),("RS",[.6,-7/15,-7/15])):
            output=events(trace,"pad/xbox/"+name)
            self.assertEqual(edges(trace,"pad/xbox/"+name),[(0,True),(50,True),(100,True),(150,False)])
            for e,value in zip(output[:-1],expected,strict=True):
                self.assertAlmostEqual(e["value"][0],value,places=5)

    def test_report_order_and_handoff(self):
        # Percent coordinates, stick displacement in pad widths, speed in widths/s.
        samples=json.loads(Path(__file__).with_name("contact-ownership.json").read_text())
        for mode in ("position","stick","delta"):
            for surface in ([False,True] if mode=="position" else [False]):
                row=dict(area=dict(id="strip"),op=dict(type=mode,id="all"))
                port="DSE / 触摸板" if surface else "Xbox / LS"
                out=dict(touchOutput=dict(mode="move",move="absolute")) if surface else {}
                doc=one("触摸板",port,dict(touchInput=[row]),out)
                config=row["op"] if mode=="position" else dict(type=mode,dead=0,radius=100,
                    origin="any",span="width",guard=0,slots=[dict(id="all",range=dict(kind="whole",lo=0,hi=100))])
                doc["profiles"][0]["touchBoard"]=dict(version=6,zones=[dict(id="strip",input=config)])
                frames=[frame(s["ms"],touch=[[x/100,.5,i] for x,i in s["contacts"]]) for s in samples]
                trace=run(doc,frames)
                self.assertEqual(events(trace),events(stream(dict(document=doc),frames)))
                reverse=[dict(f,touch=f["touch"][::-1]) for f in frames]
                self.assertEqual(events(trace),events(run(doc,reverse)))
                for s,f in zip(samples,trace,strict=True):
                    with self.subTest(mode=mode,port=port,t=s["ms"]):
                        e=f["events"][-1] if f["events"] else None
                        if not s["contacts"]:
                            self.assertFalse(e and e["down"])
                        elif surface:
                            self.assertAlmostEqual(e["touch"][0]["x"],s["position"]/100,places=5)
                        else:
                            want={"position":s["position"]/50-1,"stick":s["stick"]/100*16/9,
                                  "delta":s["speed"]}[mode]
                            actual=e["value"][0] if e and e["down"] else 0
                            self.assertAlmostEqual(actual,want,places=4)


class LayerBoundaries(unittest.TestCase):
    @staticmethod
    def layer(name, action, patch):
        return dict(id=name, name=name, conditions=[dict(system="cursor",state="visible",event="hold")],
                    rows={action:patch})

    def test_same_action_multiple_layers_only_admit_their_own_complete_bindings(self):
        for patch,expected,warning in [
            ({"in":["A"],"out":["键盘 / E"]},8,None),
            ({"in":[],"out":[]},None,None),
            ({"out":["键盘 / E"]},None,"incomplete"),
            ({"in":["A"]},None,"incomplete"),
            ({"in":["陀螺仪"],"out":["键盘 / E"]},None,"incompatible"),
            ({"in":["missing"],"out":["键盘 / E"]},None,"missing-field"),
        ]:
            with self.subTest(patch=patch):
                doc=workspace(("aim","A",{},"键盘 / Q",{}))
                p=doc["profiles"][0]
                p["controller"].update(gyro=True,ports=["A","陀螺仪"])
                p["behaviorLayers"]=[self.layer("shop","aim",patch),
                                     self.layer("scope","aim",{"in":["A"],"out":["键盘 / F"]})]
                frames=[frame(t,keys=[k],cursor="visible" if t<60 else "hidden")
                        for t,k in [(0,0),(20,1),(40,0),(60,0),(80,1),(100,0)]]
                for count in [2,1]:
                    p["behaviorLayers"]=p["behaviorLayers"][:count]
                    result=run(doc,frames,issues=True)
                    events_at_press=[e["target"] for e in events(result["frames"]) if e["down"]]
                    targets=([] if expected is None else [f"keyboard/{expected}"])+(["keyboard/9"] if count==2 else [])
                    self.assertCountEqual(events_at_press,targets+["keyboard/20"])
                    errors=[n for n in result["inspection"]["notes"] if n["code"]=="layer-invalid"]
                    self.assertEqual([(n["layer"],n["detail"]) for n in errors],
                                     [("shop",warning)] if warning else [])

    def test_sensor_only_replay_matches_live_stream(self):
        # Same trigger-only setup and three samples as tests/live/windows.cpp.
        doc=workspace(("jump","A",{},"键盘 / Q",{}))
        p=doc["profiles"][0]
        p["controller"].update(gyro=True,ports=["A","B","陀螺仪"])
        p["behaviorLayers"]=[dict(id="scope",name="sensor",conditions=[dict(port="陀螺仪",event="hold")],
                                  rows={"jump":{"in":["A"],"out":["键盘 / E"]}})]
        data=[gyro(i*10,1,2,3,keys=[a]) for i,a in enumerate([0,1,0],1)]
        trace=run(doc,data)
        self.assertEqual([f["activeLayers"] for f in trace],[["scope"]]*3)
        self.assertEqual(edges(trace,"keyboard/8"),[(20,True),(30,False)])
        self.assertFalse(events(trace,"keyboard/20"))
        self.assertEqual(events(trace),events(stream(dict(document=doc),data)))

    def test_active_layer_drops_only_the_rejected_claim(self):
        doc,p=BehaviorLayers.make()
        p["behaviorLayers"]=[self.layer("shop","shoot",{"in":["A"],"out":[]}),self.layer("scope","shoot",{"in":["A"],"out":["键盘 / F"]})]
        p["behaviorLayers"][0]["rows"]["walk"]={"in":["B"],"out":["键盘 / E"]}
        data=[frame(i*20,keys=[a,a],cursor="visible") for i,a in enumerate([0,1,0])]
        result=run(doc,data,issues=True)
        trace=result["frames"]
        self.assertEqual(trace[1]["activeLayers"],["shop","scope"])
        for key in ["keyboard/8","keyboard/9"]:
            self.assertEqual(edges(trace,key),[(20,True),(40,False)])
        self.assertFalse(events(trace,"keyboard/20"))
        self.assertEqual(events(trace),events(stream(dict(document=doc),data)))

    def test_partial_sensor_diagnostics_reach_desktop_and_receipt(self):
        from workspace_api import editor
        edit=editor(lib)
        for accel in [False,True]:
            doc=workspace(("aim","LS",{},"鼠标 / 移动",mouse(counts=36000)),
                          ("use","A",{},"键盘 / E",{}))
            p=doc["profiles"][0]
            p["controller"].update(gyro=True,accel=accel,ports=["LS","A","陀螺仪"])
            p["behaviorLayers"]=[self.layer("scope","aim",{
                "in":["LS","陀螺仪"],"out":["鼠标 / 移动"],"params":{"out|鼠标 / 移动":mouse(counts=36000),"in|陀螺仪":{"motion":{"mode":"四元数"}}}})]
            p["behaviorLayers"][0]["name"]="开镜"
            p["behaviorLayers"][0]["rows"]["use"]=shared_row(p,1)
            r=edit(dict(id="start",document=doc,expected=0,commands=[]))
            data=[gyro(t,axes=[v,0],keys=[int(v!=0)],cursor="visible") for t,v in [(0,0),(30,32767),(90,0)]]
            result=run(r["document"],data,issues=True)
            self.assertTrue(events(result["frames"],"mouse/move"))
            self.assertTrue(events(result["frames"],"keyboard/8"))
            saved=edit(dict(state=r["state"],expected=r["revision"],id="ack",started="p1",session="one"))
            self.assertEqual(saved["document"]["history"]["0"]["in"],["LS","陀螺仪"] if accel else ["LS"])
            skipped=[n for n in result["inspection"]["notes"] if n["code"]=="input-skipped"]
            self.assertEqual([(n["action"],n["layer"],n["layerName"],n["field"],n["detail"]) for n in skipped],
                             [] if accel else [("aim","scope","开镜","controller.accel","陀螺仪")])

    def test_held_surface_is_released_but_not_repressed_on_layer_edges(self):
        from workspace_api import editor
        op=dict(type="contact",id="press",trigger="按下")
        doc=one("触摸板","键盘 / Q",dict(touchInput=[dict(area=dict(id="zone"),op=op)]))
        p=doc["profiles"][0]
        p["touchBoard"]=dict(version=6,zones=[dict(id="zone",x=0,y=0,w=100,h=100,
                             input=dict(type="contact",gestures={"按下":op}))])
        p["controller"].update(ports=["触摸板","LT"],contacts=2)
        p["behaviorLayers"]=[dict(id="shop",name="商店",mode="hold",port="LT",threshold=20,
                                  touchBoard=copy.deepcopy(p["touchBoard"]),
                                  rows={"a":dict(shared_row(p,0),out=["键盘 / E"])})]
        data=[frame(i*10,axes=[0,0,0,0,10000 if lt else -32768,-32768],
                    touch=[[.5,.5,3]] if down else []) for i,(down,lt) in enumerate(
                        [(0,0),(1,0),(1,1),(1,1),(1,0),(0,0),(1,0),(0,1),(1,1),(0,1)])]
        saved=editor(lib)(dict(document=doc,commands=[],expected=0,id="save"))["document"]
        for source in (doc,saved):
            trace=run(source,data)
            self.assertEqual(events(trace),events(stream(dict(document=source),data)))
            self.assertEqual(edges(trace,"keyboard/20"),[(10,True),(20,False),(60,True),(70,False)])
            self.assertEqual(edges(trace,"keyboard/8"),[(80,True),(90,False)])

    def test_desktop_mixed_contact_lifetime_survives_cursor_switch(self):
        doc=desktop_document()
        p=doc["profiles"][doc["profile"]]
        p["behaviorLayers"]=[self.layer("shop",doc["actionIds"][9],dict(shared_row(p,9),out=["键盘 / F"]))]
        p["behaviorLayers"][0]["touchBoard"]=copy.deepcopy(p["touchBoard"])
        for origin in [.35,.51]:
            for switch in [False,True]:
                for timer in [False,True]:
                    with self.subTest(origin=origin,switch=switch,timer=timer):
                        data=[gyro(i*50,keys=[1],axes=[18000,0],touch=[[.15,.4,4]]+([[u,.5,7]] if u else []),
                                   cursor="visible" if switch and i>=2 else "hidden")
                              for i,u in enumerate([origin,.78,.55,.8,.9,None,.55,.89,None])]
                        if timer and switch:data.insert(2,frame(75,timer=True,cursor="visible"))
                        trace=run(doc,data)
                        self.assertEqual(events(trace),events(stream(dict(document=doc),data)))
                        down=[(e["target"],e["atNs"]//1000000) for e in events(trace)
                              if e["down"] and e["target"].startswith("keyboard/")]
                        self.assertEqual(down,([("keyboard/21",50)] if origin>.5 else [])+
                                         ([] if switch else [("keyboard/23",300)])+[("keyboard/9" if switch else "keyboard/21",350)])


class DesktopReplay(unittest.TestCase):
    @staticmethod
    def sequence():
        first = [[.15, .4, 4]]
        return [gyro(0, keys=[1], touch=first, axes=[18000, 0]),
                gyro(70, y=50, z=600, keys=[0], touch=first+[[.6,.3,7]], axes=[18000,0]),
                frame(110, touch=first+[[.9,.3,7]]), frame(300,timer=True),
                frame(419,timer=True), frame(420,timer=True), frame(450,stop=True),
                frame(800,stop=True)]

    def test_invalid_mouse_mode_skips_one_action_in_saved_workspace(self):
        doc=desktop_document()
        data=self.sequence()
        baseline=events(run(doc,data))
        expected=[e for e in baseline if e["target"]!="mouse/move"]
        self.assertLess(len(expected),len(baseline))
        p=doc["profiles"][doc["profile"]]
        lane=p["params"]["0|out|鼠标 / 移动"]["analogOutput"]["paths"]["xy"]
        lane.update(mode="speed",full=720,speed=1200)
        result=run(doc,data,issues=True)
        report=result["inspection"]
        issue,=report["issues"]
        self.assertEqual((issue["action"],issue["code"]),(doc["actionIds"][0],"incompatible"))
        self.assertEqual(len(report["actions"]),6)
        self.assertEqual(events(result["frames"]),expected)
        self.assertEqual(events(stream(dict(document=doc),data)),expected)
        lane["mode"]="angle"
        self.assertEqual(events(run(doc,data)),baseline)

    def test_saved_workspace_replay(self):
        doc=desktop_document()
        data=self.sequence()
        trace=run(doc,data)
        self.assertEqual(len(trace[0]["processors"]),6)
        self.assertEqual(events(stream(dict(document=doc),data)),events(trace))
        self.assertEqual(edges(trace,"keyboard/44"),[(70,True),(420,False)])
        self.assertEqual(edges(trace,"keyboard/20"),[(70,True),(450,False)])
        self.assertEqual(edges(trace,"keyboard/23"),[(300,True),(450,False)])
        self.assertEqual(edges(trace,"keyboard/21"),[(110,True),(111,False)])
        self.assertEqual(edges(trace,"pad/xbox/LS"),[(0,True),(70,True),(110,False)])
        self.assertTrue(events(trace,"mouse/move"))
        self.assertEqual(trace[-1]["events"],[])
        self.assertEqual(events(trace),events(run(doc,data,preview=False)))
        # Removing the surface must not change any other backend, time or value.
        p=doc["profiles"][doc["profile"]]
        for i in ["8","9"]:
            del p["bindings"][i]
        del p["touchBoard"]
        expected=[e for e in events(trace) if e["target"] not in ("keyboard/21","keyboard/23")]
        self.assertEqual(expected,events(run(doc,data)))

    def test_dual_touch_and_imu_subsamples(self):
        doc=one("触摸板","DSE / 触摸板",dict(passTouch=True),dict(touchOutput=dict(mode="raw")))
        profile=doc["profiles"][0]
        profile["controller"]["ports"]=["触摸板"]
        profile["touchBoard"]=dict(version=6,zones=[],raw=True)
        trace=run(doc,[frame(0,keys=[1],touch=[[.2,.3,1],[.4,.5,6]]),
                       frame(10,keys=[0],touch=[[.5,.6,6],[.4,.7,1]]),frame(30,stop=True)])
        start,move,end=events(trace,"pad/dse/touch")
        self.assertTrue(start["touchClick"])
        self.assertFalse(move["touchClick"])
        self.assertEqual([p["id"] for p in move["touch"]],[1,6])
        self.assertEqual([p["x"] for p in move["touch"]],[.4,.5])
        self.assertFalse(end["touch"] or end["down"])
        frames=self.sequence()[:3]
        for i,f in enumerate(frames):
            f.update(measurementNs=10_000_000+i*1_000_000,reportNs=900_000_000+i*50_000_000)
        frames.append(dict(frames[-1],atNs=110_200_000,gyroDps=[0,0,0],measurementNs=12_200_000))
        trace=run(desktop_document(),frames+[frame(120,timer=True)])
        self.assertEqual(edges(trace,"keyboard/21"),[(110,True),(111,False)])
        for name,proc in trace[-1]["processors"].items():
            if "surface" in name:
                self.assertEqual(proc["samples"],3)

    def test_idle_latch_does_not_cancel_release(self):
        doc=workspace(("release","A",dict(trigger="松开",releaseMs=350),"键盘 / Space",{}),
                      ("latch","B",{},"键盘 / Q",dict(latch=True)))
        doc["profiles"][0]["controller"]["ports"]=["A","B"]
        for toggle in (0,1):
            trace=stream(dict(document=doc),[frame(0,keys=[1,toggle]),frame(70,keys=[0,0]),
                 frame(268,timer=True),frame(420,timer=True),frame(430,stop=True)])
            self.assertEqual(trace[2].get("finishingRelease",False),not toggle)
            self.assertEqual(edges(trace,"keyboard/44"),[(70,True),(420,False)])
            self.assertEqual(edges(trace,"keyboard/20"),[(0,True),(430,False)] if toggle else [])

    def test_interrupt_segment_and_bad_area(self):
        for interrupt in [frame(268,stop=True),frame(268,segment=9,measurementNs=0)]:
            trace=run(desktop_document(),self.sequence()[:2]+[interrupt,frame(750,stop=True)])
            for target in ["keyboard/44","keyboard/20","pad/xbox/LS"]:
                self.assertEqual([edge for edge in edges(trace,target) if not edge[1]],[(268,False)])
            self.assertFalse(events(trace,"keyboard/23"))
        doc=desktop_document()
        board=doc["profiles"][doc["profile"]]["touchBoard"]
        board["zones"][0]["id"]="deleted"
        report=run(doc,self.sequence(),issues=True)
        self.assertEqual(len(report["inspection"]["issues"]),1)
        self.assertEqual(edges(report["frames"],"keyboard/44"),[(70,True),(420,False)])
        self.assertFalse(events(report["frames"],"keyboard/23"))

    def test_real_edit_undo_retains_operation_boundaries(self):
        edit=EditedWorkspace().edit
        source=desktop_document()
        doc=edit(id="start",expected=0,document=source)
        p=doc["document"]["profiles"][source["profile"]]
        owner=p["params"]["1|in|陀螺仪"]["instanceId"]
        after=edit(id="adjust",expected=doc["revision"],state=doc["state"],commands=[
            dict(op="instance",instance=owner,slot="4",settings={"threshold":80})])
        before=run(doc["document"],self.sequence())
        changed=run(after["document"],self.sequence())
        self.assertFalse(events(changed,"keyboard/20"))
        self.assertEqual(events(changed),[e for e in events(before) if e["target"]!="keyboard/20"])
        undo=edit(id="undo",undo="adjust",expected=after["revision"],state=after["state"])
        self.assertEqual(undo["document"],doc["document"])
        self.assertEqual(events(run(undo["document"],self.sequence())),events(before))

    def test_two_regions_use_one_velocity_not_landing_distance(self):
        slots=[dict(id="fast",range=dict(kind="outer",lo=70,hi=100)),
               dict(id="slow",range=dict(kind="inner",lo=0,hi=40))]
        doc=workspace(*[(s["id"],"触摸板",dict(touchInput=[dict(area=dict(id="x"),
                       op=dict(type="delta",id=s["id"]))]),"Xbox / "+port,{})
                        for s,port in zip(slots,["LS","RS"])])
        doc["profiles"][0]["touchBoard"]=dict(version=6,zones=[dict(id="x",input=dict(
            type="delta",slots=slots,span="width",guard=0))])
        trace=run(doc,[frame(ms,touch=[[x,.5,7]]) for ms,x in [(0,.1),(100,.125),(125,.15),(200,.15)]])
        self.assertEqual(len(trace[0]["processors"]),1)
        self.assertEqual(edges(trace,"pad/xbox/RS"),[(100,True),(125,False)])
        self.assertEqual(edges(trace,"pad/xbox/LS"),[(125,True),(200,False)])
        self.assertAlmostEqual(events(trace,"pad/xbox/RS")[0]["value"][0],.25,places=5)

    @staticmethod
    def slide(target, **settings):
        row=dict(area=dict(id="strip"),op=dict(type="delta",id="all"))
        doc=one("触摸板","鼠标 / 移动",dict(touchInput=[row]),target)
        config=dict(type="delta",span="width",guard=0,slots=[dict(id="all",range=dict(kind="whole",lo=0,hi=100))])
        config.update(settings)
        doc["profiles"][0]["touchBoard"]=dict(version=6,zones=[dict(id="strip",input=config)])
        return doc

    def test_view_distance_is_not_speed_or_flick(self):
        doc=self.slide(mouse(counts=12000,angleFlags=dict(followTurn=False)))
        for duration,steps in [(20,1),(320,8),(800,16)]:
            frames=[frame(i*duration//steps,touch=[[.25+.5*i/steps,.5,2]]) for i in range(steps+1)]
            frames.extend([frame(duration+1,timer=True),frame(duration+4,touch=[[.75,.5,2]]),
                           frame(duration+6,touch=[]),frame(duration+8,touch=[[.1,.1,3]]),frame(duration+10,stop=True)])
            report=run(doc,frames,issues=True)
            self.assertFalse(report["inspection"]["issues"])
            action,=report["inspection"]["actions"]
            self.assertEqual(action["routes"][0]["conversion"],"displacement-to-turn")
            values=[e["value"] for e in events(report["frames"],"mouse/move")]
            self.assertEqual(values,[[6000//steps,0]]*steps)
            self.assertEqual(events(report["frames"]),events(run(doc,frames,preview=False)))

    def test_view_uses_speed_gates_without_integrating_or_duplicating_distance(self):
        slots=[dict(id=key,range=dict(kind="outer",lo=lo,hi=100)) for key,lo in [("all",50),("fast",80)]]
        doc=self.slide(mouse(counts=12000),slots=slots)
        p=doc["profiles"][0]
        p["params"]["0|in|触摸板"]["touchInput"].append(dict(area=dict(id="strip"),op=dict(type="delta",id="fast")))
        # Below both gates, above both gates, then back below both.
        frames=[frame(ms,touch=[[x,.5,1]]) for ms,x in [(0,.1),(100,.125),(125,.15),(225,.175)]]
        trace=run(doc,frames)
        self.assertEqual([e["value"] for e in events(trace,"mouse/move")],[[300,0]])
        self.assertEqual(len(trace[0]["processors"]),1)
        # A speed output keeps integrating its held velocity between reports.
        speed=self.slide(mouse("speed",speed=1000))
        data=[frame(0,touch=[[.25,.5,1]]),frame(50,touch=[[.375,.5,1]]),frame(60,timer=True),
              frame(70,touch=[[.375,.5,1]]),frame(80,timer=True)]
        self.assertEqual([e["value"] for e in events(run(speed,data),"mouse/move")],[[10,0],[10,0]])

    def test_view_split_gain_one_delta_per_report(self):
        doc=self.slide(mouse(counts=16000,viewRoute="split",scaleX=50,scaleY=200))
        # DSE aspect is 16:9. A quarter-height stroke is 9/64 of a width.
        frames=[frame(0,touch=[[.5,.5,1]],reportNs=100_000_000),
                frame(10,touch=[[.375,.75,1]],reportNs=110_000_000),
                frame(11,touch=[[.375,.75,1]],reportNs=110_000_000),
                frame(12,timer=True),frame(50,touch=[[.5,.5,1]],reportNs=150_000_000)]
        self.assertEqual([e["value"] for e in events(run(doc,frames),"mouse/move")],[[-1000,4500],[1000,-4500]])

    def test_view_keeps_legacy_counts_and_turn_percentages(self):
        frames=[frame(0,touch=[[.1,.5,1]]),frame(50,touch=[[.6,.5,1]])]
        for settings,expected in [(dict(spanCounts=1600),800),(dict(),500),
                                  (dict(spanUnit="turns",turnShare=25,counts=12000),1500),
                                  (dict(spanUnit="turns",turnShare=1,counts=12000),60),
                                  (dict(spanUnit="turns",turnShare=400,counts=200000),400000)]:
            old=mouse("relative",viewRoute="split",scaleX=770,scaleY=20,verticalPercent=5,**settings)
            report=run(self.slide(old),frames,issues=True)
            self.assertFalse(report["inspection"]["issues"])
            self.assertEqual(report["inspection"]["actions"][0]["outputs"][0]["transfer"],"angle")
            self.assertEqual([e["value"] for e in events(report["frames"],"mouse/move")],[[expected,0]])

    def test_view_adds_independent_turns_without_repeating_displacement(self):
        doc=self.slide(mouse(counts=36000))
        p=doc["profiles"][0]
        p["bindings"]["0"]["in"]+=["陀螺仪","LS"]
        p["params"]["0|in|陀螺仪"]=motion("简单",0)
        frames=[gyro(0,touch=[[.25,.5,1]],axes=[0,0],reportNs=100_000_000),
                gyro(10,y=90,touch=[[.375,.5,1]],axes=[32767,0],reportNs=110_000_000),
                gyro(20,y=90,touch=[[.375,.5,1]],axes=[32767,0],reportNs=110_000_000),
                frame(110,timer=True)]
        self.assertEqual([e["value"] for e in events(run(doc,frames),"mouse/move")],
                         [[4500+90,0],[1710+90,0],[7290,0]])

    def test_relative_distance_and_stationary_virtual_contact(self):
        doc=self.slide(mouse("relative",spanCounts=1000))
        p=doc["profiles"][0]
        p["bindings"]["0"]["out"].append("DSE / 触摸板")
        p["params"]["0|out|DSE / 触摸板"]=dict(touchOutput=dict(mode="move",move="relative",x=50,y=50))
        trace=run(doc,[frame(ms,touch=[[x,.5,2]]) for ms,x in [(0,.25),(10,.375),(30,.375),(130,.5)]]+
                  [frame(150,stop=True)])
        self.assertEqual([e["value"] for e in events(trace,"mouse/move")],[[125,0],[125,0]])
        points=events(trace,"pad/dse/touch")
        self.assertEqual([e["touch"][0]["x"] for e in points[:-1]],[.5,.625,.625,.75])
        self.assertEqual(len({e["touch"][0]["id"] for e in points[:-1]}),1)
        self.assertEqual(points[-1]["touch"],[])


if __name__ == "__main__":
    unittest.main()
