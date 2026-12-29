"""A foreign client with no native headers, UI, device or private plan access."""
import ctypes as c
import json
import sys
import unittest

lib = c.CDLL(sys.argv.pop(1))
ptr, u32, u64 = c.c_void_p, c.c_uint32, c.c_uint64
ms = 1_000_000
FRAME, TIMER, STOP = 1, 2, 3


class Key(c.Structure):
    _fields_ = [("version", u32), ("size", u32), ("ns", u64), ("usage", u32), ("down", u32)]


Record = c.CFUNCTYPE(None, ptr, c.POINTER(Key))


def api(name, result, *args):
    func = getattr(lib, 'fi_' + name + '_v1')
    func.restype = result
    func.argtypes = args
    return func


compile_plan = api("mapping_open", ptr, c.c_char_p, u32, ptr, u32)
save = api("mapping_document", c.c_char_p, ptr)
describe = api("mapping_explain", c.c_char_p, ptr)
count = api("mapping_button_count", u32, ptr)
button_id = api("mapping_button_id", c.c_char_p, ptr, u32)
close = api("mapping_close", None, ptr)
start = api("replay_start", ptr, ptr, ptr, u32)
deadline = api("replay_deadline", u64, ptr)
step = api("replay_step", c.c_int32, ptr, u64, u32, ptr, u32, Record, ptr)
end = api("replay_close", None, ptr)


def action(id_="jump", key="A", usage=44, gesture="press", **params):
    return dict(id=id_, name="跳跃", inputs=[dict(button=key, gesture=gesture, **params)], keys=[usage])


def config(*actions, buttons=("A",)):
    return json.dumps(dict(schema=1, buttons=buttons, actions=actions), ensure_ascii=False).encode()


class Public(unittest.TestCase):
    def setUp(self):
        self.error = c.create_string_buffer(256)
        self.events = []
        self.record = Record(lambda ctx, p: self.events.append(
            (p.contents.version, p.contents.size, p.contents.ns, p.contents.usage, p.contents.down)))

    def load(self, doc):
        handle = compile_plan(doc, len(doc), self.error, len(self.error))
        self.assertTrue(handle, self.error.value)
        return handle

    def replay(self, *actions, **kwargs):
        handle = self.load(config(*actions, **kwargs))
        try:
            return self.launch(handle)
        finally:
            close(handle)

    def launch(self, plan):
        run = start(plan, self.error, len(self.error))
        self.assertTrue(run, self.error.value)
        self.addCleanup(end, run)
        return run

    def send(self, run, t, data=None, kind=FRAME, status=0):
        rc = step(run, t*ms, kind, data, len(data) if data else 0, self.record, None)
        self.assertEqual(rc, status)

    def check(self, *events):
        self.assertEqual(self.events, [(1, c.sizeof(Key), t*ms, key, down) for t, key, down in events])

    def test_roundtrip_and_isolation(self):
        doc = config(action(), buttons=["B", "A"])
        plan = self.load(doc)
        self.addCleanup(close, plan)
        self.assertEqual(count(plan), 2)
        self.assertEqual(button_id(plan, 1), b"A")
        self.assertIsNone(button_id(plan, 2))
        self.assertEqual(json.loads(save(plan)), json.loads(doc))
        other = self.load(save(plan))
        self.addCleanup(close, other)
        self.assertEqual(save(plan), save(other))
        summary = json.loads(describe(other))
        self.assertEqual(summary["actions"][0]["inputs"][0]["index"], 1)
        self.assertEqual(summary["actions"][0]["usages"], [44])
        first, second = self.launch(other), self.launch(other)
        self.send(first, 1, bytes([0, 1]))
        self.send(second, 2, bytes([0, 0]))
        self.send(first, 9, kind=STOP)
        self.send(first, 10, bytes([0, 1]), status=4)
        self.assertEqual(deadline(first), 0)
        self.check((1, 44, 1), (9, 44, 0))

    def test_shared_key_ownership(self):
        run = self.replay(action(), action("other", "B"), buttons=["A", "B"])
        for t, values in enumerate([[1, 0], [1, 1], [0, 1], [0, 0]], start=1):
            self.send(run, t, bytes(values))
        self.send(run, 5, kind=STOP)
        self.check((1, 44, 1), (4, 44, 0))

    def test_bad_frames_never_advance(self):
        run = self.replay(action())
        self.send(run, 1, b"\x01")
        self.send(run, 20, b"\x02", status=1)
        self.send(run, 20, bytes(2), status=1)
        self.send(run, 20, bytes(1), TIMER, status=1)
        self.send(run, 0, bytes(1), status=2)
        self.send(run, 3, bytes(1))
        self.check((1, 44, 1), (3, 44, 0))

    def test_independent_hold_deadlines(self):
        run = self.replay(action(gesture="hold", ms=150),
                          action("later", "A", 45, gesture="hold", ms=250))
        self.send(run, 1, b"\x01")
        self.assertEqual(deadline(run), 151*ms)
        self.send(run, 151, kind=TIMER)
        self.check((151, 44, 1))
        self.assertEqual(deadline(run), 251*ms)
        self.send(run, 251, kind=TIMER)
        self.send(run, 300, kind=STOP)
        self.check((151, 44, 1), (251, 45, 1), (300, 44, 0), (300, 45, 0))

    def test_release_pulse_without_more_samples(self):
        run = self.replay(action(gesture="release", ms=80))
        self.send(run, 1, b"\x01")
        self.send(run, 20, bytes(1))
        self.assertEqual(deadline(run), 100*ms)
        self.send(run, 100, kind=TIMER)
        self.check((20, 44, 1), (100, 44, 0))

    def test_double(self):
        run = self.replay(action(gesture="double", ms=200))
        for t, value in [(1,1),(20,0),(180,1),(190,0)]:
            self.send(run, t, bytes([value]))
        self.send(run, 250, kind=STOP)
        self.assertEqual([event[3:] for event in self.events], [(44,1),(44,0)])

    def test_invalid_documents(self):
        for doc in [b"{}", b"\xff", b'{"schema":1,"schema":2}', config(action(), action()),
                    config(action(gesture="hold")), config(action(ms=10)), config(action(usage=0)),
                    config(action(key="C")), config(action(gesture="invalid")),
                    config(action(gesture="double", ms=10001)), config(action(), buttons=["A","A"]),
                    config(dict(action(), extra=True)), config(action()).replace(b'"schema": 1', b'"schema": 2')]:
            with self.subTest(doc=doc):
                self.assertFalse(compile_plan(doc, len(doc), self.error, len(self.error)))
                self.assertTrue(self.error.value)
        self.assertFalse(compile_plan(None, 0, None, 0))


if __name__ == "__main__":
    unittest.main()
