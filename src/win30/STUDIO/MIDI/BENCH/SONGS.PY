#!/usr/bin/env python3
"""Made-up songs for CHECK.PY: random but valid ones, damaged ones, and files at every limit."""
import random
import struct


def number(n):
    """A length or a time as MIDI files write it"""
    out = [n & 127]
    while n > 127:
        n >>= 7
        out.append(128 | n & 127)
    return bytes(out[::-1])


def tempo(us):
    return b'\xff\x51\x03'+struct.pack('>I', us)[1:]


def file(tracks, division=96, form=None):
    form = form if form is not None else int(len(tracks) > 1)
    return b'MThd'+struct.pack('>IHHH', 6, form, len(tracks), division)+b''.join(b'MTrk'+struct.pack('>I', len(t))+t for t in tracks)


END = b'\xff\x2f\0'
CONTROLS = (1, 1, 7, 7, 10, 11, 11, 64, 64, 64, 91, 93, 120, 121, 123, 0, 32, 6, 38, 74, 100)


def song(r, dense, seconds, conductor=False):
    """Notes on every channel, chords, pedal, bends, controllers, tempo changes, SysEx, texts. With a
    conductor only the first track changes the tempo, as in most real songs."""
    count = r.choice((1, 1, 2, 3, 5, 9, 16))
    division = r.choice((24, 96, 120, 192, 480, 960, r.randint(1, 32767)))
    beat = r.choice((500000, r.randint(200000, 1200000), 400000))
    second = division*1e6/beat
    tracks = []
    for t in range(count):
        ev, status, tick, end, held, n = b'', None, 0, seconds*second*r.uniform(.5, 1), [], 0
        channels = [r.randrange(16) for _ in range(r.choice((1, 1, 2, 4)))]
        if not t:
            ev += number(0)+tempo(beat)
        while tick < end and n < 900*dense:
            wait = 0 if r.random() < .45 else int(max(1, r.expovariate(dense/(second*r.choice((.01, .03, .08, .2, .9))))))
            tick, n, c, x = tick+wait, n+1, r.choice(channels), r.random()
            ev += number(wait)
            if x > .97:
                if x < .98 and not (conductor and t):
                    ev += tempo(max(1, int(beat*r.uniform(.6, 1.7)) & 0xffffff))
                elif x < .99:
                    ev += b'\xf0'+number(5)+b'\x41\x10\x42\x12\xf7'
                else:
                    ev += b'\xff\x06'+number(200)+b'm'*200
                status = None
                continue
            if x < .42 or not held:
                key = r.choice((r.randrange(128), r.randint(45, 96), r.randint(28, 60), r.randint(35, 81)))
                m = (0x90 | c, key, r.choice((r.randint(1, 127), 100, 127, 1)))
                held.append((c, key))
            elif x < .75:
                c, key = held.pop(r.randrange(len(held)))
                m = (0x80 | c, key, 64) if r.random() < .5 else (0x90 | c, key, 0)
            elif x < .80:
                m = (0xe0 | c, r.randrange(128), r.randrange(128))
            elif x < .92:
                m = (0xb0 | c, r.choice(CONTROLS), r.choice((0, 127, r.randrange(128))))
            elif x < .95:
                m = (0xc0 | c, r.randrange(128))
            else:
                m = r.choice(((0xd0 | c, r.randrange(128)), (0xa0 | c, 60, r.randrange(128))))
            ev += bytes(m[1:] if status == m[0] and r.random() < .9 else m)
            status = m[0]
        tracks.append(ev+number(int(r.choice((0, second*.01, second*.5, second*2))))+END)
    return file(tracks, division, int(count > 1 or r.random() < .4))+b'\0'*r.choice((0,)*9+(r.randint(1, 7),))


def damaged(r):
    b = bytearray(song(r, 1, 3, r.random() < .5))
    kind, i = r.randrange(5), r.randrange(22, len(b))
    if kind == 0:
        b = b[:r.randint(1, len(b)-1)]
    elif kind == 1:
        for _ in range(r.randint(1, 4)):
            b[r.randrange(len(b))] = r.randrange(256)
    elif kind == 2:
        b[r.randrange(22)] = r.randrange(256)
    elif kind == 3:
        b[i:i+r.randint(1, 9)] = b''
    else:
        b[i:i] = bytes(r.randrange(256) for _ in range(r.randint(1, 6)))
    return bytes(b)


def crowd(events, tracks):
    """Many events in the same moment: more than 1024 are refused"""
    part = b''.join(number(0)+bytes((60+i % 20, i & 64)) for i in range(events//tracks))
    return file([number(20)+bytes((0x90 | t, 60, 100))+part+number(96)+END for t in range(tracks)])


def songs():
    r = random.Random(1)
    return [song(r, r.choice((.5, 1, 1, 2, 4)), r.choice((3, 6, 12, 30))) for _ in range(90)]


def long_songs():
    """Seventy seconds with something to hear until the last one, for the test without service. Every
    third is so dense that the 1024 states of the clock are the limit, not the 20 seconds."""
    out = []
    for i in range(24):
        r = random.Random(100+i)
        tracks = []
        for c in r.sample((0, 1, 2, 3, 4, 5, 9), r.choice((1, 2, 4))):
            ev, ms = number(0)+bytes((0xc0 | c, r.randrange(128))), 0
            while ms < 68000:
                key, wait, held = r.randint(40, 90), r.choice((0, 30, 120, 400)), r.choice((60, 150, 480, 1100))
                if i % 3 == 0:
                    wait, held = r.choice((0, 9, 20)), r.choice((12, 25, 40))
                ev += number(wait)+bytes((0x90 | c, key, r.randint(40, 127)))
                if r.random() < .2:
                    ev += number(0)+bytes((0xe0 | c, r.randrange(128), r.randrange(128)))
                ev += number(held)+bytes((0x80 | c, key, 64))
                ms += wait+held
            tracks.append(ev+number(200)+END)
        out.append(file(tracks, 500, 1))        # 500 ticks for a beat of 500 ms
    return out


def verdicts():
    r = random.Random(2)
    out = [song(r, r.choice((.3, 1, 2)), 900 if i % 9 == 0 else r.choice((1, 4, 6, 15)), i % 4 > 0) for i in range(300)]
    out += [damaged(r) for _ in range(500)]
    out += [crowd(n, t) for n in (900, 1000, 1020, 1022, 1023, 1024, 1025, 1030, 1100, 2000, 5000) for t in (1, 2, 8)]
    on = b'\0\x90\x3c\x40'
    # one hour, the largest time, running status after a text, 65000 events, and too little of everything
    out += [file([b'\0'+tempo(1000000)+on+number(ms*96//1000)+b'\x80\x3c\0\0'+END]) for ms in (3599999, 3600000, 3600001, 7000000)]
    out += [file([on+(number(0x0fffffff)+b'\x3c\0')*n+b'\0'+END], 32767) for n in (16, 17, 20)]
    out += [file([on+b'\0\xff\x06\x01a\0\x3c\0\0'+END]), file([b'\0\x3c\x40\0'+END])]
    out += [file([on+b'\x01\x3c\0'*n+b'\0'+END]) for n in (64996, 64997, 64998, 64999, 65000, 65001, 65010)]
    out += [file([b'\0'+END]), file([b'']), file([on]), file([on+b'\0'+END+b'\0'])]
    return out
