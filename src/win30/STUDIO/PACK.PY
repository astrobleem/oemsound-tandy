#!/usr/bin/env python3
"""Pack STUDIO.ZIP, or check one.

  python3 -B src/win30/STUDIO/PACK.PY --build DIR --out NEW.ZIP     DIR is the --out folder of BUILD.PY
  python3 -B src/win30/STUDIO/PACK.PY --verify [ZIP]                artifacts/win30/STUDIO.ZIP when no name is given

Launchers, the instrument driver, Setup and the old example files are the published bytes: they are
read from the pinned kits in artifacts/win30. The check needs only Python.
"""
from pathlib import Path
import argparse
import hashlib
import importlib.machinery
import io
import json
import struct
import sys
import zipfile

sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
KITS = {
    'BEATSFX': 'b0bba1de8573bca46b5ca0e1e849397b3ae16e83f01447cb104f26ee49cd248a',
    'TWXT2': 'fed4fdec0bb5652a6da4c987b6b8e7a4f860f92f4a8e34aad30ac26b49fb3486',
    'PITEXPR': '295c064bb140e20058469d8348b5e02443922d4a6e5d839eb62be76cae5e7be7',
}
PUBLISHED = {
    'BEATSFX': '''BTSTART.EXE FXSTART.EXE MIDIMAP.DRV TBRIDGE.EXE RESERVE.COM TWSETUP.EXE FXGROOVE.BTS FXPLAY.H
                  COIN.FXP COINSP.FXP LASER.FXP LASERSP.FXP BOOM.FXP BOOMSP.FXP JUMP.FXP JUMPSP.FXP BLIP.FXP BLIPSP.FXP''',
    'TWXT2': 'TPLAY.EXE STREAM.MID SHORT.VGM PLUCK.TND CHIME.SND',
    'PITEXPR': '''STARTER.BTS POCKET.BTS LOWRIDER.BTS NIGHT.BTS FIVE.BTS
                  STARTER.MML POCKET.MML LOWRIDER.MML NIGHT.MML FIVE.MML''',
}
OWN = {'GO.BAT': 'GO.BAT', 'README.TXT': 'KIT.TXT', 'NOTICES.TXT': 'NOTICES.TXT', 'DEMO.MID': 'DEMO.MID'}
STAMP = (2026, 12, 29, 0, 0, 0)


def sha(data):
    return hashlib.sha256(data).hexdigest()


def crlf(data):
    return data.replace(b'\r\n', b'\n').replace(b'\n', b'\r\n')


def script(name):
    return importlib.machinery.SourceFileLoader(name.split('.')[0].lower(), str(HERE/name)).load_module()


def published():
    """name -> bytes of everything that comes unchanged from a published kit; and the kits"""
    files, kits = {}, {}
    for kit, want in KITS.items():
        data = (ROOT/'artifacts/win30'/(kit+'.ZIP')).read_bytes()
        assert sha(data) == want, kit+'.ZIP is not the pinned kit'
        kits[kit] = zipfile.ZipFile(io.BytesIO(data))
        for name in PUBLISHED[kit].split():
            files[name] = kits[kit].read(kit+'/'+name)
    return files, kits


def own():
    files = {name: (HERE/path).read_bytes() for name, path in OWN.items()}
    files['LICENSE.TXT'] = crlf((ROOT/'LICENSE').read_bytes())
    return files


def sources(record):
    """Everything that built the programs, this folder without its guides, and the source of the helpers."""
    files = {}
    for name in record:
        for path in record[name]['sources']:
            files[path] = (ROOT/path).read_bytes()
    for path in sorted(HERE.iterdir()):
        if path.is_file() and path.suffix != '.MD':
            files[path.relative_to(ROOT).as_posix()] = path.read_bytes()
    files['BUILD.JSN'] = crlf((json.dumps(record, indent=1, sort_keys=True)+'\n').encode())
    kits = published()[1]
    for info in kits['BEATSFX'].infolist():
        if info.filename.startswith('BEATSFX/SOURCE/') and not info.is_dir():
            files['HELPERS/'+info.filename.replace('/SOURCE/', '/')] = kits['BEATSFX'].read(info)
    for info in kits['TWXT2'].infolist():
        if info.filename.startswith('TWXT2/DEPS/') and not info.is_dir():
            files['HELPERS/'+info.filename.replace('/DEPS/', '/')] = kits['TWXT2'].read(info)
    return files


def pack(files, prefix=''):
    out = io.BytesIO()
    with zipfile.ZipFile(out, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for name in sorted(files):
            info = zipfile.ZipInfo(prefix+name, STAMP)
            info.compress_type = zipfile.ZIP_DEFLATED
            info.external_attr = 0o100644 << 16
            z.writestr(info, files[name])
    return out.getvalue()


def check(data):
    """The kit against this repository: programs, their recorded sources, and every other byte."""
    z = zipfile.ZipFile(io.BytesIO(data))
    assert z.testzip() is None
    kit = {n[len('STUDIO/'):]: z.read(n) for n in z.namelist()}
    assert all(n.startswith('STUDIO/') for n in z.namelist())
    source = zipfile.ZipFile(io.BytesIO(kit.pop('SOURCE.ZIP')))
    record = json.loads(source.read('BUILD.JSN'))
    build = script('BUILD.PY')
    assert sorted(record) == sorted([*build.PROGRAMS, *build.LIBRARIES]), 'the kit holds other programs than BUILD.PY'
    facts = build.facts
    for name in record:
        exe = kit.pop(record[name]['file'])
        assert dict(bytes=len(exe), sha256=sha(exe)) == record[name]['program'], name
        assert facts(exe) == {k: record[name][k] for k in ('heap', 'stack', 'segments')}, name
        assert name in build.LIBRARIES or sum(s['bytes'] for s in record[name]['segments']) < 0x15000, name+' is too big for 640x200'
        for path, want in record[name]['sources'].items():
            here = (ROOT/path).read_bytes()
            here = here if path.endswith('.ICO') else crlf(here)
            assert dict(bytes=len(here), sha256=sha(here)) == want, path+' changed after the build'
    expected = {**published()[0], **own()}
    assert sorted(kit) == sorted(expected), sorted(set(kit) ^ set(expected))
    for name, want in expected.items():
        assert kit[name] == want, name
    for name, want in sources(record).items():
        assert source.read(name) == want, 'SOURCE.ZIP: '+name
    assert script('MKDEMO.PY').make() == kit['DEMO.MID']
    for name in kit:
        stem, _, ext = name.partition('.')
        assert name == name.upper() and len(stem) <= 8 and len(ext) <= 3, name
    for name in ('README.TXT', 'NOTICES.TXT', 'GO.BAT'):
        text = kit[name].decode('ascii')
        assert '\n' not in text.replace('\r\n', '') and max(map(len, text.split('\r\n'))) < 80, name
    assert len(z.namelist()) <= 112, 'a FAT root folder holds 112 names'
    return record, kit


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--build', type=Path)
    p.add_argument('--out', type=Path)
    p.add_argument('--verify', nargs='?', const=ROOT/'artifacts/win30/STUDIO.ZIP', type=Path)
    a = p.parse_args()
    if a.verify:
        data = a.verify.read_bytes()
        record, kit = check(data)
        print('PASS', a.verify.name, sha(data), len(record), 'programs and drivers,', len(kit), 'other files')
        return
    if not a.build or not a.out:
        p.error('--build and --out, or --verify')
    record = json.loads((a.build/'BUILD.JSN').read_bytes())
    files = {**published()[0], **own(), 'SOURCE.ZIP': pack(sources(record))}
    for name in record:
        files[record[name]['file']] = (a.build/record[name]['file']).read_bytes()
    data = pack(files, 'STUDIO/')
    check(data)
    with open(a.out, 'xb') as f:
        f.write(data)
    print(a.out, len(data), sha(data))


if __name__ == '__main__':
    main()
