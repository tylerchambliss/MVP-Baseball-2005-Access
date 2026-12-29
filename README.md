# MVP Baseball 2005 Access

Play the original USA Xbox edition of **MVP Baseball 2005** natively on Windows with blind accessibility features powered by the **Prism Speech Library** (NVDA, JAWS, ZoomText, Windows OneCore, UI Automation, and SAPI5), spoken screens and game state summaries, controller Accessibility Mode, and stereo audio cues for pitching, batting, and fielding.

> **Bring your own game files.** This repository and its installers **do not** include any copyrighted ROMs, ISOs, `default.xbe`, extracted assets, or generated game code. You must supply your own legally acquired USA Original Xbox copy of MVP Baseball 2005 (Title ID `0x45410056`).

## Requirements

- 64-bit Windows 10 or 11 with Direct3D 12 and .NET Framework 4.8.
- Your own USA Original Xbox copy of **MVP Baseball 2005** (`.iso` / `.xiso` disc image or extracted folder containing `default.xbe`).
- A screen reader such as **NVDA** or **JAWS**.
- An Xbox-compatible controller. **PlayStation** (DualShock 3/4, DualSense), **Nintendo Switch** (Pro Controller and Joy-Con), and **GameCube** controllers also work natively through SDL3 HIDAPI and the MVP05-Plus base. On Nintendo Switch controllers, the **bottom face button (Switch B)** maps to **Xbox A** (confirm / swing), and the **right face button (Switch A)** maps to **Xbox B** (back / cancel). Stereo headphones are strongly recommended for directional audio cues.

## Installation

1. Run **MVP.2005.Access.Setup.exe**.
2. Press **Alt+B** to select your USA Xbox MVP Baseball 2005 `.iso` image (or **Alt+F** for an extracted folder containing `default.xbe`).
3. Press **Alt+N** to change the destination folder if needed.
4. Press **Alt+I** to verify Title ID `0x45410056`, extract your assets locally, copy the accessibility runtime and guides, and build locally.
5. Press **Alt+S** at any time to review status output.
6. Start your screen reader, connect your controller, and run **Play MVP 2005.exe**.

You can also validate an ISO from the command line:

```powershell
MVP.2005.Access.Setup.exe --verify-iso "path\to\MVP Baseball 2005 (USA).iso"
```

## First Controls

### Keyboard Shortcuts
- **F1**: Repeat the last spoken message.
- **F2**: Stop speech immediately (`Shift+F2` toggles mute).
- **F3 / Shift+F3**: Browse speech history (last 50 entries).
- **F5**: Read the current screen (menus) or full live game summary (gameplay).
- **F6 / Shift+F6**: Repeat the latest notification / browse notification history (last 50 entries).
- **Shift+F7**: Toggle batting audio cues.
- **Shift+F8**: Toggle pitching strike-zone and meter audio cues.
- **Shift+F9**: Toggle fielding and baserunning directional cues.
- **Shift+F10**: Play a full sequential demonstration of all stereo audio cues.
- **Shift+F11**: Toggle Accessibility Hints Mode (spoken gameplay guidance).
- **F12**: Context-sensitive help (includes active screen button legend).
- **S / C / B / M / E / P / H** (when a controller is connected during gameplay): Score & inning, count & outs, bases, batter/pitcher matchup, pitcher stamina, pitch info (with stamina), and phase controls help.
- **Ctrl+Shift+F12**: Save a PNG screenshot.
- **Ctrl+Shift+F3**: Developer thread dump.
- **Esc**: Safe quit confirmation prompt.

### Controller Accessibility Mode
Hold **View (Back)** for half a second until you hear a rising chime and "Accessibility":
- **X**: Repeat last speech.
- **A**: Read current screen or live game summary.
- **Y**: Context-sensitive help.
- **D-pad Left / Right**: Step through speech history.
- **D-pad Up / Down**: Read pitcher stamina / read pitch info (with stamina).
- **LB**: Read batter and pitcher matchup (with stamina).
- **RB**: Read score and inning.
- **RT / LT**: Repeat / browse notifications.
- **Menu (Start)**: Open the spoken Accessibility Settings menu (Up/Down choose, A toggles, B closes).
- **Tap View (Back)**: Exit Accessibility Mode ("Game controls").

## Key Accessibility Features (v1.0.0)

- **Full Menu & Dialog Speech:** Speaks menus, grids, popups, team/uniform/stadium select, pause menus, bullpen, substitutions, franchise menus, and umpire/manager argument meter feedback through NVDA, JAWS, ZoomText, Windows OneCore, UI Automation, or SAPI5.
- **Smooth Strike-Zone Pitch Aiming:** Anti-twitch smoothed aiming maps `0–95%` stick deflection to the strike zone and `95–100%` to the outside ball rim, with stereo pan/pitch cues and spoken zone hints.
- **3-Beat Pitch Meter Return:** Rising power tone, peak bell, 3-beat accuracy return with zero-drop tap capture, sweet-spot chime, and spoken lock/timing feedback (`Perfect!`, `Green!`, `Early.`, `Late.`).
- **Physics-Locked 3-Beat Batting:** Even `1 – 2 – bell` metronome locked to real ball flight time, optional slow-motion pitching and batting (`access_slow_pitch = true`), zero-drop quick-tap button latching (prevents accidental slow-mo check-swing aborts), and post-pitch timing feedback (`Early swing.` / `Late swing.`).
- **Fielding Radar & Accessibility Hints Mode (`Shift+F11`):** Stereo 3D ball-in-play radar pings, fielded chime, automatic play-by-play callouts, low-stamina pitcher fatigue alerts (`50%`, `35%`, `25%`, `15%`), and spoken throw/baserunning hints.
- **Settings (`mvp05-settings.toml`):** Configure `access_enabled`, `access_hints_mode`, `access_pitch_cues`, `access_batting_cues`, `access_slow_pitch`, `access_fielding_cues`, `access_auto_announce`, `access_cue_volume`, and `access_log`.

See `guides/Accessibility_Guide.html`, `guides/Accessibility_Guide.txt`, and `guides/Controls_Reference.txt` for full details.

## Building from Source

```powershell
# 1. Extract your own USA Xbox ISO into assets\ (gitignored)
# 2. Build the native executable (requires VS 2022 Build Tools, LLVM Clang, CMake, Ninja):
cmake --preset release
cmake --build --preset release --target MVP05

# 3. Build the clean, copyright-free BYO-ISO installer/launcher package into dist\:
powershell -ExecutionPolicy Bypass -File tools\Build-Installer-Package.ps1
```

## Legal & Open-Source Attribution

This is an unofficial, independent accessibility project not affiliated with or endorsed by EA or Microsoft. Built on:

- [XboxXBERecomp](https://github.com/TGP482/XboxXBERecomp) by **TGP482** (MIT License)
- [MVP-Baseball-2005-XBERecomp](https://github.com/maddog847/MVP-Baseball-2005-XBERecomp) by **maddog847**
- [MVP05-Plus](https://github.com/spy-jam/MVP05-Plus) by **spy_jam**
- [Prism Speech Library](https://github.com/ethindp/prism) by **Matthew Duffell-Hoffman (ethindp)** (MPL-2.0)
- Accessibility ergonomics and BYO-ISO installer workflow modeled after [NFL 2K5 Access](https://github.com/PawsTogetherGaming/NFL-2K5-Access) by **Paws Together Gaming**
