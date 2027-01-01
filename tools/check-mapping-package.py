"""Verify the installed runtime using the same search path as an external client."""
from pathlib import Path
import ctypes
import json
import sys
import os
import subprocess

folder = Path(sys.argv[1]).resolve(strict=True)
if sys.argv[2:] not in ([], ['OFF'], ['--without-ocr']):
    sys.exit('Only the unified native package is supported')
files = {f.name.lower() for f in folder.iterdir()}
required = {'freeinput.orbit.exe', 'freeinput_mapping.dll', 'freeinput_runtime.dll',
            'officialbridge.dll', 'web', 'profiles'}
forbidden = {'freeinput_sources.dll', 'behaviormapping.dll', 'freeinput.windows.behavior.dll',
             'outputdescriptors.json', 'mapper.frontend.exe'}
surface = {'freeinput.surfacecompatibility.dll', 'freeinput_behavior.dll'}
forbidden.update(surface)
missing, unexpected = required - files, forbidden & files
if missing or unexpected:
    sys.exit(f'Missing {sorted(missing)}, unexpected {sorted(unexpected)}')
for relative in ('licenses/lua/LICENSE.txt', 'Web/filters/library.js', 'Web/gyro/custom-filters.js',
                 'Web/filters/rack.js', 'Web/filters/rack.css', 'Web/filters/preview.js',
                 'Web/filters/visual.js', 'Web/filters/visual.css',
                 'Web/filters/opposite-aim.fifilter', 'Web/filters/stick-precision.fifilter',
                 'Web/filters/low-speed.fifilter', 'Web/filters/steady-y.fifilter'):
    if not (folder / relative).is_file():
        sys.exit('Missing filter component: ' + relative)
if 'ocr-runtime.json' in files:
    sys.exit('Do not distribute the build machine OCR configuration')
runtime = folder / 'Capture' / 'Runtime'
crt = ['msvcp140.dll', 'msvcp140_2.dll', 'msvcp140_atomic_wait.dll', 'vcruntime140.dll', 'vcruntime140_1.dll']
for name in crt:
    if not (folder / name).is_file():
        sys.exit('Missing desktop runtime: ' + name)
if '--without-ocr' in sys.argv[2:]:
    if runtime.exists():
        sys.exit('Unexpected OCR runtime in a minimal package')
else:
    for name in ['python.exe', *crt]:
        if not (runtime / name).is_file():
            sys.exit('Missing OCR component: ' + name)
    # Do not let an existing developer installation satisfy missing dependencies.
    env = {k: v for k, v in os.environ.items() if not k.upper().startswith('PYTHON')}
    env['PATH'] = str(Path(os.environ['SystemRoot']) / 'System32')
    subprocess.run([runtime/'python.exe', '-I', '-B', '-S', folder/'Capture'/'recognize.py', '--check'],
                   check=True, cwd=runtime, env=env, timeout=60)
for component in ('FreeInput.OutputSetup.exe','FreeInput.OutputSetup.dll','HIDMaestro.Core.dll'):
    if not (folder/'output-setup'/component).is_file():
        sys.exit('Missing output maintenance component: '+component)
deps = json.loads((folder/'FreeInput.Orbit.deps.json').read_text(encoding='utf8'))
names = {k.split('/')[0] for k in deps['libraries']}
if names & {'BehaviorMapping', 'FreeInput.Windows.Behavior'} or 'FreeInput.SurfaceCompatibility' in names:
    sys.exit('Desktop project graph does not match the selected flavor')
for name, symbols in {
    'mapping': ['fi_filters_v1','fi_workspace_edit_v1','fi_preview_open_v1','fi_preview_step_v1'],
    'runtime': ['fi_runtime_filters_v1','fi_runtime_prepare_v1','fi_runtime_recalibrate_v1','fi_runtime_visibility_v1','fi_sources_scan_v1','fi_sources_open_v1','fi_sources_poll_v1']
}.items():
    dll = ctypes.CDLL(str(folder / f'freeinput_{name}.dll'))
    for sym in symbols:
        getattr(dll, sym)
    for retired in ('fi_pad_open','fi_sources_open','fi_session_open'):
        if hasattr(dll, retired):
            sys.exit(f'Private entry point leaked from {name}: {retired}')
print('Orbit package OK, unified native execution')
