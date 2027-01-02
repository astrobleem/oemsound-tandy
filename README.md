<p align="center">
  <img src="docs/SHOTS/STUDIO/STUDIO.GIF" width="992" alt="Tandy Sound Studio, moving: Beats Lab runs through a loop while Winamp, MiniMIDI, Effects Lab, Mini Piano and JoyMIDI play">
</p>

<h1 align="center">OEMSound-Tandy</h1>

<p align="center">
  <strong>A complete music studio for Windows 3.0 on a Tandy 1000 EX or HX.</strong><br>
  Seven programs. Three tones, one noise channel and a PC speaker. 640 KB.
</p>

<p align="center">
  <strong><a href="https://raw.githubusercontent.com/astrobleem/oemsound-tandy/main/artifacts/win30/STUDIO.ZIP">Download STUDIO.ZIP</a></strong> ·
  <a href="src/win30/STUDIO/README.MD">Guide</a> ·
  <a href="docs/INSTALL.MD#start-the-sound-studio">Installation</a> ·
  <a href="docs/DOWNLOADS.MD">All downloads</a>
</p>

<p align="center"><em>Dr. DRAM's Tandy music lab. DWA: DAWs With Attitude. Straight Outta LLMompton.</em></p>

The picture shows Windows 3.0 in real mode, running the programs in the download. Every program window is an
unedited recording at its own speed, made one at a time in an emulator that is faster than an EX.
[How fast is it on an 8088?](#fast-on-an-8088)

## Make a beat

<img align="right" src="docs/SHOTS/STUDIO/BEATS.PNG" width="400" alt="Beats Lab playing Effects groove in five colors">

**Beats Lab** gives you eight steps and five lanes: three tones, drums and the PC speaker. Click or
drag over the grid, press **F5**, and it loops until you stop it.

- Six demo songs to play and take apart
- A laser or an explosion on any step
- Songs keep their effects inside one `.BTS` file
- Mute a lane, take back a mistake, export the song as text

<br clear="both">

## Make the sound, too

<img align="right" src="docs/SHOTS/STUDIO/EFFECTS.PNG" width="400" alt="Effects Lab with the Laser preset: a falling pitch curve over a fading loudness curve">

**Effects Lab** has eleven sliders and draws the pitch and loudness of your sound while you turn them.

- Start with **Coin, Laser, Boom, Jump** or **Blip**
- **Random** and **Mutate** for happy accidents
- Drop the result onto a step in Beats Lab
- Or export it as a C header for your own game with
  [libtandy](https://github.com/astrobleem/libtandy)

<br clear="both">

## Just press Play

<img align="right" src="docs/SHOTS/STUDIO/WINAMP.PNG" width="400" alt="Winamp playing the demo tune, with four level meters">

**Winamp** plays MIDI, Tandy VGM and VGZ, MOD, TND and AGI SND. The four meters show what the three
tones and the noise are really doing.

- Add a whole folder at once; the list is kept for next time
- Released binaries: two sets of MIDI instruments, Default and Chamber
- The matching WINLIB30 and optimized Studio source also support Stage and the expanded GM168 Reference bank.
  See [bank selection](https://github.com/astrobleem/libwintandy/blob/main/docs/BANKS.TXT).
  Studio release binaries remain unchanged.
- A MIDI song starts in seconds, not after half a minute

MIDI and MOD are arranged for the chip's voices: square waves, not samples.

<br clear="both">

## Play it, type it, look inside

| | |
| --- | --- |
| <img src="docs/SHOTS/STUDIO/PIANO.PNG" width="370" alt="Mini Piano holding a C major chord"> | <img src="docs/SHOTS/STUDIO/JOYMIDI.PNG" width="370" alt="JoyMIDI: a dot on a pad of notes, G4 sounding"> |
| **Mini Piano.** Eight sounds, a tape recorder, and it names the chord you hold. | **JoyMIDI.** Your joystick is the instrument: sideways is the note, up is louder, and the scale keeps you in tune. |
| <img src="docs/SHOTS/STUDIO/FIDDLE.PNG" width="370" alt="MML Fiddle playing a text score, with lamps for its five parts"> | <img src="docs/SHOTS/STUDIO/MINIMIDI.PNG" width="370" alt="MiniMIDI with sixteen channel lamps and the note of each chip voice"> |
| **MML Fiddle.** Music as text. Lamps show which parts sound, and F1 explains the words. | **MiniMIDI.** See what a MIDI file does, channel by channel. Switch one off or hear it alone. |

## Every Tandy screen

160x200, 320x200 and 640x200, in 2, 4 and 16 colors. The same programs fit all five
[Windows XT](https://github.com/astrobleem/oemdisplay-tandy) modes.

<p align="center">
  <img src="docs/SHOTS/STUDIO/MODES.PNG" width="960" alt="Beats Lab, Winamp, JoyMIDI and MiniMIDI in five Tandy screen modes">
</p>

## Fast on an 8088

The new windows and the new MIDI driver make the same sound with much less work. Measured on
[MartyPC](https://github.com/dbalsom/martypc), an emulator that counts 8088 cycles, as a Tandy 1000 at
7.16 MHz. **A physical EX or HX has not been timed yet.**

| | Earlier kit | Sound Studio |
| --- | ---: | ---: |
| Winamp: Play to the first note, 5 KB MIDI | 21 s | **1.7 s** |
| Winamp: the same, 48 KB MIDI with 14 tracks | 71 s | **3.4 s** |
| Beats Lab: move to another step | 10 s | **0.1 to 0.2 s** |
| Beats Lab: Play to the first note | 7.5 s | **2.2 s** |
| Effects Lab: change a value | 5 to 10 s | **1.0 to 1.4 s** |

[All numbers, 4.77 MHz too, and how it was done](src/win30/STUDIO/README.MD#faster-in-numbers) ·
[What was tested](src/win30/STUDIO/NATIVE.MD)

## Get started

1. Extract **[STUDIO.ZIP](https://raw.githubusercontent.com/astrobleem/oemsound-tandy/main/artifacts/win30/STUDIO.ZIP)**
   and copy the whole `STUDIO` folder to the Tandy.
2. Leave Windows. In that folder, run this in DOS:

   ```dos
   TWSETUP
   GO BEATS
   ```

   `TWSETUP` installs the shared sound driver, once. If Windows isn't in `C:\WINDOWS`, add its folder:
   `GO BEATS C:\WIN30`.
3. Open the **Demos** menu, choose **Effects groove** and press **F5**. **Esc** is always silence.

`GO EFFECTS` and `GO WINAMP` work the same way. Start the other four inside Windows with **File, Run**,
for example `C:\STUDIO\MINIPIAN.EXE`. **F1** shows the keys of every program. One program at a time can
have the sound.

Coming from an earlier kit? Leave Windows once first, so that it doesn't go on with the older sound files.
[Full installation guide](docs/INSTALL.MD)

### Requirements

- **Tandy 1000 EX or HX** with **640 KB** and **DOS 3.0 or later**
- **Windows 3.0 in real mode**, on a screen at least 160 pixels wide.
  [Windows XT](https://github.com/astrobleem/oemdisplay-tandy) has the display drivers in these pictures

Windows 3.1, protected mode and other Tandy or PCjr models are outside the supported scope. IBM PC DOS 3.x
holds the timer that the sound needs; use the Tandy's own MS-DOS.

The programs bring their own MIDI support. They don't add a MIDI device for other Windows software.

## The earlier kits

They are unchanged, still work, and share their songs, effects and scores with the Studio. Their Beats Lab
and Effects Lab need a desktop at least 320 pixels wide.

| | |
| --- | --- |
| [BEATSFX.ZIP](https://raw.githubusercontent.com/astrobleem/oemsound-tandy/main/artifacts/win30/BEATSFX.ZIP) | Beats Lab, Effects Lab and Fiddle · [Beats](src/win30/BEATLAB/README.MD) · [Effects](src/win30/EFFECTS/README.MD) · [MML](src/win30/FIDDLE/README.MD) |
| [TWSETUP.EXE](https://raw.githubusercontent.com/astrobleem/oemsound-tandy/main/artifacts/win30/TWSETUP.EXE) | Just the sound driver and the earlier Winamp · [Player guide](experimental/WINAMP30/README.md) |
| [All downloads](docs/DOWNLOADS.MD) | The instrument kit, DOS sound test, tiny video players and more |

[Launch paths](docs/APPS.MD) · [Supported formats](docs/FORMATS.MD) · [Earlier demos](docs/DEMOS.MD)

## Under the hood

One `SOUND.DRV` brings the Tandy's PSG chip to Windows sounds and alerts, and the programs add the music.
All of it is synthesized; there is no sample bank.

[Source and build guide](docs/DEVELOP.MD) · [Studio source](src/win30/STUDIO) · [License](LICENSE) ·
[Component licensing](docs/DEVELOP.MD#licensing)
