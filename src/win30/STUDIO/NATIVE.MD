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
| Sound | The published `SOUND.DRV`, launchers and `MIDIMAP.DRV`; `RAWCLK.DLL`, `MIDICLK.DLL` and `MCITNDY.DLL` of this kit |

IBM PC DOS 3.20 always takes the timer interrupt for itself, and the launchers refuse that. A 15-byte test
program gave the interrupt back to the ROM. Tandy's own MS-DOS does not need this.

## The programs check themselves

`BUILD.PY --test` builds each program from the same source with a built-in test. It presses the real
buttons and asks the real sound driver what is on.

| Program | Checks | Passed in |
| --- | ---: | --- |
| Beats Lab | 57 | 160x200x16, 320x200x16, 320x200x4, 640x200x4 |
| Effects Lab | 41 | all five modes |
| Winamp | 36 | all five modes |
| MML Fiddle | 25 | all five modes |
| Mini Piano | 24 | all five modes |
| JoyMIDI | 38 | all five modes |
| MiniMIDI | 28 | all five modes |

Beats Lab's test build is about 2 KB too big for the memory that is free at 640x200x2, so it did not start
there. The program itself fits and was played there, as in every other mode.

What the checks cover: play, pause, stop and Esc; another program that has the sound; a driver that fails
in the middle; leaving the window while it plays; closing while it plays; damaged, missing and oversized
files; saving; every program ends with no voice on and no owner left.

Beats, Effects, Winamp and Fiddle also save while the disk is full: a file takes every free byte of it
([TESTDISK.H](TESTDISK.H)). Each has to report the failure, keep the old file byte for byte, and save again
once there is room. Winamp must leave no temporary file behind and must repair a save that was interrupted
between its two renames. Its first version failed this test: it emptied `WINAMP.M3U` before writing and
deleted it when the disk was full.

MiniMIDI has to bring back the instruments of the beginning when it moves back or repeats. Its first version
kept the later ones and failed both checks.

Winamp reads song lists from other programs: full paths shorter than the kit's own folder, a song called
`#1.MID`, comments, and a last line without an end. Its first version failed five of these seven checks.
Fiddle shows its longest hint in the 158 pixels of the narrowest screen, and every dot of every letter has to
be there. Hints longer than 190 pixels used to vanish, and 158 to 190 pixels lost their end; now they take
two rows.

GitHub cannot run any of this: Windows 3.0 and Microsoft C are not ours to hand out. It does run
[HOSTTEST.C](HOSTTEST.C), which checks the list reader and the line breaks, and [NATIVE.PY](NATIVE.PY). That one
compares the sources with [NATIVE.JSN](NATIVE.JSN), the record of the runs on this page, and fails when anything
changed after them. It cannot prove that the runs took place.

Beats Lab's engine files are compiled for size now instead of without optimization. The first 1,500 output
bursts of each of the six demos give the same checksum either way.

## The new MIDI driver against the published one

[CHECK.PY](MIDI/BENCH/CHECK.PY) builds both as DOS programs, with stand-ins for Windows and a clock that is
only a counter, and compares them. The reference is the published source with the two corrections that the
script lists. Result on December 29, 2026:

| | |
| --- | --- |
| 853 files opened, more than half of them broken or at a limit | the same ones refused, the same length and number of events |
| 91 songs, with the speaker free and taken, in memory, in pieces and from disk | every one of about 80,000 changes of a tone, the noise or the speaker is there, at the same clock cycle; both players report the end of every song at its full length |
| 25 songs, most of them 70 seconds long, without service for 40 seconds from the fifth on, in memory and from disk | each falls silent once, goes on where it stopped, has every later change in time, and plays to its end; the published driver gives up 13 of them |
| 120 runs of random live calls to `MIDICLK.DLL`, 577,000 calls | the same answers, status blocks and 137,756 sound states |
| 80 runs of random calls to `RAWCLK.DLL`, 865,000 calls | the same 952,355 bytes to the chip at the same times |

The test without service was done by hand at first; now it is part of the script. Three drivers damaged on
purpose did not pass it: one that never goes on, one that loses the state that was waiting, and one that ends a
second early after a gap.

On genuine Windows 3.0, on the emulated 4.77 MHz machine below: a song of 48 KB with 14 tracks plays to its
end in step with the 7.16 MHz recording. With menus, the Add dialog, minimizing and restoring from the fourth
second on, Windows did not answer for up to 15 seconds at a time; the music paused once or a few times and
went on. A song whose first event comes 5 ms after its start: the published kit plays 0.06 seconds of it and
says "The song could not go on", this one plays it to the end.

## Played with keys and mouse

Every program was started from the packed kit in every mode (35 sessions), with `GO` for Beats, Effects and
Winamp and from Windows for the others. Each played, drew correctly and closed. The
[pictures](../../../docs/SHOTS/STUDIO) come from these sessions.

## Sound

* Winamp, all of `DEMO.MID` on the emulated 8088, published kit against this one: the spectra match 0.950 at
  4.77 and 0.934 at 7.16 MHz, without any shift in time. The published one against itself at the other
  speed: 0.947. The noise is never the same twice.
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
