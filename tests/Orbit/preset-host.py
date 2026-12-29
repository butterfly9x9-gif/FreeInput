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


state = Path(sys.argv[1])
if not state.exists():
    r = shared_key_history() if state.stem.startswith("m08") else workspace.shared_preset_fixture()
    reply = dict(revision=r["revision"],document=r["editor"])
else:
    req = json.load(sys.stdin)
    cmd = {k:req[k] for k in ('edits','commands','undo','preview','physical') if k in req}
    try:
        r = workspace.call(dict(**cmd,state=json.loads(state.read_bytes()),expected=req['revision'],
                                id=req['transaction'],view='editor'))
    except ValueError as error:
        print(json.dumps(dict(id=req['id'],type=req['type'],error=str(error))))
        sys.exit(0)
    reply = dict(id=req['id'],type=req['type'],revision=r["revision"],document=r["editor"],
                 pending=r["pending"],issues={})
if 'state' in r:
    state.write_text(json.dumps(r["state"]),encoding='utf8')
print(json.dumps(reply))
