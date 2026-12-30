# Tandy Sound Studio

Seven music programs for Windows 3.0 on the Tandy 1000 EX and HX, in one look and one folder.
They do what Beats Lab, Effects Lab, Winamp, Fiddle, Mini Piano, JoyMIDI and MiniMIDI always did
and sound the same, but they draw much faster and fit every Windows XT screen. Winamp starts a MIDI
song in seconds instead of half a minute or more.

[Download STUDIO.ZIP](https://raw.githubusercontent.com/astrobleem/oemsound-tandy/main/artifacts/win30/STUDIO.ZIP) ·
[What was tested](NATIVE.MD) · [All downloads](../../../docs/DOWNLOADS.MD)

<p align="center">
  <img src="../../../docs/SHOTS/STUDIO/STUDIO.GIF" width="992" alt="Six of the programs at work: Beats Lab runs through a loop while Winamp, MiniMIDI, Effects Lab, Mini Piano and JoyMIDI play">
</p>

## Start

1. Copy the whole `STUDIO` folder to the Tandy, for example to `C:\STUDIO`.
2. No Tandy sound driver yet? Leave Windows and run `TWSETUP` in that folder, once.
3. From DOS, in the folder: `GO BEATS`, `GO EFFECTS` or `GO WINAMP`. If Windows is somewhere else,
   add its folder: `GO BEATS C:\WIN30`. `GO` alone lists everything.
4. The other four run in any Windows session with **File, Run**: `C:\STUDIO\MMLFIDL.EXE`,
   `MINIPIAN.EXE`, `JOYMIDI.EXE` and `MINIMIDI.EXE`.

**F1** shows the keys of each program and **Esc** is always silence. One program at a time can have
the sound. Coming from an older sound kit? Leave Windows once first, so that it doesn't go on with
the older sound files.

## The programs

| | |
| --- | --- |
| <img src="../../../docs/SHOTS/STUDIO/BEATS.PNG" width="320" alt="Beats Lab"> | **Beats Lab.** Eight steps, three tones, drums and the PC speaker. Click or drag over the grid, choose a demo from the menu, mute a lane, take back a mistake. The lamps fill while a song is being prepared, then follow the beat. Opens and saves `.BTS`, imports `.FXP` effects, exports MML. |
| <img src="../../../docs/SHOTS/STUDIO/EFFECTS.PNG" width="320" alt="Effects Lab with the Laser preset"> | **Effects Lab.** Eleven sliders and a picture of the sound's pitch and loudness that changes as you turn them. Five presets, Random and Mutate for happy accidents, undo, and export as a C header for libtandy. |
| <img src="../../../docs/SHOTS/STUDIO/WINAMP.PNG" width="320" alt="Winamp playing the demo tune with four level meters"> | **Winamp.** MIDI, VGM, VGZ, MOD, TND and SND. The four meters show what the three tones and the noise really play. It goes on to the next song by itself, repeats the list, adds a whole folder at once and keeps the list in `WINAMP.M3U`. |
| <img src="../../../docs/SHOTS/STUDIO/FIDDLE.PNG" width="320" alt="MML Fiddle playing a score, with lamps for the parts A, B, C, N and P"> | **MML Fiddle.** Music as text. The lamps show which parts sound; a click on one jumps to its lines. The Insert menu types the words for you, F1 explains them, and a mistake is selected with the reason below. |
| <img src="../../../docs/SHOTS/STUDIO/PIANO.PNG" width="320" alt="Mini Piano with a C major chord held"> | **Mini Piano.** Big keys that light up, eight sounds, the name of the chord you hold, a small tape recorder, and a fourth note on the PC speaker. |
| <img src="../../../docs/SHOTS/STUDIO/JOYMIDI.PNG" width="320" alt="JoyMIDI: the dot shows the stick on a pad of notes"> | **JoyMIDI.** Sideways chooses the note, up is louder, the button plays. Set-up takes two steps and is remembered. Major, minor, five-note and blues scales keep it in tune. No joystick? Arrows and Space, or the mouse, play the same pad. |
| <img src="../../../docs/SHOTS/STUDIO/MINIMIDI.PNG" width="320" alt="MiniMIDI: sixteen channel lamps, and the notes that each voice of the chip plays"> | **MiniMIDI.** Look inside a MIDI file: a lamp for every channel, and the note that each voice of the chip has right now. Click a channel to switch it off, right-click to hear it alone. Pause, jump, repeat. Notes too low or high for the chip move by octaves instead of being dropped. |

All of it works at 160x200, 320x200 and 640x200, in 2, 4 and 16 colors:

<p align="center"><img src="../../../docs/SHOTS/STUDIO/MODES.PNG" width="960" alt="Beats Lab, Winamp, JoyMIDI and MiniMIDI in five Tandy screen modes"></p>

## Faster, in numbers

Measured on [MartyPC](https://github.com/dbalsom/martypc), an emulator that counts 8088 cycles, with
a Tandy 1000 at 320x200x16. **These are emulator times, not a physical Tandy.** The old column is the
published kit on the same emulated machine.

| | 7.16 MHz: before | now | 4.77 MHz: before | now |
| --- | ---: | ---: | ---: | ---: |
| Beats Lab: move to another step | 10 s | 0.1 to 0.2 s | 14 to 21 s | 0.1 to 1.3 s |
| Beats Lab: next demo | 9 to 11 s | 0.9 to 1.0 s | 16 to 24 s | 1.2 to 1.9 s |
| Beats Lab: Play to the first sound | 7.5 s | 2.2 s | 14.3 s | 3.3 s |
| Beats Lab: show the MML text | 37 s | 5 s | 59 s | 8 s |
| Beats Lab: Windows starts until all is drawn | 56 s | 38 s | 85 s | 53 s |
| Effects Lab: choose another slider | 3.9 s | 0.2 s | | |
| Effects Lab: change a value | 5 to 10 s | 1.0 to 1.4 s | | |
| Fiddle: Play to the first sound | 1.9 s | 0.3 s | 2.8 s | 0.4 s |
| MiniMIDI: Play to the first sound | 5.3 s | 2.7 s | 8.0 s | 4.1 s |
| Winamp: Play to the first sound, `DEMO.MID` (5 KB) | 21 s | 1.7 s | 32 s | 2.7 s |
| Winamp: the same, a song of 48 KB with 14 tracks | 71 s | 3.4 s | 109 s | 5.1 s |

The published Winamp gave up on that last song after 26 seconds of music, even at 7.16 MHz: the
driver could not keep up. Now it plays to the end at 4.77 MHz. Mini Piano was quick already: 0.06 s
from the key to the sound at 7.16 MHz, before and now.

## The MIDI driver

Why was it so slow? It read the whole file once in pieces of 64 bytes to check it. Then it worked out up
to 1,024 sound states, often most of the song, before it played the first one. It had to: a state cost
up to 15 ms of a 7.16 MHz 8088, a busy song needs up to 100 of them per second, and the interrupt that
plays them took another 3 ms each. The long wait only hid that the computer was too slow for it.

The driver in the folder [MIDI](MIDI) makes the same sound with a fraction of the work:

* A song is checked track by track, straight through, and read in one go if there is memory for it.
* Events go from the file directly into the synthesizer. The queue in `MIDICLK.DLL` is only for the
  programs that play live.
* The synthesizer computes a voice only when something about it has changed, and leaves out states that
  nobody could tell from the one before.
* The interrupt sends the chip only what has changed, and takes about a third of the time.
* The first three seconds are ready before the first note. Winamp then uses idle time to build up a
  reserve of more than 20 seconds.

The instruments are untouched: both sound banks are the ones of
[libtandy](https://github.com/astrobleem/libtandy), and `CHECK.PY` below fails if they ever differ.

It also corrects two faults. A song whose first event came 1 to 7 ms after its start stopped at once with
an error. And when Windows was too busy to prepare more music, the song ended with "The song could not go
on"; now it pauses and goes on where it stopped.

## Older kits

[BEATSFX, TWXT2, PITEXPR and EFFECTS](../../../docs/DOWNLOADS.MD) are unchanged and stay available.
Songs, effects and scores go both ways. The launchers, `MIDIMAP.DRV` and Setup are the published files,
byte for byte. `RAWCLK.DLL`, `MIDICLK.DLL` and `MCITNDY.DLL` are new and work with them; the ones in the
older kits stay as they are.

## How it is built

The windows and the MIDI driver are new; the music is not. Every other engine file is compiled from the
place that owns it ([list](BUILD.PY)) and is not copied here. The speed comes from [PANEL.C](PANEL.C): no child
windows, every button is a one-color picture kept in memory and shown with a single BitBlt, and one
small thing is drawn at a time, after the sound has been served.

```
python3 -B src/win30/STUDIO/BUILD.PY --toolchain TOOLS --watcom OW19 --lock EMU.LOCK --out NEWDIR
python3 -B src/win30/STUDIO/BUILD.PY ... --test --out NEWDIR2      programs that check themselves
python3 -B src/win30/STUDIO/PACK.PY --build NEWDIR --out STUDIO.ZIP
python3 -B src/win30/STUDIO/PACK.PY --verify                       needs only Python
python3 -B src/win30/STUDIO/NATIVE.PY --check                      the recorded runs belong to these sources
python3 -B src/win30/STUDIO/MIDI/BENCH/CHECK.PY --toolchain TOOLS --lock EMU.LOCK --out NEWDIR3
```

`CHECK.PY` is for work on the MIDI driver. It builds the published driver and this one as DOS programs
and compares them on hundreds of made-up songs, damaged files and random live calls, down to the moment
at which every tone changes. Its `BENCH.EXE` also tells how long opening, starting and playing a song
takes on an 8088.

After any change to a source, run the self-tests and that comparison again and write them down with
`NATIVE.PY --record`; GitHub refuses the kit otherwise. [HOSTTEST.C](HOSTTEST.C) runs on any computer.

`TOOLS` is a folder with Microsoft C 6, LINK4, MASM and the Windows 3.0 DDK includes; `OW19` is Open
Watcom 1.9, for its resource compiler. `MKFONT.PY` makes the small letters, `MKICON.PY` the icons and
`MKDEMO.PY` the demo tune.

Mini Piano is GPL-3.0-or-later, the panel, small font, dialogs, icons, demo tune and MIDI driver are MIT,
and the engines keep their notices: see [NOTICES.TXT](NOTICES.TXT).
