#!/usr/bin/env python3
"""Exercise installation exclusively in disposable home directories."""
import json
import importlib.util
import os
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import patch
from argparse import Namespace

ROOT = Path(__file__).resolve().parents[1]
UUID = 'ubuntrafine@hanvv3.github.com'


class InstallTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.home = Path(self.temp.name)
        self.env = dict(os.environ, HOME=str(self.home),
                        XDG_DATA_HOME=str(self.home / 'data'),
                        XDG_STATE_HOME=str(self.home / 'state'))
        self.helper = self.home / 'source-helper'
        self.helper.write_text('#!/bin/sh\nexit 0\n')
        self.helper.chmod(0o755)
        self.bin = self.home / '.local/bin/ufctl'
        self.extension = self.home / 'data/gnome-shell/extensions' / UUID
        self.manifest = self.home / 'state/ubuntrafine/install-manifest.json'

    def run_script(self, name, *args, success=True):
        result = subprocess.run([str(ROOT / 'scripts' / name), *args],
                                env=self.env, text=True, capture_output=True)
        self.assertEqual(result.returncode == 0, success, result.stdout + result.stderr)
        return result

    def install(self, *args, **kwargs):
        return self.run_script('install.sh', '--helper', str(self.helper), *args, **kwargs)

    def test_dry_run_does_not_create_destinations(self):
        self.install()
        self.assertFalse(self.bin.exists())
        self.assertFalse(self.manifest.exists())
        self.assertFalse(self.extension.exists())

    def test_roundtrip_restores_previous_files_and_preserves_unmanaged_files(self):
        self.bin.parent.mkdir(parents=True)
        self.bin.write_text('old helper')
        self.bin.chmod(0o700)
        self.extension.mkdir(parents=True)
        original = self.extension / 'extension.js'
        original.write_text('old extension')
        unmanaged = self.extension / 'personal-note.txt'
        unmanaged.write_text('keep me')
        self.install('--apply')
        data = json.loads((self.extension / 'install.json').read_text())
        self.assertEqual(data['helperPath'], str(self.bin))
        self.assertFalse((self.extension / 'tests').exists())
        before = self.manifest.read_bytes()
        self.install('--apply')
        self.assertEqual(before, self.manifest.read_bytes())
        self.run_script('uninstall.sh')
        self.assertTrue(self.bin.exists())
        self.run_script('uninstall.sh', '--apply')
        self.assertEqual(self.bin.read_text(), 'old helper')
        self.assertEqual(self.bin.stat().st_mode & 0o777, 0o700)
        self.assertEqual(original.read_text(), 'old extension')
        self.assertEqual(unmanaged.read_text(), 'keep me')
        self.assertFalse((self.extension / 'install.json').exists())
        self.assertFalse(self.manifest.exists())
        self.run_script('uninstall.sh', '--apply')

    def test_changed_managed_file_blocks_all_removal(self):
        self.install('--apply')
        self.bin.write_text('local edit')
        self.run_script('uninstall.sh', '--apply', success=False)
        self.assertTrue((self.extension / 'install.json').exists())
        self.assertTrue(self.manifest.exists())
        self.install('--apply', success=False)

    def test_symlink_original_is_restored_without_changing_its_target(self):
        self.bin.parent.mkdir(parents=True)
        target = self.home / 'legacy'
        target.write_text('legacy target')
        self.bin.symlink_to(target)
        self.install('--apply')
        self.assertFalse(self.bin.is_symlink())
        self.run_script('uninstall.sh', '--apply')
        self.assertTrue(self.bin.is_symlink())
        self.assertEqual(target.read_text(), 'legacy target')

    def test_missing_helper_apply_has_no_side_effects(self):
        self.helper.unlink()
        self.install('--apply', success=False)
        self.assertFalse(self.manifest.parent.exists())
        self.assertFalse(self.bin.parent.exists())

    def test_udev_staging_roundtrip(self):
        system = self.home / 'system'
        rule = system / 'etc/udev/rules.d/70-ubuntrafine.rules'
        rule.parent.mkdir(parents=True)
        rule.write_text('# previous local rule\n')
        options = ('--system-root', str(system))
        self.run_script('install-udev.sh', *options)
        self.assertEqual(rule.read_text(), '# previous local rule\n')
        self.run_script('install-udev.sh', *options, '--apply')
        self.run_script('install-udev.sh', *options, '--apply')
        self.assertEqual(rule.read_text(), (ROOT / 'packaging/70-ubuntrafine.rules').read_text())
        self.run_script('uninstall-udev.sh', *options, '--apply')
        self.assertEqual(rule.read_text(), '# previous local rule\n')

    def test_symlink_parent_is_rejected(self):
        other = self.home / 'elsewhere'
        other.mkdir()
        (self.home / '.local').symlink_to(other, target_is_directory=True)
        self.install('--apply', success=False)
        self.assertFalse((other / 'bin').exists())

    def test_missing_or_incomplete_extension_fails_before_state_creation(self):
        spec = importlib.util.spec_from_file_location('installer', ROOT / 'scripts/install_manager.py')
        installer = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(installer)
        repository = self.home / 'incomplete-source'
        repository.mkdir()
        options = Namespace(action='install', apply=True, helper=str(self.helper), system_root=Path('/'))
        with patch.object(installer, 'ROOT', repository), patch.dict(os.environ, self.env):
            with self.assertRaises(ValueError):
                installer.run(options)
            extension = repository / UUID
            extension.mkdir()
            (extension / 'extension.js').write_text('// partial checkout\n')
            with self.assertRaises(ValueError):
                installer.run(options)
        self.assertFalse(self.manifest.parent.exists())
        self.assertFalse(self.bin.exists())
        self.assertFalse(self.extension.exists())

    def test_invalid_extension_metadata_fails_before_state_creation(self):
        spec = importlib.util.spec_from_file_location('installer', ROOT / 'scripts/install_manager.py')
        installer = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(installer)
        repository = self.home / 'invalid-source'
        extension = repository / UUID
        extension.mkdir(parents=True)
        for name in installer.EXTENSION_FILES:
            (extension / name).write_bytes((ROOT / UUID / name).read_bytes())
        options = Namespace(action='install', apply=True, helper=str(self.helper), system_root=Path('/'))
        invalid = ('{broken json', json.dumps({'uuid': 'wrong-uuid'}),
                   json.dumps({'uuid': UUID, 'name': 'test', 'description': 'test', 'shell-version': ['42.9']}))
        with patch.object(installer, 'ROOT', repository), patch.dict(os.environ, self.env):
            for metadata in invalid:
                (extension / 'metadata.json').write_text(metadata)
                with self.assertRaises(ValueError):
                    installer.run(options)
                self.assertFalse(self.manifest.parent.exists())
                self.assertFalse(self.bin.exists())
                self.assertFalse(self.extension.exists())


if __name__ == '__main__':
    unittest.main()
