"""Enforce real include edges and cycles, including transitive contract imports.

Namespaces remain source compatible; filesystem ownership is the boundary.
Windows composition roots are explicit, never portable App sources.
"""
from pathlib import Path
import re, sys

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / 'src'
errors = []
edges = {}
allowed = {
    'timing': {'timing', 'contracts'}, 'contracts': {'contracts'}, 'input': {'input', 'contracts', 'timing'},
    'core': {'core', 'contracts', 'timing'}, 'output': {'output', 'contracts', 'timing'},
    'config': {'config', 'core', 'contracts'},
    'app': {'app', 'config', 'input', 'core', 'output', 'contracts', 'timing'},
}
windows_roots = {'app/windows_main.cpp', 'app/windows_sources.cpp',
                 'app/windows_sources.h', 'app/windows_control_pipe.h'}
for p in SRC.rglob('*'):
    if p.suffix not in {'.cpp', '.h'} or {'obj', 'bin'} & set(p.parts):
        continue
    name = p.relative_to(SRC).as_posix()
    layer = name.split('/')[0]
    imports = re.findall(r'^\s*#\s*include\s*[<"]([^>"\n]+)[>"]', p.read_text(encoding='utf-8-sig'), re.M)
    edges[name] = []
    for include in imports:
        target = SRC / include
        if not target.is_file():
            target = p.parent / include
        if target.is_file() and target.is_relative_to(SRC):
            imported = target.relative_to(SRC).as_posix()
            edges[name].append(imported)
            if layer in allowed and name not in windows_roots and imported.split('/')[0] not in allowed[layer]:
                errors.append(f'{name} imports {imported}')
        elif layer in allowed and name not in windows_roots and re.search(r'windows|hidhide|hidmaestro|sdl|setupapi|winusb', include, re.I):
            errors.append(f'{name} imports platform dependency {include}')

# Include cycles cannot be hidden behind a wrapper or a transitive contract.
visited, stack = set(), []
def visit(name):
    if name in stack:
        errors.append('include cycle: '+' -> '.join(stack[stack.index(name):]+[name]));return
    if name in visited:return
    visited.add(name);stack.append(name)
    for target in edges.get(name, []):visit(target)
    stack.pop()
for name in edges:visit(name)

# Narrow libraries must not regain the orchestration umbrella.
for name in edges:
    if name.startswith(('core/state/', 'core/mapping/', 'core/touch/', 'core/gyro/')) and 'core/core.h' in edges[name]:
        errors.append(f'{name} imports Core orchestration facade')
# Keep the standalone translator closure independent from its consumer, even
# when both implementations happen to live under src/input.
manifest=(SRC/'input/freehid.cmake').read_text(encoding='utf-8')
seeds=['input/'+p for p in re.findall(r'\$\{CMAKE_CURRENT_LIST_DIR\}/([\w/]+\.cpp)',manifest)]
seeds+=['input/translator.h']
translator_files=set()
def translator_visit(name):
    if name in translator_files:return
    translator_files.add(name)
    if not name.startswith(('input/','contracts/')) or name.startswith((
        'input/generic_hid','input/hid_report_decoder','input/standard_input_session',
        'input/input_description','input/sample_timeline','input/native_state','input/logical_devices','input/joycon_pair')):
        errors.append(f'FreeHid exports consumer dependency: {name}')
    for dependency in edges.get(name,[]):translator_visit(dependency)
for name in seeds:translator_visit(name)
# Production orchestration must use the HID ingress, never the implementation
# protocol-frame callback or an optional legacy-frame fallback.
for name in ('app/orchestrator.h','app/orchestrator.cpp'):
    contents=(SRC/name).read_text(encoding='utf-8')
    for forbidden in ('input::DeviceRuntime','StandardHidInput','legacy_input_fallback','require_standard_hid'):
        if forbidden in contents:errors.append(f'{name} reintroduces {forbidden}')
for path in (SRC/'app').glob('*.cpp'):
    contents=path.read_text(encoding='utf-8')
    if 'declared_hid_description' in contents or re.search(r'\b(?:probe|protocol)->capabilities\(',contents):
        errors.append(f'{path.name} consumes private input declarations outside standard HID ingress')
print(f'FreeHid: {len(translator_files)} translator/contract files; App uses standard ingress')
if errors:
    print('\n'.join(errors), file=sys.stderr);sys.exit(1)
print(f'Architecture: {len(edges)} native files; {sum(map(len,edges.values()))} include edges; no cycles or prohibited layer imports')
