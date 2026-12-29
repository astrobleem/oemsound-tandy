# What was tested

On December 29, 2026 all seven Studio programs ran on genuine Windows 3.0 in real mode, in all five
Windows XT screen modes. The computers were emulated Tandys, not a real one: **how it sounds, how fast it
is and how a joystick feels on a physical EX or HX is still to be tried.**

The programs were the ones in `artifacts/win30/STUDIO.ZIP`. Their sizes, checksums and sources are in
`BUILD.JSN` inside `SOURCE.ZIP`, and `PACK.PY --verify` compares all of it with this repository.

## The setup

| | |
| --- | --- |
| Emulator | DOSBox-X 2024.03.01, `machine=tandy`, 8086 with prefetch, no coprocessor, 60,000 cycles per millisecond |
| Memory | 640 KB, no EMS, XMS or UMB |
| DOS and Windows | IBM PC DOS 3.20, Windows 3.00 in real mode |
| Screen | The Windows XT drivers for 160x200x16, 320x200x16, 320x200x4, 640x200x4 and 640x200x2; Windows XT Start as the shell |
| Sound | The published `SOUND.DRV`, launchers, `RAWCLK.DLL`, `MIDICLK.DLL`, `MCITNDY.DLL` and `MIDIMAP.DRV` |

IBM PC DOS 3.20 always takes the timer interrupt for itself, and the launchers refuse that. A 15-byte test
program gave the interrupt back to the ROM. Tandy's own MS-DOS does not need this.

## The programs check themselves

`BUILD.PY --test` builds each program from the same source with a built-in test. It presses the real
buttons and asks the real sound driver what is on.

| Program | Checks | Passed in |
| --- | ---: | --- |
| Beats Lab | 53 | 160x200x16, 320x200x16, 320x200x4, 640x200x4 |
| Effects Lab | 37 | all five modes |
| Winamp | 19 | all five modes |
| MML Fiddle | 21 | all five modes |
| Mini Piano | 24 | all five modes |
| JoyMIDI | 38 | all five modes |
| MiniMIDI | 26 | all five modes |

Beats Lab's test build is about 2 KB too big for the memory that is free at 640x200x2, so it did not start
there. The program itself fits and was played there, as in every other mode.

What the checks cover: play, pause, stop and Esc; another program that has the sound; a driver that fails
in the middle; leaving the window while it plays; closing while it plays; damaged, missing and oversized
files; saving, and that a failed save keeps the old file; every program ends with no voice on and no owner
left.

Beats Lab's engine files are compiled for size now instead of without optimization. The first 1,500 output
bursts of each of the six demos give the same checksum either way.

## Played with keys and mouse

Every program was started from the packed kit in every mode (35 sessions), with `GO` for Beats, Effects and
Winamp and from Windows for the others. Each played, drew correctly and closed. The
[pictures](../../../docs/SHOTS/STUDIO) come from these sessions.

## Sound

* Winamp, the same MIDI song, old player against new: the spectra match 0.983 and 0.992. The old player
  against itself: 0.986.
* A small MOD and a compressed VGM (VGZ), made for the test, play too, and the next song follows by itself.
* Winamp's recording is digital silence while it is paused and after it is stopped.
* MiniMIDI plays all 66 lead notes of `DEMO.MID`, 8 of 10 within about 50 ms of their place. Windows' own
  timer ticks every 55 ms.

## On an 8088 that counts cycles

[MartyPC](https://github.com/dbalsom/martypc) emulates the 8088 cycle by cycle. Its core ran the same hard
disk as a Tandy 1000 at 4.77 and 7.16 MHz, with a free BIOS instead of Tandy's. The times in the
[guide](README.MD#faster-in-numbers) come from there: seconds until the screen is still, or until the sound
chip is first heard. They are good for comparing old with new, and no promise for a real Tandy.

* JoyMIDI was played there through the emulated game port at both speeds: set-up, notes, volume, second
  button, exit, and the set-up saved.
* `DEMO.MID` at 4.77 MHz: the published MiniMIDI stopped after 25 of 30 seconds with "Timing stalled". The
  new one plays it to the end.

## Not tested

A physical Tandy, a real joystick, long MOD and VGZ songs in the new Winamp (its decoders are the published
source), and installing with `TWSETUP`, which is the published file.
