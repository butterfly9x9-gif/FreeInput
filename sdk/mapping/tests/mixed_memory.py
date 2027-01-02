"""Use a real six-profile Orbit export in the native and WebView paths."""
from copy import deepcopy
import workspace as w

PAD = "触摸板"
INPUT = "9|in|" + PAD
F, R = "键盘 / F", "键盘 / R"


def shop(**rows):
    return dict(id="shop", name="商店", conditions=[dict(system="cursor", state="visible", event="hold")],
                rows=rows)


def learned(export):
    doc = deepcopy(export)
    idx, ids = doc["profile"], doc["actionIds"]
    profile = doc["profiles"][idx]
    doc["history"] = {}
    # The layer owns a board because it edited a different region. Its
    # swipe keeps its own input settings when the base is edited later.
    board = deepcopy(profile["touchBoard"])
    board["zones"][0]["input"]["gestures"]["长按"]["hold"] = 650
    hold = deepcopy(profile["params"]["8|in|触摸板"])
    hold["touchInput"][0]["op"]["hold"] = 650
    layer = shop(**{
        ids[8]: w.row([PAD],profile["bindings"]["8"]["out"],params={"in|触摸板":hold}),
        ids[9]: w.row([PAD],[F],params={"in|触摸板":deepcopy(profile["params"][INPUT])})})
    layer["touchBoard"] = board
    profile["behaviorLayers"] = [layer]
    root = ["profiles", str(idx)]
    return w.edit(w.start(doc), view="editor", edits=[
        dict(path=root+["touchBoard","zones","1","input","distance"], value=70),
        dict(path=root+["params",INPUT,"touchInput","0","op","distance"], value=70)])


def fresh(confirmed, distance=40):
    doc = deepcopy(confirmed["document"])
    src = doc["profiles"][doc["profile"]]
    target = dict(profileId="fresh", name="新测试", controller=deepcopy(src["controller"]),
                  bindings={}, params={}, behaviorLayers=[shop()])
    if distance is not None:
        target["touchBoard"] = deepcopy(src["touchBoard"])
        target["touchBoard"]["zones"][1]["input"]["distance"] = distance
        # Seed a separate board in both layers for the common-settings conflict case.
        target["behaviorLayers"][0]["touchBoard"]=deepcopy(target["touchBoard"])
    doc["profiles"].append(target)
    doc["profile"] = len(doc["profiles"])-1
    return doc


def distances(result):
    record = result["document"]["history"]["9"]
    presets = [record["settings"][INPUT]] + record.get("variants", {}).get("in|"+PAD, [])
    return [(value["touchInput"][0]["op"]["distance"], origins)
            for value, origins in zip(presets, record["layerSources"]["in|"+PAD], strict=True)]
