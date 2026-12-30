#!/usr/bin/env python3
"""Write DEMO.MID, the original tune that MiniMIDI and Winamp start with. SPDX-License-Identifier: MIT

Three voices and drums, so that nothing has to wait for a free tone: lead on channel 1, a broken
chord on 2, bass on 3, drums on 10.  MKDEMO.PY --check compares the file with this script.
"""
from pathlib import Path
import struct
import sys

HERE = Path(__file__).resolve().parent
BEAT, TEMPO = 96, 126
CHORDS = 'Am F C G Am F G E F G Am Am F G C E'.split()
# note:length in eighths; one string for a bar
LEAD = """E5:3 D5:1 C5:2 A4:2|C5:3 A4:1 F4:2 A4:2|G4:2 C5:2 E5:3 D5:1|D5:4 B4:2 G4:2
E5:3 D5:1 C5:1 D5:1 E5:2|F5:3 E5:1 C5:2 A4:2|B4:2 D5:2 G5:3 F5:1|E5:4 B4:2 G#4:2
A5:2 G5:1 F5:1 C5:2 F5:2|G5:2 F5:1 D5:1 B4:2 D5:2|E5:1 A5:1 E5:1 C5:1 A4:2 C5:2|E5:6 D5:1 C5:1
F5:2 A5:2 C6:3 A5:1|B5:2 G5:2 D5:2 G5:2|E5:1 F5:1 G5:2 C6:2 G5:2|G#5:2 B5:2 E5:3 R:1""".replace('\n', '|').split('|')
TONES = {'Am': 'A3 C4 E4', 'F': 'A3 C4 F4', 'C': 'G3 C4 E4', 'G': 'G3 B3 D4', 'E': 'G#3 B3 E4'}
ROOT = {'Am': 'A2', 'F': 'F3', 'C': 'C3', 'G': 'G3', 'E': 'E3'}
NAMES = 'C C# D D# E F F# G G# A A# B'.split()


def pitch(s):
    return NAMES.index(s[:-1])+12*(int(s[-1])+1)


def var(n):
    out = [n & 127]
    while n > 127:
        n >>= 7
        out.insert(0, 128 | n & 127)
    return bytes(out)


def track(events):
    """events: (tick, order, bytes); notes end before new ones start"""
    data, at = b'', 0
    for t, _, e in sorted(events):
        data += var(t-at)+e
        at = t
    end = 4*BEAT*len(CHORDS)
    data += var(end-at)+b'\xff\x2f\x00'
    return b'MTrk'+struct.pack('>I', len(data))+data


def notes(channel, program, parts):
    out = [(0, 0, bytes([0xc0 | channel, program]))] if program is not None else []
    for start, length, key, loud in parts:
        out += [(start, 2, bytes([0x90 | channel, key, loud])), (start+length, 1, bytes([0x80 | channel, key, 0]))]
    return track(out)


def make():
    lead, chord, bass, drums, eighth, six = [], [], [], [], BEAT//2, BEAT//4
    for bar, name in enumerate(CHORDS):
        at = t = bar*4*BEAT
        for word in LEAD[bar].split():
            note, n = word.split(':')
            if note != 'R':
                lead.append((t, int(n)*eighth-6, pitch(note), 112))
            t += int(n)*eighth
        assert t == at+4*BEAT, bar
        tones = [pitch(x) for x in TONES[name].split()]
        for i in range(16):
            chord.append((at+i*six, six-3, tones[(0, 1, 2, 1)[i % 4]]+(12 if bar >= 8 and i % 8 > 3 else 0), 72 if i % 4 else 84))
        root = pitch(ROOT[name])
        for i, up in enumerate((0, 0, 12, 0, 0, 7, 12, 7)):
            bass.append((at+i*eighth, eighth-6, root+up, 104))
        beat = (36, 42, 38, 42, 36, 36, 38, 46) if bar % 4 != 3 else (36, 42, 38, 36, 36, 38, 38, 38)
        drums += [(at+i*eighth, eighth//2, d, 110 if d != 42 else 80) for i, d in enumerate(beat)]
    head = track([(0, 0, b'\xff\x03\x0bStudio demo'), (0, 0, b'\xff\x51\x03'+struct.pack('>I', 60000000//TEMPO)[1:])])
    tracks = [head, notes(0, 80, lead), notes(1, 0, chord), notes(2, 32, bass), notes(9, None, drums)]
    return b'MThd'+struct.pack('>IHHH', 6, 1, len(tracks), BEAT)+b''.join(tracks)


if __name__ == '__main__':
    path = HERE/'DEMO.MID'
    if '--check' in sys.argv:
        sys.exit(0 if path.read_bytes() == make() else 'DEMO.MID differs from MKDEMO.PY')
    path.write_bytes(make())
    print(path.name, len(make()), 'bytes')
