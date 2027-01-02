"""Black-box P3 tests. No desktop files, connected devices or user profile."""
import ctypes as c
import json
import sys
import tempfile
import unittest
from concurrent.futures import ThreadPoolExecutor
from copy import deepcopy
from pathlib import Path

from workspace_api import editor

dll = c.CDLL(str(Path(sys.argv.pop(1)).resolve()))
call = editor(dll)
Q, E, K, W = ("键盘 / " + k for k in "QEKW")
MOVE = "鼠标 / 移动"
GYRO = "陀螺仪"


def row(left=(), right=(), **values):
    return {"in": list(left), "out": list(right), **values}


def profile(pid="main"):
    return dict(profileId=pid, bindings={}, params={}, layout={"art": "keep"},
                controller=dict(kind="DSE", key="a", signature="b", accel=True,
                                ports=["A", "B", "X", "Y", "FnL", "LT", "LS", "RS", GYRO, "触摸板"]))


def document():
    return dict(profile=0, names=["瞄准", "交互", "喝药"], actionIds=["aim", "use", "drink"],
                history={}, profiles=[profile(), profile("other")])


def active(r):
    doc = r["document"]
    return doc["profiles"][doc["profile"]]


def start(doc, *ops, **kwargs):
    return call(dict(document=doc, commands=ops, expected=0, id="start", **kwargs))


def edit(r, *ops, undo=None, **kw):
    req = dict(state=r["state"], expected=r["revision"], id=str(r["revision"]+1), **kw)
    if undo:
        req.update(undo=undo)
    else:
        req.update(commands=ops)
    return call(req)


def confirm(r, session="one", update=False, **kw):
    request=dict(state=r["state"],expected=r["revision"],id="ack-"+str(r["revision"]+1),
                 session=session,**kw)
    request["applied" if update else "started"]=active(r)["profileId"]
    return call(request)


def bind(action, side, port, **data):
    return dict(op="bind", action=action, side=side, port=port, settings=data)


def shared_preset_fixture():
    def tune(state, gesture, exclusive, **options):
        slots = [dict(trigger=gesture, **options), dict(trigger="按下")]
        return edit(state, view="editor", edits=[
            dict(path=["profiles","0","params",f"{i}|in|X"],
                 value=dict(editOperation=dict(id="shared",kind="gestures"),
                            exclusive=exclusive,**slot)) for i,slot in enumerate(slots)])
    doc=document()
    for p in doc["profiles"]:
        p["name"]=p["profileId"]
        p.pop("layout")
    r = start(doc, bind("aim","in","X",trigger="长按"),bind("aim","out",E),
              bind("use","in","X"),bind("use","out",Q))
    r = confirm(tune(r,"长按",False,hold=610))
    r = confirm(tune(r,"双击",True,doubleMs=225),"two")
    r = edit(r,dict(op="select",profile="other"),bind("use","out",Q))
    if r["pending"]:
        r = edit(r,dict(op="choose",revision=r["revision"],action="use",side="in",port="X",choice=0))
    r = edit(r,bind("aim","out",E),view="editor")
    return r


class ReleaseScenarios(unittest.TestCase):
    def test_preset_entry_points_preserve_the_live_operation(self):
        r=shared_preset_fixture()
        self.assertTrue(r["editor"]["profiles"][1]["params"]["1|in|X"]["exclusive"])
        options = r["pending"][0]["options"]
        hold, = [i for i,opt in enumerate(options) if opt["settings"]["trigger"]=="长按"]
        variants = r["editor"]["history"]["0"]
        candidates = [variants["settings"]["0|in|X"],*variants["variants"]["in|X"]]
        index = next(i for i,v in enumerate(candidates) if v["trigger"]=="长按")
        for cmd in [dict(op="choose",revision=r["revision"],choice=hold),dict(op="bind",variant=index)]:
            result = edit(r,dict(cmd,action="aim",side="in",port="X"),view="editor")
            params = result["editor"]["profiles"][1]["params"]
            self.assertTrue(params["1|in|X"]["exclusive"])
            self.assertTrue(params["0|in|X"]["exclusive"])
            self.assertEqual(params["0|in|X"]["hold"],610)
            self.assertEqual(result["document"]["history"],r["document"]["history"])

    def test_mixed_profile_growth_delete_restore_and_old_full_log(self):
        with tempfile.TemporaryDirectory() as temp:
            folder=Path(temp)
            file=folder/"editor-p3.json"
            def send(**kw):
                return call(dict(view="editor",inspect=False,**kw),folder)
            doc=json.loads((Path(__file__).parent/"fixtures/mixed-orbit.json").read_bytes())
            first=send(document=doc,id="init",expected=0)
            export=send(expected=1,exportProfile=active(first)["profileId"])
            add=dict(op="importProfile",file=export)
            for n in range(1,36):
                result=send(id=f"add{n}",expected=n,commands=[add])
            self.assertEqual(len(result["document"]["profiles"]),len(doc["profiles"])+35)
            state=json.loads(file.read_bytes())
            self.assertLessEqual(len(state["journal"]),32)
            self.assertLess(file.stat().st_size,2*1024*1024)
            # Recreate a valid legacy workspace near its old size cap.
            state["journal"]=[dict(id="old",changes=[],request="x")]
            state["journal"][0]["request"]="x"*(4*1024*1024-len(json.dumps(state).encode())-64)
            file.write_text(json.dumps(state),encoding="utf8")
            before=send(load=True)
            last=active(before)["profileId"]
            for scope in ("variant","library"):
                rev=before["revision"]
                deleted=send(expected=rev,id=f"del{scope}",commands=[dict(op="deleteProfile",profile=last,scope=scope)])
                self.assertEqual(len(deleted["document"]["profiles"]),len(doc["profiles"])+34)
                before=send(expected=rev+1,id=f"undo{scope}",undo=f"del{scope}")
                self.assertEqual(send(load=True)["document"],result["document"])
            profiles=before["editor"]["profiles"]+[profile("blank")]
            created=send(expected=before["revision"],id="blank",edits=[dict(path=["profiles"],value=profiles)])
            self.assertEqual(created["document"]["profiles"][-1]["profileId"],"blank")
            self.assertEqual(send(load=True)["document"],created["document"])


class LayerWorkspace(unittest.TestCase):
    def test_profile_import_translates_motion_condition_and_keeps_time(self):
        d=document()
        p=d["profiles"][0]
        p.update(name="aim",behaviorLayers=[dict(id="scope",name="开镜",conditions=[
            dict(port=GYRO,event="hold",action="aim"),dict(port="B",event="double",exit=True,ms=220),
            dict(system="cursor",event="hold",state="hidden")],
            rows={"drink":{"member":True}})])
        src=start(d)
        bundle=call(dict(state=src["state"],exportProfile="main"))
        other=document()
        other["actionIds"][0]="same-name-new-id"
        result=edit(start(other),dict(op="importProfile",file=bundle))
        tests=active(result)["behaviorLayers"][0]["conditions"]
        self.assertEqual(tests[0]["action"],"same-name-new-id")
        self.assertEqual(tests[1],dict(port="B",event="double",exit=True,ms=220))
        self.assertEqual(tests[2],dict(system="cursor",event="hold",state="hidden"))

    def test_unfinished_member_keeps_identity_without_base_or_history(self):
        d=document()
        p=d["profiles"][0]
        p.update(name="pending",behaviorLayers=[dict(id="shop",name="商店",port="B",mode="hold",
                                                    rows={"drink":{"member":True}})])
        src=start(d)
        bundle=call(dict(state=src["state"],exportProfile="main"))
        other=document()
        other["actionIds"][2]="rekeyed"
        result=edit(start(other),dict(op="importProfile",file=bundle))
        self.assertEqual(active(result)["behaviorLayers"][0]["rows"],{"rekeyed":{"member":True}})
        self.assertFalse(active(result)["bindings"])
        self.assertFalse(result["inspection"]["actions"])
        self.assertNotIn("2",result["document"]["history"])


    @staticmethod
    def shop(**rows):
        return dict(id="shop",name="商店",port="LT",mode="hold",threshold=20,rows=rows)

    @staticmethod
    def line(name,port,layer=""):
        return dict(name=name,port=port,layer=layer,checked=True)

    def test_pad_defaults_never_become_a_history_or_reservation(self):
        d=document()
        p=d["profiles"][0]
        p["padDefaults"]={"DSE":{}}
        p["behaviorLayers"]=[dict(self.shop(),padDefaults={"Xbox":{}})]
        r=start(d,view="editor")
        self.assertTrue(all(a["implicit"] for a in r["inspection"]["actions"]))
        self.assertEqual(confirm(r)["document"]["history"],{})
        q=edit(r,dict(op="quick",input="B",output="Xbox / A",layer="shop"),view="editor")
        self.assertFalse(q["document"]["history"])
        for layer,claimed in [("",False),("shop",True)]:
            state={i["input"]:i["occupied"] for i in q["padRoutes"][layer]}
            self.assertEqual(state["B"],claimed)
            self.assertFalse(state["A"])
        logged=confirm(q)["document"]["history"]
        self.assertEqual(len(logged),1)
        self.assertEqual(logged["3"]["layerSources"],{"in|B":[["商店"]],"out|Xbox / A":[["商店"]]})
        undone=edit(q,undo=str(r["revision"]+1),view="editor")
        self.assertFalse(any(i["occupied"] for i in undone["padRoutes"]["shop"]))
        self.assertEqual(undone["document"]["names"],d["names"])

    def test_quick_pad_axis_settings_and_history(self):
        d=document()
        d["profiles"][0]["padDefaults"]={"Xbox":{}}
        q=start(d,dict(op="quick",input="LT",output="Xbox / RT"),
                dict(op="quick",input="RS",output="Xbox / LS"),view="editor")
        self.assertEqual(active(q)["params"]["3|in|LT"]["axisBand"],[0,100])
        self.assertFalse(active(q)["params"]["4|in|RS"]["stickShape"]["on"])
        receipt=confirm(q)["document"]["history"]
        self.assertEqual(set(receipt),{"3","4"})
        self.assertEqual(receipt["3"]["settings"]["3|in|LT"]["axisBand"],[0,100])

    def test_scope_reservations_and_completion_work_in_both_directions(self):
        for side,ports in (("in",["A","B"]),("out",[Q,K])):
            with self.subTest(side=side):
                d=document()
                d["profiles"][0]["padDefaults"]={"Xbox":{}}
                d["history"]={"0":row(["A"],[Q]),"1":row(["A"],[Q]),
                              "2":row(["A","B"],[K]) if side=="in" else row(["B"],[Q,K])}
                for item in d["history"].values():
                    item["layerSources"]={end+"|"+port:[["","商店"]] for end in ("in","out") for port in item[end]}
                if side=="in":
                    commands=[dict(op="table",layers=[self.shop()],rows=[
                        self.line("瞄准",Q),self.line("喝药",K,"shop"),self.line("交互",Q,"shop")])]
                else:
                    d["profiles"][0]["behaviorLayers"]=[self.shop()]
                    commands=[bind("aim","in","A"),dict(bind("drink","in","B"),layer="shop"),
                              dict(bind("use","in","A"),layer="shop")]
                r=start(d,*commands)
                self.assertFalse(r["pending"])
                self.assertEqual(active(r)["bindings"]["0"][side],ports[:1])
                layer=active(r)["behaviorLayers"][0]["rows"]
                self.assertEqual(layer["use"][side],ports[:1])
                self.assertEqual(layer["drink"][side],ports[1:])
                self.assertFalse(r["inspection"]["issues"])

    def test_forget_does_not_revoke_existing_layer_or_base_binding(self):
        d=document()
        d["history"]["1"]=row(["A"],[E],layerSources={"in|A":[["商店"]]})
        r=start(d,dict(op="table",layers=[self.shop()],rows=[self.line("交互",E,"shop")]))
        self.assertEqual(active(r)["behaviorLayers"][0]["rows"]["use"]["auto"]["in"],"A")
        result=edit(r,dict(op="forget",action="use",side="in",port="A",layer="shop"))
        saved=active(result)["behaviorLayers"][0]["rows"]["use"]
        self.assertEqual(saved["in"],["A"])
        self.assertNotIn("auto",saved)
        self.assertFalse(active(result)["bindings"])

    def test_distinct_history_is_restored_per_layer_without_editing_other_slots(self):
        d=document()
        p=d["profiles"][0]
        p["bindings"]["0"]=row(["A"],[Q])
        def hold(ms):
            return dict(trigger="长按",hold=ms,editOperation=dict(id="button",kind="gestures"))
        p["params"]["0|in|A"]=hold(500)
        p["behaviorLayers"]=[self.shop(aim=row(["A"],[Q],params={"in|A":hold(250)}))]
        logged=confirm(start(d,view="editor"),view="editor")
        other=edit(logged,dict(op="select",profile="other"))
        restored=edit(other,dict(op="table",layers=[self.shop()],rows=[self.line("瞄准",Q,"shop")]))
        self.assertEqual(restored["pending"],[])
        chosen=edit(restored,view="editor")
        saved=chosen["editor"]["profiles"][1]
        self.assertEqual(saved["behaviorLayers"][0]["rows"]["aim"]["params"]["in|A"]["hold"],250)
        self.assertNotIn("0",saved["bindings"])
        self.assertEqual(chosen["editor"]["profiles"][0]["params"]["0|in|A"]["hold"],500)

    def test_simultaneous_choices_require_correct_layer(self):
        d=document()
        d["history"]["1"]=row(["A","B"],[E],layerSources={"in|A":[["商店"]],"in|B":[["商店"]]})
        r=start(d,dict(op="table",layers=[self.shop()],rows=[self.line("交互",E,"shop")]))
        self.assertEqual([p["layer"] for p in r["pending"]],["shop"])
        choice=dict(op="choose",revision=r["revision"],action="use",side="in",choice=0,port="A")
        with self.assertRaisesRegex(ValueError,"no longer pending"):
            edit(r,choice)
        result=edit(r,dict(choice,layer="shop"))
        self.assertEqual(active(result)["behaviorLayers"][0]["rows"]["use"]["in"],["A"])
        self.assertFalse(active(result)["bindings"])
        self.assertFalse(result["pending"])

    def test_mixed_table_shared_identity_drafts_rejection_and_undo(self):
        d=document()
        r=start(d)
        cmd=dict(op="table",layers=[self.shop()],rows=[self.line("确认",E),self.line("确认",Q,"shop"),
            dict(self.line("喝药","","shop"),nameOnly=True)])
        for invalid in [self.line("确认",K,"shop"),self.line("后退",K,"gone")]:
            with self.assertRaises(ValueError):
                edit(r,dict(cmd,rows=cmd["rows"]+[invalid]))
        result=edit(r,cmd)
        self.assertEqual(result["document"]["names"].count("确认"),1)
        action=result["document"]["actionIds"][-1]
        self.assertEqual(active(result)["bindings"]["3"]["out"],[E])
        shop=active(result)["behaviorLayers"][0]["rows"]
        self.assertEqual(shop[action]["out"],[Q])
        self.assertTrue(shop["drink"]["member"])
        self.assertEqual(result["document"]["history"],{})
        self.assertEqual(edit(result,undo=str(r["revision"]+1))["document"],r["document"])

    def test_library_import_never_auto_starts_a_layer_row(self):
        d=document()
        d["profiles"][0]["behaviorLayers"]=[self.shop(use={"in":["A"]})]
        r=start(d,dict(op="table",libraryOnly=True,layers=[self.shop()],
                       rows=[self.line("交互",E,"shop")]))
        self.assertEqual(r["document"]["layerSuggestions"]["use"]["商店"],[E])
        self.assertTrue(active(r)["behaviorLayers"][0]["rows"]["use"]["deferOut"])
        self.assertFalse(r["inspection"]["actions"])

    def test_quick_samples_ignore_held_gate_and_undo_only_one_scope(self):
        d=document()
        p=d["profiles"][0]
        p["bindings"]["0"]=row(["A"],[Q])
        p["behaviorLayers"]=[self.shop()]
        r=start(d)
        samples=[dict(ms=t,down=["A"],outputs=[E],travel={"LT":.9}) for t in (0,70)]
        result=edit(r,dict(op="quick",samples=samples,layer="shop"))
        self.assertEqual(active(result)["bindings"],p["bindings"])
        self.assertFalse(result["document"]["history"])
        rec=confirm(result)["document"]["history"]
        self.assertEqual((rec["3"]["in"],rec["3"]["out"]),(["A"],[E]))
        self.assertEqual((rec["0"]["in"],rec["0"]["out"]),(["A"],[Q]))
        self.assertEqual(edit(result,undo=str(r["revision"]+1))["document"],r["document"])
        with self.assertRaisesRegex(ValueError,"unknown operation layer"):
            edit(r,dict(op="quick",samples=samples,layer="removed"))

    def test_two_branches_one_port_rebuild_only_the_same_live_session(self):
        def hold(ms):
            return dict(trigger="长按",hold=ms)
        d=document()
        p=d["profiles"][0]
        p["bindings"]["0"]=row(["A"],[Q])
        p["params"]["0|in|A"]=hold(500)
        p["behaviorLayers"]=[self.shop(aim=row(["A"],[Q],params={"in|A":hold(250)}),use={"in":["B"]})]
        def durations(result):
            hist=result["document"]["history"]
            self.assertNotIn("1",hist)
            self.assertEqual(hist["0"]["settings"]["0|in|A"],hold(500))
            return sorted(x["hold"] for x in hist["0"]["variants"]["in|A"])
        r=confirm(start(d))
        self.assertEqual(durations(r),[250])
        draft=edit(r,dict(bind("aim","in","A",**hold(300)),layer="shop"))
        self.assertEqual(durations(draft),[250])
        applied=confirm(draft,update=True)
        self.assertEqual(durations(applied),[300])
        later=edit(applied,dict(bind("aim","in","A",**hold(350)),layer="shop"))
        self.assertEqual(durations(confirm(later,"two")),[300,350])
        self.assertEqual(active(later)["params"]["0|in|A"],hold(500))

    def test_editor_template_and_history_are_separate(self):
        d=document()
        p=d["profiles"][0]
        p.update(name="test")
        p["bindings"]["0"]=row(["A"],[Q])
        p["params"]["0|in|A"]={"trigger":"长按","hold":500,
                                  "editOperation":{"id":"button","kind":"gestures"}}
        variant=deepcopy(p["params"]["0|in|A"])
        variant["hold"]=250
        p["behaviorLayers"]=[dict(id="scope",name="开镜",mode="hold",port="LT",
                               rows={"aim":row(["A"],[Q],params={"in|A":variant}),
                                     "use":row(["B"],[E])})]
        result=start(d,view="editor")
        self.assertEqual(result["inspection"]["issues"],[])
        canonical=active(result)
        self.assertEqual(canonical["operationInstances"]["button"]["slots"]["aim/0"]["hold"],500)
        patch=canonical["behaviorLayers"][0]["rows"]["aim"]["params"]["in|A"]
        self.assertEqual(patch["operationTemplate"]["slots"]["aim/0"]["hold"],250)
        self.assertEqual(active(confirm(result))["operationInstances"],canonical["operationInstances"])
        self.assertEqual(result["document"]["history"],{})
        history=confirm(result,view="editor")["editor"]["history"]
        self.assertEqual(history["1"]["in"],["B"])
        self.assertEqual(history["1"]["out"],[E])
        self.assertEqual(history["0"]["settings"]["0|in|A"]["hold"],500)
        self.assertEqual(history["0"]["variants"]["in|A"][0]["hold"],250)
        reopened=call(dict(state=result["state"],load=True,view="editor"))["editor"]
        edited=reopened["profiles"][0]["behaviorLayers"][0]["rows"]["aim"]["params"]["in|A"]
        self.assertEqual(edited["hold"],250)
        self.assertEqual(edited["editOperation"]["id"],"button")

    def test_export_keeps_layer_only_actions_and_rekeys_them(self):
        d=document()
        p=d["profiles"][0]
        p.update(name="layered",behaviorLayers=[dict(id="one",name="驾驶",port="B",mode="toggle",
                                                rows={"drink":row(["A"],[E])})])
        src=start(d)
        bundle=call(dict(state=src["state"],exportProfile="main"))
        self.assertEqual(bundle["document"]["names"],["喝药"])
        other=document()
        other["actionIds"][2]="remapped"
        result=edit(start(other),dict(op="importProfile",file=bundle))
        self.assertEqual(active(result)["behaviorLayers"][0]["rows"],{"remapped":row(["A"],[E])})
        self.assertEqual(result["inspection"]["actions"][0]["id"],"remapped")

class LayerMemory(unittest.TestCase):
    def gyro_history(self):
        file=Path(__file__).resolve().parents[1]/"examples"/"layers.freeinput.json"
        d=json.loads(file.read_text(encoding="utf8"))["document"]
        p=d["profiles"][0]
        layer=p["behaviorLayers"][0]
        param=p["params"]["0|in|"+GYRO]
        param["motion"]["stages"]["space"].update(on=True,dead=5,overall21_dead=5)
        scoped=deepcopy(param)
        scoped["motion"]["stages"]["space"].update(dead=12,overall21_dead=12)
        layer["rows"]["view"]["params"]["in|"+GYRO]=scoped
        # Context is the name. Neither UUID nor condition is portable.
        target=dict(layer,id="new-ads",port="RT",rows={})
        fresh=dict(profileId="fresh",bindings={},params={},behaviorLayers=[target])
        d["profiles"].append(fresh)
        r=confirm(start(d))
        self.assertEqual(r["document"]["history"]["0"]["layerSources"],
                         {"in|"+GYRO:[[""],["开镜"]],"out|"+MOVE:[[""],["开镜"]]})
        return edit(r,dict(op="select",profile="fresh"))

    @staticmethod
    def pair(state,layer):
        p=active(state)
        params=p["behaviorLayers"][0]["rows"]["view"]["params"] if layer else p["params"]
        prefix="" if layer else "0|"
        dead=params[prefix+"in|"+GYRO]["motion"]["stages"]["space"]["dead"]
        scale=params[prefix+"out|"+MOVE]["analogOutput"]["paths"]["xy"]["scale"]
        return (dead,scale)

    def test_actual_gyro_and_angle_recall_in_both_orders(self):
        fresh=self.gyro_history()
        for side,port in (("in",GYRO),("out",MOVE)):
            for order in (("","new-ads"),("new-ads","")):
                with self.subTest(side=side,order=order):
                    r=fresh
                    for layer in order:
                        r=edit(r,dict(op="bind",side=side,port=port,action="view",layer=layer))
                        self.assertFalse(r["pending"])
                        self.assertFalse(r["inspection"]["issues"])
                    self.assertEqual(self.pair(r,False),(5,100))
                    self.assertEqual(self.pair(r,True),(12,50))
                    self.assertEqual(edit(r)["document"],r["document"])

    def test_cross_layer_variant_requires_explicit_transfer(self):
        r=self.gyro_history()
        for side,port in (("in",GYRO),("out",MOVE)):
            with self.assertRaisesRegex(ValueError,"another layer"):
                edit(r,dict(op="bind",action="view",side=side,port=port,layer="new-ads",variant=0))
        # Editing a parameter by hand is still allowed.
        manual=edit(r,dict(op="bind",action="view",side="out",port=MOVE,layer="new-ads",
                           settings=r["document"]["history"]["0"]["settings"]["0|out|"+MOVE]))
        self.assertEqual(self.pair(edit(manual),True),(12,100))
        self.assertEqual(self.pair(edit(manual,dict(op="select",profile="p1")),True),(12,50))

    def test_no_matching_layer_and_no_legacy_origins_do_not_cross_fill(self):
        r=self.gyro_history()
        for legacy in (False,True):
            d=deepcopy(r["document"])
            if legacy:
                del d["history"]["0"]["layerSources"]
            else:
                d["profiles"][1]["behaviorLayers"][0]["name"]="载具"
            for side,port in (("in",GYRO),("out",MOVE)):
                result=start(d,dict(op="bind",action="view",layer="new-ads",side=side,port=port,settings={}))
                self.assertFalse(result["pending"])
                patch=active(result)["behaviorLayers"][0]["rows"]["view"]
                self.assertEqual(patch[side],[port])
                self.assertFalse(patch.get("in" if side=="out" else "out"))

    def button_history(self):
        d=document()
        p=d["profiles"][0]
        p["bindings"]["0"]=row(["A"],[Q])
        p["params"]["0|out|"+Q]=dict(repeat=True,hz=6)
        p["params"]["0|in|A"]=dict(trigger="长按",hold=500)
        scope=LayerWorkspace.shop(aim={"in":["A"],"out":[Q],"params":{
            "in|A":dict(trigger="长按",hold=200),"out|"+Q:dict(repeat=True,hz=12)}})
        p["behaviorLayers"]=[scope]
        d["profiles"][1]["behaviorLayers"]=[dict(scope,id="other-shop",rows={})]
        return confirm(start(d))

    def test_same_layer_competition_does_not_choose_latest(self):
        r=edit(self.button_history(),dict(bind("aim","in","A",trigger="长按",hold=300),layer="shop"))
        r=confirm(r,"later")
        r=edit(r,dict(op="select",profile="other"),
               dict(op="table",rows=[LayerWorkspace.line("瞄准",Q,"other-shop")]))
        choice,=r["pending"]
        self.assertEqual(sorted(o["settings"]["hold"] for o in choice["options"]),[200,300])
        self.assertEqual(choice["layer"],"other-shop")
        self.assertEqual(active(r)["behaviorLayers"][0]["rows"]["aim"]["params"]["out|"+Q]["hz"],12)

    def test_shared_origins_split_and_merge_on_live_retune(self):
        r=self.button_history()
        def update(previous,value):
            changed=edit(previous,dict(bind("aim","in","A",trigger="长按",hold=value),layer="shop"))
            return confirm(changed,update=True)
        shared=update(r,500)
        h=shared["document"]["history"]["0"]
        self.assertEqual(h["layerSources"]["in|A"],[["","商店"]])
        self.assertNotIn("in|A",h.get("variants",{}))
        separate=update(shared,320)
        h=separate["document"]["history"]["0"]
        self.assertEqual(h["layerSources"]["in|A"],[[""],["商店"]])
        self.assertEqual([v["hold"] for v in h["variants"]["in|A"]],[320])
        # Baseline from the previous session must retain all its sources.
        later=confirm(separate,"later")
        later=confirm(edit(later,dict(bind("aim","in","A",trigger="长按",hold=360),layer="shop")),
                      "later",update=True)
        h=later["document"]["history"]["0"]
        self.assertEqual(h["layerSources"]["in|A"],[[""],["商店"],["商店"]])
        forgotten=edit(later,dict(op="forget",action="aim",side="in",port="A"))
        h=forgotten["document"]["history"]["0"]
        self.assertEqual(h["layerSources"]["in|A"],[["商店"],["商店"]])
        forgotten=edit(forgotten,dict(op="forget",action="aim",side="in",port="A",layer="shop"))
        self.assertNotIn("in|A",forgotten["document"]["history"]["0"]["layerSources"])
        self.assertEqual(h["layerSources"]["out|"+Q],[[""],["商店"]])

    def test_quick_and_mixed_table_keep_each_sides_settings(self):
        r=edit(self.button_history(),dict(op="select",profile="other"))
        quick=dict(op="quick",input="A",output=Q,layer="other-shop")
        suggestion,=edit(r,quick,preview=True)["pending"]
        option,=suggestion["options"]
        self.assertEqual((option["input"]["hold"],option["output"]["hz"]),(200,12))
        paired=edit(r,dict(quick,choice=0))
        self.assertEqual(active(paired)["behaviorLayers"][0]["rows"]["aim"]["params"]["in|A"]["hold"],200)
        mixed=edit(r,dict(op="table",rows=[LayerWorkspace.line("瞄准",Q),
                                          LayerWorkspace.line("瞄准",Q,"other-shop")]))
        self.assertFalse(mixed["pending"])
        params=active(mixed)["behaviorLayers"][0]["rows"]["aim"]["params"]
        self.assertEqual((params["in|A"]["hold"],params["out|"+Q]["hz"]),(200,12))
        self.assertEqual(active(mixed)["params"]["0|out|"+Q]["hz"],6)
        self.assertEqual(active(mixed)["params"]["0|in|A"]["hold"],500)
        self.assertEqual(edit(mixed,undo=str(r["revision"]+1))["document"],r["document"])

    def test_only_same_layer_choices_can_compete(self):
        d=document()
        d["profiles"][0]["behaviorLayers"]=[LayerWorkspace.shop()]
        d["history"]["0"]=row(["A","B"],[Q],layerSources={"in|A":[["商店"]],"in|B":[[""]]})
        d["history"]["1"]=row(["A"],[E],layerSources={"in|A":[["商店"]]})
        first=LayerWorkspace.line("瞄准",Q,"shop")
        second=LayerWorkspace.line("交互",E,"shop")
        r=start(d,dict(op="table",rows=[first]))
        self.assertEqual(active(r)["behaviorLayers"][0]["rows"]["aim"]["in"],["A"])
        r=edit(r,dict(op="table",rows=[second]))
        rows=active(r)["behaviorLayers"][0]["rows"]
        self.assertFalse(rows["aim"].get("in"))
        self.assertFalse(rows["use"].get("in"))
        self.assertEqual({p["action"] for p in r["pending"]},{"aim","use"})
        self.assertTrue(all(p["layer"]=="shop" for p in r["pending"]))


class LayerAssignments(unittest.TestCase):
    @staticmethod
    def assign(mode, source, targets=(), actions=("aim",), **opts):
        return {"op":"assign", "mode":mode, "from":source, "actions":actions, "targets":targets, **opts}

    def fixture(self):
        d=document()
        p=d["profiles"][0]
        p["behaviorLayers"]=[LayerWorkspace.shop(),dict(LayerWorkspace.shop(),id="menu",name="菜单",port="B")]
        p["bindings"]["0"]=row(["A"],[Q])
        p["params"]["0|in|A"]=dict(trigger="长按",hold=540)
        p["params"]["0|out|"+Q]=dict(repeat=True,hz=12)
        return d

    def test_parameter_draft_neither_imports_base_nor_blocks_explicit_share(self):
        d=self.fixture()
        shop=d["profiles"][0]["behaviorLayers"][0]
        shop["rows"]["aim"]={"params":{"in|A":{"trigger":"长按","hold":180}}}
        initial=start(d)
        self.assertFalse(any(a.get("layer") for a in initial["inspection"]["actions"]))
        shared=edit(initial,self.assign("share","",["shop"]))
        target=active(shared)["behaviorLayers"][0]["rows"]["aim"]
        self.assertEqual((target["in"],target["out"]),(["A"],[Q]))
        self.assertEqual(target["params"]["in|A"]["hold"],540)
        self.assertFalse(shared["document"]["history"])
        with self.assertRaisesRegex(ValueError,"target already contains"):
            edit(shared,self.assign("share","",["shop"]))

    def test_batch_share_move_and_atomic_rejection(self):
        d=self.fixture()
        r=start(d,bind("use","in","X"),bind("use","out",E))
        share=self.assign("share","",["shop","menu"],["aim","use"])
        s=edit(r,share)
        self.assertFalse(s["document"]["history"])
        self.assertEqual(s["document"]["actionIds"],d["actionIds"])
        for layer in active(s)["behaviorLayers"]:
            self.assertEqual(layer["rows"]["aim"]["params"]["out|"+Q]["hz"],12)
            self.assertEqual(layer["rows"]["use"]["in"],["X"])
        with self.assertRaisesRegex(ValueError,"already contains"):
            edit(s,self.assign("move","shop",["menu"],["use","aim"]))
        self.assertEqual(edit(s,undo="2")["document"],r["document"])
        moved=edit(r,self.assign("move","",["shop"],["use","aim"]))
        self.assertFalse(active(moved)["bindings"])
        self.assertFalse(active(moved)["params"])
        self.assertEqual(active(moved)["behaviorLayers"][0]["rows"]["aim"]["params"]["in|A"]["hold"],540)
        self.assertEqual(moved["document"]["profiles"][1],r["document"]["profiles"][1])
        self.assertEqual(edit(moved,undo="2")["document"],r["document"])

    def test_independent_action_survives_base_move_and_removal(self):
        d=self.fixture()
        p=d["profiles"][0]
        p["behaviorLayers"][1]["rows"]["aim"]=row(["A"],[Q],params={
            "in|A":dict(trigger="长按",hold=180),"out|"+Q:dict(repeat=True,hz=12)})
        m=edit(start(d),self.assign("move","",["shop"]))
        other=active(m)["behaviorLayers"][1]["rows"]["aim"]
        self.assertEqual(other["params"]["in|A"]["hold"],180)
        self.assertEqual(other["params"]["out|"+Q]["hz"],12)
        logged=confirm(m)
        self.assertEqual(logged["document"]["history"]["0"]["layerSources"]["out|"+Q],[["商店","菜单"]])
        removed=edit(logged,self.assign("remove","shop"))
        self.assertFalse(active(removed)["behaviorLayers"][0]["rows"])
        self.assertEqual(removed["document"]["history"],logged["document"]["history"])
        self.assertEqual(active(removed)["behaviorLayers"][1]["rows"]["aim"],other)

    def test_share_prefers_destination_both_ends_and_retune_is_local(self):
        d=self.fixture()
        r=edit(start(d),self.assign("share","",["shop"]))
        r=edit(r,dict(bind("aim","in","A",trigger="长按",hold=250),layer="shop"),
              dict(bind("aim","out",Q,repeat=True,hz=7),layer="shop"))
        r=confirm(r)
        r=edit(r,self.assign("remove","shop"))
        s=edit(r,self.assign("share","",["shop"]))
        self.assertEqual(s["document"]["history"],r["document"]["history"])
        t=active(s)["behaviorLayers"][0]["rows"]["aim"]["params"]
        self.assertEqual((t["in|A"]["hold"],t["out|"+Q]["hz"]),(250,7))
        self.assertEqual(edit(s)["document"],s["document"])
        changed=edit(s,dict(bind("aim","in","A",trigger="长按",hold=355),layer="shop"))
        logged=confirm(changed,update=True)
        h=logged["document"]["history"]["0"]
        self.assertEqual(h["settings"]["0|in|A"]["hold"],540)
        self.assertEqual([x["hold"] for x in h["variants"]["in|A"]],[355])
        forgotten=edit(logged,dict(op="forget",action="aim",side="out",port=Q,layer="shop"))
        again=confirm(forgotten,update=True)
        self.assertEqual(again["document"]["history"]["0"]["layerSources"]["out|"+Q],[[""]])

    def test_live_retune_through_peer_value_then_restart(self):
        r=edit(start(self.fixture()),self.assign("share","",["shop"]))
        def tune(r,ms):
            return edit(r,dict(bind("aim","in","A",trigger="长按",hold=ms),layer="shop"))
        for n,ms in enumerate([280,340,540,340,220]):
            r=confirm(tune(r,ms),update=n!=0)
            h=r["document"]["history"]["0"]
            self.assertEqual(h["settings"]["0|in|A"]["hold"],540)
            variants=h.get("variants",{}).get("in|A",[])
            self.assertEqual([x["hold"] for x in variants],[] if ms==540 else [ms])
            self.assertEqual(h["layerSources"]["in|A"],[["","商店"]] if ms==540 else [[""],["商店"]])
        stopped=tune(r,320)
        self.assertEqual(stopped["document"]["history"],r["document"]["history"])
        learned=confirm(stopped,"two")["document"]["history"]["0"]
        self.assertEqual(sorted(x["hold"] for x in learned["variants"]["in|A"]),[220,320])
        self.assertEqual(learned["layerSources"]["in|A"],[[""],["商店"],["商店"]])

    def test_layer_suggestion_only_completes_in_its_library_after_rename(self):
        d=document()
        d["profiles"][0]["behaviorLayers"]=[LayerWorkspace.shop()]
        r=start(d,dict(op="table",libraryOnly=True,rows=[LayerWorkspace.line("瞄准",E,"shop")]))
        self.assertFalse(r["document"]["history"])
        saved=deepcopy(r["document"])
        saved["profiles"][0]["behaviorLayers"][0].update(name="商店菜单",libraryKey="商店")
        r=start(saved,bind("aim","in","A"),dict(bind("aim","in","A"),layer="shop"))
        self.assertEqual(active(r)["bindings"]["0"]["out"],[])
        self.assertEqual(active(r)["behaviorLayers"][0]["rows"]["aim"]["out"],[E])
        logged=confirm(r)
        self.assertEqual(logged["document"]["history"]["0"]["layerSources"]["out|"+E],[["商店"]])
        self.assertFalse(logged["document"].get("layerSuggestions"))

    def test_first_assignment_never_picks_up_an_unrequested_base_endpoint(self):
        for command in [dict(op="table",rows=[LayerWorkspace.line("瞄准",E,"shop")]),
                        dict(bind("aim","out",E),layer="shop"),
                        dict(bind("aim","in","B"),layer="shop")]:
            r=edit(start(self.fixture()),command)
            side="out" if command.get("side")=="in" else "in"
            self.assertEqual(active(r)["behaviorLayers"][0]["rows"]["aim"][side],[])
            self.assertFalse(any(a.get("layer") for a in r["inspection"]["actions"]))
            self.assertNotIn("商店",str(confirm(r)["document"]["history"]))
            self.assertEqual(edit(r)["document"],r["document"])

    def test_learning_preserves_physical_port_order_when_batching_layers(self):
        d=self.fixture()
        d["profiles"][0]["bindings"]["0"]["in"]=["X","A"]
        m=confirm(start(d))
        self.assertEqual(m["document"]["history"]["0"]["in"],["X","A"])
        self.assertEqual(confirm(m,update=True)["document"]["history"],m["document"]["history"])

    def test_single_recalled_side_survives_an_unrelated_save(self):
        for side,port in (("in","B"), ("out",E)):
            d=self.fixture()
            d["history"]["0"]=row(layerSources={side+"|"+port:[["商店"]]})
            d["history"]["0"][side]=[port]
            s=edit(start(d),self.assign("share","",["shop"],carry=False))
            self.assertEqual(active(s)["behaviorLayers"][0]["rows"]["aim"][side],[port])
            self.assertEqual(edit(s)["document"],s["document"])

    def test_no_carry_and_quick_does_not_match_other_layers(self):
        d=self.fixture()
        r=confirm(start(d))
        s=edit(r,self.assign("share","shop",["menu"],carry=False))
        self.assertEqual(active(s)["behaviorLayers"][1]["rows"]["aim"],row(member=True))
        self.assertFalse(s["pending"])
        pair=edit(s,dict(op="quick",input="A",output=Q,layer="shop"))
        self.assertNotEqual(pair["affected"][0],"aim")
        self.assertEqual(pair["document"]["history"],r["document"]["history"])
        self.assertFalse(active(pair)["behaviorLayers"][1]["rows"]["aim"]["in"])

    def test_batch_resolve_only_target_candidates_and_reject_incompatibility(self):
        d=self.fixture()
        d["history"]["0"]=row(["A","B","Y"],[Q],layerSources={"in|A":[["商店"]],"in|B":[["商店"]],"in|Y":[["菜单"]]})
        d["history"]["1"]=row(["A"],[E],layerSources={"in|A":[["商店"]]})
        r=start(d,bind("use","in","X"),bind("use","out",E))
        for ids in (["aim","use"],["use","aim"]):
            s=edit(r,self.assign("share","",["shop"],ids))
            rows=active(s)["behaviorLayers"][0]["rows"]
            self.assertEqual([rows[k]["in"] for k in ("aim","use")],[["B"],["A"]])
            self.assertFalse(s["pending"])
            self.assertEqual(edit(s)["document"],s["document"])

    def test_created_members_export_without_any_ports(self):
        r=start(self.fixture(),dict(op="create",id="new",name="拾取",layer="shop"),
                dict(op="create",id="blank",name="前进"))
        self.assertTrue(active(r)["bindings"]["4"]["member"])
        self.assertTrue(active(r)["behaviorLayers"][0]["rows"]["new"]["member"])
        self.assertNotIn("3",active(r)["bindings"])
        self.assertFalse(r["document"]["history"])
        active(r)["name"]="layers"
        r=start(r["document"])
        exported=call(dict(state=r["state"],exportProfile="main"))
        self.assertTrue({"前进","拾取"}.issubset(exported["document"]["names"]))


class CalibrationMemory(unittest.TestCase):
    def test_sensor_offset_is_not_a_player_choice(self):
        d=document()
        d["profiles"][1]["controller"].update(key="second",signature="second")
        output=bind("aim","out","DSE / RS")
        def setting(value,dead=7):
            return dict(motion=dict(mode="简单",bias=[0,value,0],stages=dict(space=dict(on=True,dead=dead))))
        r=start(d,bind("aim","in",GYRO,**setting(4)),output)
        self.assertEqual(r["document"]["history"],{})
        r=confirm(r)
        key="0|in|"+GYRO
        first=r["document"]["history"]["0"]["settings"][key]["motion"]
        self.assertNotIn("bias",first)
        self.assertEqual(first["stages"]["space"]["dead"],7)
        r=edit(r,dict(op="select",profile="other"),output)
        self.assertFalse(r["pending"])
        self.assertEqual(active(r)["bindings"]["0"]["auto"]["in"],GYRO)
        self.assertEqual(active(r)["params"][key]["motion"],first)
        # A real manual change is a distinct preset, unlike a new sensor.
        r=edit(r,bind("aim","in",GYRO,**setting(-2,12)))
        r=confirm(r,"two")
        h=r["document"]["history"]["0"]
        choices=[h["settings"][key],*h["variants"]["in|"+GYRO]]
        self.assertEqual(sorted(v["motion"]["stages"]["space"]["dead"] for v in choices),[7,12])
        self.assertFalse(any("bias" in v["motion"] for v in choices))

    def test_legacy_offsets_merge_and_preserve_layer_sources(self):
        d=document()
        key="0|in|"+GYRO
        local="in|"+GYRO
        a=dict(motion=dict(mode="简单",bias=[0,1,0],custom=dict(params=dict(bias=3))))
        b=deepcopy(a)
        b["motion"]["bias"]=[0,-1,0]
        d["history"]["0"]=row([GYRO],["DSE / RS"],settings={key:a},variants={local:[b]},
                              layerSources={local:[[""],["开镜"]]})
        r=start(d,bind("aim","out","DSE / RS"))
        h=r["document"]["history"]["0"]
        self.assertFalse(h.get("variants",{}).get(local))
        self.assertEqual(set(h["layerSources"][local][0]),{"","开镜"})
        self.assertFalse(r["pending"])
        restored=active(r)["params"][key]["motion"]
        self.assertNotIn("bias",restored)
        self.assertEqual(restored["custom"]["params"]["bias"],3)

class ExecutionMemory(unittest.TestCase):
    def test_only_accepted_start_learns_and_retune_replaces_session(self):
        d=document()
        d['names'][0]='拾取'
        r=start(d,bind("aim","in","X",trigger="长按",hold=620),bind("aim","out",E),
                bind("drink","in","B"))
        self.assertEqual(r["document"]["history"],{})
        # An older frontend submitting a preset with an edit cannot publish it.
        r=edit(r,view="editor",edits=[dict(path=["history","0"],value=row(["A"],[Q]))])
        self.assertEqual(r["document"]["history"],{})
        self.assertEqual(edit(r)["document"]["history"],{})
        with self.assertRaisesRegex(ValueError,"committed revision"):
            confirm(r,preview=True)
        with self.assertRaisesRegex(ValueError,"stale mapping session"):
            confirm(r,update=True)
        start_one=confirm(r)
        self.assertFalse(start_one["executionChanged"])
        self.assertEqual(list(start_one["document"]["history"]),["0"])
        def presets(state):
            h=state["document"]["history"]["0"]
            return [h["settings"]["0|in|X"],*h.get("variants",{}).get("in|X",[])]
        long=dict(trigger="长按",hold=620)
        double=dict(trigger="双击",doubleMs=230)
        self.assertEqual(presets(start_one),[long])
        draft=edit(start_one,bind("aim","in","X",**double))
        self.assertEqual(presets(draft),[long])
        self.assertEqual(presets(confirm(draft,update=True)),[double])
        # Stopping and starting again with the same draft archives the old run.
        later=confirm(draft,"two")
        self.assertEqual(presets(later),[double,long])
        with self.assertRaisesRegex(ValueError,"stale mapping session"):
            confirm(later,"one",update=True)
        for duration in range(100,137):
            later=edit(later,bind("aim","in","X",trigger="双击",doubleMs=duration))
            later=confirm(later,"two",update=True)
        self.assertEqual(presets(later),[dict(trigger="双击",doubleMs=136),long])
        # Reverting to the first run's parameters also removes duplicates.
        later=confirm(edit(later,bind("aim","in","X",**long)),"two",update=True)
        self.assertEqual(presets(later),[long])
        self.assertEqual(confirm(later,"two",update=True)["revision"],later["revision"])

    def test_shared_button_editor_changes_only_active_slot(self):
        r=start(document(),bind("aim","in","X"),bind("aim","out",E),
                bind("use","in","X",trigger="长按"),bind("use","out",Q))
        def tune(state,trigger,**parameters):
            changes=[dict(path=["profiles","0","params",str(i)+"|in|X"],value={
                "editOperation":{"id":"trigger-group","kind":"gestures"},
                "exclusive":True,**slot}) for i,slot in enumerate([
                    dict(trigger=trigger,**parameters),dict(trigger="松开",releaseMs=90)])]
            return edit(state,view="editor",edits=changes)
        r=confirm(tune(r,"长按",hold=610),view="editor")
        r=confirm(tune(r,"双击",doubleMs=225,hold=610),update=True,view="editor")
        h=r["editor"]["history"]
        self.assertEqual(h["0"]["settings"]["0|in|X"]["trigger"],"双击")
        self.assertEqual(h["1"]["settings"]["1|in|X"]["releaseMs"],90)
        self.assertFalse(any(x.get("variants") for x in h.values()))
        # A different stored hold duration cannot change the effective double click.
        r=confirm(tune(r,"双击",doubleMs=225,hold=520),"two",view="editor")
        self.assertFalse(r["editor"]["history"]["0"].get("variants"))
        r=confirm(tune(r,"长按",hold=520),"three",view="editor")
        h=r["editor"]["history"]
        self.assertEqual(h["0"]["settings"]["0|in|X"]["hold"],520)
        self.assertEqual([v["doubleMs"] for v in h["0"]["variants"]["in|X"]],[225])
        self.assertFalse(h["1"].get("variants"))

    def test_partial_and_failed_starts_and_previews(self):
        d=document()
        r=start(d,bind("drink","in","A"))
        with self.assertRaisesRegex(ValueError,"no runnable"):
            confirm(r)
        for accel in (False,True):
            d=document()
            p=d["profiles"][0]
            p["controller"].update(gyro=True,accel=accel)
            p["bindings"].update({"0":row([GYRO,"LS"],[MOVE]),"1":row(["X"],[E]),"2":row([GYRO],["Xbox / LT"])})
            p["params"]["0|in|"+GYRO]={"motion":{"mode":"四元数"}}
            p["params"]["0|out|"+MOVE]=dict(analogOutput=dict(paths=dict(xy=dict(mode="angle"))))
            p["params"]["2|in|"+GYRO]={"motion":{"mode":"简单"}}
            r=start(d)
            self.assertFalse(r["document"]["history"])
            h=confirm(r,gravityBlocked=accel)["document"]["history"]
            self.assertEqual(set(h),{"0","1"})
            self.assertEqual(h["0"]["in"],["LS"])
            self.assertEqual(h["1"]["out"],[E])
            with self.assertRaisesRegex(ValueError,"revision conflict"):
                call(dict(state=r["state"],expected=0,started="main",session="one",id="stale"))
        quick=start(document(),dict(op="quick",input="X",output=E))
        self.assertFalse(quick["document"]["history"])
        self.assertTrue(confirm(quick)["document"]["history"])

    def test_invalidated_automatic_preset_resolved_in_one_edit(self):
        key="0|out|"+MOVE
        speed=dict(analogOutput=dict(paths=dict(xy=dict(mode="speed",speed=1200))))
        angle=dict(analogOutput=dict(paths=dict(xy=dict(mode="angle",counts=36000))))
        select=lambda name:dict(op="select",profile=name)
        r=confirm(start(document(),bind("aim","in","LS"),bind("aim","out",MOVE,**speed)))
        r=edit(r,select("other"),bind("aim","in","LS"))
        self.assertEqual(active(r)["params"][key],speed)
        r=confirm(edit(r,select("main"),bind("aim","out",MOVE,**angle)),"two")
        r=edit(r,select("other"))
        self.assertEqual(active(r)["params"][key],speed)
        r=edit(r,bind("aim","in",GYRO,motion={"mode":"简单"}))
        self.assertEqual(active(r)["params"][key],angle)
        self.assertEqual(active(r)["bindings"]["0"]["auto"]["out"],MOVE)
        self.assertEqual(r["inspection"]["issues"],[])
        self.assertFalse(edit(r)["executionChanged"])
        self.assertEqual(edit(r)["revision"],r["revision"])
        self.assertEqual(confirm(r,"three")["inspection"],r["inspection"])

    def test_profile_import_normalized_before_first_response(self):
        d=document()
        d["profiles"][0]["name"]="Legacy"
        r=start(d,bind("aim","in","LS"),bind("aim","out",MOVE))
        file=call(dict(state=r["state"],exportProfile="main",expected=r["revision"]))
        key="0|out|"+MOVE
        file["document"]["profiles"][0]["params"][key]=dict(analogOutput=dict(type="mouse",route="xy",
            paths=dict(xy=dict(mode="relative",spanCounts=937,full=360,limit=100))))
        result=edit(start(document()),dict(op="importProfile",file=file),view="editor")
        self.assertEqual(active(result)["params"][key]["analogOutput"]["paths"]["xy"],
                         dict(mode="angle",counts=937,scale=100))
        self.assertEqual(result["editor"]["history"],{})
        self.assertFalse(edit(result)["executionChanged"])

    def test_scalar_fields_removed_in_every_history_copy(self):
        for port in ("Xbox / RT","DSE / L2","DS4 / R2"):
            d=document()
            val=lambda n:dict(analogOutput=dict(type="trigger",route="x",
                              paths=dict(x=dict(mode="continuous",full=n,limit=60,speed=870,counts=1234))))
            key="0|out|"+port
            d["history"]["0"]=row([], [port],settings={key:val(180)},variants={"out|"+port:[val(720)]})
            r=start(d,bind("aim","in","LT"))
            expected=dict(mode="continuous",limit=60)
            for item in [active(r)["params"][key],active(r)["bindings"]["0"]["auto"]["settings"],
                         r["document"]["history"]["0"]["settings"][key]]:
                self.assertEqual(item["analogOutput"]["paths"]["x"],expected)
            self.assertFalse(r["document"]["history"]["0"].get("variants"))
            self.assertNotIn("full",r["inspection"]["actions"][0]["outputs"][0])


class Editor(unittest.TestCase):
    def test_device_capabilities_filter_candidates_before_uniqueness(self):
        d=document()
        p=d["profiles"][0]
        del p["controller"]
        p["bindings"]["0"]=row([],[MOVE])
        p["params"]["0|out|"+MOVE]=dict(analogOutput=dict(paths=dict(xy=dict(mode="angle",counts=36000))))
        d["history"]["0"]=row([GYRO,"LS"],[],settings={"0|in|"+GYRO:dict(motion={"mode":"四元数"})})
        xbox=dict(key="test",driver="xbox",vendor=1,product=2,buttons=11,axes=6,hats=1,
                  gyro=False,accel=False,contacts=0)
        sony=dict(xbox,driver="ps5-edge",gyro=True,accel=True,contacts=2)
        p["layout"].update(device="Xbox",lastInput=dict(xbox,ports=["A","LS","RS"],kind="Xbox"))
        for options in ({},dict(physical=xbox),dict(physical=dict(sony,accel=False))):
            result=start(d,**options)
            self.assertEqual(active(result)["bindings"]["0"]["in"],["LS"])
            self.assertNotIn("controller",active(result))
            self.assertEqual(active(result)["layout"],p["layout"])
            self.assertEqual(result["document"]["history"]["0"]["in"],[GYRO,"LS"])
        def choices(r):
            return [o["port"] for o in r["pending"][0]["options"]]
        connected=start(d,physical=sony)
        self.assertEqual(choices(connected),[GYRO,"LS"])
        choose=dict(op="choose",action="aim",side="in",port=GYRO,choice=0,revision=connected["revision"])
        with self.assertRaises(ValueError):
            edit(connected,choose,physical=xbox)
        gyro=edit(connected,choose,physical=sony)
        self.assertEqual(gyro["inspection"]["issues"],[])
        self.assertEqual(gyro["inspection"]["device"],"DSE")
        self.assertEqual(active(gyro)["bindings"]["0"]["in"],[GYRO])
        self.assertEqual(active(gyro)["layout"],p["layout"])
        d["history"]["0"]["in"]=[GYRO]
        unavailable=start(d,physical=xbox)
        self.assertEqual(active(unavailable)["bindings"]["0"]["in"],[])
        self.assertEqual(unavailable["pending"],[])
        d["history"]["0"]["in"]=[GYRO,"LS","RS"]
        before=start(d,physical=sony)
        after=edit(before,physical=xbox)
        self.assertEqual(choices(before),[GYRO,"LS","RS"])
        self.assertEqual(choices(after),["LS","RS"])
        self.assertGreater(after["revision"],before["revision"])
        choice=dict(op="choose",action="aim",side="in",port="LS",choice=0)
        with self.assertRaises(ValueError):
            edit(after,dict(choice,revision=before["revision"]),physical=xbox)
        picked=edit(after,dict(choice,revision=after["revision"]),physical=xbox)
        self.assertEqual(active(picked)["bindings"]["0"]["in"],["LS"])

    def test_old_output_defaults_are_separated_in_bindings_and_history(self):
        d=document()
        p=d["profiles"][0]
        lanes=dict(xy=dict(full=701,limit=67,speed=1600,counts=42000,scale=123,nodes=[]),
                   x=dict(full=702,limit=80,speed=800))
        for idx,port,kind in (("0",MOVE,"mouse"),("1","Xbox / LS","stick"),("2","DSE / 陀螺仪","imu")):
            k=idx+"|out|"+port
            p["params"][k]=dict(analogOutput=dict(type=kind,imuMode="match",space="world",paths=lanes))
            d["history"][idx]=row([], [port],settings={k:p["params"][k]})
        result=start(d)
        params=active(result)["params"]
        for key,value in params.items():
            self.assertEqual(result["document"]["history"][key[0]]["settings"][key],value)
        self.assertEqual(params["0|out|"+MOVE]["analogOutput"],dict(type="mouse",paths=dict(
            xy=dict(speed=1600,counts=42000,scale=123,nodes=[]),x=dict(speed=800))))
        self.assertEqual(params["1|out|Xbox / LS"]["analogOutput"],dict(type="stick",paths=dict(
            xy=dict(full=701,limit=67,nodes=[]),x=dict(full=702,limit=80))))
        self.assertEqual(params["2|out|DSE / 陀螺仪"]["analogOutput"],dict(type="imu",imuMode="match",space="world"))
        self.assertEqual(edit(result)["document"],result["document"])

    def test_rename_keeps_all_variants_and_the_running_plan(self):
        d = document()
        for p in d["profiles"]:
            p.update(name="原名",libraryId="group")
        d["profiles"].append(dict(profile("third"), name="A"))
        before = start(d,bind("aim","in","B",hold=712))
        def rename(title):
            return edit(before,dict(op="renameProfile",profile="other",name=title))
        for invalid in ("　", " ａ ", "A", "x\ny"):
            with self.assertRaises(ValueError):
                rename(invalid)
        after = rename(" 训练场 ")
        self.assertFalse(after["executionChanged"])
        expected = json.loads(json.dumps(before["document"]))
        for p in expected["profiles"][:2]:
            p["name"]="训练场"
        self.assertEqual(after["document"],expected)
        self.assertTrue(edit(after,bind("use","in","X"))["executionChanged"])


    def test_view_migrates_history_before_auto_completion(self):
        d=document()
        p=d["profiles"][0]
        p["bindings"]["0"]=row(["触摸板"])
        p["params"]["0|in|触摸板"]=dict(touchInput=[dict(area=dict(id="strip"),op=dict(type="delta",id="all"))])
        p["touchBoard"]=dict(version=6,zones=[dict(id="strip",input=dict(type="delta",span="width",guard=0,
            slots=[dict(id="all",range=dict(kind="whole",lo=0,hi=100))]))])
        key="0|out|"+MOVE
        def mouse(**args):
            return dict(analogOutput=dict(type="mouse",route="xy",paths=dict(xy=args)))
        old=mouse(mode="relative",spanUnit="turns",counts=12000,turnShare=25,scaleX=200,viewRoute="split")
        angle=mouse(mode="angle",counts=12000,scale=25)
        other=mouse(mode="relative",spanCounts=937)
        d["history"]["0"]=row([], [Q,MOVE], settings={key:old},variants={"out|"+MOVE:[angle]})
        d["profiles"][1]["params"][key]=other
        r=start(d,view="editor")
        self.assertEqual(active(r)["bindings"]["0"]["out"],[MOVE])
        self.assertEqual(active(r)["params"][key],angle)
        self.assertEqual(r["editor"]["profiles"][1]["params"][key],mouse(mode="angle",counts=937,scale=100))
        self.assertEqual(r["editor"]["history"]["0"]["settings"][key],angle)
        self.assertEqual(edit(r)["revision"],r["revision"])
        # Another distance is a distinct setting, never auto-pick just because the port matches.
        d["history"]["0"]["variants"]["out|"+MOVE].append(other)
        choices=start(d,view="editor")
        self.assertFalse(active(choices)["bindings"]["0"]["out"])
        options=choices["pending"][0]["options"]
        self.assertEqual([o["port"] for o in options],[MOVE,MOVE])
        self.assertEqual({o["settings"]["analogOutput"]["paths"]["xy"]["counts"] for o in options},{937,12000})

    def test_native_view_upgrade_load_edit_undo_and_commands(self):
        d=document()
        p=d["profiles"][0]
        key="0|out|"+MOVE
        def mouse(**args):
            return dict(analogOutput=dict(type="mouse",route="xy",paths=dict(xy=args)))
        old=mouse(mode="relative",spanUnit="counts",spanCounts=800,counts=9000,scale=200)
        new=mouse(mode="angle",counts=800,scale=100)
        p["bindings"]["0"]=row(["LS"],[MOVE],auto=dict(out=MOVE,settings=old,choices=[MOVE]))
        p["params"][key]=old
        d["history"]["0"]=row([], [MOVE],settings={key:old})
        state=dict(schema=1,revision=7,document=d)
        loaded=call(dict(state=state,load=True,view="editor"))
        self.assertEqual(loaded["state"],dict(state,journal=[],learning={},issues=[],pending=[]))
        self.assertEqual(active(loaded)["bindings"]["0"]["auto"]["settings"],new)
        self.assertEqual(loaded["editor"]["profiles"][0]["params"][key],new)
        changed=edit(loaded,view="editor",edits=[dict(path=["profiles","0","params",key,"analogOutput","paths","xy","scale"],value=150)])
        self.assertEqual(active(changed)["params"][key],mouse(mode="angle",counts=800,scale=150))
        restored=edit(changed,undo="8",view="editor")
        self.assertEqual(restored["editor"],loaded["editor"])
        self.assertEqual(restored["state"]["document"],d)
        actual=start(document(),bind("aim","out",MOVE,**old))
        self.assertEqual(active(actual)["params"][key],new)

    def test_unique_chains_and_order(self):
        d = document()
        d["history"] = {"0": row([], [Q]), "1": row([], [Q, E]), "2": row([], [Q, E, K])}
        p = d["profiles"][0]
        p["bindings"] = {"2": row("X"), "1": row("B"), "0": row("A")}
        r = start(d)
        for i, expected in enumerate([Q, E, K]):
            self.assertEqual(active(r)["bindings"][str(i)]["out"], [expected])
        self.assertEqual(edit(r)["revision"], 1)
        self.assertEqual(r["document"]["profiles"][1], d["profiles"][1])
        p["bindings"]["0"]["clearedout"] = True
        p["bindings"]["1"]["deferOut"] = True
        r = start(d)
        self.assertFalse(any(v["out"] for v in active(r)["bindings"].values()))

    def test_auto_source_reconsidered_but_manual_reuse_survives(self):
        for side in ["in", "out"]:
            d = document()
            left = side == "in"
            port = "A" if left else Q
            other = "out" if left else "in"
            d["history"] = {i: row([port]) if left else row([], [port]) for i in ["0", "1"]}
            d["profiles"][0]["bindings"]["0"] = row([], [K]) if left else row("X")
            r = edit(start(d))
            self.assertEqual(active(r)["bindings"]["0"]["auto"][side], port)
            r = edit(r, bind("use", other, E if left else "Y"))
            self.assertEqual([p["kind"] for p in r["pending"]], ["conflict"]*2)
            self.assertEqual(active(r)["bindings"]["0"][side], [])
            r = edit(r, bind("use", side, port), bind("aim", side, port))
            self.assertTrue(all(v[side] == [port] for v in active(r)["bindings"].values()))
            self.assertEqual(r["pending"], [])

    def test_sequential_activation_in_every_order_and_side(self):
        from itertools import permutations
        for source, target, ports, triggers in [
                ("in", "out", ["鼠标 / 左键", E], ["A", "B", "X"]),
                ("out", "in", ["A", "B"], [Q, E, K])]:
            for order in permutations(range(3)):
                d = document()
                for i in range(3):
                    h = d["history"][str(i)] = row()
                    h[target] = ports[:1] if i == 0 else ports[:]
                r = start(d)
                for i in order:
                    r = edit(r, bind(d["actionIds"][i], source, triggers[i]))
                    r = edit(r)
                    b = active(r)["bindings"]
                    if i == order[0] and i != 0:
                        self.assertEqual(b[str(i)][target], [])
                    if len(b) == 2 and "0" in b:
                        self.assertEqual(b["0"][target], ports[:1])
                        self.assertEqual(b["1" if "1" in b else "2"][target], ports[1:])
                self.assertEqual(b["0"][target], ports[:1])
                self.assertEqual(b["1"][target], [])
                self.assertEqual(b["2"][target], [])
                self.assertEqual({p["action"] for p in r["pending"]}, {"use", "drink"})
                r = edit(r, bind("drink", target, ports[1]))
                self.assertEqual(active(r)["bindings"]["2"][target], ports[1:])
                self.assertEqual(active(r)["bindings"]["1"][target], [])

    def test_catalog_keeps_addresses_and_forgetting_is_not_unbinding(self):
        r = start(document(), bind("aim", "in", "A", trigger="长按", hold=305),
                  bind("use", "out", Q), dict(op="rename", action="aim", name="瞄准/开镜"))
        r = confirm(edit(r,bind("aim","out",E)))
        r = edit(r, dict(op="reorder", order=["use", "drink", "aim"]))
        r = edit(r, dict(op="delete", action="drink"))
        self.assertEqual(r["document"]["names"], ["交互", "瞄准"])
        self.assertEqual(active(r)["params"]["1|in|A"]["hold"], 305)
        self.assertEqual(r["document"]["history"]["1"]["settings"]["1|in|A"]["hold"], 305)
        self.assertEqual(r["document"]["aliases"]["aim"], ["开镜"])
        r = edit(r, dict(op="forget", action="aim", side="in", port="A"))
        self.assertEqual(r["document"]["history"]["1"]["in"], [])
        self.assertEqual(active(r)["bindings"]["1"]["in"], ["A"])

    def test_forget_retains_current_automatic_binding(self):
        d = document()
        d["history"]["0"] = row([], [Q])
        r = start(d, bind("aim", "in", "B"))
        r = edit(r, dict(op="forget", action="aim", side="out", port=Q))
        self.assertEqual(active(r)["bindings"]["0"]["out"], [Q])
        self.assertNotIn("auto", active(r)["bindings"]["0"])

    def test_duplicate_slot_and_changed_identity_rejected(self):
        d = json.loads((Path(__file__).parents[1]/"examples/ownership.json").read_bytes())
        a, _, right, _ = d["actionIds"]
        with self.assertRaisesRegex(ValueError, "duplicate operation slot"):
            start(d, bind(right, "in", GYRO, instanceId="lean", slotIds=["4"]))
        with self.assertRaisesRegex(ValueError, "identity"):
            start(d, bind(a, "in", GYRO, bindingId="other"))
        r = start(d, bind(a, "in", GYRO, motion={"mode": "简单"}))
        self.assertEqual(active(r)["params"]["0|in|"+GYRO]["bindingId"], "aim-input")

    def test_clear_source_releases_only_automatic_peer(self):
        d = document()
        d["history"]["0"] = row([], [Q])
        r = start(d, bind("aim", "in", "X"))
        self.assertEqual(active(r)["bindings"]["0"]["out"], [Q])
        r = confirm(r)
        r = edit(r, dict(op="clear", action="aim", side="in"))
        self.assertEqual(active(r)["bindings"]["0"]["out"], [])
        self.assertFalse(r["pending"])
        r = edit(r, bind("aim", "out", Q))
        self.assertEqual(active(r)["bindings"]["0"]["in"], [])
        r = edit(r, dict(op="resume", action="aim", side="in"))
        self.assertEqual(active(r)["bindings"]["0"]["in"], ["X"])

    def test_variants_and_effective_identity(self):
        d = document()
        h = d["history"]["0"] = row("A", settings={"0|in|A": dict(trigger="长按", hold=300)})
        h["variants"] = {"in|A": [dict(trigger="长按", hold=300.0, doubleMs=500, exclusive=False),
                                   dict(trigger="长按", hold=600), {}, dict(trigger="按下", hold=715)]}
        d["profiles"][0]["bindings"]["0"] = row([], [Q])
        r = start(d)
        opts = r["pending"][0]["options"]
        self.assertEqual([p["settings"].get("hold") for p in opts], [300, 600, None])
        self.assertEqual(r["pending"][0]["kind"], "choice")
        r = edit(r, dict(op="bind", action="aim", side="in", port="A", variant=1))
        self.assertEqual(active(r)["params"]["0|in|A"]["hold"], 600)
        self.assertEqual(len(r["document"]["history"]["0"]["variants"]["in|A"]), 2)

    def test_editor_view_contract_is_available_before_and_after_first_save(self):
        request=dict(load=True,optional=True,view="editor",inspect=False)
        first=call(request)
        self.assertIsNone(first["document"])
        saved=start(document())
        loaded=call(dict(request,state=saved["state"]))
        self.assertEqual(first["motionView"],loaded["motionView"])
        self.assertEqual(set(first["motionView"]),{"camera","expanded","panelOpen","viewport","selected","focus"})
        self.assertNotIn("motionView",loaded["document"])
        self.assertEqual(first["editorView"],loaded["editorView"])
        self.assertEqual(loaded["editorView"]["motion"],loaded["motionView"])
        self.assertEqual(loaded["editorView"]["analogOutput"],["editAxis"])
        self.assertNotIn("editorView",loaded["document"])

    def test_loading_original_receipts_preserves_variant_choice_ordinals(self):
        dst="DSE / RS"
        key="0|out|"+dst
        def preset(axis,limit):
            return dict(analogOutput=dict(type="stick",route="split",editAxis=axis,
                paths={k:dict(mode="continuous",limit=limit,full=360) for k in "xy"}))
        d=document()
        p=d["profiles"][0]
        p["bindings"]={"0":row(["RS"],[dst])}
        p["params"]={key:preset("x",85)}
        saved=confirm(start(d,view="editor"))
        h=saved["state"]["document"]["history"]["0"]
        h["settings"][key]=preset("x",85)
        h["variants"]={"out|"+dst:[preset("y",85),preset("x",45)]}
        h["layerSources"]["out|"+dst]=[[""],["商店"],[""]]
        loaded=call(dict(load=True,state=saved["state"],view="editor"))
        shown=loaded["editor"]["history"]["0"]
        option,=shown["variants"]["out|"+dst]
        self.assertEqual(set(shown["layerSources"]["out|"+dst][0]),{"","商店"})
        self.assertEqual(option["analogOutput"]["paths"]["x"]["limit"],45)
        chosen=edit(saved,dict(op="bind",action="aim",side="out",port=dst,variant=1),view="editor")
        self.assertEqual(active(chosen)["params"][key],option)
        self.assertEqual(loaded["revision"],saved["revision"])

    def test_gyro_view_is_not_a_binding_variant(self):
        d = document()
        def route(tab,dead):
            return dict(motion=dict(mode="简单",selected=tab,focus="dead",
                                    stages=dict(flat=dict(on=True,dead=dead))))
        d["history"]["0"] = row([GYRO],settings={"0|in|"+GYRO:route("flat",3)},
                                variants={"in|"+GYRO:[route("project",3),route("space",6)]})
        p=d["profiles"][0]
        p["bindings"]["0"]=row([], [MOVE])
        p["params"]["0|out|"+MOVE]=dict(analogOutput=dict(paths=dict(xy=dict(mode="angle",counts=36000))))
        r=start(d)
        self.assertEqual([x["settings"]["motion"]["stages"]["flat"]["dead"]
                          for x in r["pending"][0]["options"]],[3,6])

    def test_other_profile_new_port_does_not_displace_auto(self):
        for side in ["in", "out"]:
            d = document()
            original, new = ("A", "B") if side == "in" else (K, E)
            d["history"]["0"] = row()
            d["history"]["0"][side] = [original]
            d["profiles"][0]["bindings"]["0"] = row([], [Q]) if side == "in" else row("X")
            d["profiles"][0]["params"]["0|out|"+Q if side=="in" else "0|in|X"]={}
            r = start(d)
            expected = deepcopy(active(r))
            r = edit(r, dict(op="select", profile="other"), bind("aim", side, new),
                     bind("aim","out",Q) if side=="in" else bind("aim","in","X"))
            self.assertEqual(r["document"]["history"]["0"][side],[original])
            r = confirm(r)
            r = edit(r, dict(op="select", profile="main"))
            self.assertEqual(active(r), expected)
            self.assertEqual(r["document"]["history"]["0"][side], [original, new])

    def test_other_profile_cannot_change_saved_timing(self):
        d = document()
        d["history"]["0"] = row("A", settings={"0|in|A": dict(trigger="长按", hold=715)})
        d["profiles"][0]["bindings"]["0"] = row([], [Q])
        r = start(d)
        r = edit(r, dict(op="select", profile="other"), bind("aim", "in", "A", trigger="长按", hold=500))
        r = edit(r, dict(op="select", profile="main"))
        self.assertEqual(active(r)["params"]["0|in|A"]["hold"], 715)
        self.assertIn("auto", active(r)["bindings"]["0"])

    def test_mouse_variant_source_is_not_pinned_by_save(self):
        d = document()
        key = "0|out|" + MOVE
        angle = dict(analogOutput={"paths": {"xy": {"mode": "angle", "counts": 36000}}})
        speed = dict(analogOutput={"paths": {"xy": {"mode": "speed", "speed": 700}}})
        d["history"]["0"] = row([], [MOVE], settings={key: speed}, variants={"out|"+MOVE: [angle]})
        d["history"]["1"] = row([], [MOVE], settings={"1|out|"+MOVE: speed})
        r = start(d, bind("aim", "in", GYRO, motion={"mode": "简单"}))
        self.assertEqual(active(r)["params"][key], angle)
        for _ in range(3):
            r = edit(r)
            self.assertEqual(r["revision"], 1)
            self.assertEqual(active(r)["bindings"]["0"]["auto"]["out"], MOVE)
        r = edit(r, bind("use", "in", "LS"))
        self.assertEqual(len(r["pending"]), 2)
        self.assertFalse(any(b["out"] for b in active(r)["bindings"].values()))
        r = edit(r, dict(op="clear", action="use", side="in"))
        self.assertEqual(active(r)["params"][key], angle)

    def test_single_resource_two_mouse_settings(self):
        fixed = dict(analogOutput={"paths": {"xy": {"mode": "fixed"}}})
        speed = dict(analogOutput={"paths": {"xy": {"mode": "speed", "speed": 700}}})
        d = document()
        k = "0|out|" + MOVE
        d["history"]["0"] = row([], [MOVE], settings={k: speed}, variants={"out|"+MOVE: [fixed]})
        d["profiles"][0]["bindings"]["0"] = row(["LS"])
        r = start(d)
        self.assertEqual(len(r["pending"][0]["options"]), 2)
        r = edit(r, bind("aim", "out", MOVE, **fixed), bind("use", "out", MOVE, **speed))
        self.assertEqual(active(r)["params"][k], fixed)
        self.assertEqual(active(r)["params"]["1|out|"+MOVE], speed)
        self.assertEqual(edit(r, undo="2")["document"], start(d)["document"])

    def test_directional_group_and_buttons_undo_together(self):
        r = start(document())
        rows = [dict(name=n, key=k) for n,k in zip(["前进","右移","后退","左移"], "WDSA")]
        batch = edit(r, dict(op="table", rows=rows))
        self.assertEqual(edit(batch, undo="2")["document"], r["document"])

    def test_filter_before_unique(self):
        d = document()
        d["history"]["0"] = row([], [Q, MOVE],settings={"0|out|"+MOVE:
            dict(analogOutput=dict(paths=dict(xy=dict(mode="angle"))))})
        d["profiles"][0]["bindings"]["0"] = row([GYRO])
        r = start(d)
        self.assertEqual(active(r)["bindings"]["0"]["out"], [MOVE])
        self.assertEqual(r["issues"][0]["reason"], "incompatible")

    def test_group_reserves_each_actual_key(self):
        d = document()
        p = d["profiles"][0]
        group = "键盘 / 方向组:W,D,S,A"
        p["bindings"] = {"0": row(["LS"], [group]), "1": row("B")}
        p["params"]["0|out|"+group] = {"keyDirections": ["H", "J", "K", "L"]}
        d["history"]["1"] = row([], [K, W])
        self.assertEqual(active(start(d))["bindings"]["1"]["out"], [W])
        p["bindings"]["0"]["out"] = []
        d["history"]["0"] = row([], [group])
        d["history"]["1"] = row([], [W])
        self.assertEqual([x["kind"] for x in start(d)["pending"]], ["review", "review"])

    def test_gestures_bands_and_reserved_slots(self):
        d = document()
        p = d["profiles"][0]
        p["bindings"] = {"0": row(["LT"], [K]), "1": row([], [Q]), "2": row([], [E])}
        d["history"]["1"] = row(["LT"], settings={"1|in|LT": {"axisBand": [20, 100]}})
        d["history"]["2"] = row(["LT"], settings={"2|in|LT": {"axisBand": [60, 90]}})
        r = start(d)
        self.assertEqual(r["pending"][0]["kind"], "conflict")
        self.assertEqual(active(r)["bindings"]["2"]["in"], ["LT"])
        p["bindings"]["0"]["in"] = ["A"]
        for i, trigger in [("1", "长按"), ("2", "双击")]:
            d["history"][i] = row(["A"], settings={i+"|in|A": {"trigger": trigger}})
        self.assertEqual(start(d)["pending"], [])

    def test_direct_and_shared_operations(self):
        d = json.loads((Path(__file__).parents[1]/"examples/ownership.json").read_bytes())
        d["profiles"].append(profile("other"))
        aim, left, right, _ = d["actionIds"]
        common = {"motion": {"mode": "姿态", "stages": {"flat": {"on": True, "dead": 9}}}}
        r = start(d, dict(op="instance", instance="lean", settings=common))
        self.assertEqual(set(r["affected"]), {left, right})
        self.assertEqual(active(r)["params"]["0|in|"+GYRO]["motion"]["stages"]["flat"]["dead"], 2)
        r = confirm(r)
        r = edit(r, dict(op="instance", instance="lean", slot="4", settings={"threshold": 26}))
        self.assertEqual(r["affected"], [left])
        r = confirm(r,"two")
        h = r["document"]["history"]["1"]["settings"]["1|in|"+GYRO]
        self.assertEqual(list(h["operationTemplate"]["slots"]), ["4"])
        r = edit(r, bind(aim, "in", GYRO, motion={"mode": "四元数", "algorithm": "AxisSpace"}))
        r = edit(r, dict(op="select", profile="other"), bind(left, "out", Q),
                 bind(aim, "out", MOVE, analogOutput=dict(paths=dict(xy=dict(mode="angle")))))
        self.assertEqual(active(r)["bindings"]["0"]["in"], [GYRO])
        self.assertEqual(r["pending"][0]["kind"], "choice")
        r = edit(r, dict(op="bind", action=left, side="in", port=GYRO, variant=0))
        self.assertEqual(list(active(r)["operationInstances"]["lean"]["slots"]), ["4"])
        r = edit(r, bind(right, "out", E))
        self.assertEqual(active(r)["bindings"]["2"]["in"], [GYRO])
        self.assertEqual(len(r["inspection"]["processors"]), 2)
        self.assertEqual(r["inspection"]["issues"], [])

    def test_conflicting_common_parameters_need_review(self):
        d = json.loads((Path(__file__).parents[1]/"examples/ownership.json").read_bytes())
        other = profile("other")
        d["profiles"].append(other)
        other["operationInstances"] = deepcopy(d["profiles"][0]["operationInstances"])
        del other["operationInstances"]["lean"]["slots"]["4"]
        other["bindings"]["2"] = row([GYRO], [K])
        other["params"]["2|in|"+GYRO] = {"instanceId": "lean", "slotIds": ["5"]}
        left, right = d["actionIds"][1:3]
        r = start(d, dict(op="instance", instance="lean", settings={"motion": {"mode": "姿态"}}))
        r = edit(confirm(r), dict(op="select", profile="other"), bind(left, "out", Q))
        self.assertEqual(r["pending"][0]["kind"], "review")
        self.assertEqual(r["pending"][0]["options"][0]["affected"], [right])
        self.assertEqual(active(r)["operationInstances"], other["operationInstances"])

    def test_quick_pair(self):
        d = document()
        samples = [dict(ms=t, down=[], outputs=[Q], travel={"LT": x})
                   for t, x in [(0, .54), (1, .55), (12, .4), (66, 0)]]
        r = start(d, dict(op="quick", samples=samples))
        self.assertEqual(r["document"]["names"][-1], "新行为 1")
        self.assertEqual(active(r)["bindings"]["3"], row(["LT"], [Q]))
        self.assertEqual(edit(r, dict(op="quick", input="LT", output=Q))["revision"], 1)
        d["history"]["0"] = row(["A"], [Q], settings={"0|in|A": {"trigger": "长按", "hold": 555}})
        r = start(d, dict(op="quick", input="A", output=Q), preview=True)
        self.assertEqual(r["pending"][0]["kind"], "quick")
        self.assertFalse(active(r)["bindings"])
        samples[2]["down"] = ["B"]
        with self.assertRaisesRegex(ValueError, "ambiguous"):
            start(d, dict(op="quick", samples=samples))

    def test_import_overlap_split_and_game_hold(self):
        one = [[dict(text="行为"), dict(text="按键设置")],
               [dict(text="长按 K 举盾")], [dict(text="跳跃"), dict(text="空格")]]
        two = [[dict(text="跳跃", x=1), dict(text="空格", x=120)],
               [dict(text="射", x=1), dict(text="击", x=25), dict(text="Q", x=120)]]
        r = start(document(), dict(op="table", pages=[dict(rows=one), dict(rows=two, split=80)]))
        self.assertEqual(r["document"]["names"][-3:], ["举盾", "跳跃", "射击"])
        self.assertEqual(active(r)["bindings"]["3"], row([], [K]))
        self.assertEqual(active(r)["bindings"]["5"], row([], [Q]))

    def test_table_import(self):
        d = document()
        d["profiles"][0]["bindings"]["0"] = row("A")
        d["aliases"] = {"aim": ["开镜"]}
        rows = [dict(name="开镜（长按）", key="ｑ"), dict(name="新操作", key="Q")]
        r = start(d, dict(op="table", rows=rows, libraryOnly=True))
        self.assertTrue(active(r)["bindings"]["0"]["deferOut"])
        self.assertEqual(r["document"]["history"], {})
        self.assertEqual(r["document"]["libraryOutputs"]["aim"], [Q])
        self.assertEqual(len(r["document"]["names"]), 4)
        r = edit(r, dict(op="table", rows=rows))
        self.assertEqual(active(r)["bindings"]["0"]["out"], [Q])
        self.assertEqual(active(r)["gameWords"]['["","开镜"]'], "aim")
        self.assertEqual(active(r)["gameNames"]["aim"], "开镜")
        d = document()
        rows = [dict(name=n, key=k) for n,k in zip(["前进","右移","后退","左移"],"WDSA")]
        r = start(d, dict(op="table", rows=rows))
        self.assertEqual(active(r)["bindings"]["3"]["out"], ["键盘 / 方向组:W,D,S,A"])

    def test_unresolved_table_and_review_are_read_only(self):
        d = document()
        d["aliases"] = {"aim": ["操作"], "use": ["操作"]}
        cmd = dict(op="table", rows=[dict(name="操作", key="A")])
        r = start(d, cmd, preview=True)
        self.assertEqual(r["pending"][0]["actions"], ["aim", "use"])
        self.assertFalse(active(r)["bindings"])
        with self.assertRaisesRegex(ValueError, "review required"):
            start(d, cmd)

    def test_gyro_only_device_preserves_independent_imu_settings(self):
        d = json.loads((Path(__file__).parents[1]/"examples/ownership.json").read_bytes())
        cmd = dict(op="device", controller=dict(kind="DS4", key="2", signature="gyro-only",
                                               ports=[GYRO, "RS"], gyro=True, accel=False))
        r = start(d, cmd)
        self.assertFalse(r["pending"])
        copied = active(r)
        self.assertFalse(copied["controller"]["accel"])
        self.assertEqual(copied["params"]["0|in|"+GYRO]["motion"]["mode"], "四元数")
        self.assertEqual(copied["operationInstances"]["lean"], d["profiles"][0]["operationInstances"]["lean"])
        for i in (1, 2):
            self.assertEqual(copied["bindings"][str(i)]["in"], [GYRO])
        self.assertTrue(r["document"]["profiles"][0]["controller"]["accel"])
        # An unavailable mode may survive copying but cannot be newly activated.
        with self.assertRaises(ValueError):
            edit(r, bind(d["actionIds"][0], "in", GYRO, motion={"mode": "四元数"}))
        edited = edit(r, bind(d["actionIds"][0], "in", GYRO, motion={"mode": "简单"}))
        self.assertEqual(active(edited)["params"]["0|in|"+GYRO]["motion"]["mode"], "简单")

    def test_device_plan(self):
        d = document()
        p = d["profiles"][0]
        p["bindings"]["0"] = row("A", [Q])
        p["params"]["0|in|A"] = {"trigger": "组合键", "members": ["FnL"]}
        cmd = dict(op="device", controller=dict(kind="DS4", key="2", signature="ds4", ports=["A","B"]))
        r = start(d, cmd, preview=True)
        self.assertEqual(r["pending"][0]["missing"][0]["port"], "FnL")
        cmd["map"] = {"FnL": "B"}
        r = start(d, cmd)
        self.assertEqual(active(r)["params"]["0|in|A"]["members"], ["B"])
        self.assertEqual(active(r)["bindings"]["0"]["out"], [Q])
        self.assertEqual(r["document"]["profiles"][0]["params"], p["params"])
        self.assertEqual(edit(r, cmd)["revision"], 1)
        cmd["map"] = {"FnL": ""}
        self.assertEqual(active(start(d, cmd))["bindings"]["0"]["in"], [])

    def test_touch_passthrough(self):
        d = document()
        p = d["profiles"][0]
        p["bindings"]["0"] = row(["触摸板"], [Q])
        op = dict(id="chord",type="contact",trigger="组合键",members=["FnL"])
        p["params"]["0|in|触摸板"] = dict(touchInput=[dict(area=dict(id="left"),op=op)])
        p["touchBoard"] = dict(version=6,zones=[dict(id="left",input=dict(type="contact",gestures={"组合键":op}))])
        r = start(d)
        self.assertEqual(active(r), p)
        self.assertFalse(r["inspection"]["issues"])
        cmd = dict(op="device", controller=dict(kind="DS4", key="2", signature="ds4", ports=["触摸板","B"]))
        preview = edit(r, cmd, preview=True)
        self.assertEqual(preview["pending"][0]["missing"][0]["port"], "FnL")
        result=edit(r,dict(cmd,map={"FnL":"B"}))
        changed=active(result)
        self.assertEqual(changed["params"]["0|in|触摸板"]["touchInput"][0]["op"]["members"],["B"])
        self.assertEqual(changed["touchBoard"]["zones"][0]["input"]["gestures"]["组合键"]["members"],["B"])
        self.assertFalse(result["inspection"]["issues"])

class ProfileLibrary(unittest.TestCase):
    def test_portable_group_merges_catalog_preserving_private_and_shared_settings(self):
        d = json.loads((Path(__file__).parents[1]/"examples/ownership.json").read_bytes())
        aim, left, right, pointer = d["actionIds"]
        p = d["profiles"][0]
        p.update(name="my game", libraryId="source", gameNames={left:"向左倾斜"},
                 gameWords={"word":left})
        p["params"]["1|in|B"] = {"hold":675}
        d["aliases"] = {left:["向左倾斜"], aim:["开镜","瞄准镜"]}
        d["profiles"].append(dict(profile("second"), name="my game", libraryId="source"))
        d["profiles"].append(dict(profile("secret"), name="other game"))
        d["names"].append("private action")
        d["actionIds"].append("private")
        d["history"]["4"] = row(["B"], settings={"4|in|B":{"hold":555}})
        d.update(profile=1, captureKey=9)
        source = start(d)
        bundle = call(dict(state=source["state"], exportProfile="second"))
        self.assertNotIn("private", json.dumps(bundle))
        self.assertNotIn("other game", json.dumps(bundle))
        self.assertNotIn("captureKey", bundle["document"])
        self.assertEqual(bundle["document"]["history"], {})
        self.assertEqual(len(bundle["document"]["profiles"]), 2)
        target = document()
        target["names"] = ["交互", "瞄准", "喝药"]
        target["aliases"] = {"use":["已有别名","开镜"]}
        target["profiles"][0]["name"] = "my game"
        target["history"]["1"] = row([GYRO], settings={"1|in|"+GYRO:{"hold":711}})
        before = start(target)
        r = edit(before, dict(op="importProfile", file=bundle))
        result = r["document"]
        self.assertEqual(active(r)["name"], "my game (2)")
        self.assertEqual(result["names"], target["names"]+d["names"][1:4])
        self.assertEqual(result["profiles"][:2], before["document"]["profiles"])
        self.assertEqual(result["history"]["1"]["settings"]["1|in|"+GYRO]["hold"], 711)
        first, second = result["profiles"][-2:]
        self.assertEqual(second, active(r))
        self.assertNotEqual(second["profileId"], "second")
        self.assertEqual(first["libraryId"],second["libraryId"])
        self.assertNotEqual(first["libraryId"], "source")
        new_left = result["actionIds"][3]
        self.assertEqual(result["aliases"][new_left], ["向左倾斜"])
        self.assertEqual(result["aliases"]["use"], ["已有别名","开镜","瞄准镜"])
        self.assertEqual(first["gameNames"], {new_left:"向左倾斜"})
        self.assertEqual(first["gameWords"]["word"], new_left)
        self.assertEqual(first["operationInstances"], p["operationInstances"])
        self.assertEqual(first["params"]["3|in|B"]["hold"], 675)
        for new, old in [(1,0),(3,1),(4,2),(5,3)]:
            self.assertEqual(first["bindings"][str(new)], p["bindings"][str(old)])
            for side, ports in p["bindings"][str(old)].items():
                for port in ports:
                    suffix = "|"+side+"|"+port
                    self.assertEqual(first["params"][str(new)+suffix],
                                     source["document"]["profiles"][0]["params"].get(str(old)+suffix, {}))
        removed = edit(r,dict(op="deleteProfile",profile=first["profileId"],scope="library"))
        self.assertEqual(removed["document"]["profiles"], before["document"]["profiles"])
        self.assertEqual(removed["document"]["history"], result["history"])
        self.assertEqual(edit(removed,undo=str(r["revision"]+1))["document"],result)

    def test_empty_profile_file_and_delete_last_profile(self):
        d = document()
        d["profiles"] = [dict(profile(), name="only")]
        before = start(d)
        bundle = call(dict(state=before["state"], exportProfile="main"))
        self.assertEqual(bundle["document"]["names"], [])
        r = edit(before,dict(op="importProfile",file=bundle))
        self.assertEqual(active(r)["name"],"only (2)")
        r = edit(before,dict(op="deleteProfile",profile="main",scope="variant"))
        self.assertEqual(active(r)["name"],"默认配置")
        self.assertEqual(active(r)["bindings"],{})
        self.assertNotEqual(active(r)["profileId"],"main")
        self.assertEqual(r["document"]["actionIds"],d["actionIds"])


class Transactions(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.path = Path(self.temp.name)
        self.file = self.path/"editor-p3.json"
        d = document()
        d["names"][0] = "举盾"
        d["aliases"] = {"aim": ["防御"]}
        d["history"]["0"] = row("A", settings={"0|in|A": dict(trigger="长按", hold=715)})
        self.initial = self.send(expected=0, document=d, id="init")

    def send(self, **kw):
        return call(kw, self.path)

    def test_profile_file_errors_leave_store_untouched(self):
        original = self.file.read_bytes()
        with self.assertRaises(ValueError):
            self.send(expected=0,exportProfile="main")
        with self.assertRaises(ValueError):
            self.send(expected=1,exportProfile="missing")
        d = document()
        for p in d["profiles"]:
            p.update(name="game",libraryId="both")
        r = start(d)
        file = call(dict(state=r["state"],exportProfile="main"))
        broken = deepcopy(file)
        other = broken["document"]["profiles"][1]
        other.update(bindings={"0":row(["A"])},params={"0|in|A":{"instanceId":"unknown"}})
        for bad in [broken, {}, dict(file,version=99)]:
            with self.assertRaises(ValueError):
                self.send(expected=1,id="bad",commands=[dict(op="importProfile",file=bad)])
        for args in [dict(profile="main"),dict(profile="unknown",scope="library")]:
            with self.assertRaises(ValueError):
                self.send(expected=1,id="remove",commands=[dict(op="deleteProfile",**args)])
        self.assertEqual(self.file.read_bytes(),original)
        req=dict(expected=1,id="once",commands=[dict(op="importProfile",file=file)])
        first=self.send(**req)
        self.assertTrue(self.send(**req)["repeated"])
        self.assertEqual(self.send(load=True)["document"],first["document"])
        self.assertEqual(self.send(expected=2,id="undo",undo="once")["document"],self.initial["document"])

    def test_undo_full_batch_reopen_with_unrelated_edits(self):
        original = self.initial["document"]
        cmd = dict(op="table", rows=[dict(name="防御", key="K")])
        r = self.send(expected=1, id="import", commands=[cmd])
        self.assertEqual(active(r)["bindings"]["0"]["in"], ["A"])
        self.assertEqual(active(r)["params"]["0|in|A"]["hold"], 715)
        self.assertEqual(self.send(load=True)["revision"], 2)
        self.send(expected=2, id="edit", commands=[bind("use", "in", "B")])
        self.send(expected=3, id="undo", undo="import")
        r = self.send(load=True)
        self.assertEqual(r["revision"], 4)
        self.assertNotIn("0", active(r)["bindings"])
        self.assertNotIn("0|in|A", active(r)["params"])
        self.assertEqual(r["document"]["history"]["0"], original["history"]["0"])
        self.assertEqual(active(r).get("gameNames", {}), {})
        self.assertEqual(active(r).get("gameWords", {}), {})
        self.assertEqual(active(r)["bindings"]["1"]["in"], ["B"])

    def test_undo_conflict_and_duplicate_commit(self):
        req = dict(expected=1, id="first", commands=[bind("use", "in", "A", trigger="长按", hold=300)])
        self.send(**req)
        r = self.send(**req)
        self.assertTrue(r["repeated"])
        self.assertEqual(r["revision"], 2)
        with self.assertRaisesRegex(ValueError, "reused"):
            self.send(expected=1, id="first", commands=[])
        self.send(expected=2, id="later", commands=[bind("use", "in", "A", trigger="长按", hold=500)])
        before = self.file.read_bytes()
        with self.assertRaisesRegex(ValueError, "undo conflict"):
            self.send(expected=3, id="undo", undo="first")
        self.assertEqual(before, self.file.read_bytes())

    def test_bad_command_and_failed_publish_are_atomic(self):
        before = self.file.read_bytes()
        with self.assertRaises(ValueError):
            self.send(expected=1, id="bad", commands=[bind("use", "in", "A"), bind("drink", "in", "bogus")])
        self.assertEqual(before, self.file.read_bytes())
        (self.path/"editor-p3.tmp").mkdir()
        with self.assertRaises(ValueError):
            self.send(expected=1, id="disk", commands=[bind("use", "in", "B")])
        self.assertEqual(before, self.file.read_bytes())
        self.assertEqual(self.send(load=True)["revision"], 1)

    def test_preview_and_readback_pending(self):
        d = document()
        d["history"]["0"] = row([], [Q,E])
        r = start(d, bind("aim", "in", "A"))
        self.assertEqual(call(dict(state=r["state"], load=True))["pending"], r["pending"])
        preview = edit(r, bind("aim", "out", E), preview=True)
        self.assertNotIn("state", preview)
        self.assertEqual(preview["revision"], 1)

    def test_race_one_winner(self):
        def writer(i):
            try:
                self.send(expected=1, id=str(i), commands=[bind("drink", "in", "ABXY"[i])])
                return True
            except ValueError as e:
                self.assertRegex(str(e), "lock|revision conflict")
                return False
        with ThreadPoolExecutor(max_workers=4) as pool:
            self.assertEqual(sum(pool.map(writer, range(4))), 1)
        self.assertEqual(self.send(load=True)["revision"], 2)

    def test_recovery_and_future_format(self):
        self.send(expected=1, id="write", commands=[bind("drink", "in", "B")])
        for i in (3, 4):
            self.file.write_bytes(b"broken")
            self.assertTrue(self.send(load=True)["recovered"])
            r = self.send(expected=1, id="recover"+str(i))
            self.assertEqual(r["revision"], i)
        self.assertEqual(len(list(self.path.glob("editor-p3.corrupt-*"))), 2)
        self.file.write_text('{"schema":9}')
        with self.assertRaisesRegex(ValueError, "unsupported"):
            self.send(load=True)
        self.assertEqual(self.file.read_text(), '{"schema":9}')


if __name__ == "__main__":
    unittest.main()
