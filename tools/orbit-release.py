"""Seal one tested Orbit build and verify it without loading its binaries."""
from hashlib import sha256
from pathlib import Path
import json
import re
import stat
import sys

REQUIRED = {
    'FreeInput.exe', 'FreeInput.Orbit.exe', 'FreeInput.Orbit.dll',
    'FreeInput.Orbit.runtimeconfig.json', 'freeinput_runtime.dll', 'freeinput_mapping.dll',
    'OfficialBridge.dll', 'Web/index.html', 'Web/orbit.js', 'Capture/recognize.py',
    'Capture/Runtime/python.exe', 'Capture/Runtime/LICENSE.txt',
    'output-setup/FreeInput.OutputSetup.exe', 'output-setup/HIDMaestro.Core.dll',
    'licenses/FreeInput-MIT.txt', 'licenses/managed/inventory.json',
}
BLOCKED = {'mapper.frontend.exe', 'freeinput_behavior.dll', 'behaviormapping.dll',
           'freeinput.windows.behavior.dll', 'ocr-runtime.json', 'editor-p3.json',
           'editor-p3.bak','workspace-preferences.json', 'freeinput_sources.dll'}
EXCLUDED = {'.git','node_modules','personal','evidence','local-archive','prototypes','__pycache__'}

# New builds ship offline guides. Previously sealed builds retain their own inventory.
PUBLICATION = {
    'docs/START-HERE.md', 'docs/START-HERE.zh-CN.md', 'docs/DATA-AND-PRIVACY.md',
    'docs/RELEASE_02.md', 'docs/THIRD_PARTY.md', 'licenses/ocr.json',
    'licenses/rapidocr/LICENSE.txt', 'licenses/rapidocr/README.md', 'licenses/rapidocr/models.sha256',
    'licenses/LICENSE', 'licenses/THIRD-PARTY-NOTICES.txt', 'licenses/hidhide/README.md',
    'licenses/controller-protocols/README.md',
    'licenses/lua/LICENSE.txt', 'docs/CUSTOM_FILTERS.zh-CN.md',
    'Web/filters/low-speed.fifilter', 'Web/filters/steady-y.fifilter',
    'Web/filters/library.js', 'Web/filters/library.css',
    'Web/filters/rack.js', 'Web/filters/rack.css', 'Web/filters/preview.js',
    'Web/filters/visual.js', 'Web/filters/visual.css',
    'Web/filters/opposite-aim.fifilter', 'Web/filters/stick-precision.fifilter',
    'Web/updates.js', 'Web/updates.css',
    'Web/gyro/custom-filters.js', 'Web/gyro/custom-filters.css',
}

def require(ok, message):
    if not ok:
        raise ValueError(message)

def digest(path):
    with path.open('rb') as f:
        h = sha256()
        for part in iter(lambda:f.read(1024*1024), b''):
            h.update(part)
        return h.hexdigest()

def inventory(root, skip):
    found = {}
    for f in root.rglob('*'):
        attrs = f.lstat()
        require(not (f.is_symlink() or getattr(attrs, 'st_file_attributes', 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT),
                f'Filesystem link in payload: {f}')
        rel = f.relative_to(root).as_posix()
        require(f.name.lower() not in EXCLUDED and not any(c in rel for c in '{}:"\r\n'), rel)
        if f.is_dir() or rel == skip:
            continue
        require(f.is_file() and f.name.lower() not in BLOCKED and
                not re.search(r'(?:session-.*\.log|frames-.*\.jsonl|(?:compiled|plan)-.*\.profile\.json)$',rel,re.I),rel)
        found[rel] = digest(f)
    return found

def compare(files, entries):
    expected = {}
    names = set()
    for item in entries:
        key = item['path']
        require(key.casefold() not in names, 'Duplicate file: '+key)
        names.add(key.casefold())
        expected[key] = item['sha256'].lower()
    diff = sorted(k for k in files.keys()|expected.keys() if files.get(k)!=expected.get(k))
    require(not diff, 'Missing, changed or unregistered: '+str(diff[:5]))

def verify_source(root):
    manifest = root/'SOURCE-MANIFEST.json'
    source = json.loads(manifest.read_bytes())
    compare(inventory(root, manifest.name),source['files'])
    return digest(manifest)

def package_files(root):
    files = inventory(root,'RELEASE.json')
    missing = REQUIRED-files.keys()
    require(not missing, f'Missing Orbit components: {sorted(missing)}')
    require(any(k.startswith('profiles/') for k in files),'Missing virtual profiles')
    return files

def seal(root, version, source, preview='0'):
    require(re.fullmatch(r'0|[1-9][0-9]{0,8}',preview),'Invalid preview number')
    require(re.fullmatch(r'\d+\.\d+(?:\.\d+)?',version),'Invalid release version')
    require(re.fullmatch('[0-9a-f]{64}',source),'Missing source identity')
    files = package_files(root)
    missing = PUBLICATION-files.keys()
    require(not missing, f'Missing publication files: {sorted(missing)}')
    manifest = dict(product='FreeInput.Orbit',schema=1,version=version,preview=int(preview),
                    source_manifest_sha256=source,entry='FreeInput.Orbit.exe',
                    files=[dict(path=k,sha256=v) for k,v in sorted(files.items())])
    with (root/'RELEASE.json').open('x',encoding='utf8',newline='\n') as f:
        json.dump(manifest,f,indent=2,ensure_ascii=False)

def verify(root):
    files = package_files(root)
    data = json.loads((root/'RELEASE.json').read_bytes())
    require(data['product']=='FreeInput.Orbit' and data['schema']==1 and
            data['entry']=='FreeInput.Orbit.exe' and re.fullmatch(r'\d+\.\d+(?:\.\d+)?',data['version']) and
            re.fullmatch('[0-9a-f]{64}',data['source_manifest_sha256']), 'Invalid Orbit manifest')
    require(type(data.get('preview',0)) is int and 0 <= data.get('preview',0) < 10**9,'Invalid preview number')
    compare(files,data['files'])
    print('ORBIT_RELEASE_PASS',data['version'],len(files),data['source_manifest_sha256'])

if __name__=='__main__':
    action, folder, *args = sys.argv[1:]
    root = Path(folder).absolute()
    if action=='source':
        print(verify_source(root))
    elif action=='seal':
        seal(root,*args)
        verify(root)
    elif action=='verify':
        verify(root)
    else:
        raise SystemExit('Expected source, seal or verify')
