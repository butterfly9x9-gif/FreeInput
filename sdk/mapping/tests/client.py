"""P6 contract. No desktop assembly, driver, device, or user directory."""
import ctypes as c
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from orbit_review import lib, exe, profile, aim, left, right, workspace

ptr, text, length = c.c_void_p, c.c_char_p, c.c_uint32
def abi(name, result, *args):
    fn = getattr(lib, 'fi_' + name + '_v1')
    fn.argtypes, fn.restype = args, result
    return fn

edit = abi('workspace_edit', ptr, text, length, text, ptr, length)
open_preview = abi('preview_open', ptr, text, length, ptr, length)
describe = abi('preview_description', text, ptr)
step = abi('preview_step', ptr, ptr, text, length, ptr, length)
close = abi('preview_close', None, ptr)

def request(fn, payload, *extra):
    buf = json.dumps(payload, ensure_ascii=False).encode()
    error = c.create_string_buffer(1024)
    args = (buf, len(buf))
    handle = fn(*(extra + args if fn == step else args + extra), error, len(error))
    if not handle:
        raise ValueError(error.value.decode())
    if fn == open_preview:
        return handle
    try:
        return json.loads(lib.fi_review_json_v1(handle))
    finally:
        lib.fi_review_close_v1(handle)

def replay(mode, payload):
    with tempfile.TemporaryDirectory() as tmp:
        f = Path(tmp) / 'command.json'
        f.write_text(json.dumps(payload), encoding='utf8')
        return json.loads(subprocess.check_output([exe, mode, str(f)]))

class Client(unittest.TestCase):
    def test_editor_selects_one_executor(self):
        doc = workspace(('jump','A',{},'键盘 / Space',{}))
        batch = dict(id='edit', expected=0, view='editor', document=doc,
                     inspect=False, catalog=['Xbox / 主页','DSE / 主页'])
        result = request(edit, batch, None)
        self.assertNotIn('inspection', result)
        self.assertFalse(result['requiresSurface'])
        self.assertEqual(result['unsupported'], ['Xbox / 主页'])
        # Repeating a commit with different read options must not mutate it.
        batch.update(state=result['state'], inspect=True, catalog=None)
        again = request(edit, batch, None)
        self.assertTrue(again['repeated'])
        self.assertIn('inspection', again)
        self.assertNotIn('unsupported', again)
        h = request(open_preview, dict(document=result['document'], inspectOnly=True))
        try:
            self.assertEqual(len(json.loads(describe(h))['inspection']['actions']), 1)
            with self.assertRaisesRegex(ValueError, 'inspection only'):
                request(step, dict(atNs=1, keys=[1]), h)
        finally:
            close(h)
        for source, target in [('触摸板','键盘 / T'), ('A','DSE / 触摸板')]:
            surface = workspace(('s',source,{},target,{}))['profiles'][0]
            surface['profileId'] = 'second'
            doc['profiles'] = [doc['profiles'][0],surface]
            for active in (0,1):
                doc['profile'] = active
                reply = request(edit, dict(id='s',expected=0,document=doc,inspect=False), None)
                self.assertFalse(reply['requiresSurface'])

    def test_legacy_import_is_read_only_and_repeatable(self):
        path = dict(mode='angle', counts=36000, scale=200, verticalPercent=75)
        output = dict(analogOutput=dict(paths=dict(xy=path)))
        doc = workspace(('aim','陀螺仪',{},'鼠标 / 移动',output))
        del doc['profiles'][0]['profileId'], doc['actionIds']
        doc['history']['0'] = {'in':['陀螺仪'], 'out':['鼠标 / 移动'],
            'settings':{'0|out|鼠标 / 移动':output},
            'variants':{'out|鼠标 / 移动':[dict(analogOutput=dict(paths=dict(xy=dict(path,scale=100))))]}}
        doc['futureData'] = {'preserve':['extension']}
        source = dict(schema=1,revision=42,document=doc)
        command = {'import':source}
        converted = request(edit, command, None)
        self.assertEqual(converted,replay('--edit',command))
        with tempfile.TemporaryDirectory() as folder:
            with self.assertRaises(ValueError):
                request(edit, command, folder.encode())
            self.assertFalse(any(Path(folder).glob('*.json')))
        audit = converted['migration']
        self.assertEqual(audit['before'],audit['after'])
        self.assertEqual(audit['after']['variants'],1)
        self.assertEqual(len(audit['converted']),3)
        editor = converted['editor']
        self.assertEqual(editor['futureData'], doc['futureData'])
        gain = editor['profiles'][0]['params']['0|out|鼠标 / 移动']['analogOutput']['paths']['xy']
        self.assertEqual((gain['scaleX'],gain['scaleY']),(200,150))
        self.assertNotIn('verticalPercent',gain)
        self.assertEqual(editor,request(edit,{'import':dict(source,document=editor)},None)['editor'])
        for invalid in [dict(source,schema=2),dict(source,revision=-1),dict(source,document={})]:
            with self.assertRaises(ValueError):
                request(edit,{'import':invalid},None)

    def test_import_preserves_surface_references_without_repair(self):
        area = {'id':'saved-zone','w':50}
        touch = {'touchInput':[dict(area=area,op={'type':'contact'})]}
        doc = workspace(('tap','触摸板',touch,'键盘 / E',{}))
        for copies in [0,1,2]:
            doc['profiles'][0]['touchBoard'] = dict(version=6,zones=[area]*copies)
            loaded = request(edit,{'import':dict(schema=1,revision=0,document=doc)},None)
            self.assertEqual(loaded['editor'],doc)
            missing = loaded['migration']['unresolved']
            self.assertEqual(len(missing), int(copies != 1))
            if missing:
                self.assertEqual(missing[0]['matches'],copies)
                self.assertEqual(missing[0]['region'],area['id'])

    def test_cli_and_editor(self):
        doc = profile(aim, left, right)
        doc['history']['0'] = dict(**{'in':['陀螺仪']}, out=['鼠标 / 移动'])
        initial = dict(id='seed', expected=0, view='editor', document=doc)
        base = request(edit, initial, None)
        self.assertEqual(base, replay('--edit', initial))
        def params(result):
            return result['editor']['profiles'][0]['params']
        def path(i, *tail):
            return ['profiles','0','params',str(i)+'|in|陀螺仪','motion',*tail]
        def value(result, i):
            return params(result)[str(i)+'|in|陀螺仪']['motion']['stages']['flat']['dead']
        changes = [dict(path=path(1,'stages','flat','dead'), value=13),
                   dict(path=path(2,'gestures','5','threshold'), value=36)]
        command = dict(id='two', view='editor', expected=1, edits=changes, state=base['state'])
        result = request(edit, command, None)
        self.assertEqual(result, replay('--edit',command))
        self.assertEqual([value(result,i) for i in range(3)], [5,13,13])
        self.assertEqual(len(result['inspection']['processors']),2)
        self.assertEqual(result['inspection']['issues'],[])
        self.assertEqual(params(result)['2|in|陀螺仪']['motion']['gestures'],{'5':{'threshold':36}})
        self.assertNotIn('editOperation',json.dumps(result['document']))
        self.assertEqual(request(edit,dict(state=result['state'],view='editor',expected=2,id='idle',edits=[]),None)['revision'],2)
        with self.assertRaises(ValueError):
            request(edit,dict(command,state=result['state'],id='stale'),None)
        changes.append(dict(path=path(2,'stages','flat','dead'), value=99))
        with self.assertRaises(ValueError):
            request(edit,command,None)

    def test_slot_boundaries_survive_editing_other_fields(self):
        doc=workspace(
            ('tap','A',dict(trigger='按下',exclusive=True),'键盘 / A',{}),
            ('hold','A',dict(trigger='长按',hold=610,exclusive=True),'键盘 / B',{}),
            ('move','LS',dict(stickRanges=[dict(kind='whole')]),'Xbox / RS',{}),
            ('run','LS',dict(stickRanges=[dict(kind='outer',lo=80)]),'键盘 / Shift',{}),
            ('light','RT',dict(axisBand=[10,39]),'键盘 / T',{}),
            ('heavy','RT',dict(axisBand=[40,95]),'键盘 / R',{}))
        for i,(kind,port) in enumerate([('gestures','A'),('regions','LS'),('ranges','RT')]):
            for j in (2*i,2*i+1):
                p=doc['profiles'][0]['params'][f'{j}|in|{port}']
                p['editOperation']=dict(kind=kind,id='op-'+kind)
                if kind=='regions':
                    p['stickShape']=dict(dead=[10,0])
        first=request(edit,dict(view='editor',id='a',expected=0,document=doc),None)
        self.assertEqual(first['inspection']['issues'],[])
        self.assertEqual(len(first['inspection']['processors']),3)
        def patch(index,field,value):
            return dict(path=['profiles','0','params',index,field],value=value)
        updates=[patch('0|in|A','exclusive',False),patch('1|in|A','hold',720),
                 patch('2|in|LS','stickShape',dict(dead=[25,0])),patch('5|in|RT','axisBand',[50,90])]
        changed=request(edit,dict(view='editor',id='b',expected=1,state=first['state'],edits=updates),None)
        self.assertEqual(changed['inspection']['issues'],[])
        params=changed['editor']['profiles'][0]['params']
        self.assertFalse(params['1|in|A']['exclusive'])
        self.assertEqual(params['1|in|A']['hold'],720)
        self.assertNotIn('hold',params['0|in|A'])
        self.assertEqual(params['3|in|LS']['stickShape']['dead'],[25,0])
        self.assertEqual(params['3|in|LS']['stickRanges'][0]['lo'],80)
        self.assertEqual(params['4|in|RT']['axisBand'],[10,39])
        self.assertEqual(params['5|in|RT']['axisBand'],[50,90])
        undo=request(edit,dict(view='editor',id='c',expected=2,state=changed['state'],undo='b'),None)
        self.assertEqual(first['document'],undo['document'])

    def test_history_and_pending(self):
        doc = workspace(('heal','A',{},'键盘 / Q',{}), ('use','B',{},'键盘 / E',{}))
        p = doc['profiles'][0]
        for i in ['0','1']:
            doc['history'][i] = {'in':[], 'out':['键盘 / E','键盘 / Q']}
            p['bindings'][i]['out'] = []
        with tempfile.TemporaryDirectory() as tmp:
            folder = tmp.encode()
            self.assertIsNone(request(edit,dict(load=True,optional=True),folder)['document'])
            seed = dict(document=doc,expected=0,id='a',view='editor')
            started = request(edit,seed,folder)
            cli = replay('--edit',seed)
            self.assertEqual(started['pending'],cli['pending'])
            self.assertEqual(len(started['pending']),2)
            change = dict(id='b',expected=1,view='editor',edits=[
                dict(path=['profiles','0','bindings','0','out'],value=['键盘 / Q'])])
            result = request(edit,change,folder)
            self.assertEqual(result['pending'],[])
            self.assertEqual(result['document']['profiles'][0]['bindings']['1']['auto']['out'],'键盘 / E')
            self.assertEqual(result['document'],replay('--edit',dict(change,state=cli['state']))['document'])
            self.assertTrue(request(edit,change,folder)['repeated'])
            with self.assertRaises(ValueError):
                request(edit,dict(change,id='another'),folder)
            with self.assertRaises(ValueError):
                request(edit,dict(change,id='bad',expected=2,edits=[dict(path=['profiles','99','name'],value='x')]),folder)
            self.assertEqual(request(edit,dict(load=True),folder)['document'],result['document'])

    def test_persisted_cli_and_export(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp) / '独立 workspace'
            folder.mkdir()
            f = Path(tmp) / 'seed.json'
            doc = profile(aim,left,right)
            f.write_text(json.dumps(dict(document=doc,expected=0,id='seed')),encoding='utf8')
            start = json.loads(subprocess.check_output([exe,'--edit',str(f),str(folder)]))
            native = request(edit,dict(load=True),str(folder).encode())
            exported = json.loads(subprocess.check_output([exe,'--export',str(folder)]))
            self.assertEqual(exported,native)
            self.assertEqual(exported['document'],start['document'])
            self.assertNotIn('state',exported)
            self.assertEqual(exported['revision'],1)

    def test_recorder_matches_cli_and_timing(self):
        doc = workspace(('jump','A',dict(trigger='松开',releaseMs=350),'键盘 / Space',{}))
        doc['profiles'][0]['controller']['ports']=['A']
        h = request(open_preview,dict(document=doc,catalog=['Xbox / 主页','DSE / 主页']))
        try:
            view=json.loads(describe(h))
            self.assertEqual(view['unsupported'],['Xbox / 主页'])
            self.assertEqual(view['channels'],[dict(id='A',type=0)])
            frames=[dict(atNs=0,keys=[1]),dict(atNs=1,keys=[0]),dict(atNs=350000001,timer=True)]
            expected=replay('--trace',dict(document=doc,frames=frames,preview=True))
            self.assertEqual(expected['inspection'],view['inspection'])
            frames[0]=dict(atNs=0,manual=[1])
            result=[request(step,dict(f,preview=True),h) for f in frames]
            self.assertEqual(expected['frames'],result)
            self.assertEqual(result[1]['nextNs'],350000001)
            self.assertFalse(result[2]['events'][0]['down'])
            with self.assertRaises(ValueError):
                request(step,dict(atNs=1,manual=[0]),h)
        finally:
            close(h)

    def test_controller_order_and_capability(self):
        doc = workspace(('back','BackL',{},'DSE / ×',{}))
        physical=dict(key='pad',driver='ps5-wired-dualsense-edge',buttons=17,axes=6,hats=1,contacts=2,gyro=1)
        h=request(open_preview,dict(document=doc,physical=physical))
        try:
            self.assertEqual(json.loads(describe(h))['inspection']['targets'],['pad/dse/a'])
            keys=[0]*17
            keys[15]=1
            self.assertTrue(request(step,dict(atNs=1,keys=keys),h)['events'][0]['down'])
            self.assertFalse(request(step,dict(atNs=2,stop=True),h)['events'][0]['down'])
            self.assertEqual(request(step,dict(atNs=3,stop=True),h)['events'],[])
        finally:
            close(h)
        doc['profiles'][0]['controller']['key']='other'
        with self.assertRaises(ValueError):
            request(open_preview,dict(document=doc,physical=physical))

if __name__=='__main__':
    unittest.main()
