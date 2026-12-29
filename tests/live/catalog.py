"""Read-only capability check against the built NativeAOT bridge. No open/submit calls."""
import ctypes as c
import json
from pathlib import Path
import sys

# Independent protocol expectations, including reserved Sony usages and
# Switch 2's four digital directions in place of a hat switch.
PROFILES = {
    "xbox-one-original": (range(1, 11), [48, 49, 50, 51, 52, 53]),
    "dualshock-4-v2": ([1, 2, 3, 4, 5, 6, 9, 10, 11, 12, 13], [48, 49, 50, 51, 52, 53]),
    "dualsense-edge": ([1, 2, 3, 4, 5, 6, 9, 10, 11, 12, 13, 15], [48, 49, 50, 51, 52, 53]),
    "switch-pro-source-follow": (range(1, 15), [48, 49, 51, 52]),
    "switch2-pro-controller-composite-source-follow": (range(1, 22), [48, 49, 51, 53]),
}


def check(directory):
    dll = c.CDLL(str(directory / "OfficialBridge.dll"))
    if dll.mapper_hm203_version() != 20009:
        raise RuntimeError("Incompatible bridge")
    dll.mapper_hm203_catalog_directory.argtypes = [c.c_char_p]
    if dll.mapper_hm203_catalog_directory(str(directory / "profiles").encode()):
        raise RuntimeError("Cannot read profile directory")
    dll.mapper_hm203_can_control.argtypes = [c.c_int, c.c_uint16, c.c_uint16, c.c_int]
    results = {}
    for i in range(dll.mapper_hm203_count()):
        data = c.create_string_buffer(4096)
        if dll.mapper_hm203_entry(i, data, len(data)) <= 0:
            raise RuntimeError("Catalog error")
        name, kind, deployable, *_ = data.value.decode().split("|")
        if name not in PROFILES:
            continue
        size = dll.mapper_hm203_descriptor(i, None, 0)
        if kind != "gamepad" or deployable != "1" or size <= 0:
            raise RuntimeError(name)
        if dll.mapper_hm203_descriptor(i, c.create_string_buffer(size), size) != size:
            raise RuntimeError("Descriptor error")
        buttons, axes = PROFILES[name]
        fields = [(9, b, 1) for b in buttons] + [(1, a, 2) for a in axes]
        if not name.startswith("switch2"):
            fields.append((1, 57, 3))
        if not name.startswith("xbox"):
            fields.extend((32, k, 4) for k in [0x453, 0x454, 0x455, 0x457, 0x458, 0x459])
        if name == "dualsense-edge":
            fields.extend((0xff00, k, 5) for k in range(1, 5))
        for field in fields:
            if dll.mapper_hm203_can_control(i, *field) != 1:
                raise RuntimeError((name, field))
        results[name] = {"descriptorBytes": size, "fields": len(fields)}
    if results.keys() != PROFILES.keys():
        raise RuntimeError(PROFILES.keys() - results.keys())
    return {"abi": 20009, "opened": False, "profiles": results}


if __name__ == "__main__":
    print(json.dumps(check(Path(sys.argv[1]).resolve()), indent=2))
