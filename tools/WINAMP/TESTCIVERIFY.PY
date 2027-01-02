"""Exercise release selection using synthetic files; no real receipts are changed."""
import importlib.util
from importlib.machinery import SourceFileLoader
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import patch

loader = SourceFileLoader('civerify', str(Path(__file__).with_name('CIVERIFY.PY')))
spec = importlib.util.spec_from_loader(loader.name, loader)
ci = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ci)


class Selection(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.current = Path(directory.name) / 'current'
        self.frozen = Path(directory.name) / 'frozen'
        for name in set(ci.FILES['studio'] + ci.FILES['unified']):
            for root in (self.current, self.frozen):
                path = root / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(('synthetic unit input '+name).encode())
        self.anchor = patch.object(ci, 'frozen_checkout')
        self.anchor.start()
        self.addCleanup(self.anchor.stop)

    def assert_strict_failure(self, group, strict=False):
        # Current strict verifier failure is propagated, never retried at
        # the historical snapshot (neither for a changed artifact nor dispatch).
        with patch.object(ci.subprocess, 'run',
                          side_effect=subprocess.CalledProcessError(1, ['strict'])) as run:
            with self.assertRaises(subprocess.CalledProcessError):
                ci.verify(group, self.current, self.frozen, strict)
            self.assertEqual(run.call_count, 1)
            self.assertEqual(run.call_args.kwargs['cwd'], self.current)

    def test_unchanged_release_runs_all_historical_checks(self):
        for group, checks in ci.CHECKS.items():
            with self.subTest(group=group), patch.object(ci.subprocess, 'run') as run:
                ci.verify(group, self.current, self.frozen)
                self.assertEqual(run.call_count, len(checks))
                for call, args in zip(run.call_args_list, checks):
                    self.assertEqual(call.kwargs['cwd'], self.frozen)
                    self.assertEqual(tuple(call.args[0][2:]), args)
                    self.assertTrue(call.kwargs['check'])

    def test_tampered_archive_selects_strict(self):
        for group, name in (('studio', 'STUDIO.ZIP'), ('unified', 'TWXT2.ZIP')):
            with self.subTest(group=group):
                path = self.current / 'artifacts/win30' / name
                original = path.read_bytes()
                path.write_bytes(bytes([original[0] ^ 1]) + original[1:])
                self.assert_strict_failure(group)
                path.write_bytes(original)

    def test_changed_existing_receipt_selects_strict(self):
        for group, path in (('studio', 'src/win30/STUDIO/NATIVE.JSN'),
                            ('unified', 'tools/WINAMP/RELEASE.JSN')):
            with self.subTest(group=group):
                p = self.current / path
                original = p.read_bytes()
                p.write_bytes(original + b'x')
                self.assert_strict_failure(group)
                p.write_bytes(original)

    def test_changed_shared_installer_selects_both_strict(self):
        p = self.current / 'artifacts/win30/TWSETUP.EXE'
        p.write_bytes(b'tampered installer')
        for group in ci.FILES:
            self.assert_strict_failure(group)

    def test_explicit_release_dispatch_never_falls_back(self):
        for group in ci.FILES:
            self.assert_strict_failure(group, strict=True)

    def test_wrong_frozen_anchor_cannot_fall_back(self):
        with patch.object(ci, 'frozen_checkout', side_effect=ValueError('wrong anchor')), \
                patch.object(ci.subprocess, 'run') as run:
            with self.assertRaisesRegex(ValueError, 'wrong anchor'):
                ci.verify('studio', self.current, self.frozen)
            run.assert_not_called()

    def test_strict_release_needs_no_historical_checkout_or_history(self):
        with patch.object(ci, 'frozen_checkout', side_effect=AssertionError('unused')), \
                patch.object(ci.subprocess, 'run') as run:
            ci.verify('unified', self.current, None, strict=True)
            self.assertEqual(run.call_count, 1)
            self.assertEqual(run.call_args.kwargs['cwd'], self.current)

    def test_symlink_artifact_selects_strict(self):
        p = self.current / 'artifacts/win30/TWXT2.ZIP'
        p.unlink()
        p.symlink_to(self.frozen / 'artifacts/win30/TWXT2.ZIP')
        self.assert_strict_failure('unified')

    def test_missing_artifact_selects_strict(self):
        (self.current / 'artifacts/win30/STUDIO.ZIP').unlink()
        self.assert_strict_failure('studio')


if __name__ == '__main__':
    unittest.main()
