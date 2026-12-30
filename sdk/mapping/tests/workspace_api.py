"""Shared native workspace adapter. No test or CLI state at import time."""
import ctypes as c
import json


def editor(dll):
    dll.fi_workspace_edit_v1.argtypes = [c.c_char_p, c.c_uint32, c.c_char_p, c.c_char_p, c.c_uint32]
    dll.fi_workspace_edit_v1.restype = c.c_void_p
    dll.fi_review_json_v1.argtypes = [c.c_void_p]
    dll.fi_review_json_v1.restype = c.c_char_p
    dll.fi_review_close_v1.argtypes = [c.c_void_p]
    dll.fi_review_close_v1.restype = None
    def call(request, folder=None):
        data = json.dumps(request, ensure_ascii=False).encode()
        error = c.create_string_buffer(512)
        h = dll.fi_workspace_edit_v1(data, len(data), str(folder).encode() if folder else None, error, len(error))
        if not h:
            raise ValueError(error.value.decode())
        try:
            return json.loads(dll.fi_review_json_v1(h))
        finally:
            dll.fi_review_close_v1(h)

    return call
