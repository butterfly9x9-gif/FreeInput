"""Release manifest failures are tested with synthetic files, never installed."""
from pathlib import Path
import tempfile
import unittest
import runpy
import json
import re

tool=runpy.run_path(str(Path(__file__).parents[1]/'tools/orbit-release.py'))
docs=runpy.run_path(str(Path(__file__).parents[1]/'tools/stage-orbit-docs.py'))

class Documentation(unittest.TestCase):
    def test_links_in_export_and_offline_guides(self):
        root=Path(__file__).resolve().parents[1]
        manifest=root/'SOURCE-MANIFEST.json'
        paths={root/'docs'/name for name in docs['GUIDES']}
        guides=paths.copy()
        if manifest.exists():
            paths.update(root/item['path'] for item in json.loads(manifest.read_bytes())['files']
                         if item['path'].lower().endswith('.md'))
        for path in paths:
            for link in re.findall(r'\]\((?!https?://|#)([^)#]+)',path.read_text(encoding='utf-8-sig',errors='replace')):
                target=(path.parent/link).resolve()
                self.assertTrue(target.is_relative_to(root) and target.exists(),f'{path}: {link}')
                if path in guides:
                    self.assertIn(target,guides,f'Guide target missing from runtime: {link}')

class Distribution(unittest.TestCase):
    def setUp(self):
        sandbox=tempfile.TemporaryDirectory()
        self.addCleanup(sandbox.cleanup)
        self.root=Path(sandbox.name)
        for name in tool['REQUIRED']|tool['PUBLICATION']|{'profiles/test.json'}:
            target=self.root/name
            target.parent.mkdir(exist_ok=True,parents=True)
            target.write_bytes(b'synthetic')
        tool['seal'](self.root,'0.2.0','a'*64)
        tool['verify'](self.root)

    def test_preview_sequence(self):
        manifest=self.root/'RELEASE.json'
        self.assertEqual(json.loads(manifest.read_bytes())['preview'],0)
        manifest.unlink()
        for invalid in ('-1','01','1000000000'):
            with self.assertRaisesRegex(ValueError,'preview'):
                tool['seal'](self.root,'0.3.0','a'*64,invalid)
        tool['seal'](self.root,'0.3.0','a'*64,'12')
        self.assertEqual(json.loads(manifest.read_bytes())['preview'],12)
        tool['verify'](self.root)

    def test_cannot_publish_without_notices_or_player_guides(self):
        (self.root/'RELEASE.json').unlink()
        for name in ('licenses/rapidocr/LICENSE.txt','docs/START-HERE.zh-CN.md'):
            path=self.root/name
            path.unlink()
            with self.assertRaisesRegex(ValueError,'Missing publication'):
                tool['seal'](self.root,'0.2.0','a'*64)
            path.write_bytes(b'synthetic')

    def test_model_inventory(self):
        from hashlib import sha256
        manifest=self.root/'models.sha256'
        manifest.write_text(sha256(b'original').hexdigest()+'  text.onnx\n')
        def check():
            return docs['model_inventory'](self.root,manifest)
        with self.assertRaisesRegex(ValueError,'OCR model'):
            check()
        model=self.root/'text.onnx'
        model.write_bytes(b'original')
        self.assertEqual(len(check()),1)
        model.write_bytes(b'changed')
        with self.assertRaisesRegex(ValueError,'OCR model'):
            check()
        model.write_bytes(b'original')
        (self.root/'new.onnx').touch()
        with self.assertRaisesRegex(ValueError,'OCR model'):
            check()

    def test_modified_and_missing(self):
        path=self.root/'freeinput_mapping.dll'
        path.write_bytes(b'changed')
        with self.assertRaisesRegex(ValueError,'changed'):
            tool['verify'](self.root)
        path.unlink()
        with self.assertRaisesRegex(ValueError,'Missing Orbit'):
            tool['verify'](self.root)

    def test_registration(self):
        extra=self.root/'unknown.dll'
        extra.touch()
        with self.assertRaisesRegex(ValueError,'unregistered'):
            tool['verify'](self.root)
        extra.unlink()
        manifest=self.root/'RELEASE.json'
        data=json.loads(manifest.read_bytes())
        data['files'].append(data['files'][0])
        manifest.write_text(json.dumps(data))
        with self.assertRaisesRegex(ValueError,'Duplicate'):
            tool['verify'](self.root)

    def test_old_host_cannot_be_shipped(self):
        (self.root/'Mapper.Frontend.exe').touch()
        with self.assertRaises(ValueError):
            tool['verify'](self.root)

if __name__=='__main__':
    unittest.main()
