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


class BehaviorLayers(unittest.TestCase):
    @staticmethod
    def make():
        doc=workspace(("shoot","A",{},"键盘 / Q",{}),("walk","B",{},"键盘 / W",{}))
        p=doc["profiles"][0]
        p["controller"]["ports"]=["A","B","LT","RT"]
        p["behaviorLayers"]=[dict(id="scope",name="开镜",port="LT",mode="hold",threshold=20,
                                  rows={"shoot":{"out":["键盘 / E"]}})]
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

    def test_different_action_takes_only_same_input_and_waits_for_release(self):
        doc,p,_=self.shop()
        p["bindings"]["0"]["in"].append("B")
        t=self.tick
        data=[t(0,1,b=0),t(10,1,30,b=0),t(20,0,30),t(30,1,30),t(40,1,b=0),
              t(50,b=0),t(60,1,b=0),frame(70,stop=True)]
        trace=run(doc,data)
        self.assertEqual(edges(trace,"keyboard/20"),[(0,True),(10,False),(20,True),(40,False),(60,True),(70,False)])
        self.assertEqual(edges(trace,"keyboard/26"),[(20,True),(40,False)])
        self.assertEqual(edges(trace,"keyboard/8"),[(30,True),(40,False)])
        self.assertEqual(events(trace),events(stream(dict(document=doc),data)))

    def test_table_to_quick_to_history_and_replay(self):
        from workspace_api import editor
        submit=editor(lib)
        doc,p=self.make()
        p["behaviorLayers"]=[]
        shop=dict(id="shop",name="商店",port="LT",threshold=20,mode="hold",rows={})
        table=dict(op="table",layers=[shop],rows=[dict(name="购买物品",key="E",layer="shop")])
        a=submit(dict(document=doc,commands=[table],expected=0,id="import"))
        samples=[dict(ms=t,down=["A"],travel={"LT":.6},outputs=["键盘 / E"]) for t in (0,70)]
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

    def test_other_gesture_survives_shared_operation_rebuild(self):
        saved,p,layer=self.shop()
        op=dict(common={},endpoint="A",kind="gestures")
        p["operationInstances"]={"key-a":dict(**op,slots={"shoot/0":dict(trigger="长按",hold=200)})}
        p["params"]["0|in|A"]=dict(instanceId="key-a",slotIds=["shoot/0"])
        layer["rows"]["buy"]["params"]={"in|A":dict(instanceId="key-a",slotIds=["buy/0"],
            operationTemplate=dict(**op,slots={"buy/0":dict(trigger="按下")}))}
        t=self.tick
        trace=run(saved,[t(0,1,30),t(270,1,30),t(300,0,30),frame(350,stop=True)])
        self.assertEqual(edges(trace,"keyboard/20"),[(200,True),(300,False)])
        self.assertEqual(edges(trace,"keyboard/8"),[(0,True),(300,False)])

        # Switching to a different gesture must not interrupt an independent
        # long press already in flight, or fabricate a fresh press on entry.
        trace=run(saved,[t(0,1),t(50,1,30),t(320,1,30),t(400,0,30)])
        self.assertEqual(edges(trace,"keyboard/20"),[(200,True),(400,False)])
        self.assertEqual(edges(trace,"keyboard/8"),[])

    def test_stick_overlap_follows_processed_region(self):
        doc,p,layer=self.shop()
        p["bindings"]["0"]["in"]=["LS"]
        p["controller"]["ports"].extend(["LS","LS X","LS Y"])
        p["params"]["0|in|LS"]={"stickRanges":[dict(kind="outer",lo=35)]}
        layer["rows"]["buy"].update({"in":["LS"],"params":{"in|LS":{"stickRanges":[dict(kind="outer",lo=80)]}}})
        data=[frame(i,keys=[0,0],axes=[v,0,0,0,0,-32768]) for i,v in enumerate([0,18000,31000,17000,0])]
        trace=run(doc,data)
        self.assertEqual(edges(trace,"keyboard/20"),[(1,True),(2,False),(3,True),(4,False)])
        self.assertEqual(edges(trace,"keyboard/8"),[(2,True),(3,False)])

    def test_gesture_identity_excludes_timing_and_action_name(self):
        doc,p,layer=self.shop()
        p["params"]["0|in|A"]=dict(trigger="长按",hold=200)
        layer["rows"]["buy"]["params"]={"in|A":dict(trigger="长按",hold=400)}
        t=self.tick
        trace=run(doc,[t(0,1,30),t(500,1,30),t(510),t(530,1),t(775),frame(780,stop=True)])
        self.assertEqual(edges(trace,"keyboard/20"),[(730,True),(775,False)])
        self.assertEqual(edges(trace,"keyboard/8"),[(400,True),(510,False)])

    def test_two_layers_priority_and_same_layer_fanout(self):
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
        self.assertEqual(edges(trace,"keyboard/9"),[(0,True),(5,False),(30,True),(40,False)])
        for key in ["keyboard/8","keyboard/26"]:
            self.assertEqual(edges(trace,key),[(10,True),(20,False)])
        self.assertEqual(events(trace),events(stream(dict(document=doc),data)))

    def test_takeover_releases_latch_and_does_not_restore_it(self):
        doc,p,_=self.shop()
        p["params"]["0|out|键盘 / Q"]=dict(latch=True)
        t=self.tick
        data=[t(0,1),t(5),t(10,lt=30),t(15,1,30),t(20,0),t(30,1),t(35),frame(40,stop=True)]
        trace=run(doc,data)
        self.assertEqual(edges(trace,"keyboard/20"),[(0,True),(10,False),(30,True),(40,False)])
        self.assertEqual(edges(trace,"keyboard/8"),[(15,True),(20,False)])

    def test_trigger_owns_only_intersection_not_entire_axis(self):
        doc,p,layer=self.shop()
        p["bindings"]["0"]["in"]=["RT"]
        p["params"]["0|in|RT"]={"axisBand":[10,100]}
        layer["rows"]["buy"].update({"in":["RT"],"params":{"in|RT":{"axisBand":[60,90]}}})
        t=self.tick
        data=[t(0,lt=30,rt=35),t(1,lt=30,rt=75),t(2,lt=30,rt=98),t(3,lt=30,rt=20),
              t(4,rt=80),frame(5,stop=True)]
        trace=run(doc,data)
        self.assertEqual(edges(trace,"keyboard/20"),[(0,True),(1,False),(2,True),(5,False)])
        self.assertEqual(edges(trace,"keyboard/8"),[(1,True),(2,False)])

    def test_draft_and_incomplete_new_action_do_not_occupy_key(self):
        doc,p,layer=self.shop()
        layer["rows"]={"buy":{"member":True,"in":["A"]},"shoot":{"params":{"in|B":{"hold":300}}}}
        t=self.tick
        trace=run(doc,[t(0,1,30),t(1,0,30),frame(2,stop=True)])
        self.assertEqual(edges(trace,"keyboard/20"),[(0,True),(1,False)])

    def test_press_cycle_release_and_other_owners(self):
        doc,p=self.make()
        t=self.tick
        data=[t(0),t(10,1),t(20,1,25),t(30,0,25),t(40,1,25),t(50,0),t(60,1),frame(70,stop=True)]
        trace=run(doc,data)
        self.assertEqual(edges(trace,"keyboard/26"),[(0,True),(70,False)])
        self.assertEqual(edges(trace,"keyboard/20"),[(10,True),(20,False),(60,True),(70,False)])
        self.assertEqual(edges(trace,"keyboard/8"),[(40,True),(50,False)])
        self.assertEqual(events(trace),events(stream(dict(document=doc),data)))
        p["behaviorLayers"][0]["rows"]["shoot"]={"in":[],"out":[]}
        self.assertEqual(edges(run(doc,data),"keyboard/8"),[])

    def test_toggle_priority_hysteresis_and_disconnect(self):
        doc,p=self.make()
        p["behaviorLayers"].append(dict(id="alt",name="载具",port="RT",mode="toggle",
                                         rows={"shoot":{"out":["键盘 / F"]}}))
        t=self.tick
        data=[t(0,1,0,30),t(1,0,0,40),t(2,1,21),t(3,1,19),t(4,0,16),t(5,1),
              t(6,0,0,40),t(7,0),t(8,1,0,30),t(9,0,segment=2),t(10,1,segment=2),frame(11,stop=True)]
        trace=run(doc,data)
        self.assertEqual([f["activeLayers"] for f in trace],
                         [["alt"],["alt"],["scope","alt"],["scope","alt"],["alt"],["alt"],
                          [],[],["alt"],[],[],[]])
        self.assertEqual(edges(trace,"keyboard/8"),[(2,True),(4,False)])
        self.assertEqual(edges(trace,"keyboard/9"),[(0,True),(1,False),(5,True),(6,False),(8,True),(9,False)])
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
        p["behaviorLayers"][0]["rows"]["shoot"]={"params":{"in|RT":{"axisBand":[20,100]}}}
        t=self.tick
        data=[t(0,rt=40),t(1,lt=25,rt=40),t(2,lt=0,rt=40),t(3,rt=80),frame(4,stop=True)]
        trace=run(doc,data)
        self.assertEqual(edges(trace,"keyboard/26"),[(1,True),(2,False)])
        self.assertEqual(edges(trace,"keyboard/20"),[(1,True),(2,False),(3,True),(4,False)])

    def test_timing_does_not_cross_switch(self):
        doc,p=self.make()
        p["params"]["0|in|A"]={"trigger":"长按","hold":500}
        p["behaviorLayers"][0]["rows"]["shoot"]={"params":{"in|A":{"trigger":"长按","hold":200}}}
        t=self.tick
        data=[t(0,1),t(130,1,40),t(700,0,40),t(720,1,40),frame(930,timer=True),t(970),t(980,1),t(1500)]
        self.assertEqual(edges(run(doc,data),"keyboard/20"),[(920,True),(970,False),(1480,True),(1500,False)])

    def test_gyro_keep_samples_when_only_output_changes(self):
        doc=workspace(("view","陀螺仪",motion("简单",0),"鼠标 / 移动",mouse(counts=36000)),
                      ("walk","A",{},"键盘 / W",{}))
        p=doc["profiles"][0]
        p["controller"].update(ports=["A","LT","陀螺仪"],gyro=True)
        p["behaviorLayers"]=[dict(id="one",name="开镜",port="LT",mode="hold",threshold=20,
            rows={"view":{"params":{"out|鼠标 / 移动":mouse(counts=18000)}}})]
        data=[gyro(i*10,y=100,keys=[1],axes=[0,0,0,0,t,-32768])
              for i,t in enumerate([-32768,-32768,32767,32767,32767,-32768,-32768])]+[frame(70,stop=True)]
        trace=run(doc,data)
        self.assertEqual([e["value"][0] for e in events(trace,"mouse/move")],[100,50,50,50,100,100])
        self.assertEqual(edges(trace,"keyboard/26"),[(0,True),(70,False)])
        self.assertEqual(events(trace),events(stream(dict(document=doc),data)))

    def test_gyro_layer_uses_its_own_input_deadzone(self):
        doc=workspace(("view","陀螺仪",motion("简单",0),"鼠标 / 移动",mouse(counts=36000)))
        p=doc["profiles"][0]
        p["controller"].update(ports=["LT","陀螺仪"],gyro=True)
        p["behaviorLayers"]=[dict(id="one",name="开镜",port="LT",mode="hold",threshold=20,
            rows={"view":{"params":{"in|陀螺仪":motion("简单",150)}}})]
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
              frame(100,keys=[0],axes=[0,0]),frame(500,stop=True)]
        for order in (["LS","陀螺仪"],["陀螺仪","LS"]):
            p["bindings"]["0"]["in"]=order
            result=run(doc,data,issues=True)
            report=result["inspection"]
            self.assertEqual(report["issues"],[])
            self.assertEqual({a["id"] for a in report["actions"]},{"aim","left","right","jump"})
            self.assertEqual([n["action"] for n in report["notes"] if n["code"]=="input-skipped"],["aim"])
            trace=result["frames"]
            self.assertEqual(events(trace),events(stream(dict(document=doc),data)))
            self.assertEqual([e["value"] for e in events(trace,"mouse/move")],[[9000,0]])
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

    def test_bias_and_overrange(self):
        m = dict(mode="简单", bias=[0, 5, 0], stages=dict(space=dict(on=True, accel=True, gain=10)))
        doc = one("陀螺仪", "鼠标 / 移动", dict(motion=m), mouse(counts=36000))
        result = run(doc, [gyro(0), gyro(10, y=2005)])
        self.assertAlmostEqual(only(result[1], "processors")["planeDps"][0], 20000)
        self.assertEqual(events(result)[0]["value"], [20000, 0])

    def test_raw_and_matched(self):
        doc = one("陀螺仪", "DSE / 陀螺仪", dict(motion=dict(mode="穿透", bias=[1, 2, 3])))
        raw = run(doc, [gyro(0, x=90, accel=[1, 2, 3]), frame(5, keys=[1]), frame(10, timer=True), frame(20, stop=True)])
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
        turn = one("LS", "鼠标 / 移动", out=mouse(counts=3600))
        result = run(turn, [frame(0, axes=[32767,0]), frame(10, axes=[32767,0]), frame(20, axes=[0,0])])
        self.assertEqual([e["value"] for e in events(result)], [[900,0]])
        speed = one(dst="鼠标 / 移动", out=mouse("speed", speed=100))
        frames = [frame(0,keys=[1])] + [frame(i, timer=True) for i in range(1,11)]
        result = run(speed, frames)
        self.assertEqual(result[0]["nextNs"], 4_000_000)
        self.assertEqual([e["value"] for e in events(result)], [[1,0]])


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
                gyro(20,y=90,touch=[[.375,.5,1]],axes=[32767,0],reportNs=110_000_000)]
        self.assertEqual([e["value"] for e in events(run(doc,frames),"mouse/move")],[[9000+4500+90,0],[90,0]])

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
