"""Build an isolated Windows OCR worker from a CPython installation and a wheel cache."""
from importlib.metadata import distributions
from pathlib import Path
from shutil import copyfile
from zipfile import ZipFile
import sys


def copy_runtime(dest):
    root = Path(sys.base_prefix)
    version = f'python{sys.version_info.major}{sys.version_info.minor}'
    if sys.platform != 'win32' or sys.maxsize <= 2**32 or not (root / (version + '.dll')).is_file():
        raise SystemExit('OCR requires standard Windows x64 CPython')
    for name in ('python.exe', 'python3.dll', version + '.dll', 'LICENSE.txt'):
        copyfile(root / name, dest / name)
    # Do not ship site-packages, global startup hooks, developer caches or tools.
    lib = root / 'Lib'
    with ZipFile(dest / (version + '.zip'), 'w') as bundle:
        for member in sorted(sys.stdlib_module_names):
            path = lib / member
            if path.is_dir():
                for py in path.rglob('*.py'):
                    if 'test' not in py.relative_to(lib).parts:
                        bundle.write(py, py.relative_to(lib))
            elif path.with_suffix('.py').is_file():
                bundle.write(path.with_suffix('.py'), member + '.py')
    for binary in (root / 'DLLs').iterdir():
        if binary.suffix.lower() == '.pyd' and binary.stem in sys.stdlib_module_names and binary.stem != '_tkinter':
            copyfile(binary, dest / binary.name)
        elif binary.name.lower().startswith(('libcrypto-', 'libssl-', 'libffi-', 'zlib1.', 'sqlite3.')) and binary.suffix.lower()=='.dll':
            copyfile(binary, dest / binary.name)
    # Relative to pythonXY.dll. No registry, current directory, PYTHONPATH or site hooks.
    (dest / (version + '._pth')).write_text(version + '.zip\n.\npackages\n', encoding='ascii')


def copy_wheels(cache, dest):
    def key(name):
        return name.lower().replace('_', '-')
    installed = {key(d.name): d for d in distributions(path=[str(cache)])}
    for line in Path(__file__).with_name('requirements.txt').read_text().splitlines():
        if not line or line.startswith('#'):
            continue
        name, version = line.split('==')
        dist = installed.get(key(name))
        if dist is None or dist.version != version or not dist.files:
            raise SystemExit(f'Missing {line}. Prepare a fresh OCR wheel cache.')
        # Only include files owned by the locked wheels, including models and notices.
        for item in dist.files:
            if '..' in item.parts or item.is_absolute() or item.suffix in ('.pyc', '.exe') or item.name == 'direct_url.json':
                continue
            source = (cache / item).resolve(strict=True)
            if not source.is_relative_to(cache):
                raise SystemExit(f'Invalid wheel entry: {item}')
            target = dest / item
            target.parent.mkdir(parents=True, exist_ok=True)
            copyfile(source, target)


if __name__ == '__main__':
    cache, dest = map(Path, sys.argv[1:])
    dest.mkdir(parents=True)
    copy_runtime(dest)
    copy_wheels(cache.resolve(strict=True), dest / 'packages')
