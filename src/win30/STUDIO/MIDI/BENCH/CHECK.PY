#!/usr/bin/env python3
"""Compare this MIDI driver with the published one: same files refused, same length, same sound.

  python3 -B src/win30/STUDIO/MIDI/BENCH/CHECK.PY --toolchain TOOLS --lock EMU.LOCK --out NEWDIR [SONG.MID ...]

Both drivers are built as DOS programs in DOSBox-X: BENCH plays a song, LIVE makes random calls to
MIDICLK and CLOCK to RAWCLK. SHIM.C stands in for Windows and the interrupt, and its clock is a counter, so that every run
is the same. A program with a real timer chip also gets honest times from it: start BENCH by hand.

The reference is the published source in experimental/WINLIB30/SOURCE with two corrections, see FIXES.
What must agree: which files are refused; length and number of events; everything that can be heard, and
when, with the speaker free and taken, and with the song in memory, in pieces and on disk; that every
song is played to its end, by the player's own report, without a gap; in LIVE every answer, every status block and every
sound state; in CLOCK every byte to the chip.

Then long songs get no service for 40 seconds, as when Windows is busy with itself. The published driver
gives up in the busier ones. This one must fall silent once, go on where it stopped,
leave out nothing, and still play to the end.
"""
from pathlib import Path
import argparse
import importlib.machinery
import os
import re
import shutil
import struct
import subprocess
import sys
import time

sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[4]
OLD = ROOT/'experimental/WINLIB30/SOURCE'


def load(path):
    return importlib.machinery.SourceFileLoader(path.stem.lower(), str(path)).load_module()


B = load(HERE.parents[1]/'BUILD.PY')
SONGS = load(HERE/'SONGS.PY')
FIXES = {
    # A first event 1 to 7 ms after the start made the clock set out too late, find two states due and give up.
    'MIDICLK.C': (b'lastOutput=when;f.at=MSCycles(when-origin);}', b'lastOutput=when;f.at=haveFrame?MSCycles(when-origin):0UL;}'),
    # When an interrupt comes late and several states are due, play the newest instead of giving up.
    'TIMECLK.C': (b' while(count&&due(queuedAt(head),elapsed)&&batch<1){',
                  b' if(pairMode)while(count>1&&due(queuedAt(head),elapsed)&&due(queuedAt((head+1)&queueMask()),elapsed)){'
                  b'head=(head+1)&queueMask();count--;sent++;}\r\n while(count&&due(queuedAt(head),elapsed)&&batch<1){'),
}


class Bench:
    def __init__(self, args, name, main):
        self.a, self.out, new = args, args.out/name, name.startswith('NEW')
        self.out.mkdir(parents=True)
        for folder in (OLD, HERE, *([HERE.parent] if new else [])):
            for f in folder.iterdir():
                if f.suffix.upper() in ('.C', '.H'):
                    (self.out/f.name).write_bytes(B.crlf(f.read_bytes()))
        if not new:
            for f, (was, now) in FIXES.items():
                data = (self.out/f).read_bytes()
                assert data.count(was) == 1, f
                (self.out/f).write_bytes(data.replace(was, now))
        fast = B.FAST if new else '/AS /Od'
        parts = {'TIMECLK': ('/AS /Os' if new else '/AS /Od')+' /DTC_HOST /DCHIPLOG /Dend=tcend', 'MIDICLK': fast+' /DWEP=WEP2', 'MIDISYN': fast,
                 'MCITNDY': fast+' /DWEP=WEP3', 'SMF': fast, **(dict(SONG=fast, STBANK=fast) if new else dict(INSTR=fast, MCIPSG=fast)),
                 'SHIM': '/AS /Od', main: '/AS /Od'}
        lines = ['CL /nologo /c /G0 /Gw /Gs /W3 %s %s.C >> BUILD.LOG\nIF ERRORLEVEL 1 GOTO FAIL' % (v, k) for k, v in parts.items()]
        names = list(parts)
        (self.out/'L.RSP').write_bytes(B.crlf(('+'.join(names[:5])+'+\n'+'+'.join(names[5:])+' /NOE /STACK:6000 /CP:1\nBENCH.EXE\nNUL\nC:\\LIB\\SLIBCE.LIB;\n').encode()))
        lines += ['LINK @L.RSP >> BUILD.LOG\nIF ERRORLEVEL 1 GOTO FAIL']
        (self.out/'BUILD.BAT').write_bytes(B.crlf(B.BATCH.format(lines='\n'.join(lines)).encode()))
        self.dos('BUILD.BAT')
        log = (self.out/'BUILD.LOG').read_text(errors='replace')
        if 'PASS' not in log or ' error ' in log:
            raise SystemExit(name+' was not built: see '+str(self.out/'BUILD.LOG'))

    def dos(self, batch):
        (self.out/'RUN.CNF').write_text(B.CONFIG.format(tools=self.a.toolchain.resolve(), out=self.out).replace('CALL BUILD.BAT', 'CALL '+batch))
        while True:
            try:
                held = B.lock(self.a.lock)
                break
            except OSError:
                time.sleep(1)
        with held:
            subprocess.run([self.a.dosbox, '-conf', str(self.out/'RUN.CNF'), '-fastlaunch', '-nomenu', '-exit'], timeout=1800,
                           env=dict(os.environ, SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy'), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    def run(self, commands, files=(), keep=False):
        """The output of every command, and the chip log of each if wanted"""
        for i, data in enumerate(files):
            (self.out/f'S{i}.MID').write_bytes(data)
        lines = ['@ECHO OFF']
        for i, c in enumerate(commands):
            lines += [f'BENCH {c} > R{i}.TXT']
            if keep:
                lines += [f'IF EXIST C{i}.BIN DEL C{i}.BIN', f'REN CHIP.BIN C{i}.BIN']
        (self.out/'RUN.BAT').write_bytes(('\r\n'.join(lines)+'\r\n').encode())
        self.dos('RUN.BAT')
        text = [(self.out/f'R{i}.TXT').read_text(errors='replace').strip() for i in range(len(commands))]
        logs = [heard((self.out/f'C{i}.BIN').read_bytes()) for i in range(len(commands))] if keep else []
        return (text, logs) if keep else text


def heard(log):
    """Moments at which the sound changes, from the first state on: tones, noise and its restarts, speaker"""
    pitch, volume, noise, latch, speaker, last, out = [0]*3, [15]*4, 0, 0, 0, None, []
    records = [struct.unpack_from('<IBH', log, i) for i in range(0, len(log), 7)]
    zero = next((t for t, _, _ in records if t), 0)
    i = 0
    while i < len(records):
        now, restart = records[i][0], False
        while i < len(records) and records[i][0] == now:
            _, kind, v = records[i]
            i += 1
            if kind:
                speaker = v
            elif v & 128:
                latch = v >> 4 & 7
                if latch & 1:
                    volume[latch >> 1] = v & 15
                elif latch == 6:
                    noise, restart = v & 7, True
                else:
                    pitch[latch >> 1] = pitch[latch >> 1] & ~15 | v & 15
            else:
                pitch[latch >> 1] = pitch[latch >> 1] & 15 | (v & 63) << 4
        restart = restart and volume[3] < 15
        state = (tuple((volume[c], pitch[c] if volume[c] < 15 else -1) for c in range(3)), (volume[3], noise if volume[3] < 15 else -1), speaker)
        if state != last or restart:
            out.append((max(0, now-zero), state, restart))
        last = state
    return out


ENDED = re.compile(r'^played to its end, (\d+) gaps$', re.M)


def ending(text):
    """How often the music stopped on the way, or None if the song was not played to its end"""
    m = ENDED.search(text)
    return int(m[1]) if m else None


def silent(change):
    tones, noise, speaker = change[1]
    return all(v == 15 for v, _ in tones) and noise[0] == 15 and not speaker


def went_on(whole, broken):
    """One silence, and before and after it exactly the changes of the song that had its service"""
    k = next((i for i, (u, v) in enumerate(zip(whole, broken)) if u != v), 0)
    if not k:
        return 'no gap'
    after, rest = broken[k:], whole[k:]
    if not silent(whole[k-1]):                  # else it stopped in a rest, and nothing more is heard of it
        if not silent(after.pop(0)):
            return 'not silent'
        if after and after[0][1] == whole[k-1][1] and after[0][1] != rest[0][1]:
            after.pop(0)                        # what sounded before the silence comes back first
        elif silent(rest[0]):                   # the song had a rest next, which came with the gap
            rest.pop(0)
    if not rest or [x[1:] for x in after] != [x[1:] for x in rest]:
        return 'other sounds after the gap'
    late = {x[0]-y[0] for x, y in zip(after, rest)}
    if len(late) != 1 or not 0 < late.pop() < 40*1193182:
        return 'not in time after the gap'
    return ''


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--toolchain', type=Path, required=True)
    p.add_argument('--lock', type=Path, required=True)
    p.add_argument('--out', type=Path, required=True, help='a folder that does not exist yet')
    p.add_argument('--dosbox', default=shutil.which('dosbox-x'))
    p.add_argument('--live', type=int, default=40, help='random runs of LIVE and CLOCK')
    p.add_argument('song', nargs='*', type=Path, help='more songs to compare')
    a = p.parse_args()
    a.out = a.out.resolve()
    bad = 0
    old, new = Bench(a, 'OLD', 'BENCH'), Bench(a, 'NEW', 'BENCH')

    files = SONGS.verdicts()
    for memory in '0', '2', '1':
        wrong = 0
        for j in range(0, len(files), 250):
            part = files[j:j+250]
            x = old.run([f'S{i}.MID 0 0 0 0 O' for i in range(len(part))], part)
            y = new.run([f'S{i}.MID 0 0 {memory} 0 O' for i in range(len(part))], part)
            wrong += sum(u != v for u, v in zip(x, y))
        print(len(files), 'files opened', dict(zip('021', ('in memory', 'from disk', 'in pieces')))[memory]+':', wrong, 'differ')
        bad += wrong

    songs = [(HERE.parents[1]/'DEMO.MID').read_bytes(), *[f.read_bytes() for f in a.song], *SONGS.songs()]
    for what, bank, options in (('speaker free', 0, '0 0'), ('speaker taken', 0, '0 1'), ('Chamber, from disk', 1, '1 0'), ('Stage', 2, '0 0'), ('Reference, from disk', 3, '1 0'), ('in pieces', 0, '2 0')):
        wrong = changes = short = short_old = 0
        for j in range(0, len(songs), 12):
            part = songs[j:j+12]
            commands = [f'S{i}.MID {bank} 1 {options}' for i in range(len(part))]
            (s, x), (t, y) = old.run(commands, part, True), new.run(commands, part, True)
            wrong += sum(u != v for u, v in zip(x, y))
            changes += sum(map(len, x))
            short += sum(ending(v) != 0 for v in t)
            short_old += sum(ending(u) is None for u in s)
        print(len(songs), 'songs,', what+':', changes, 'changes of the sound,', wrong, 'songs differ;', short, 'not played to the end,',
              short_old, 'by the published driver')
        bad += wrong+short

    songs = [(HERE.parents[1]/'DEMO.MID').read_bytes(), *SONGS.long_songs()]
    for what, options in (('in memory', '0 0'), ('from disk', '1 0')):
        faults, gave_up = {}, 0
        for j in range(0, len(songs), 12):
            part = songs[j:j+12]
            whole, broken = ([f'S{i}.MID 0 1 {options}{stall}' for i in range(len(part))] for stall in ('', ' 5'))
            gave_up += sum(ending(t) is None for t in old.run(broken, part))
            (s, x), (t, y) = new.run(whole, part, True), new.run(broken, part, True)
            for i in range(len(part)):
                fault = 'not played to the end' if ending(s[i]) != 0 or ending(t[i]) is None else \
                    f'{ending(t[i])} gaps' if ending(t[i]) != 1 else went_on(x[i], y[i])
                if fault:
                    faults[j+i] = fault
        print(len(songs), 'songs without service for 40 seconds,', what+':', len(faults), 'did not go on as they should;',
              gave_up, 'given up by the published driver', faults or '')
        bad += len(faults)+(not gave_up)

    for main, commands in (('LIVE', [f'{seed} 12 150 {mode}' for mode in range(3) for seed in range(1, a.live+1)]),
                           ('CLOCK', [f'{seed} 20 200 {mode}' for mode in (0, 2) for seed in range(1, a.live+1)])):
        x, y = Bench(a, 'OLD'+main, main).run(commands), Bench(a, 'NEW'+main, main).run(commands)
        wrong = sum(u != v for u, v in zip(x, y))
        total = [sum(int(re.findall(r'\d+', t)[k]) for t in x) for k in (0, 1)]
        print(main+':', total[0], 'calls,', total[1], 'states,' if main == 'LIVE' else 'bytes,', wrong, 'of', len(commands), 'runs differ')
        bad += wrong
    if bad:
        raise SystemExit('NOT THE SAME')
    print('PASS')


if __name__ == '__main__':
    main()
