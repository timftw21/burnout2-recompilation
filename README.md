<div align="center"><img width="128" alt="Burnout2_Recomp_Logo_128_Corrected" src="https://github.com/user-attachments/assets/56cdde6c-ce6f-41a2-913c-63189fa3dbcf" /></div>

# <div align="center">Burnout 2: Point of Impact — Static Recompilation</div>

<p align="center">
  <em>From the creator of the <a href="https://github.com/timftw21/smbd-recompilation">Super Monkey Ball Deluxe</a> and <a href="https://github.com/timftw21/scoobymm-recompilation">Scooby-Doo! Mystery Mayhem</a> recompilations.</em>
</p>

An unofficial version of the original Xbox game for Windows, with experimental
Linux, Steam Deck, and macOS ports, focused on fast gameplay, preserving the original's look
and feel, and a variety of enhancements.

**Linux, Steam Deck, and macOS builds need testing.** Linux and Steam Deck still need gameplay, sound and
performance checks. macOS needs those checks on both
Intel and Apple Silicon.

<i>Still in development: Slowdown, bugs, and crashes are possible. Open an issue if you experience a problem, and
I'll try to respond in a timely manner. This is an independent fan project, unaffiliated with the game's owners.</i>

## AI Disclosure

Yes, AI (Codex) assisted in the development of this project. No, this project was not blindly thrown together.
If you're skeptical, I implore you to try the recompilation for yourself. I take quality control quite seriously!👀

## What's new in 1.20.0

- **Custom music.** Import up to 50,000 songs from one folder. The game splits
  large collections into numbered soundtracks of up to 500 songs each.
- **Audio.** Positional sound, pitch and playback timing more closely match the
  Xbox game. Turn on **Smooth effect changes** in **Audio** to reduce clicks.
- **Draw distance.** The sky keeps its original size and position at 2× and 4×
  while distant scenery stays visible.
- **Graphics and HUD.** The HUD now scales correctly when you change aspect ratio
  during play. Damage amounts follow the camera in Crash mode, and the selected
  car stays visible as the selection screen fades out.
- **Controllers.** The game now detects quick controller swaps and handles
  vibration more accurately.

Coming from a source build? See [Updating between releases](#updating-between-releases)
to keep your saves. Your own USA or European Xbox XISO is required. Game files are not included.

## Screenshots

<table width="100%">
  <tr>
    <td align="center" width="50%">
      <a href="https://raw.githubusercontent.com/timftw21/burnout2-recompilation/main/screenshots/single-player.jpg"><img src="https://raw.githubusercontent.com/timftw21/burnout2-recompilation/main/screenshots/single-player.jpg" alt="Single Player menu" width="100%"></a><br>
      <sub>Single Player menu</sub>
    </td>
    <td align="center" width="50%">
      <a href="https://raw.githubusercontent.com/timftw21/burnout2-recompilation/main/screenshots/driving-lesson.jpg"><img src="https://raw.githubusercontent.com/timftw21/burnout2-recompilation/main/screenshots/driving-lesson.jpg" alt="Driving lesson" width="100%"></a><br>
      <sub>Driving lesson</sub>
    </td>
  </tr>
  <tr>
    <td align="center" width="50%">
      <a href="https://raw.githubusercontent.com/timftw21/burnout2-recompilation/main/screenshots/snowy-track.jpg"><img src="https://raw.githubusercontent.com/timftw21/burnout2-recompilation/main/screenshots/snowy-track.jpg" alt="Police car drifting on a snowy track" width="100%"></a><br>
      <sub>Snowy track</sub>
    </td>
    <td align="center" width="50%">
      <a href="https://raw.githubusercontent.com/timftw21/burnout2-recompilation/main/screenshots/airport-terminal.jpg"><img src="https://raw.githubusercontent.com/timftw21/burnout2-recompilation/main/screenshots/airport-terminal.jpg" alt="Cars at Airport Terminal 1 and 2" width="100%"></a><br>
      <sub>Airport Terminal 1 &amp; 2</sub>
    </td>
  </tr>
</table>

## What happened to the original release?

The original recompilation worked, but its poor performance and growing complexity
led to a fresh start. Its implementation was replaced with a smaller version
focused on speed and simplicity. I couldn't bear to keep the slop version public😅

## Current status

The features below have been validated primarily on Windows. Linux and macOS
support is still being tested.

### What works

- Startup, menus, and many levels/modes.
- Background music, menu sounds and in-game sound effects.
- Creating, saving and loading profiles through the game's Load/Save menu.
- Gamepad and keyboard input.
- Saved settings for display, audio and controls, with frame rate limits from
  60 FPS through **Unlimited**. Gameplay and menus keep normal speed at high frame rates.
- Custom keyboard and controller bindings, and 1×–6× internal resolution.
- Native 16:9, 16:10, 21:9 and 32:9 cameras with the HUD's original proportions
  and edge placement.
- Adjustable camera FOV from 50% to 150%, with the original view at 100%.
- Optional MSAA or FXAA antialiasing and anisotropic filtering up to 16×.
- Optional CRT TV display filter with scanlines, an RGB grille and screen curvature.
- Optional ambient occlusion with adjustable quality and strength.
- Optional Windows HDR output with adjustable image and highlight brightness.
- Up to 100 custom soundtracks in the original Music Selection menu, with a saved
  **Loop Track** option in Music Selection and **Pause → Options**.
- Optional motion blur from the original game.
- Optional intro skipping and 2×/4× draw distance, with detailed traffic and loose
  car parts, plus extended loose-part ground shadows.
- Clean HUD redraws the original low-resolution interface assets with smooth edges.
- Optional fast loading skips loading transitions and frame delays.
- Ten achievements with saved progress and animated unlock notifications.
- Asset replacement mods with saved load order and conflict checks.
- Texture pack installation from Settings and sandboxed Lua 5.5 scripting with
  supported gameplay events.
- Optional automatic muting when the game loses focus.
- Optional Discord Rich Presence with the current game mode, elapsed time and the project's icon.

### What still needs work

- Testing all modes, tracks and saved-game progression.
- Checking sound balance and consistently smooth performance across the whole game.

## Getting started

All platforms require **your own copy of the USA or European Xbox release** as an XISO
disc image. Game files are not included. With the European release, **Game files >
Game language** offers English, French, German, Spanish and Italian; video output stays
NTSC-style 60 Hz.

### Windows x64

You need a 64-bit Windows 10 or 11 PC and a graphics card that supports DirectX 11.

1. Download [Burnout2-Setup.exe](https://github.com/timftw21/burnout2-recompilation/releases/latest/download/Burnout2-Setup.exe)
   and run it.
2. Select your USA or European Xbox XISO disc image (`.iso` or `.xiso`). Full-disc dumps need
   conversion to XISO first. Choose an installation folder; you can keep a copy of
   the image with the game and create a desktop shortcut.
3. Click **Install**. Setup checks your image, installs the game and prepares its
   files. Nothing is downloaded and no build tools are needed.
4. Click **Play game**, or launch it later from the Start menu or desktop shortcut.

The default installation folder is `%LOCALAPPDATA%\Programs\Burnout 2 Recompilation`.
If you do not keep a copy of the image, leave it where it is while playing.
Windows SmartScreen or antivirus software may warn about the unsigned setup
program; the published SHA-256 checksum is beside it on the release page.
Uninstall through Windows **Installed apps**. Saves, settings, achievement
progress, imported music, mods and your original image are kept.
To build the game yourself instead, see [BUILDING.txt](BUILDING.txt).

### Linux x86-64 and Steam Deck

You need a 64-bit distribution with glibc 2.38 or newer (for example Ubuntu
24.04+, Debian 13+, Fedora 39+, Arch Linux or current SteamOS) and a Vulkan 1.4
graphics driver.

1. Download [Burnout2-x86_64.AppImage](https://github.com/timftw21/burnout2-recompilation/releases/latest/download/Burnout2-x86_64.AppImage).
2. Allow it to run: in your file manager open **Properties → Permissions** and
   enable **Allow executing file as program** (or run `chmod +x Burnout2-x86_64.AppImage`).
3. Open it. In **Game files**, click **Browse** next to **Disc image** and
   select your USA or European Xbox XISO. The game prepares its files automatically.
4. Click **Start game**.

Settings, saves, mods and logs are kept in `~/.local/share/burnout2-recompilation`.
Keep the disc image where it is while playing. If your system lacks FUSE, start
the AppImage with `--appimage-extract-and-run`. Linux uses Vulkan through DXVK
Native and runs without Wine. Desktop gameplay, sound and graphics performance
still need testing.

On **Steam Deck**, download the AppImage in Desktop Mode and allow it to run as
above. Add it to Steam with **Add a Non-Steam Game** to play in Gaming Mode;
leave the compatibility-tool override off. Steam Deck support is experimental.

### macOS Apple Silicon and Intel

You need macOS 15 Sequoia or newer and a Mac with a Metal 3 GPU.

1. On an M-series Mac, download [Burnout2-macOS-AppleSilicon.dmg](https://github.com/timftw21/burnout2-recompilation/releases/latest/download/Burnout2-macOS-AppleSilicon.dmg).
   On an Intel Mac, [build from source](BUILDING.txt) for the latest changes.
   The [1.16.0 Intel DMG](https://github.com/timftw21/burnout2-recompilation/releases/download/v1.16.0/Burnout2-macOS-Intel.dmg)
   is still available, but lacks the save fixes from 1.17.1 and later updates.
2. Open it and drag **Burnout 2 Recompilation** to **Applications**.
3. Open the app. The app is not notarized by Apple, so macOS blocks the first
   launch: open **System Settings → Privacy & Security**, click **Open Anyway**
   for Burnout 2 Recompilation and confirm.
4. In **Game files**, click **Browse** next to **Disc image**, select your
   USA or European Xbox XISO, then click **Start game**.

Settings, saves, mods and logs are kept in
`~/Library/Application Support/Burnout 2 Recompilation`. Keep the disc image
where it is while playing. Graphics run through DXMT and Metal, without Wine or
Rosetta. Both architectures still need real gameplay, visual, audio and
performance testing on physical Macs.

Linux and macOS do not support WARP, D3D11 debug layers or hardware memory
watches. Custom music imports require FFmpeg. To build the game yourself on
Linux, Steam Deck or macOS, see [BUILDING.txt](BUILDING.txt).

### Updating between releases

On Windows, close the game and run the newer **Burnout2-Setup.exe**. It selects
your existing installation folder and keeps saves, settings, achievement
progress, imported music and mods. On Linux and macOS, replace the AppImage or
the app with the newer download; your data folder stays as it is.

**Moving from an earlier source build:** close the game, then copy the `data`
and `mods` folders from the folder containing **b2.exe** or **b2** (normally
`build/windows/Release`, `build/linux/Release`, `build/steamdeck/Release` or
`build/macos/Release` in your source folder):

- **Windows:** into a new, empty folder, then run **Burnout2-Setup.exe** and
  choose that folder. Setup keeps the copied saves and settings.
- **Linux and Steam Deck:** into `~/.local/share/burnout2-recompilation`.
- **macOS:** into `~/Library/Application Support/Burnout 2 Recompilation`.

These folders hold your saves (`data/user`), settings and achievements
(`data/local/settings.cfg` and `achievements.cfg`), imported music
(`data/local/custom-music`) and mods. On Linux and macOS, select your disc
image once in **Game files** after copying.

### Game settings

Click **Start game** to play. Press **Esc** to open Settings during play, then
press **Esc** again or click **Return to game** to continue. **Restart game**
starts a new session. Changes save automatically. Hover over a control for details.
**Restore defaults** resets preferences and bindings while keeping file locations,
saves and achievement progress.

- In **Game files**, select your disc image. The game extracts and verifies its
  executable automatically. Click **Import Xbox save…** and select the file named `Profile 1`,
  `Profile 2` or `Profile 3` in your extracted Xbox save folder. The importer
  checks the save and keeps its slot number if available. If that slot is taken,
  it uses another free slot. Open **Load/Save** in the game and choose the
  reported slot. If you imported during play, restart the game first.
- In **General**, choose a **Frame rate limit** or **Unlimited**. Turn on
  **Show frame rate** to see game and display FPS. **Discord Rich Presence**
  is off by default and requires the Discord desktop app.
- In **Audio**, adjust **Master volume** or enable **Mute when the window is inactive**.
  **Smooth effect changes** blends sudden changes over about 17 ms to reduce
  clicks. Leave it off for the original timing.
- Under **Audio → Custom music**, choose a folder and click **Import music**.
  Each import replaces your previous collection and skips subfolders. Your
  original files stay in place. Importing during play restarts the game.
  Choose a soundtrack in **Music Selection**. You can turn on **Loop Track**
  there or in **Pause → Options**.
- In **Graphics**, choose the internal resolution, aspect ratio, field of view,
  V-sync and Windows HDR output.
  Set **Display filter** to **CRT TV** for scanlines, an RGB grille and gentle
  screen curvature. Choose **Off** (the default) to restore the original picture.
  **Field of view** ranges from 50% to 150%. **100%** or **Reset** restores the
  original view. Camera zoom effects are preserved. Changes apply immediately.
  Enable HDR in Windows first. Hover over its controls for brightness guidance.
- In **Enhancements**, adjust draw distance, antialiasing, ambient occlusion and
  texture filtering under **Image quality**. **Visual effects** contains **Clean HUD**
  and **Motion blur**. **Startup and loading** contains **Skip intro splash screens**
  and **Fast load**.
- In **Controls**, select **Keyboard** or **Controller 1–4**, click a binding, then
  press the new control. Each player keeps separate mappings. Esc cancels capture.
- In **Achievements**, view progress, pause tracking or reset your achievements.
- In **Mods**, click **Install texture pack...** and select the folder containing
  `mod.cfg` from the extracted download. The pack is installed
  and enabled automatically. Start or restart the game to apply it. Use the
  **Enabled** switches to choose packs and the arrows to change their order.
  When mods overlap, the lower enabled mod takes priority.
  **Check mods** validates images and reports conflicts.
  Game file mods can still be added through **Open folder**, then **Refresh**.
  Sandboxed Lua scripts can set session FOV, display messages and react to
  supported gameplay events. Test Mod shows a confirmation at startup and your
  finishing position after a race. Executable patches and arbitrary game-memory
  access are unsupported. See [BUILDING.txt](BUILDING.txt).
- In **Diagnostics**, view recent activity, capture frames or record performance.

Press **F9** to start or stop a performance recording. Reports are saved under
`build/captures/performance-*` in the game's folder; include the whole folder
when reporting a slowdown.

### Achievements

Achievements unlock as you play and are shared across game profiles in the same
installation. Progress is saved in `data/local/achievements.cfg` beside the game
executable. Loading an existing save does not immediately award achievements;
previous medals and completions count toward aggregate goals when you next finish
a relevant event.

| Achievement | Requirement |
| --- | --- |
| Crash + Burn | Earn bronze or better on any Crash Zone. |
| See You in Hell | Earn gold on all Crash Zones. |
| Dangerous Driving | Earn gold on all Offensive Driving 101 lessons. |
| You're Winner ! | Earn first place in any race. |
| Copped Cars | Complete Pursuit 1, Pursuit 2, and Pursuit 3 in Championship mode. |
| Burnout Big Leagues | Complete Championship mode. |
| Burnt Out | Complete Custom Series Championship mode. |
| Started in Second Gear | Activate a starting boost. |
| Burnout x Achievement | Achieve a Burnout x 15 or higher. |
| Stay Frosty | Achieve a time of 0:40.00 or faster on Crystal Summit Peak in Time Attack mode. |

## Controls

Connected gamepads work automatically. Keyboard controls are enabled by default.
Remap either in **Settings → Controls**; settings navigation keeps its standard
controls. The default keyboard bindings are:

| Action | Key |
| --- | --- |
| Accelerate | W |
| Brake | S |
| Steer | A / D |
| Move through menus | Arrow keys |
| A button / Confirm | Space |
| B button / Back | Left Shift |
| Black button | R |
| White button | F |
| Start / Pause | Enter |
| Toggle settings | Esc (or F1) |
| Capture frame | F8 |
| Record / save performance | F9 |

**Black** and **White** refer to the original Xbox controller's extra face buttons.
On modern gamepads, Black defaults to **RB / R1** and White to **LB / L1**.

## Resources and credits

The project builds on preserved research from the first recompilation and checks
discoveries against the game's original executable. Original Xbox video screenshots
provide the visual reference.

- [XboxDevWiki](https://xboxdevwiki.net/Kernel) and
  [nxdk](https://github.com/XboxDev/nxdk): Xbox hardware and system interfaces.
- [xemu](https://github.com/xemu-project/xemu) and
  [Cxbx-Reloaded](https://github.com/Cxbx-Reloaded/Cxbx-Reloaded): references for
  graphics, sound and Xbox system behavior.
- [DSP56300 manual](https://www.nxp.com/docs/en/reference-manual/DSP56300FM.pdf) and
  [mborgerson's DSP56300 toolkit](https://github.com/mborgerson/dsp56300): the
  original sound processor and its instructions.
- [SDL3](https://wiki.libsdl.org/SDL3/FrontPage),
  [Dear ImGui](https://github.com/ocornut/imgui) and
  [Zydis](https://github.com/zyantific/zydis): windows, input, audio, settings and
  instruction decoding during the build.
- [Microsoft's Direct3D 11 documentation](https://learn.microsoft.com/en-us/windows/win32/direct3d11/atoc-dx-graphics-direct3d-11)
  and [Windows API documentation](https://learn.microsoft.com/en-us/windows/win32/api/):
  the Windows graphics and system backend.
- [DXVK Native](https://github.com/doitsujin/dxvk) and
  [DXMT](https://github.com/3Shain/dxmt): native Vulkan and Metal graphics backends.
- [Berkeley SoftFloat](https://www.jhauser.us/arithmetic/SoftFloat.html) and
  [MPFR](https://www.mpfr.org/): floating-point support for Apple Silicon.
- [XeGTAO](https://github.com/GameTechDev/XeGTAO): reference for ambient occlusion.

Starting with 1.17.0, releases use the [GNU GPL version 3 or later](LICENSE).
Releases through 1.16.0 used the MIT License. See [notices](NOTICE.md) for details.

See [third-party notices](THIRD_PARTY_NOTICES.txt) for dependency licenses and
[research notes](https://github.com/timftw21/burnout2-recompilation/tree/main/research)
for detailed findings and source links.
