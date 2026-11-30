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
    'contracts': {'contracts'}, 'input': {'input', 'contracts'},
    'core': {'core', 'contracts'}, 'output': {'output', 'contracts'},
    'config': {'config', 'core', 'contracts'},
    'app': {'app', 'config', 'input', 'core', 'output', 'contracts'},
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
if errors:
    print('\n'.join(errors), file=sys.stderr);sys.exit(1)
print(f'Architecture: {len(edges)} native files; {sum(map(len,edges.values()))} include edges; no cycles or prohibited layer imports')
