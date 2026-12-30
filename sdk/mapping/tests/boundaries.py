"""Same desktop export, different public clients and input schedules. No device I/O."""
from pathlib import Path
import json
import math
from copy import deepcopy
import sys
import unittest
dll=sys.argv[1]
import execution
from execution import desktop_document, run, stream, frame, events, edges, mouse
sys.argv.insert(1,dll)
import workspace as w


source = desktop_document()
if "--editor" in sys.argv:
    idx=sys.argv.index("--editor")
    exported=json.loads(Path(sys.argv[idx+1]).read_bytes())
    del sys.argv[idx:idx+2]
    source=w.start(exported,view="editor")["document"]
    assert len(source["profiles"])==6 and len(w.active({"document":source})["bindings"])==7


class Boundaries(unittest.TestCase):
    def setUp(self):
        self.doc = deepcopy(source)
        self.p = self.doc["profiles"][self.doc["profile"]]
        self.seq = execution.DesktopReplay.sequence()

    def test_swipe_deadline_uses_current_board_and_its_own_contact(self):
        # Legacy fixtures contain speed, current desktop exports use swipeMs.
        # The board's deadline takes precedence even when both fields exist.
        region=self.p["touchBoard"]["zones"][1]["input"]
        self.assertEqual(region["type"],"swipe")
        self.assertTrue("swipeMs" in region or "speed" in region)
        for limit,end,hit in [(180,180,True),(180,181,False),(0,240,True)]:
            region["swipeMs"]=limit
            f=[frame(t,touch=[[.15,.4,4],[x,.5,7]]) for t,x in
               [(0,.55),(end-1,.57),(end,.83),(305,.9)]]
            f.append(frame(400,stop=True))
            trace=run(self.doc,f)
            self.assertEqual(events(trace),events(stream(dict(document=self.doc),f)))
            self.assertEqual([t for t,down in edges(trace,"keyboard/21") if down],[end] if hit else [])
            self.assertEqual(edges(trace,"keyboard/23"),[(300,True),(400,False)])

    def test_swipe_owns_landing_across_edges_and_legacy_settings(self):
        # A narrow strip in the desktop export. Keep the neighboring hold,
        # stale binding snapshot, gyro and physical stick rules intact.
        strip=self.p["touchBoard"]["zones"][1]
        strip["w"]=10
        op=strip["input"]
        op.update(distance=15,swipeMs=120)
        def fingers(t,x):
            return frame(t,touch=[[.15,.4,4]]+([] if x is None else [[x,.5,7]]))
        frames=[fingers(t,x) for t,x in [
            (0,.64),(20,.55),(40,.78),  # entered mid-contact, not a new swipe
            (60,None),(80,.55),(160,.72),(200,.72),(240,.90),
            (260,.55),(280,.78),       # returning does not re-arm a single swipe
            (300,None),(310,.55),(390,.74)]]
        frames.append(frame(410,stop=True))
        for legacy,current,expected in [(True,None,[160,390]),(False,None,[160,240,390]),
                                        (True,True,[160,240,390]),(False,False,[160,390])]:
            op["once"]=legacy
            if current is None:op.pop("continuous",None)
            else:op["continuous"]=current
            for outside in ("stop","hold","continue"):
                op["outside"]=outside
                with self.subTest(once=legacy,continuous=current,outside=outside):
                    trace=run(self.doc,frames)
                    self.assertEqual(events(trace),events(stream(dict(document=self.doc),frames)))
                    self.assertEqual([t for t,down in edges(trace,"keyboard/21") if down],expected)
                    self.assertEqual(edges(trace,"keyboard/23"),[(300,True),(410,False)])

    def test_segment_omission_and_restart(self):
        frames = self.seq
        for f in frames[:2]:
            f.update(segment=9)
        trace = run(self.doc, frames)
        self.assertEqual(edges(trace, "keyboard/44"), [(70,True),(420,False)])
        self.assertEqual(edges(trace, "keyboard/21"), [(110,True),(111,False)])
        self.assertEqual(edges(trace, "keyboard/23"), [(300,True),(450,False)])
        self.assertEqual(events(stream(dict(document=self.doc),frames)), events(trace))
        frames[2]["segment"]=10
        self.assertEqual(edges(stream(dict(document=self.doc),frames),"keyboard/44"),[(70,True),(110,False)])
        for f in [frame(10,stop=True,timer=True),frame(10,timer=True,keys=[1])]:
            for fn in (lambda:run(self.doc,[f]), lambda:stream(dict(document=self.doc),[f])):
                with self.assertRaises(ValueError):
                    fn()

    def test_sensor_restart_does_not_end_a_gesture_or_a_shared_output(self):
        for manual in (False,True):
            f=[frame(t,manual=[key,0,0,0],holdManual=True) if manual else
               frame(t,keys=[key],touch=[[.15,.4,4]]) for t,key in [(0,1),(70,0)]]
            f+= [execution.gyro(t,imuSegment=epoch,measurementNs=stamp,touch=[[.15,.4,4]])
                 for t,epoch,stamp in [(90,1,0),(94,1,4000000),(110,2,0)]]
            f+= [frame(t,timer=True) for t in (300,390,420)]+[frame(t,stop=True) for t in (450,800)]
            for shared in (False,True):
                doc=deepcopy(self.doc)
                if shared:
                    w.active({"document":doc})["bindings"]["8"]["out"]=["键盘 / Space"]
                trace=run(doc,f)
                self.assertEqual(events(trace),events(stream(dict(document=doc),f)))
                self.assertEqual(edges(trace,"keyboard/44"),[(70,True),(450 if shared else 420,False)])
                self.assertEqual(edges(trace,"keyboard/23"),[] if shared else [(390 if manual else 300,True),(450,False)])

    def test_first_device_segment_and_implicit_sensor_epoch(self):
        f=[frame(0,manual=[1,0,0,0],holdManual=True),frame(70,manual=[0]*4),
           execution.gyro(90,segment=9,imuSegment=3,measurementNs=0),
           execution.gyro(94,measurementNs=4000000),
           execution.gyro(99,imuSegment=4,measurementNs=0),
           execution.gyro(106,measurementNs=7000000),frame(420,timer=True)]
        trace=run(self.doc,f)
        self.assertEqual(edges(trace,"keyboard/44"),[(70,True),(420,False)])
        for step,dt in zip(trace[2:6],[0,.004,0,.007]):
            times=[s["dt"] for s in step["processors"].values() if "dt" in s]
            self.assertEqual(times,[dt,dt])
        self.assertEqual(events(trace),events(stream(dict(document=self.doc),f)))

    def test_manual_vector_changes_between_reports_drive_virtual_motion(self):
        self.p["bindings"]["7"]["out"]=["DSE / 陀螺仪"]
        self.p["params"].pop("7|out|Xbox / LS",None)
        self.p["params"]["7|out|DSE / 陀螺仪"]=dict(analogOutput=dict(imuMode="match",space="world"))
        f=[frame(0,manual=[0]*4,holdManual=True),frame(1,axes=[0,0],reportNs=0),
           frame(10,manual=[0,10000,0,0],holdManual=True),
           frame(15,manual=[1,10000,0,0],holdManual=True),
           frame(20,manual=[0]*4,holdManual=True),frame(25,stop=True)]
        trace=run(self.doc,f)
        self.assertEqual(events(trace),events(stream(dict(document=self.doc),f)))
        self.assertEqual(edges(trace,"pad/dse/imu"),[(10,True),(20,False)])
        # A key-only edit between two manual positions cannot change the
        # integration interval. The next report consumes only the remainder.
        moved=frame(18,manual=[1,0,10000,0],holdManual=True)
        resumed=frame(21,axes=[0,0],reportNs=20000000)
        def packets(prefix):
            result=run(self.doc,prefix+[moved,resumed,frame(25,stop=True)])
            return events(result,"pad/dse/imu")
        self.assertEqual(packets(f[:3]),packets(f[:4]))

    def test_manual_overlay_preserves_live_channels(self):
        # A, LS X, LS Y, pad click. A manual press never lifts a real contact.
        frames = self.seq[:4]+[frame(310,manual=[1,0,0,0],holdManual=True),
            frame(320,keys=[0],touch=[[.15,.4,4]],axes=[18000,0]),
            frame(335,manual=[0]*4),frame(700,timer=True),frame(720,stop=True)]
        trace=stream(dict(document=self.doc),frames)
        self.assertEqual(events(trace),events(run(self.doc,frames)))
        self.assertEqual(edges(trace,"keyboard/23"),[(300,True),(720,False)])
        self.assertEqual(edges(trace,"keyboard/44"),[(70,True),(685,False)])
        self.assertEqual(edges(trace,"keyboard/21"),[(110,True),(111,False)])
        self.assertEqual([e["value"] for e in events(trace,"mouse/move")],[[-350,-122]])

    def test_virtual_imu_control_clock_and_device_handoff(self):
        p=self.p
        p["bindings"]["7"]["out"]=["DSE / 陀螺仪"]
        p["params"].pop("7|out|Xbox / LS",None)
        params=p["params"]["7|out|DSE / 陀螺仪"]=dict(analogOutput=dict(imuMode="match",space="world"))
        frames=[frame(0,manual=[0]*4),frame(10,manual=[0,10000,0,0],holdManual=True),
                frame(20,axes=[0,0],reportNs=100),frame(30,axes=[0,0],reportNs=10000100),
                frame(31,manual=[1,10000,0,0],holdManual=True),frame(40,stop=True)]
        result=run(self.doc,frames)
        self.assertEqual(events(result),events(stream(dict(document=self.doc),frames)))
        target="pad/dse/imu"
        self.assertEqual(edges(result,target),[(10,True),(20,True),(30,True),(40,False)])
        for sample in events(result,target)[::2]:
            self.assertAlmostEqual(math.hypot(*sample["gyroRadS"]),math.pi,places=4)
        for bad in [dict(imuMode="unknown"),dict(imuMode="match",space="unknown")]:
            params["analogOutput"]=bad
            report=run(self.doc,self.seq,issues=True)
            self.assertEqual(len(report["inspection"]["issues"]),1)
            self.assertFalse(events(report["frames"],target))
            self.assertEqual(edges(report["frames"],"keyboard/44"),[(70,True),(420,False)])

    def test_sparse_manual_triggers_preserve_neutral_and_real_values(self):
        doc=execution.workspace(("left","LT",{},"键盘 / Q",{}),("right","RT",{},"键盘 / E",{}))
        doc["profiles"][0]["controller"]["ports"]=["LT","RT"]
        f=[frame(0,manual=[0,10000],holdManual=True),
           frame(50,axes=[0,0,0,0,32767,-32768]),frame(80,manual=[0,0]),frame(100,stop=True)]
        result=run(doc,f)
        self.assertEqual(events(result),events(stream(dict(document=doc),f)))
        self.assertEqual(edges(result,"keyboard/8"),[(0,True),(80,False)])
        self.assertEqual(edges(result,"keyboard/20"),[(50,True),(100,False)])

    def test_stick_start_zone_uses_landing_and_resets_on_lift(self):
        # The right half acts as a stick, the left remains a held touch button.
        op=self.p["touchBoard"]["zones"][1]["input"]=dict(
            type="stick",origin="any",startZone="region",zone=30,dead=0,radius=30,
            slots=[dict(id="stick",range=dict(kind="whole",lo=0,hi=100))])
        self.p["params"]["9|in|触摸板"]["touchInput"][0]["op"]=dict(id="stick",type="stick")
        self.p["bindings"]["9"]["out"]=["鼠标 / 移动"]
        del self.p["params"]["9|out|键盘 / R"]
        self.p["params"]["9|out|鼠标 / 移动"]=mouse("speed",speed=1000)
        frames=[frame(t,touch=[[.15,.4,4]]+([[u,.5,7]] if u else [])) for t,u in [
            (0,.55),(75,.75),(135,.92),(215,None),(260,.75),(310,.92),(380,.92),(425,None)]]
        frames.append(frame(490,stop=True))
        for origin in ("fixed","any"):
            op["origin"]=origin
            trace=run(self.doc,frames)
            self.assertEqual(events(trace),events(stream(dict(document=self.doc),frames)))
            movement=events(trace,"mouse/move")
            self.assertTrue(movement)
            if origin=="fixed":
                self.assertTrue(all(e["atNs"]>=310000000 for e in movement))
            else:
                # A stale gate cannot reject a fresh off-centre landing in any mode.
                self.assertTrue(any(e["atNs"]<215000000 for e in movement))
            self.assertEqual(edges(trace,"keyboard/23"),[(300,True),(490,False)])
        del op["startZone"]
        self.assertEqual(events(trace),events(run(self.doc,frames)))

        # A stationary landing outside the inner zone deflects from the area
        # centre. An off-centre landing inside it must be neutral until moved.
        for shape in ("circle", "region"):
            for strict in (False, True):
                with self.subTest(shape=shape, strict=strict):
                    op["origin"]=shape
                    if strict:
                        op["startZone"]=shape
                    else:
                        op.pop("startZone",None)
                    f=[frame(t,touch=[[.15,.4,4]]+([[x,.5,7]] if x else [])) for t,x in [
                        (0,.55),(60,.55),(90,.75),(110,.91),(140,None),
                        (180,.78),(220,.78),(260,.92),(350,.92),(400,None)]]
                    f.append(frame(450,stop=True))
                    trace=run(self.doc,f)
                    self.assertEqual(events(trace),events(stream(dict(document=self.doc),f)))
                    movement=[e["atNs"]//1_000_000 for e in events(trace,"mouse/move")]
                    self.assertEqual(any(t<140 for t in movement),not strict)
                    self.assertFalse(any(180<=t<260 for t in movement))
                    self.assertTrue(any(t>=260 for t in movement))
                    self.assertEqual(edges(trace,"keyboard/23"),[(300,True),(450,False)])

    def test_expire_velocity_without_cancelling_contact_or_stick(self):
        zone=self.p["touchBoard"]["zones"][1]
        zone["input"]=dict(type="delta",span="width",guard=0,
            slots=[dict(id="velocity",range=dict(kind="whole",lo=0,hi=100))])
        self.p["params"]["9|in|触摸板"]["touchInput"][0]["op"]=dict(id="velocity",type="delta")
        self.p["bindings"]["9"]["out"]=["鼠标 / 移动"]
        del self.p["params"]["9|out|键盘 / R"]
        self.p["params"]["9|out|鼠标 / 移动"]=mouse("speed",speed=1000)
        x=[frame(t,keys=[int(not t)],touch=[[.15,.4,4],[u,.4,7]],axes=[18000,0])
           for t,u in [(0,.6),(100,.625)]]
        for wake in [[],list(range(105,200,5))]:
            f=x+[frame(t,timer=True) for t in wake+[300,450,1100]]+[frame(1150,stop=True)]
            trace=run(self.doc,f)
            self.assertEqual(events(trace),events(stream(dict(document=self.doc),f)))
            self.assertEqual(sum(e["value"][0] for e in events(trace,"mouse/move")),50)
            self.assertFalse([e for e in events(trace,"mouse/move") if e["atNs"]>200000000])
            self.assertEqual(edges(trace,"keyboard/44"),[(100,True),(450,False)])
            self.assertEqual(edges(trace,"keyboard/23"),[(300,True),(1150,False)])
            self.assertEqual(edges(trace,"pad/xbox/LS")[-1],(1150,False))

    def test_shared_edit_history_is_client_independent(self):
        r=w.start(self.doc,view="editor")
        ref=self.p["params"]["1|in|陀螺仪"]["instanceId"]
        direct=w.edit(r,dict(op="instance",instance=ref,
            settings=dict(motion=dict(mode="姿态",stages=dict(flat=dict(dead=40,on=True))))))
        draft=w.edit(r,view="editor",edits=[dict(path=["profiles",str(self.doc["profile"]),
            "params","1|in|陀螺仪","motion","stages","flat","dead"],value=40)])
        self.assertEqual(w.active(direct),w.active(draft))
        prior=r["document"]["history"]["2"].get("variants",{}).get("in|陀螺仪",[])
        for state in (direct,draft):
            self.assertEqual(state["document"]["history"],r["document"]["history"])
            doc=w.confirm(state)["document"]
            self.assertEqual(w.edit(state,undo="2")["document"],r["document"])
            h=doc["history"]["2"]
            variants=h.get("variants",{}).get("in|陀螺仪",[])
            self.assertEqual(variants[:-1],prior)
            self.assertEqual(variants[-1]["operationTemplate"]["common"]["motion"]["stages"]["flat"]["dead"],13)
            p=deepcopy(self.p)
            p.update(name="new",profileId="new",bindings={"2":w.row([], [w.E]),"6":w.row(["A"],[w.K])},
                params={"6|in|A":h["settings"]["2|in|A"]},operationInstances={})
            doc["profile"]=len(doc["profiles"])
            doc["profiles"].append(p)
            # The legacy capture has no source for 13. A live Orbit export
            # has already confirmed 13 on base, so both 13 and 40 qualify.
            key="in|陀螺仪"
            prior_sources=r["document"]["history"]["2"].get("layerSources",{}).get(key,[])
            origins=h["layerSources"][key]
            self.assertEqual(origins[0],[""])
            self.assertEqual(origins[-1],prior_sources[0] if prior_sources else [])
            def check_choice():
                choice=w.start(doc)
                self.assertEqual([(e["kind"],len(e["options"])) for e in choice["pending"]],
                                 [("choice",len(prior)+2)])
            def check_local():
                recalled=w.start(doc)
                self.assertFalse(recalled["pending"])
                row=w.active(recalled)["bindings"]["2"]
                self.assertEqual(row["in"],[w.GYRO])
                common=row["auto"]["settings"]["operationTemplate"]["common"]
                self.assertEqual(common["motion"]["stages"]["flat"]["dead"],40)
            if prior_sources:
                check_choice()
            else:
                check_local()
            # Check both policies for each client, independent of which
            # recording the release runner supplied.
            h["layerSources"][key]=[[""]]+[[] for _ in variants]
            check_local()
            h["layerSources"][key]=[[""] for _ in origins]
            check_choice()
            del h["layerSources"][key]
            check_choice()
        self.assertEqual(direct["document"]["history"],draft["document"]["history"])

    def test_shared_drag_and_presentation_saves(self):
        start=w.start(self.doc,view="editor")
        state=start
        for name,value in [("noGhost",True),("mouseRoles",["edit","bind","tune"]),("captureKey",9)]:
            state=w.edit(state,view="editor",edits=[dict(path=[name],value=value)])
            self.assertFalse(state["executionChanged"])
        root=["profiles",str(self.doc["profile"]),"params","1|in|陀螺仪"]
        def change(x,value,group):
            return w.edit(x,view="editor",editGroup=group,edits=[
                dict(path=root+["motion","stages","flat","dead"],value=value)])
        for dead in (17,20,40):
            state=change(state,dead,"drag-one")
            self.assertTrue(state["executionChanged"])
        def options(x,key):
            h=x["document"]["history"][key]
            return [v["operationTemplate"]["common"]["motion"]["stages"]["flat"]["dead"]
                    for v in h.get("variants",{}).get("in|陀螺仪",[])]
        self.assertEqual(state["document"]["history"],start["document"]["history"])
        current=w.confirm(state)
        draft=change(current,41,"drag-two")
        tuned=w.confirm(draft,update=True)
        restarted=w.confirm(draft,"two")
        for key in ("1","2"):
            self.assertEqual(options(current,key),options(start,key)+[13])
            self.assertEqual(options(tuned,key),options(current,key))
            self.assertEqual(options(restarted,key),options(start,key)+[13,40])
        self.assertEqual(w.active(start)["params"]["0|in|陀螺仪"],w.active(state)["params"]["0|in|陀螺仪"])

    def test_drag_crosses_saved_presets_and_journal_boundary(self):
        r=w.start(self.doc,view="editor")
        def drag(values):
            state=r
            for n in values:
                state=w.edit(state,view="editor",editGroup="drag",edits=[
                    dict(path=root+["motion","stages","flat","dead"],value=n)
                    for root in [["profiles",str(self.doc["profile"]),"params","1|in|陀螺仪"],
                                 ["history","1","settings","1|in|陀螺仪"]]])
            return state["document"]["history"]
        self.assertEqual(drag([15,8,13]),r["document"]["history"])
        self.assertEqual(drag(list(range(5,41))),drag([40]))

    def test_invalid_neighbor_does_not_block_shared_parameter_edits(self):
        self.p["bindings"]["2"]["out"]=["鼠标 / 移动"]
        self.p["params"]["2|out|鼠标 / 移动"]=mouse("speed")
        r=w.start(self.doc,view="editor")
        x=w.edit(r,view="editor",edits=[dict(path=["profiles",str(self.doc["profile"]),
            "params","1|in|陀螺仪","motion","stages","flat","dead"],value=35)])
        report=run(x["document"],self.seq,issues=True)
        self.assertEqual(len(report["inspection"]["issues"]),1)
        self.assertEqual(edges(report["frames"],"keyboard/44"),[(70,True),(420,False)])
        self.assertEqual(x["editor"]["profiles"][self.doc["profile"]]["params"]["2|in|陀螺仪"]["motion"]["stages"]["flat"]["dead"],35)

    def test_choice_keeps_equal_looking_but_independent_operations(self):
        h=self.doc["history"]["2"]
        other=deepcopy(h["settings"]["2|in|陀螺仪"])
        other["instanceId"]="another-posture"
        h["variants"]={"in|陀螺仪":[other]}
        # Equal provenance isolates operation identity from layer preference.
        h.setdefault("layerSources",{})["in|陀螺仪"]=[[""],[""]]
        p=deepcopy(self.p)
        p.update(name="new",profileId="new",bindings={"2":w.row([], [w.E]),"6":w.row(["A"],[w.K])},
            params={"6|in|A":h["settings"]["2|in|A"]},operationInstances={})
        self.doc["profile"]=len(self.doc["profiles"])
        self.doc["profiles"].append(p)
        r=w.start(self.doc,view="editor")
        item,=r["pending"]
        self.assertEqual(len(item["options"]),2)
        ids=set()
        for i,o in enumerate(item["options"]):
            chosen=w.edit(r,dict(op="choose",revision=r["revision"],action=item["action"],
                side="in",port=o["port"],choice=i),view="editor")
            ref=w.active(chosen)["params"]["2|in|陀螺仪"]["instanceId"]
            self.assertEqual(ref,r["state"]["pending"][0]["options"][i]["settings"]["instanceId"])
            ids.add(ref)
        self.assertEqual(len(ids),2)

    def test_choose_resolved_option_from_committed_revision(self):
        self.p["bindings"]["8"]["in"]=[]
        del self.p["params"]["8|in|触摸板"]
        h=self.doc["history"]["8"]
        # Older recordings predate the second confirmed location.
        if "A" not in h["in"]:
            h["in"].append("A")
            h["settings"]["8|in|A"]=dict(trigger="按下")
        self.p["touchBoard"]["zones"][0]["input"]["gestures"]["长按"]["hold"]=450
        r=w.start(self.doc,view="editor")
        action=self.doc["actionIds"][8]
        item=next(e for e in r["pending"] if e["action"]==action)
        self.assertEqual(len(item["options"]),2)
        i=next(i for i,v in enumerate(item["options"]) if v["port"]=="触摸板")
        self.assertEqual(item["options"][i]["settings"]["touchInput"][0]["op"]["hold"],450)
        cmd=dict(op="choose",revision=r["revision"],action=action,side="in",port="触摸板",choice=i)
        for bad in [dict(cmd,revision=0),dict(cmd,choice=999),dict(cmd,port="A")]:
            with self.assertRaises(ValueError):
                w.edit(r,bad)
        chosen=w.edit(r,cmd,view="editor")
        self.assertEqual(w.active(chosen)["params"]["8|in|触摸板"]["touchInput"][0]["op"]["hold"],450)
        trace=run(chosen["document"],self.seq[:4]+[frame(460,timer=True),frame(500,stop=True)])
        self.assertEqual(edges(trace,"keyboard/23"),[(450,True),(500,False)])

    def test_board_resolves_restored_chord_before_conversion(self):
        doc=w.document()
        p=doc["profiles"][0]
        op=dict(id="chord",type="contact",trigger="组合键",members=["FnL","A"])
        p["touchBoard"]=dict(version=6,zones=[dict(id="left",input=dict(type="contact",gestures={"组合键":op}))])
        doc["history"]={"0":w.row(["触摸板"],[],settings={"0|in|触摸板":dict(touchInput=[
            dict(area=dict(id="left"),op=dict(op,members=["A"]))])})}
        p["bindings"]["0"]=w.row([], [w.Q])
        cmd=dict(op="device",controller=dict(kind="DS4",key="2",signature="ds4",ports=["A","B","触摸板"]))
        r=w.start(doc)
        self.assertEqual(w.active(r)["params"]["0|in|触摸板"]["touchInput"][0]["op"]["members"],["FnL","A"])
        check=w.edit(r,cmd,preview=True)
        self.assertEqual([v["port"] for x in check["pending"] for v in x["missing"]],["FnL"])
        changed=w.edit(r,dict(cmd,map={"FnL":"B"}))
        for keys,want in [([1,0],[]),([1,1],[(8,True),(100,False)])]:
            f=[frame(0,keys=keys),frame(8,keys=keys,touch=[[.1,.5,0]]),frame(100,stop=True)]
            self.assertEqual(edges(run(changed["document"],f),"keyboard/20"),want)

    def test_one_board_slot_cannot_retype_its_processor(self):
        z=self.p["touchBoard"]["zones"][1]
        op=self.p["params"]["9|in|触摸板"]["touchInput"][0]["op"]
        slot=next(s for s in z["input"]["slots"] if s["id"]==op["id"])
        slot["type"]="contact"
        report=run(self.doc,self.seq,issues=True)
        self.assertEqual(len(report["inspection"]["issues"]),1)
        self.assertFalse(events(report["frames"],"keyboard/21"))
        self.assertEqual(edges(report["frames"],"keyboard/23"),[(300,True),(450,False)])

    def test_missing_v6_definition_and_unknown_targets_are_isolated(self):
        self.p["touchBoard"]["zones"][0].pop("input")
        self.p["params"]["9|in|触摸板"]["touchInput"][0]["area"]=deepcopy(
            self.p["params"]["8|in|触摸板"]["touchInput"][0]["area"])
        report=run(self.doc,self.seq,issues=True)
        self.assertEqual(len(report["inspection"]["issues"]),2)
        self.assertEqual(edges(report["frames"],"keyboard/44"),[(70,True),(420,False)])
        for mode in [dict(mode="mvoe"),dict(mode="move",move="bad"),dict(mode="fixed",slot="bad"),
                     dict(mode="fixed",x=-50),dict(mode="move",radius="wrong")]:
            self.p["bindings"]["6"]["out"]=["DSE / 触摸板"]
            self.p["params"]["6|out|DSE / 触摸板"]=dict(touchOutput=mode)
            report=run(self.doc,self.seq,issues=True)
            self.assertEqual(len(report["inspection"]["issues"]),3)
            self.assertFalse(events(report["frames"],"pad/dse/touch"))

if __name__=="__main__":
    unittest.main()
