"""Stage player docs and index notices from the actual offline OCR payload."""
from hashlib import sha256
from importlib.metadata import distributions
from pathlib import Path
from shutil import copyfile, copytree
import json
import sys

ROOT = Path(__file__).resolve().parents[1]
GUIDES = ('START-HERE.md', 'START-HERE.zh-CN.md', 'DATA-AND-PRIVACY.md',
          'RELEASE_02.md', 'THIRD_PARTY.md', 'CUSTOM_FILTERS.zh-CN.md')


def model_inventory(directory, manifest):
    expected = {}
    for line in manifest.read_text(encoding='utf-8').splitlines():
        digest, name = line.split('  ')
        if name in expected:
            raise ValueError(f'Duplicate model: {name}')
        expected[name] = digest
    found = {p.name: sha256(p.read_bytes()).hexdigest() for p in directory.glob('*.onnx')}
    if not expected or found != expected:
        raise ValueError('OCR model set or content changed. Review sources and attribution before release.')
    return expected


def notice_inventory(packages):
    entries = []
    for dist in distributions(path=[str(packages)]):
        notices = []
        for item in dist.files or ():
            if not item.name.lower().startswith(('license', 'thirdpartynotices', 'notice', 'copying')):
                continue
            path = dist.locate_file(item).resolve(strict=True)
            notices.append('Capture/Runtime/packages/' + path.relative_to(packages.resolve()).as_posix())
        if dist.name.lower().replace('_', '-') == 'rapidocr-onnxruntime':
            if dist.version != '1.2.3' or dist.metadata.get('License') != 'Apache-2.0':
                raise ValueError('Review RapidOCR attribution for the new package')
            notices.append('licenses/rapidocr/LICENSE.txt')
        if not notices:
            raise ValueError(f'No notice found for {dist.name}')
        entries.append(dict(name=dist.name, version=dist.version, notices=sorted(notices)))
    return sorted(entries, key=lambda e: e['name'].lower())


def stage(target):
    packages = target/'Capture/Runtime/packages'
    rapid = ROOT/'third_party/rapidocr'
    models = model_inventory(packages/'rapidocr_onnxruntime/models', rapid/'models.sha256')
    wheels = notice_inventory(packages)
    requirements = (ROOT/'frontend/Orbit/Capture/requirements.txt').read_text().splitlines()
    expected = {line.strip() for line in requirements if line.strip() and not line.startswith('#')}
    actual = {e['name'].lower().replace('_', '-') + '==' + e['version'] for e in wheels}
    if len(wheels) != len(expected) or actual != expected:
        raise ValueError('OCR notices do not match the pinned wheels')
    copytree(rapid, target/'licenses/rapidocr')
    (target/'licenses/ocr.json').write_text(
        json.dumps(dict(packages=wheels, models=models), indent=2) + '\n', encoding='utf-8')
    (target/'docs').mkdir(exist_ok=True)
    for name in GUIDES:
        copyfile(ROOT/'docs'/name, target/'docs'/name)
    print(f'ORBIT_DOCS_PASS {len(GUIDES)} guides, {len(wheels)} packages, {len(models)} models')


if __name__ == '__main__':
    stage(Path(sys.argv[1]).resolve(strict=True))
