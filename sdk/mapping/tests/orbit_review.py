"""Offline contract regression tests. Inputs are synthetic workspace copies."""
import copy
import ctypes as c
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

lib = c.CDLL(sys.argv.pop(1))
exe = sys.argv.pop(1)
lib.fi_orbit_inspect_v1.argtypes = c.c_void_p, c.c_uint32, c.c_void_p, c.c_uint32
lib.fi_orbit_inspect_v1.restype = c.c_void_p
lib.fi_review_json_v1.argtypes = [c.c_void_p]
lib.fi_review_json_v1.restype = c.c_char_p
lib.fi_review_close_v1.argtypes = [c.c_void_p]
lib.fi_review_close_v1.restype = None


def inspect(doc):
    data = json.dumps(doc, ensure_ascii=False).encode()
    buf = c.create_string_buffer(data)
    error = c.create_string_buffer(512)
    handle = lib.fi_orbit_inspect_v1(buf, len(data), error, len(error))
    if not handle:
        raise ValueError(error.value)
    try:
        report = json.loads(lib.fi_review_json_v1(handle))
        if buf.value != data or not report["readOnly"]:
            raise AssertionError("modified input")
        return report
    finally:
        lib.fi_review_close_v1(handle)


def workspace(*actions):
    p = dict(profileId="p1", bindings={}, params={}, controller=dict(kind="DSE"))
    doc = dict(names=[], actionIds=[], profile=0, history={}, profiles=[p])
    for i, (key, source, settings, output, target) in enumerate(actions):
        doc["names"].append(key)
        doc["actionIds"].append(key)
        p["bindings"][str(i)] = {"in": [source], "out": [output]}
        p["params"][f"{i}|in|{source}"] = settings
        p["params"][f"{i}|out|{output}"] = target
    return doc


def mouse(mode="angle", **args):
    return dict(analogOutput=dict(route="xy", paths=dict(xy=dict(mode=mode, **args))))


def motion(mode, dead):
    return dict(motion=dict(mode=mode, stages=dict(flat=dict(on=True, dead=dead))))


def pose(name, direction, key, owner="lean"):
    return name, "陀螺仪", dict(instanceId=owner, slotIds=[direction]), "键盘 / " + key, {}


def profile(*actions):
    doc = workspace(*actions)
    doc["profiles"][0]["operationInstances"] = {
        "lean": dict(endpoint="陀螺仪", kind="pose", common=motion("姿态", 5),
                     slots={"4": dict(threshold=20), "5": dict(threshold=25)})}
    return doc


def result(report):
    return {a["id"]: a for a in report["actions"]}


def nodes(report):
    return {p["id"]: p for p in report["processors"]}


ordinary = ("jump", "A", {}, "键盘 / Space", {})
aim = ("aim", "陀螺仪", motion("四元数", 5), "鼠标 / 移动", mouse(counts=36000))
left = pose("left", "4", "Q")
right = pose("right", "5", "E")


class Review(unittest.TestCase):
    def test_processor_ownership_and_order(self):
        a = inspect(profile(aim, left, right))
        b = inspect(profile(right, left, aim))
        self.assertEqual(result(a), result(b))
        self.assertEqual(nodes(a), nodes(b))
        self.assertEqual(len(nodes(a)), 2)
        self.assertEqual(len(result(a)), 3)
        self.assertEqual(a["issues"], [])
        owner = lambda key: result(a)[key]["inputs"][0]["owner"]
        self.assertEqual(owner("left"), owner("right"))
        self.assertNotEqual(owner("aim"), owner("left"))
        self.assertEqual(nodes(a)[owner("left")]["flat"]["dead"][0], 5)
        self.assertNotEqual(result(a)["left"]["inputs"][0]["slot"], result(a)["right"]["inputs"][0]["slot"])
        self.assertEqual(nodes(inspect(profile(left)))["instance/lean"]["kind"], "pose")

    def test_edit_shared_or_local(self):
        doc = copy.deepcopy(profile(aim, left, right))
        original = inspect(doc)
        p = doc["profiles"][0]
        p["params"]["0|in|陀螺仪"]["motion"]["stages"]["flat"]["dead"] = 19
        first = inspect(doc)
        direct = result(first)["aim"]["inputs"][0]["owner"]
        self.assertEqual(nodes(first)[direct]["flat"]["dead"][0], 19)
        self.assertEqual(nodes(original)["instance/lean"], nodes(first)["instance/lean"])
        lean = p["operationInstances"]["lean"]
        lean["common"]["motion"]["stages"]["flat"]["dead"] = 9
        second = inspect(doc)
        self.assertEqual(nodes(first)[direct], nodes(second)[direct])
        for who in ("left", "right"):
            owner = result(second)[who]["inputs"][0]["owner"]
            self.assertEqual(nodes(second)[owner]["flat"]["dead"][0], 9)
        lean["slots"]["4"]["threshold"] = 45
        third = inspect(doc)
        self.assertEqual(result(second)["right"], result(third)["right"])
        self.assertEqual(result(third)["left"]["inputs"][0]["thresholdDeg"], 45)
        del p["bindings"]["1"]
        self.assertEqual(result(inspect(doc)), {k:v for k,v in result(third).items() if k != "left"})
        p["bindings"]["1"] = {"in":["陀螺仪"], "out":["键盘 / Q"]}
        self.assertEqual(result(inspect(doc)), result(third))

    def test_multiple_instances_no_inference(self):
        doc = profile(left, pose("other","4","F","other"))
        instances = doc["profiles"][0]["operationInstances"]
        instances["other"] = copy.deepcopy(instances["lean"])
        self.assertEqual(len(nodes(inspect(doc))), 2)
        standalone = workspace(
            ("a","陀螺仪",dict(motion=dict(mode="姿态",gestures={"4":{}})),"键盘 / A",{}),
            ("b","陀螺仪",dict(motion=dict(mode="姿态",gestures={"5":{}})),"键盘 / B",{}))
        report = inspect(standalone)
        self.assertEqual(len(nodes(report)), 2)
        self.assertEqual(len([i for i in report["notes"] if i["code"]=="isolated-legacy-instance"]),2)

    def test_duplicate_and_missing_references(self):
        for order in [[left,pose("other","4","F")],[pose("other","4","F"),left]]:
            report = inspect(profile(aim,*order))
            self.assertEqual(set(result(report)), {"aim"})
            self.assertEqual({i["action"] for i in report["issues"]}, {"left","other"})
            self.assertEqual(len(nodes(report)), 1)
        for binding, code in [(pose("x","2","Z"),"missing-slot"),
                              (pose("x","4","Z","none"),"missing-instance")]:
            report = inspect(profile(aim,binding))
            self.assertEqual(report["issues"][0]["code"], code)

    def test_independent_same_output_and_vertical_migration(self):
        doc = workspace(("a","陀螺仪",motion("简单",1),"鼠标 / 移动",mouse(counts=36000,verticalPercent=50)),
                        ("b","LS",{},"鼠标 / 移动",mouse("speed",speed=700)))
        report = inspect(doc)
        self.assertEqual(report,inspect(doc))
        outputs = {i:a["outputs"][0] for i,a in result(report).items()}
        self.assertEqual(outputs["a"]["countsPerDegree"],[100,50])
        self.assertNotEqual(outputs["a"]["binding"], outputs["b"]["binding"])
        self.assertEqual(outputs["b"]["scale"],[700,700])
        self.assertEqual(len(nodes(report)),2)
        doc["profiles"][0]["params"]["0|out|鼠标 / 移动"]=mouse(counts=36000,verticalPercent=50,scaleY=80)
        after = result(inspect(doc))
        self.assertEqual(after["a"]["outputs"][0]["countsPerDegree"],[100,80])
        self.assertEqual(after["b"], result(report)["b"])
        del doc["profiles"][0]["bindings"]["0"]
        self.assertEqual(result(inspect(doc))["b"],result(report)["b"])

    def test_group_and_atomic_failure(self):
        key = "键盘 / 方向组:W,D,S,A"
        doc = workspace(ordinary,("walk","LS",{},key,dict(keyDirections=["K","L","J","H"])))
        report = inspect(doc)
        self.assertEqual(result(report)["walk"]["outputs"][0]["resources"],
                         ["keyboard/14","keyboard/15","keyboard/13","keyboard/11"])
        p = doc["profiles"][0]
        p["bindings"]["1"]["out"].insert(0,"键盘 / T")
        for invalid in [["W","D","S","invalid"],["W","D","S","D"],["A","B"]]:
            p["params"]["1|out|"+key]["keyDirections"]=invalid
            bad=inspect(doc)
            self.assertEqual(bad["targets"],["keyboard/44"])
            self.assertEqual(set(result(bad)),{"jump"})
        p["bindings"]["1"]["out"]=["键盘 / 方向组:%E2%86%91,%E2%86%92,%E2%86%93,%E2%86%90"]
        self.assertEqual(result(inspect(doc))["walk"]["outputs"][0]["resources"],
                         ["keyboard/82","keyboard/79","keyboard/81","keyboard/80"])

    def test_curve_projection_and_protocol(self):
        bad = mouse("speed",nodes=[dict(x=.8,y=.4),dict(x=.3,y=.6)])
        doc = workspace(ordinary, ("bad","LS",{},"鼠标 / 移动",bad),
                        ("unknown","B",{},"Xbox / 静音",{}),("ambiguous","LS",{},"Xbox / LT",{}))
        report = inspect(doc)
        self.assertEqual(set(result(report)),{"jump"})
        issues = {i["action"]: i for i in report["issues"]}
        self.assertEqual(issues["bad"]["detail"],"curve order")
        self.assertEqual(issues["unknown"]["code"],"unsupported-target")
        self.assertEqual(issues["ambiguous"]["code"],"projection-required")
        doc["profiles"][0]["params"]["3|out|Xbox / LT"]={"analogOutput":{"route":"y"}}
        self.assertIn("ambiguous",result(inspect(doc)))

    def test_layout_and_nested_dependencies(self):
        doc = workspace(("chord","A",dict(trigger="组合键",members=["FnL"]),"键盘 / Q",{}),
                        ("gate","陀螺仪",dict(motion=dict(activation=dict(members=["FnL"]))),"鼠标 / 移动",mouse()),
                        ("layout","group-1",{},"Xbox / LS",{}),ordinary)
        p = doc["profiles"][0]
        board = dict(bundles=[dict(id="group-1",shape="axis",members=[None,"HidAxis1","HidAxis1","HidAxis2"])])
        p["layout"]=dict(boards=dict(DS4=board))
        p["controller"]=dict(kind="DS4",ports=["A","陀螺仪","HidAxis1"])
        self.assertEqual(set(result(inspect(doc))),{"jump"})
        p["controller"]["ports"]+=["FnL","HidAxis2"]
        report=inspect(doc)
        self.assertEqual(len(result(report)),4)
        self.assertEqual(result(report)["chord"]["inputs"][0]["members"],["button/FnL"])
        self.assertIn("pad/xbox/LS",report["targets"])

    def test_gestures_and_regions(self):
        doc=workspace(("a","A",dict(instanceId="g",slotIds=["tap"]),"键盘 / A",{}),
                      ("b","A",dict(instanceId="g",slotIds=["hold"]),"键盘 / B",{}),
                      ("walk","LS",dict(instanceId="stick",slotIds=["all"]),"Xbox / RS",{}),
                      ("sprint","LS",dict(instanceId="stick",slotIds=["outer"]),"键盘 / Shift",{}))
        doc["profiles"][0]["operationInstances"]={
            "g":dict(endpoint="A",kind="gestures",common=dict(exclusive=True),
                     slots=dict(tap={},hold=dict(trigger="长按",hold=610))),
            "stick":dict(endpoint="LS",kind="regions",common=dict(stickShape=dict(dead=[20,0])),
                         slots=dict(all=dict(kind="whole"),outer=dict(kind="outer",lo=80)))}
        report=inspect(doc)
        self.assertEqual(len(nodes(report)),2)
        self.assertEqual(result(report)["b"]["inputs"][0]["durationMs"],610)
        self.assertTrue(result(report)["a"]["inputs"][0]["exclusive"])
        self.assertEqual(result(report)["sprint"]["inputs"][0]["region"]["lower"],80)

    def test_misplaced_parameters_never_override_shared_state(self):
        doc = profile(left, right, aim)
        group = doc["profiles"][0]["operationInstances"]["lean"]
        group["slots"]["4"]["stages"] = {"flat": {"dead": 90}}
        report = inspect(doc)
        self.assertEqual(report["issues"][0]["code"],"common-in-slot")
        self.assertEqual(set(result(report)),{"right","aim"})
        self.assertEqual(nodes(report)["instance/lean"]["flat"]["dead"][0],5)
        del group["slots"]["4"]["stages"]
        group["common"]["motion"]["gestures"] = {"4":{"threshold":80}}
        self.assertEqual(set(result(inspect(doc))),{"aim"})

    def test_half_axis_and_controller_variant(self):
        doc = workspace(("x","group-1",{},"Xbox / LT",{}),
                        ("y","LS Y−",dict(axisBand=[-100,-10]),"键盘 / D",{}),
                        ("fn","FnL",{},"键盘 / Q",{}))
        p = doc["profiles"][0]
        p["controller"]["kind"]="DS4"
        p["layout"]=dict(boards=dict(DS4=dict(bundles=[
            dict(id="group-1",shape="axis",members=[None,"HidAxis1",None,None])])))
        report=inspect(doc)
        self.assertEqual(set(result(report)),{"x","y"})
        self.assertEqual(result(report)["x"]["inputs"][0]["signal"],"scalar")
        self.assertEqual(result(report)["y"]["inputs"][0]["band"],[-100,-10])
        self.assertEqual(report["issues"][0]["detail"],"FnL")

    def test_history_is_not_active_and_ids_survive_rename(self):
        doc=workspace(ordinary)
        previous=inspect(doc)
        doc["names"][0]="new name"
        doc["history"]={"0":{"in":["B"],"out":["键盘 / Z"]}}
        doc["profiles"].append({"bindings":{},"params":{}})
        current=inspect(doc)
        self.assertEqual(previous["targets"],current["targets"])
        self.assertEqual(nodes(previous),nodes(current))
        self.assertEqual(result(previous)["jump"]["outputs"],result(current)["jump"]["outputs"])
        doc["profile"]=1
        self.assertEqual(inspect(doc)["actions"],[])

    def test_file_read_only_and_touch_reference(self):
        doc=workspace(ordinary,("surface","触摸板",dict(touchInput=[dict(area=dict(id="t"),op=dict(type="contact"))]),"键盘 / Q",{}))
        doc["profiles"][0]["touchBoard"]={"zones":[]}
        with tempfile.TemporaryDirectory() as d:
            p=Path(d)/"source.json"
            data=json.dumps(doc,ensure_ascii=False).encode()
            p.write_bytes(data)
            report=json.loads(subprocess.check_output([exe,"--inspect",p]))
            self.assertEqual(report["issues"][0]["code"],"unresolved-region")
            self.assertEqual(p.read_bytes(),data)
        doc["profiles"][0]["touchBoard"]["zones"].append({"id":"t"})
        self.assertEqual(len(inspect(doc)["actions"]),2)
        doc["profiles"][0]["touchBoard"]["zones"].append({"id":"t"})
        self.assertEqual(inspect(doc)["issues"][0]["code"],"unresolved-region")
        doc["actionIds"]=["same","same"]
        with self.assertRaises(ValueError):
            inspect(doc)


if __name__=="__main__":
    unittest.main()
