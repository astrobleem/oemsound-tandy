# Downloads

**New: [STUDIO.ZIP](https://raw.githubusercontent.com/astrobleem/oemsound-tandy/main/artifacts/win30/STUDIO.ZIP)**, all seven programs in one folder with a new, much faster look for
every Windows XT screen. [Guide and pictures](../src/win30/STUDIO/README.MD).

For the earlier authoring suite, start with **[BEATSFX.ZIP](https://raw.githubusercontent.com/astrobleem/oemsound-tandy/main/artifacts/win30/BEATSFX.ZIP)**:
current Beats Lab, Effects Lab and MML Fiddle, with shared Setup and source.

For just the driver and music player, choose **[TWSETUP.EXE — native DOS Setup](https://raw.githubusercontent.com/astrobleem/oemsound-tandy/main/artifacts/win30/TWSETUP.EXE)**.
It installs the shared Windows sound driver, Winamp and the required helpers.
[Installation instructions](INSTALL.MD).

| Download | What you get |
| --- | --- |
| [STUDIO.ZIP](https://raw.githubusercontent.com/astrobleem/oemsound-tandy/main/artifacts/win30/STUDIO.ZIP) | The Sound Studio: Beats Lab, Effects Lab, Winamp, Fiddle, Mini Piano, JoyMIDI and MiniMIDI with new windows, a demo tune, shared Setup and source. Extract `STUDIO`, then `GO` from DOS lists the programs. |
| [TWSETUP.EXE](https://raw.githubusercontent.com/astrobleem/oemsound-tandy/main/artifacts/win30/TWSETUP.EXE) | The self-contained DOS installer. Run `TWSETUP`, then `C:\WINAMP\GO`. |
| [TWXT2.ZIP](https://github.com/astrobleem/oemdisplay-tandy/releases/download/windows-xt/TWXT2.ZIP) | The same driver/player as an expanded kit, with original example songs and source. Extract `TWXT2` and run its `SETUP.EXE`. |
| [BEATSFX.ZIP](https://raw.githubusercontent.com/astrobleem/oemsound-tandy/main/artifacts/win30/BEATSFX.ZIP) | Beats Lab with Effects Lab patch import, per-step FX and embedded songs, plus Effects Lab, Fiddle, shared Setup and source. Extract `BEATSFX`, run its `TWSETUP`, then `GO` from DOS. |
| [MML3AUTH.ZIP](https://github.com/astrobleem/oemdisplay-tandy/releases/download/windows-xt/MML3AUTH.ZIP) | Earlier Beats/Fiddle note-pattern kit. For the current editor with imported Effects patches, choose BEATSFX.ZIP. |
| [PITEXPR.ZIP](https://github.com/astrobleem/oemdisplay-tandy/releases/download/windows-xt/PITEXPR.ZIP) | Mini Piano, JoyMIDI and MiniMIDI, plus the earlier note-pattern Beats editor and shared Setup. Use BEATSFX.ZIP for the current Beats editor. |
| [EFFECTS.ZIP](https://raw.githubusercontent.com/astrobleem/oemsound-tandy/main/artifacts/win30/EFFECTS.ZIP) | Effects Lab with PSG/speaker patches, C export and shared Setup. Extract `EFFECTS`, then follow its `GO C:\WINDOWS` instructions. |
| [PITDOS.ZIP](https://github.com/astrobleem/oemdisplay-tandy/releases/download/windows-xt/PITDOS.ZIP) | A separate DOS sound test. Extract it, change to its folder and run `PSGTEST` or `PSGTEST /pit`. Windows is not needed. |

The Windows apps share one installed `SOUND.DRV`. Keep each kit's app-local
support files together; there is no different driver to select. Restart Windows before switching from an older kit.
[Requirements](../README.md#requirements) · [App controls and launch paths](APPS.MD)

## Buddy Holly tiny video players

These separate players run actual frame video with synthesized music.
Windows 3.0 real mode fits the 160x100 16-color CGA desktop; DOS supports
CGA, Tandy graphics and text fallbacks. Sound and display choices are independent.

| Download | What you get |
| --- | --- |
| [WINPLAY.ZIP](https://raw.githubusercontent.com/astrobleem/oemsound-tandy/main/examples/BUDDY/WINPLAY.ZIP) | Windows player, one-voice speaker arrangement, Tandy-compatible PSG mapper, optional faster speaker clock, wallpaper and fresh-directory DOS installer. |
| [DOSPLAY.ZIP](https://raw.githubusercontent.com/astrobleem/oemsound-tandy/main/examples/BUDDY/DOSPLAY.ZIP) | Standalone DOS player with speaker, PSG or silent output, and high/low-resolution video. Use LOWRES on an original-speed CGA 8088. |
| [WINSRC.ZIP](https://raw.githubusercontent.com/astrobleem/oemsound-tandy/main/examples/BUDDY/WINSRC.ZIP) | Corresponding Windows source with the current broker inputs and license notices. DOS source is in the repository. |

[Install and controls](../examples/BUDDY/README.TXT) -
[Windows guide](../examples/BUDDY/WIN30/README.TXT) -
[DOS guide](../examples/BUDDY/DOS/README.TXT) -
[Paired release and checksums](https://github.com/astrobleem/oemsound-tandy/releases/tag/buddy-2026.10.28)

The Buddy installer uses a new app folder and leaves system/INI/boot files
alone. Auto uses recognized Tandy ROM hardware or falls back to PC speaker;
select PSG explicitly for a configured compatible C0 sound card. AdLib and
General MIDI are not implemented. Read the guides for fast-clock prerequisites,
attribution and emulator qualification limits.

Source and component notices are included. [Developer documentation](DEVELOP.MD)
keeps build instructions and versioned evidence separate from installation.
