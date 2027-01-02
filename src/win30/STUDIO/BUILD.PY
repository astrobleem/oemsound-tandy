#!/usr/bin/env python3
"""Build the Studio programs and their MIDI driver with Microsoft C 6 and LINK4 in DOSBox-X.

  python3 -B src/win30/STUDIO/BUILD.PY --toolchain TOOLS --watcom OW19 --lock EMU.LOCK --out NEWDIR [BEATS ...]

TOOLS holds BIN, INCLUDE, LIB and DDK/286/INC, and is mounted read-only. OW19 is Open Watcom 1.9;
only its resource compiler is used. The windows are in this folder. The engines come from the places
that own them and are never copied into this folder: see PROGRAMS and LIBRARIES. One emulator runs at
a time.
"""
from pathlib import Path
import argparse
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import time

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
WINLIB = 'experimental/WINLIB30/SOURCE'
PIT = 'experimental/PITPUBLIC/PITEXPR/SOURCE'
SHARED = ['PANEL.C', 'PANEL.H', 'MINIFONT.H', 'WRAP.H', 'BOX.H', 'FILEBOX.H']
CLOCK = [(WINLIB, 'TIMECLK.H'), (WINLIB, 'TCBURST.H'), (WINLIB, 'TCXBASS.H'), (WINLIB, 'PITLINK.H')]
# name: (files of this folder, files that others own)
PROGRAMS = {
    'BEATS': (['BEATS.C', 'BEATS.RH', 'BTTEST.H', 'TESTDISK.H'],
              [('src/win30/BEATLAB', n) for n in ('BEATPAT.C', 'BEATPAT.H', 'BEATEXP.C', 'BEATEXP.H', 'BEATPLAY.C', 'BEATPLAY.H',
                                                  'INSTR.C', 'INSTR.H', 'MIDIAPI.H', 'PERIODS.H')] +
              [('src/win30/EFFECTS', 'FXCORE.C'), ('src/win30/EFFECTS', 'FXCORE.H'), (WINLIB, 'FXMERGE.C'), (WINLIB, 'FXMERGE.H')] + CLOCK),
    'EFFECTS': (['EFFECTS.C', 'EFFECTS.RH', 'FXTEST.H', 'TESTDISK.H'],
                [('src/win30/EFFECTS', 'FXCORE.C'), ('src/win30/EFFECTS', 'FXCORE.H')] + CLOCK),
    'MINIPLAY': (['MINIPLAY.C', 'MINIPLAY.RH', 'WPTEST.H', 'TESTDISK.H', 'LISTLINE.H'],
                 [('src/win30/PLAYER', n) for n in ('LWAUDIO.H', 'MCIAPI.H', 'RAWAPP.C', 'RAWAPP.H', 'RAWFILE.C', 'RAWFILE.H', 'FMTAPP.C',
                                                    'FMTAPP.H', 'FMTCORE.C', 'FMTCORE.H', 'VGM.C', 'VGM.H', 'VGMGRP.C', 'VGMGRP.H', 'MODPLAY.C',
                                                    'MODPLAY.H', 'GUNZIP.C', 'GUNZIP.H', 'PLLIST.C', 'PLLIST.H', 'TCBURST.H', 'TIMECLK.H')]),
    'MINIPIAN': (['MINIPIAN.C', 'MINIPIAN.RH', 'PITEST.H'],
                 [(PIT+'/PIANO', 'PIANO.C'), (PIT+'/PIANO', 'PIANO.H'), (PIT+'/PIANO', 'MIDIAPI.H'), (PIT+'/JOYMIDI', 'PITCLNT.H')]),
    'MMLFIDL': (['MMLFIDL.C', 'MMLFIDL.RH', 'MFTEST.H', 'TESTDISK.H'],
                [('src/win30/FIDDLE', n) for n in ('MMLCORE.C', 'MMLCORE.H', 'MIDIAPI.H')]),
    'JOYMIDI': (['JOYMIDI.C', 'JOYMIDI.RH', 'JMTEST.H'],
                [(PIT+'/JOYMIDI', n) for n in ('JMCORE.C', 'JMCORE.H', 'JOYCORE.C', 'JOYCORE.H', 'JOYCAP.ASM', 'MIDIAPI.H', 'PITCLNT.H')]),
    'MINIMIDI': (['MINIMIDI.C', 'MINIMIDI.RH', 'MMTEST.H'],
                 [(PIT+'/MINIMIDI', n) for n in ('SMF.C', 'SMF.H', 'MIDIAPI.H')]),
}
# The MIDI driver: the folder MIDI holds what differs from the published one.
MIDI = 'src/win30/STUDIO/MIDI'
SYNTH = [(MIDI, n) for n in ('MIDISYN.C', 'MIDISYN.H', 'STBANK.C', 'STBANK.H')] + [(WINLIB, n) for n in ('LTPBASE.H', 'LTMATH.H', 'PERIODS.H', 'PITNOTES.H', 'MIDIMSG.H', 'ENTRY.ASM', 'INSTR.C', 'INSTR.H', 'gm168.h')]
FAST = '/ASw /Ot /Oi /Ol /Oe /Og'
LIBRARIES = {
    'RAWCLK': ('/AS /Os', [(MIDI, 'TIMECLK.C'), (WINLIB, 'TIMECLK.DEF'), (WINLIB, 'TIMECLK.RSP'), (WINLIB, 'CLOCK.ASM'),
                           (WINLIB, 'WINHOOK.ASM'), (WINLIB, 'PSGOWN.H')] + CLOCK),
    'MIDICLK': (FAST, [(MIDI, 'MIDICLK.C'), (MIDI, 'MIDICLK.RSP'), (WINLIB, 'MIDICLK.DEF'), (WINLIB, 'MDAPI.H')] + SYNTH + CLOCK),
    'MCITNDY': (FAST, [(MIDI, n) for n in ('MCITNDY.C', 'MCITNDY.RSP', 'MCITNDY.DEF', 'SONG.C', 'SONG.H', 'SMF.C', 'SMF.H')] +
                [(WINLIB, n) for n in ('MCIAPI.H', 'MIDISKIP.H')] + SYNTH + CLOCK),
}
CONFIG = """[sdl]
output=surface
[dosbox]
machine=tandy
memsize=16
[cpu]
core=normal
cputype=8086_prefetch
cycles=fixed 400000
fpu=false
[mixer]
nosound=true
[midi]
mididevice=none
[autoexec]
@echo off
mount C "{tools}" -ro
mount D "{out}"
D:
SET TMP=D:\\
SET TEMP=D:\\
CALL BUILD.BAT
exit
"""
BATCH = """@ECHO OFF
PATH=C:\\BIN
SET INCLUDE=C:\\DDK\\286\\INC;C:\\INCLUDE
SET LIB=C:\\LIB
IF EXIST BUILD.LOG DEL BUILD.LOG
{lines}
ECHO PASS >> BUILD.LOG
GOTO END
:FAIL
ECHO FAIL >> BUILD.LOG
:END
EXIT
"""


def crlf(data):
    return data.replace(b'\r\n', b'\n').replace(b'\n', b'\r\n')


def pin(data):
    return dict(bytes=len(data), sha256=hashlib.sha256(data).hexdigest())


def lock(path):
    """The shared lock is taken at once or not at all."""
    f = open(path, 'r+b')
    if os.name == 'nt':
        import msvcrt
        msvcrt.locking(f.fileno(), msvcrt.LK_NBLCK, 1)
    else:
        import fcntl
        fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)
    return f


def gather(name, out):
    if name in LIBRARIES:
        paths = [ROOT/d/n for d, n in LIBRARIES[name][1]]
    else:
        own, others = PROGRAMS[name]
        paths = [HERE/n for n in own+SHARED+[name+'.DEF', name+'.RSP', name+'.RC', name+'.ICO']]+[ROOT/d/n for d, n in others]
    record = {}
    for path in paths:
        data = path.read_bytes()
        (out/path.name).write_bytes(data if path.suffix == '.ICO' else crlf(data))
        record[path.relative_to(ROOT).as_posix()] = pin(crlf(data) if path.suffix != '.ICO' else data)
    return record


def facts(data):
    o = struct.unpack_from('<H', data, 0x3c)[0]
    if data[o:o+2] != b'NE' or data[o+0x36] != 2:
        raise SystemExit('Not a Windows program')
    word = lambda n: struct.unpack_from('<H', data, o+n)[0]
    segs = [struct.unpack_from('<4H', data, o+word(0x22)+8*i) for i in range(word(0x1c))]
    return dict(heap=word(0x10), stack=word(0x12), segments=[dict(kind='data' if s[2] & 1 else 'code', bytes=s[3] or 65536) for s in segs])


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--toolchain', type=Path, required=True)
    p.add_argument('--watcom', type=Path, required=True)
    p.add_argument('--lock', type=Path, required=True)
    p.add_argument('--out', type=Path, required=True, help='a folder that does not exist yet')
    p.add_argument('--dosbox', default=shutil.which('dosbox-x'))
    p.add_argument('--wait', type=int, default=0, help='seconds to wait for the lock')
    p.add_argument('--test', action='store_true', help='build the programs that check themselves (GO /TEST runs RAWGUI.EXE)')
    p.add_argument('program', nargs='*', default=[])
    a = p.parse_args()
    names, out, record = a.program or [*PROGRAMS, *LIBRARIES], a.out.resolve(), {}
    for n in names:
        if n not in PROGRAMS and n not in LIBRARIES:
            p.error('unknown program '+n)
    out.mkdir(parents=True)
    for n in names:
        d = out/n
        d.mkdir()
        sources = gather(n, d)
        library = n in LIBRARIES
        script = next(d.glob('*.RSP'))
        objects = re.findall(r'(\w+)\.OBJ', script.read_text())
        switches = LIBRARIES[n][0] if library else '/AS /Os'+(' /DSELFTEST' if a.test else '')
        lines = ['CL /nologo /c /G0 /Gw /Gs /W3 %s %s.C >> BUILD.LOG\nIF ERRORLEVEL 1 GOTO FAIL' % (switches, x) for x in objects if (d/(x+'.C')).exists()]
        lines += ['MASM /MX %s.ASM; >> BUILD.LOG\nIF ERRORLEVEL 1 GOTO FAIL' % x for x in objects if (d/(x+'.ASM')).exists()]
        lines += ['LINK4 /MAP /NOE /NOD @%s >> BUILD.LOG\nIF ERRORLEVEL 1 GOTO FAIL' % script.name]
        (d/'BUILD.BAT').write_bytes(crlf(BATCH.format(lines='\n'.join(lines)).encode()))
        (d/'BUILD.CNF').write_text(CONFIG.format(tools=a.toolchain.resolve(), out=d))
        end = time.monotonic()+a.wait
        while True:
            try:
                held = lock(a.lock)
                break
            except OSError:
                if time.monotonic() > end:
                    raise SystemExit('The emulator lock is in use')
                time.sleep(1)
        with held:
            env = dict(os.environ, SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy')
            subprocess.run([a.dosbox, '-conf', str(d/'BUILD.CNF'), '-fastlaunch', '-nomenu', '-exit'], env=env, timeout=180,
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        log = (d/'BUILD.LOG').read_text(errors='replace') if (d/'BUILD.LOG').exists() else 'no log'
        for line in log.splitlines():
            # C4204 only says that a function with assembler inside is left as it is
            if ('warning' in line and 'C4204' not in line) or 'error' in line or 'L4' in line:
                print(n+':', line)
        if 'PASS' not in log or 'FAIL' in log:
            raise SystemExit(n+' was not built: see '+str(d/'BUILD.LOG'))
        file = n+('.DLL' if library else '.EXE')
        if not library:
            w = a.watcom.resolve()
            env = dict(os.environ, WATCOM=str(w), PATH=str(w/'binl')+os.pathsep+os.environ['PATH'], INCLUDE=str(w/'h'/'win'))
            r = subprocess.run(['wrc', '-q', '-30', '-k', '-bt=windows', n+'.RC', n+'.EXE'], cwd=d, env=env, capture_output=True, text=True)
            if r.returncode or r.stdout.strip():
                raise SystemExit(r.stdout+r.stderr)
        data = (d/file).read_bytes()
        record[n] = dict(file=file, program=pin(data), **facts(data), sources=sources)
        shutil.copyfile(d/file, out/(file if library or not a.test else n+'T.EXE'))
        print(json.dumps({n: dict(record[n], sources=len(sources))}))
    (out/'BUILD.JSN').write_text(json.dumps(record, indent=1, sort_keys=True)+'\n')


if __name__ == '__main__':
    main()
