"""Select strict current-release verification or exact historical artifact verification.

Ordinary source CI may verify an unchanged published two-bank kit at its
genuine pre-GM snapshot. This does not qualify present-day native sources.
A changed archive/evidence file or an explicit release check always invokes
the existing strict validators against the active checkout.
"""
from pathlib import Path
import argparse
import subprocess
import sys

REPO = Path(__file__).resolve().parents[2]
FROZEN = 'f55593c8fed3bb70d67e5965556e1aa271adc025'
SHARED = (
    'artifacts/win30/TWXT2.ZIP',
    'artifacts/win30/TWSETUP.EXE',
    'artifacts/win30/MML3AUTH.ZIP',
    'artifacts/win30/PITEXPR.ZIP',
    'artifacts/win30/BEATSFX.ZIP',
    'experimental/WINLIB30/NATIVE/BANKS.JSN',
    'tools/WINAMP/RELEASE.JSN',
    'tools/WINAMP/MIDIBASE.JSN',
    'tools/WINAMP/TESTS.JSN',
)
FILES = {
    'studio': SHARED + (
        'artifacts/win30/STUDIO.ZIP',
        'src/win30/STUDIO/NATIVE.JSN',
        'src/win30/STUDIO/NATIVE.MD',
    ),
    'unified': SHARED,
}
CHECKS = {
    'studio': (
        ('src/win30/STUDIO/PACK.PY', '--verify'),
        ('src/win30/STUDIO/NATIVE.PY', '--check'),
    ),
    'unified': (('tools/WINAMP/VERIFY.PY', '--self-test'),),
}


def frozen_checkout(path):
    def git(*args):
        return subprocess.check_output(['git', '-C', str(path), *args], text=True).strip()
    if git('rev-parse', 'HEAD') != FROZEN:
        raise ValueError('Historical checkout is not the exact pre-GM commit')
    if git('status', '--porcelain', '--untracked-files=all', '--ignored=matching'):
        raise ValueError('Historical checkout has modified or untracked files')


def regular_under(root, relative):
    path = root
    for part in Path(relative).parts:
        path = path / part
        if path.is_symlink():
            return False
    return path.is_file()


def same_file(current, frozen, relative):
    return (regular_under(current, relative) and regular_under(frozen, relative) and
            (current/relative).read_bytes() == (frozen/relative).read_bytes())


def verification_root(group, current, frozen, strict=False):
    if strict:
        return current, False
    if frozen is None:
        raise ValueError('An exact historical checkout is required for source-only CI')
    frozen_checkout(frozen)
    if all(same_file(current, frozen, p) for p in FILES[group]):
        return frozen, True
    return current, False


def verify(group, current, frozen=None, strict=False):
    root, historical = verification_root(group, current, frozen, strict)
    if historical:
        print('Frozen two-bank artifact validation at '+FROZEN+
              '; current native build/QA not claimed.', flush=True)
    else:
        print('Strict current-source release validation (no historical fallback).', flush=True)
    for args in CHECKS[group]:
        subprocess.run([sys.executable, '-B', *args], cwd=root, check=True)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('group', choices=FILES)
    p.add_argument('--frozen-root', type=Path)
    p.add_argument('--current', action='store_true',
                   help='Require the current-source release/QA gate; never use a historical snapshot')
    a = p.parse_args()
    verify(a.group, REPO, a.frozen_root.resolve() if a.frozen_root else None, a.current)


if __name__ == '__main__':
    main()
