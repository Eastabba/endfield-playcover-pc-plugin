from contextlib import redirect_stdout
import errno
import hashlib
import io
import json
import os
import plistlib
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import install_dualsense_candidate as installer
from install_plugin_transaction import open_staging_file, stage_plugin


class CandidateInstallTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix='ufr-install-fixture-')
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.app = self.root / 'Endfield.app'
        self.plugin_name = 'libUnityFPSResolutionUnlocker.dylib'
        self.target = self.app / 'Frameworks/UserPlugins' / self.plugin_name
        self.target.parent.mkdir(parents=True)
        self.target.write_bytes(b'installed plugin')
        self.vfs = self.app / 'Data/Raw/VFS/07A1BB91/1ECB8B66C1CFFAFC0592888242CA7564.chk'
        self.vfs.parent.mkdir(parents=True)
        self.vfs.write_bytes(b'x' * 99058)
        self.vfs_backup = self.root / 'vfs-backup.chk'
        self.vfs_backup.write_bytes(self.vfs.read_bytes())
        self.candidate = self.root / self.plugin_name
        self.candidate.write_bytes(b'candidate plugin')
        (self.root / '.ufr-backups').mkdir()
        (self.app / 'Info.plist').write_bytes(plistlib.dumps({
            'CFBundleIdentifier': 'com.gryphline.endfield.ios',
            'CFBundleShortVersionString': '1.6.3',
            'CFBundleExecutable': 'Endfield',
        }))
        (self.app / 'Endfield').touch()
        self.unity = self.app / 'Frameworks/UnityFramework.framework/UnityFramework'
        self.unity.parent.mkdir()
        self.unity.touch()
        self.manifest = self.root / 'build-manifest.json'
        self.manifest.write_text(json.dumps({'dylibSHA256': self.sha(self.candidate)}))
        self.evidence = self.root / 'evidence'

    def sha(self, path):
        return hashlib.sha256(path.read_bytes()).hexdigest()

    @staticmethod
    def fake_run(argv, **kwargs):
        if argv[0] == 'ps':
            return subprocess.CompletedProcess(argv, 0, stdout='')
        if argv[0] == 'codesign':
            return subprocess.CompletedProcess(argv, 0)
        if argv[:3] == ['xcrun', 'dwarfdump', '--uuid']:
            return subprocess.CompletedProcess(argv, 0, stdout=(
                'UUID: 40B9C954-0207-3FD5-9E81-E387D087D480 (arm64) Fixture\n'
            ))
        raise ValueError(argv)

    def install(self, expected, run=None):
        argv = ['install', expected, str(self.candidate), str(self.manifest),
                '--vfs-backup', str(self.vfs_backup), '--evidence-dir', str(self.evidence)]
        with patch.object(installer, 'APP', self.app), patch.object(installer, 'ROOT', self.root), \
             patch.object(installer, 'VFS_SHA256', self.sha(self.vfs)), \
             patch.object(installer.subprocess, 'run', side_effect=run or self.fake_run), \
             patch.object(sys, 'argv', argv), redirect_stdout(io.StringIO()):
            installer.main()

    def test_mismatched_installed_sha_rejected(self):
        with self.assertRaisesRegex(SystemExit, 'Installed plugin changed'):
            self.install('0' * 64)
        self.assertEqual(self.target.read_bytes(), b'installed plugin')
        self.assertFalse(self.evidence.exists())
        self.assertEqual(list((self.root / '.ufr-backups').iterdir()), [])

    def test_policy_denial_identifies_staging_operation(self):
        directory = os.open(self.target.parent, os.O_RDONLY | os.O_DIRECTORY)
        self.addCleanup(os.close, directory)
        with patch('install_plugin_transaction.os.open', side_effect=PermissionError(errno.EPERM, 'Operation not permitted')) as denied:
            with self.assertRaisesRegex(PermissionError, r'create plugin staging file failed \(EPERM 1.*parent mode='):
                open_staging_file(directory, self.target.parent, '.test-stage.dylib')
            denied.assert_called_once()
            self.assertEqual(denied.call_args.kwargs['dir_fd'], directory)
        self.assertEqual(self.target.read_bytes(), b'installed plugin')

    def test_staging_rejects_insufficient_space_before_creating_a_file(self):
        size = self.candidate.stat().st_size
        space = SimpleNamespace(f_bavail=(size // 2) - 1, f_frsize=2)
        available = space.f_bavail * space.f_frsize
        original = self.target.stat()
        with patch('install_plugin_transaction.os.fstatvfs', return_value=space), \
             patch('install_plugin_transaction.open_staging_file', wraps=open_staging_file) as create:
            with self.assertRaisesRegex(OSError, f'needs {size} bytes.*{available} bytes available') as error:
                with stage_plugin(self.app, self.plugin_name, self.candidate):
                    self.fail('Staging proceeded without enough space')
            self.assertEqual(error.exception.errno, errno.ENOSPC)
            self.assertEqual(error.exception.filename, str(self.target.parent.resolve()))
            create.assert_not_called()
        self.assertEqual(self.target.stat(), original)
        self.assertEqual(list(self.target.parent.iterdir()), [self.target])

    def test_staging_allows_reported_space_equal_to_candidate_size(self):
        space = SimpleNamespace(f_bavail=self.candidate.stat().st_size, f_frsize=1)
        with patch('install_plugin_transaction.os.fstatvfs', return_value=space):
            with stage_plugin(self.app, self.plugin_name, self.candidate) as stage:
                staged = self.target.with_name(stage.temporary)
                self.assertEqual(staged.read_bytes(), self.candidate.read_bytes())
        self.assertFalse(staged.exists())

    def test_mismatched_candidate_rejected(self):
        self.candidate.write_bytes(b'candidate changed after build')
        with self.assertRaisesRegex(SystemExit, 'Candidate SHA-256'):
            self.install(self.sha(self.target))
        self.assertEqual(self.target.read_bytes(), b'installed plugin')

    def test_incompatible_version_rejected_before_writes(self):
        info = self.app / 'Info.plist'
        values = plistlib.loads(info.read_bytes())
        values['CFBundleShortVersionString'] = '9.9.9'
        info.write_bytes(plistlib.dumps(values))
        with self.assertRaisesRegex(SystemExit, 'Unsupported Endfield client version'):
            self.install(self.sha(self.target))
        self.assertFalse(self.evidence.exists())

    def test_missing_framework_rejected_before_writes(self):
        self.unity.unlink()
        with self.assertRaisesRegex(SystemExit, 'Missing UnityFramework binary'):
            self.install(self.sha(self.target))
        self.assertFalse(self.evidence.exists())

    def test_symlinked_plugin_directory_rejected(self):
        plugins = self.target.parent
        detached = self.root / 'external-plugins'
        plugins.rename(detached)
        plugins.symlink_to(detached, target_is_directory=True)
        with self.assertRaisesRegex(SystemExit, 'UserPlugins must be a real directory'):
            self.install(self.sha(self.target))
        self.assertEqual((detached / self.plugin_name).read_bytes(), b'installed plugin')
        self.assertFalse(self.evidence.exists())

    def test_symlinked_target_rejected(self):
        detached = self.root / 'external-plugin.dylib'
        self.target.rename(detached)
        self.target.symlink_to(detached)
        with self.assertRaisesRegex(SystemExit, 'Installed plugin must be a regular file'):
            self.install(self.sha(self.target))
        self.assertEqual(detached.read_bytes(), b'installed plugin')

    def test_precommit_rejects_client_updated_during_signing(self):
        def run(argv, **kwargs):
            if argv[0] == 'codesign' and Path(argv[-1]).name.startswith('.ufr-install-'):
                info = self.app / 'Info.plist'
                data = plistlib.loads(info.read_bytes())
                data['CFBundleShortVersionString'] = '9.9.9'
                info.write_bytes(plistlib.dumps(data))
            return self.fake_run(argv, **kwargs)

        with self.assertRaisesRegex(SystemExit, 'Unsupported Endfield client version'):
            self.install(self.sha(self.target), run)
        self.assertEqual(self.target.read_bytes(), b'installed plugin')
        self.assertFalse(list(self.target.parent.glob('.ufr-install-*')))

    def test_precommit_preserves_concurrent_target_update(self):
        def run(argv, **kwargs):
            if argv[0] == 'codesign' and Path(argv[-1]).name.startswith('.ufr-install-'):
                self.target.write_bytes(b'concurrent update')
            return self.fake_run(argv, **kwargs)

        with self.assertRaisesRegex(SystemExit, 'Installed plugin changed while staging'):
            self.install(self.sha(self.target), run)
        self.assertEqual(self.target.read_bytes(), b'concurrent update')
        self.assertEqual(list(self.target.parent.glob('.ufr-install-*')), [])

    def test_directory_replaced_during_staging_is_rejected(self):
        plugin_dir = self.target.parent
        original_dir = plugin_dir.with_name('previous-plugins')
        with self.assertRaisesRegex(SystemExit, 'Plugin directory changed during installation'):
            with stage_plugin(self.app, self.plugin_name, self.candidate) as stage:
                plugin_dir.rename(original_dir)
                plugin_dir.mkdir()
                stage.commit(self.sha(self.candidate), '', '', None)
        self.assertEqual(list(plugin_dir.iterdir()), [])
        self.assertEqual([p.name for p in original_dir.iterdir()], [self.plugin_name])
        self.assertEqual((original_dir / self.plugin_name).read_bytes(), b'installed plugin')

    def test_independent_backup_and_atomic_replacement(self):
        original_vfs = self.vfs.stat()
        self.install(self.sha(self.target))
        self.assertEqual(self.target.read_bytes(), self.candidate.read_bytes())
        backups = list((self.root / '.ufr-backups').glob('*/' + self.plugin_name))
        self.assertEqual(len(backups), 1)
        self.assertEqual(backups[0].read_bytes(), b'installed plugin')
        self.assertNotEqual(backups[0].stat().st_ino, self.target.stat().st_ino)
        self.assertEqual(self.vfs.stat(), original_vfs)
        self.assertEqual(self.vfs.read_bytes(), self.vfs_backup.read_bytes())
        self.assertEqual(len(list(self.evidence.glob('install-*-after.json'))), 1)


if __name__ == '__main__':
    unittest.main()
