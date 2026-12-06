<p align="center">
  <img src="docs/preview.png" alt="ECHO — Native Windows Per-App Audio Mixer, Auto-Ducker & Mic Sentinel" width="880" />
</p>

<h1 align="center">ECHO</h1>

<p align="center">
  <strong>Native Windows Per-App Audio Mixer, Smart Auto-Ducker &amp; Mic Sentinel</strong><br/>
  Live per-app WASAPI mixing, automatic media ducking during voice calls, and an always-visible floating mic status pill with global mute hotkey — in a single ~680 KB C++17 / Direct2D executable with zero external dependencies.
</p>

<p align="center">
  <a href="https://github.com/qu3zel/ECHO/releases/latest"><img src="https://img.shields.io/github/v/release/qu3zel/ECHO?style=flat-square&color=38bdf8" alt="Latest Release"/></a>
  <img src="https://img.shields.io/badge/C%2B%2B17-WASAPI%20%2B%20Direct2D-121823?style=flat-square&logo=cplusplus&logoColor=38bdf8" alt="C++17 WASAPI Direct2D"/>
  <img src="https://img.shields.io/badge/Dependencies-Zero-22c55e?style=flat-square" alt="Zero Dependencies"/>
  <img src="https://img.shields.io/badge/Platform-Windows%2010%20%2F%2011-2dd4bf?style=flat-square" alt="Windows 10/11"/>
</p>

---

## Why ECHO?

Every day on Windows, people run into three tiny audio headaches:
1. *"Wait — am I muted on Discord/Zoom right now?!"*
2. Constantly alt-tabbing to lower Spotify/YouTube whenever someone starts speaking in voice chat.
3. Windows forgetting your carefully tuned per-app volumes after updates or restarts.

**ECHO** solves all three natively via the **Windows Core Audio (WASAPI) COM API** — no Electron, no .NET runtime, no virtual audio drivers, and under 700 KB total.

## Key Features

- **Mic Sentinel & Floating Status Pill:**
  - Always-on-top, non-stealing (`WS_EX_NOACTIVATE`) draggable capsule displaying live **MIC LIVE** (with 4-bar real-time input meter) or **MIC MUTED** status across games, meetings, and desktops.
  - Global hard-mute hotkey (`Ctrl+Alt+M`, `Ctrl+Shift+M`, `Alt+M`, or `F9`) that toggles hardware/WASAPI microphone mute from anywhere.
- **Smart Auto-Ducker:**
  - Tag apps in one click as **`PRIORITY`** (Discord, Teams, Zoom, OBS, Slack), **`DUCK`** (Spotify, Chrome, Edge, Firefox, VLC), or **`NORMAL`**.
  - Whenever a Priority app produces voice audio, Duckable media smoothly ramps down to your chosen target level (`10%–70%`) and gently fades back to its exact original volume after a brief hold — and automatically restores all volumes on exit.
- **Live Per-App WASAPI Mixer & Remembered Volumes:**
  - Groups multi-process browser tabs cleanly, extracts real app icons, displays real-time peak meters, smooth interactive sliders, per-app Mute, and one-click **Pin Vol** so ECHO restores your preferred volume automatically.
- **Master Output Monitor & System Tray:**
  - Hot-plug aware default speaker & microphone monitoring, Master Output slider + mute, single-instance guard, and quiet System Tray operation with a quick right-click control menu.
- **Tactile Hardware Mixing Console UI & Monitor-Hz Ballistic Meters:** Inspired by Dieter Rams / analog studio racks (matte powder-coated charcoal `#141517`, Braun signal orange `#E86A2C`, phosphor mint `#34C77B`, warm brass `#C8A252`). Features a 3-module top hardware rack (`Mic Sentinel`, `Auto-Ducker`, `Master Bus`) above real **vertical channel fader strips** with engraved scale ticks, machined fader caps, and 16-segment vertical LED VU meters with gravity peak-hold — all animated via **DWM VSync monitor-Hz pacing** (60–360 Hz, 0% CPU when idle), Per-Monitor V2 DPI scaling (**80%–130%**), instant **TR/EN** switching, and a 4-step Quick Tour (`?`).
- **Headless CLI:**
  ```powershell
  ECHO.exe                         # Launch GUI + Mic Sentinel + System Tray
  ECHO.exe --toggle-mic            # Toggle default microphone mute from scripts/Stream Deck
  ECHO.exe --selftest build        # Run full automated self-test suite
  ```

## Download

Grab the portable standalone executable from [**Releases**](https://github.com/qu3zel/ECHO/releases/latest) — no installer or runtime needed.

## Building from Source

Requires **MSVC (Visual Studio Build Tools)** or **MinGW-w64 (`g++` + `windres`)**:

```bat
build.bat          :: Builds standalone build\ECHO.exe
build.bat test     :: Builds and runs the --selftest suite
```

Or with CMake:

```powershell
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

## Architecture & Master Prompt

- Want to study or rebuild ECHO from scratch? See the complete specification in [`PROMPT.md`](PROMPT.md).
- Zero third-party libraries: links strictly against standard Windows system DLLs (`d2d1`, `dwrite`, `dwmapi`, `windowscodecs`, `ole32`, `shell32`, `user32`, `gdi32`, `kernel32`) and UCRT.

## License

MIT License — feel free to use, modify, and distribute.
