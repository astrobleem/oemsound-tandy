@ECHO OFF
REM Tandy Sound Studio: start a program from DOS. Windows is in C:\WINDOWS, or
REM name its folder: GO BEATS C:\WIN30
IF "%1"=="" GOTO LIST
FOR %%A IN (BEATS beats Beats) DO IF "%1"=="%%A" GOTO BEATS
FOR %%A IN (EFFECTS effects Effects FX fx) DO IF "%1"=="%%A" GOTO EFFECTS
FOR %%A IN (WINAMP winamp Winamp) DO IF "%1"=="%%A" GOTO WINAMP
:LIST
ECHO.
ECHO   GO BEATS      Beats Lab
ECHO   GO EFFECTS    Effects Lab
ECHO   GO WINAMP     Winamp
ECHO.
ECHO   These run in Windows with File, Run:
ECHO   MMLFIDL.EXE   MML Fiddle
ECHO   MINIPIAN.EXE  Mini Piano
ECHO   JOYMIDI.EXE   JoyMIDI
ECHO   MINIMIDI.EXE  MiniMIDI
ECHO.
ECHO   The first time on this computer: TWSETUP
GOTO END
:BEATS
IF "%2"=="" BTSTART C:\WINDOWS
IF NOT "%2"=="" BTSTART %2
GOTO END
:EFFECTS
IF "%2"=="" FXSTART C:\WINDOWS
IF NOT "%2"=="" FXSTART %2
GOTO END
:WINAMP
IF "%2"=="" TPLAY C:\WINDOWS
IF NOT "%2"=="" TPLAY %2
:END
