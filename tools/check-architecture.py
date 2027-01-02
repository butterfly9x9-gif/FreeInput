"""Enforce real include edges and cycles, including transitive contract imports.

Namespaces remain source compatible; filesystem ownership is the boundary.
Windows composition roots are explicit, never portable App sources.
"""
from pathlib import Path
import re, sys
import xml.etree.ElementTree as ET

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

# Offline planning knows numeric contract types, never the editor, runtime
# session, compiled document format or output injection.
for name, imports in edges.items():
    if name.startswith('core/workspace/'):
        for target in imports:
            if not target.startswith('core/workspace/'):
                errors.append(f'{name} imports outside the portable editing policies: {target}')
    if name.startswith('config/workspace/') and any(
            target.startswith(('core/behavior/', 'input/', 'output/', 'platform/', 'app/')) for target in imports):
        errors.append(f'{name} imports live session or device dependencies')
    if name.startswith('core/execution/'):
        for target in imports:
            if not target.startswith(('core/execution/', 'core/planning/', 'core/behavior/')) and (
                    target not in ('core/mapping/relative_counts.h','core/touch/contact.h')):
                errors.append(f'{name} bypasses the compiled execution contract: {target}')
            if target in ('core/behavior/session.h', 'core/behavior/signals.h', 'core/behavior/touch_input.h'):
                errors.append(f'{name} depends on the legacy session: {target}')
    if name.startswith(('core/behavior/', 'core/touch/', 'core/planning/', 'config/orbit/', 'config/workspace/')) and any(
            target.startswith('core/execution/') for target in imports):
        errors.append(f'{name} has a reverse dependency on execution')
    if name.startswith('core/planning/'):
        for target in imports:
            if target != 'core/behavior/plan.h' and not target.startswith('core/planning/'):
                errors.append(f'{name} imports outside the planning contract: {target}')
    if name.startswith('config/orbit/') and 'core/behavior/session.h' in imports:
        errors.append(f'{name} starts a session dependency during inspection')

# Compile-time contracts for modules with standalone link tests.
for module, permitted in {
    'core/behavior/source.h': {'core/behavior/samples.h'},
    'core/behavior/source.cpp': {'core/behavior/source.h'},
    'core/behavior/condition.h': {'core/behavior/clock.h'},
    'core/behavior/condition_state.h': {'core/behavior/condition.h'},
    'core/behavior/condition_source.h': {'core/behavior/source.h', 'core/behavior/condition.h'},
    'core/behavior/target.h': {'core/behavior/samples.h', 'core/behavior/response.h',
                               'core/behavior/turn_timing.h'},
    'core/behavior/turn_timing.h': {'core/behavior/clock.h'},
    'core/behavior/follow_rotation.h': {'core/behavior/clock.h', 'core/geometry/vector.h'},
    'core/behavior/direction_turn.h': {'core/behavior/turn_timing.h', 'core/behavior/follow_rotation.h',
                                       'core/geometry/vector.h'},
    'core/behavior/response.cpp': {'core/behavior/response.h'},
    'core/touch/contact.cpp': {'core/touch/contact.h'},
    'core/touch/contact.h': {'core/behavior/samples.h', 'core/touch/types.h'},
    'core/touch/types.h': set(),
    'core/behavior/samples.h': {'core/behavior/clock.h', 'core/geometry/vector.h', 'core/geometry/contact.h'},
    'core/geometry/contact.h': set(),
    'core/filters/controls.h': {'core/geometry/contact.h'},
    'core/filters/contract.h': {'core/filters/controls.h'},
    'core/behavior/control_context.h': {'core/behavior/source.h', 'core/filters/controls.h'},
    'core/behavior/effects.h': {'core/behavior/clock.h'},
    'core/behavior/effects.cpp': {'core/behavior/effects.h'},
}.items():
    for target in edges[module]:
        if target not in permitted:
            errors.append(f'{module} imports unrelated module {target}')

# Narrow libraries must not regain the orchestration umbrella.
for name in edges:
    if name.startswith('core/geometry/') or name == 'core/mapping/stick_transform.h':
        for target in edges[name]:
            if not target.startswith('core/geometry/') or (
                name == 'core/mapping/stick_transform.h' and target == 'core/geometry/regions.h'
            ):
                errors.append(f'{name} imports unrelated processing module {target}')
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
# The legacy CLI and portable consumers need not ship the desktop projects.
managed = ROOT/'frontend/BehaviorMapping'
platform = SRC/'platform/windows/behavior'
orbit = ROOT/'frontend/Orbit'
surface = ROOT/'frontend/SurfaceCompatibility'
if managed.exists() or orbit.exists():
    for directory, name, dependencies in (
        (managed, 'BehaviorMapping', set()),
        (platform, 'FreeInput.Windows.Behavior', {managed}),
        (surface, 'FreeInput.SurfaceCompatibility', set()),
        (orbit, 'Orbit', set()),
    ):
        project = directory/(name+'.csproj')
        if not project.exists():
            errors.append(f'Missing mapping project {project}')
            continue
        xml = ET.parse(project)
        refs = {(directory/ref.attrib['Include']).resolve().parent
                for ref in xml.findall('.//ProjectReference')}
        if refs != dependencies:
            errors.append(f'{name} has unexpected project references: {refs}')
        if directory == orbit:
            for group in xml.findall('ItemGroup'):
                for element in group:
                    ref = element.get('Include','').replace('\\','/').lower()
                    if any(old in ref for old in ('../host/','../spike/','freeinput_sources','behaviormapping/')):
                        errors.append(f'Orbit leaks an old project dependency: {ref}')
                    if 'surfacecompatibility' in ref or 'freeinput_behavior' in ref:
                        errors.append('Orbit cannot reference the retired surface executor')
        if directory == surface:
            files = {Path(path).name for node in xml.findall('.//Compile')
                     for path in node.get('Include','').split(';')}
            if files & {'Workspace.cs','WorkspaceStore.cs','Resolver.cs','BindingHistory.cs'} or any('*' in f for f in files):
                errors.append('Do not ship the managed editor in surface compatibility')
        if 'prototypes' in project.read_text(encoding='utf-8').lower():
            errors.append(f'{name} depends on local preview files')
        if directory != orbit and xml.findtext('.//UseWPF') == 'true':
            errors.append(f'{name} imports WPF')
        if directory == managed and xml.findtext('.//TargetFramework') != 'net10.0':
            errors.append('BehaviorMapping must target portable .NET')
        for path in directory.rglob('*.cs'):
            if {'obj','bin'} & set(path.parts):continue
            source = path.read_text(encoding='utf-8-sig')
            if directory != orbit and re.search(r'\b(?:System\.Windows|Microsoft\.Web\.WebView2)\b',source):
                errors.append(f'{path.name} imports a UI framework')
            if directory == managed:
                if path.name == 'MappingSession.cs':
                    if 'Json' in source or 'const string Lib="freeinput_behavior"' not in source:
                        errors.append('Keep MappingSession a typed native ABI, with configuration outside the frame path')
                    source = source.replace('[DllImport(Lib,','')
                if re.search(r'\b(?:DllImport|LibraryImport|NativeLibrary)\b',source):
                    errors.append(f'{path.name} adds platform interop to portable planning')
            if directory == orbit and re.search(r'\b(?:fi_session_\w+|fi_sources_poll_v1|mapper_hm203_\w+|SendInput)\s*\(',source):
                errors.append(f'{path.name} bypasses the behavior adapters')
            if directory == orbit:
                rel = path.relative_to(orbit).as_posix()
                if rel != 'Mapping/TouchCompatibility.cs' and re.search(
                        r'\b(?:DigitalCompiler\.Compile|OutputPump\.Run|new\s+MappingSession)\s*\(', source):
                    errors.append(f'{rel} bypasses the native plan outside surface compatibility')
                if re.search(r'\b(?:WorkspaceStore|PadReader|NativeSources)\b', source):
                    errors.append(f'{rel} must use the workspace client')
                if re.search(r'\b(?:Workspace\.Reconcile|fi_sources_\w+|fi_pad_\w+|fi_runtime_\w+|fi_workspace_\w+|fi_preview_\w+)\s*\(', source):
                    errors.append(f'{rel} bypasses the public SDK client')
    for sdk in ('mapping', 'runtime'):
        for path in (ROOT/'sdk'/sdk/'dotnet').glob('*.cs'):
            if re.search(r'\b(?:System\.Windows|Microsoft\.Web\.WebView2|FreeInput\.BehaviorMapping)\b',
                         path.read_text(encoding='utf-8-sig')):
                errors.append(f'{path.name} depends on the desktop client')
    print('Behavior: portable planning, Windows adapters, Orbit host and SDK boundaries checked')
if errors:
    print('\n'.join(errors), file=sys.stderr);sys.exit(1)
print(f'Architecture: {len(edges)} native files; {sum(map(len,edges.values()))} include edges; no cycles or prohibited layer imports')
