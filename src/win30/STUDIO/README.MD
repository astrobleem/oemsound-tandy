# Tandy Sound Studio

Seven music programs for Windows 3.0 on the Tandy 1000 EX and HX, in one look and one folder.
They do what Beats Lab, Effects Lab, Winamp, Fiddle, Mini Piano, JoyMIDI and MiniMIDI always did,
on the same sound engine, but they draw much faster and fit every Windows XT screen.

[Download STUDIO.ZIP](https://raw.githubusercontent.com/astrobleem/oemsound-tandy/main/artifacts/win30/STUDIO.ZIP) ·
[What was tested](NATIVE.MD) · [All downloads](../../../docs/DOWNLOADS.MD)

<p align="center">
  <img src="../../../docs/SHOTS/STUDIO/BEATS.PNG" width="640" alt="Beats Lab playing Effects groove: five colored lanes of eight steps, with laser, explosion and jump effects among the notes">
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

Mini Piano was quick already: 0.06 s from the key to the sound at 7.16 MHz, before and now. One wait is
left as it was: Winamp's MIDI driver works out the first seconds of a song before the first note, 21
seconds for `DEMO.MID` at 7.16 MHz.

## Older kits

[BEATSFX, TWXT2, PITEXPR and EFFECTS](../../../docs/DOWNLOADS.MD) are unchanged and stay available.
Songs, effects and scores go both ways. No other sound driver is needed: launchers, sound DLLs and
`MIDIMAP.DRV` are the published files, byte for byte.

## How it is built

The windows are new; the music is not. Every engine file is compiled from the place that owns it
([list](BUILD.PY)) and is not copied here. The speed comes from [PANEL.C](PANEL.C): no child
windows, every button is a one-color picture kept in memory and shown with a single BitBlt, and one
small thing is drawn at a time, after the sound has been served.

```
python3 -B src/win30/STUDIO/BUILD.PY --toolchain TOOLS --watcom OW19 --lock EMU.LOCK --out NEWDIR
python3 -B src/win30/STUDIO/BUILD.PY ... --test --out NEWDIR2      programs that check themselves
python3 -B src/win30/STUDIO/PACK.PY --build NEWDIR --out STUDIO.ZIP
python3 -B src/win30/STUDIO/PACK.PY --verify                       needs only Python
```

`TOOLS` is a folder with Microsoft C 6, LINK4, MASM and the Windows 3.0 DDK includes; `OW19` is Open
Watcom 1.9, for its resource compiler. `MKFONT.PY` makes the small letters, `MKICON.PY` the icons and
`MKDEMO.PY` the demo tune.

Mini Piano is GPL-3.0-or-later, the panel, small font, dialogs, icons and demo tune are MIT, and the
engines keep their notices: see [NOTICES.TXT](NOTICES.TXT).
