#!/usr/bin/env python3
"""Do the recorded runs on Windows 3.0 belong to the sources that are here now?

  python3 -B src/win30/STUDIO/NATIVE.PY --check
  python3 -B src/win30/STUDIO/NATIVE.PY --record --tests DIR --kit DIR --logs DIR --bench TEXT

The self-tests need Windows 3.0 and the benchmark needs Microsoft C 6.0. Neither can be handed out, so
GitHub cannot run them. It can refuse a kit whose sources changed after the last recorded run, and a run
with a failure or a missing screen mode. NATIVE.JSN is written after such a run, from its own logs:
--tests and --kit are --out folders of BUILD.PY, with and without --test; --logs holds PROGRAM.MODE.LOG;
--bench is the output of MIDI/BENCH/CHECK.PY.
"""
from pathlib import Path
import argparse
import hashlib
import importlib.machinery
import io
import json
import re
import sys
import zipfile

sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
RECORD = HERE/'NATIVE.JSN'
MODES = ['160x200x16', '320x200x16', '320x200x4', '640x200x4', '640x200x2']
MISSING = {('BEATS', '640x200x2')}              # the test build does not fit there; NATIVE.MD tells
TITLES = {'BEATS': 'Beats Lab', 'EFFECTS': 'Effects Lab', 'MINIPLAY': 'Winamp', 'MMLFIDL': 'MML Fiddle', 'MINIPIAN': 'Mini Piano',
          'JOYMIDI': 'JoyMIDI', 'MINIMIDI': 'MiniMIDI'}


def pin(path):
    data = path.read_bytes()
    if path.suffix != '.ICO':
        data = data.replace(b'\r\n', b'\n').replace(b'\n', b'\r\n')
    return hashlib.sha256(data).hexdigest()


def bench():
    return {p.relative_to(ROOT).as_posix(): pin(p) for p in sorted((HERE/'MIDI/BENCH').iterdir()) if p.is_file()}


def result(log):
    lines = log.splitlines()
    assert lines and lines[-1] == 'TOTAL_FAILURES=0' and all(x.startswith('PASS ') for x in lines[:-1]), log
    return dict(checks=len(lines)-1, log=hashlib.sha256(log.encode()).hexdigest())


def record(a):
    sources, runs, builds = {}, {}, {}
    for folder in a.kit, a.tests:
        for name, r in json.loads((folder/'BUILD.JSN').read_bytes()).items():
            sources.update({p: s['sha256'] for p, s in r['sources'].items()})
            if folder == a.tests:
                builds[name] = r['program']['sha256']
    for name in builds:
        runs[name] = dict(test_build=builds[name], modes={
            m: result((a.logs/f'{name}.{m}.LOG').read_bytes().decode('latin1')) for m in MODES if (name, m) not in MISSING})
    out = dict(programs=runs, sources=sources, bench=dict(sources=bench(), output=a.bench.read_text().splitlines()))
    RECORD.write_bytes((json.dumps(out, indent=1, sort_keys=True)+'\n').replace('\n', '\r\n').encode())


def check():
    r = json.loads(RECORD.read_bytes())
    kit = zipfile.ZipFile(ROOT/'artifacts/win30/STUDIO.ZIP').read('STUDIO/SOURCE.ZIP')
    built = json.loads(zipfile.ZipFile(io.BytesIO(kit)).read('BUILD.JSN'))
    for name in built:
        for path, s in built[name]['sources'].items():
            assert r['sources'].get(path) == s['sha256'], path+' of the kit is not what the self-tests ran with'
    for path, want in r['sources'].items():
        assert pin(ROOT/path) == want, path+' changed after the self-tests: run them again on Windows 3.0'
    assert r['bench']['sources'] == bench(), 'MIDI/BENCH changed after its last run'
    assert r['bench']['output'][-1] == 'PASS', 'the MIDI benchmark did not pass'
    guide, total = (HERE/'NATIVE.MD').read_text(), 0
    assert sorted(r['programs']) == sorted(TITLES)
    for name, title in TITLES.items():
        modes = r['programs'][name]['modes']
        assert sorted(modes) == sorted(m for m in MODES if (name, m) not in MISSING), name+': a screen mode is missing'
        counts = {m['checks'] for m in modes.values()}
        assert len(counts) == 1 and counts != {0}, name+': not the same checks in all modes'
        assert re.search(r'^\| %s \| %d \|' % (title, *counts), guide, re.M), 'NATIVE.MD has another number for '+title
        total += sum(m['checks'] for m in modes.values())
    print('PASS', total, 'recorded checks on Windows 3.0 and the MIDI benchmark belong to these sources')


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--check', action='store_true')
    p.add_argument('--record', action='store_true')
    for name in 'tests', 'kit', 'logs', 'bench':
        p.add_argument('--'+name, type=Path)
    a = p.parse_args()
    if a.record:
        record(a)
    elif not a.check:
        p.error('--check or --record')
    else:
        check()


if __name__ == '__main__':
    main()
