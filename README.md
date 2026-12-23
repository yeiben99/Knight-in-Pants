# Knight in Pants

**Ghosts ’n Goblins: Gold Knights I & II for Windows x64**

Knight in Pants is an unofficial native recompilation of Capcom’s two iOS games. The launcher builds each game on your PC from a US IPA you provide. You can install either game first and add the other later.

<p align="center">
  <a href="https://quiverlauncher.com/apps/ghosts-n-goblins-gold-knights-knight-in-pants">
    <img src="https://quiverlauncher.com/badges/available-on-quiver.png" alt="Available on Quiver Launcher" height="56" />
  </a>
</p>

## Getting started

1. Download **KnightInPants-Windows-x64.zip** from the repository’s **Releases** page. Extract the entire archive. Keep the `music` and `source` folders next to `KnightInPants.exe`.
2. Run **KnightInPants.exe**. Drop your IPA files into the window or click **Choose IPA**. The filenames do not matter. Until you select a game, its slot shows a helmet. The launcher reads the cover art from your IPA and keeps a local copy after setup.
3. Select **Build and play**. The launcher checks your files, downloads the build tools and compiles the games locally. Use **Play** on subsequent launches.

| Game | US iOS version | Bundle ID |
| --- | --- | --- |
| Gold Knights I | 1.00.08 | `jp.co.capcom.makaikus` |
| Gold Knights II | 1.00.04 | `jp.co.capcom.makaik2us` |

A single matching US IPA is enough. An unavailable game appears greyed out. With only Gold Knights I installed, the selector plays music from that game. The launcher checks the executable and assets, so a different build with the same version number may be rejected. Your IPA files stay on your computer.

### Updating from v0.1.0

Open the updated launcher and select **Build and play** to rebuild your installed games. If you moved an IPA, select it again. Keep the existing installation folder. Your saves, replays and PC settings carry over.

## Soundtracks

The Windows release includes both fan arrangements. Press **Tab** from a menu, then open **Audio → Soundtrack**. The setting applies to both games.

| Option | Music |
| --- | --- |
| **Original** | The original score from your IPA. This is the default. |
| **Remastered** | A fan remaster of the original music. |
| **Big Band** | A fan arrangement in a big band style. |

The two albums contain 44 MP3 files in total. The launcher installs them with the games. No separate music download or audio software is required.

## Requirements

- Windows 11 x64 or Windows 10 22H2 x64 with .NET Framework 4.8 and an OpenGL graphics driver. Tested on Windows 11. Windows 10 has passed SDK and framework compatibility checks. A direct playtest on Windows 10 is still pending.
- Allow 1 GB of free space during setup. Each build typically downloads 89 MB of temporary tools. Setup removes them when it finishes. Installed games and the Japanese artwork importer work offline.
- Keep your IPAs for future builds. The launcher remembers their locations in `sources.txt`. If a file moves, select it again when rebuilding.

## Playing

Press **Enter**, **Z**, **Space** or the bottom face button to skip the animated prologue. Press **Start** or **Enter** at the title screen to open the game menu. The opening scene of stage 1 is separate.

| Action | Keyboard | Xbox controller |
| --- | --- | --- |
| Move | Arrow keys or WASD | D-pad or left stick |
| Jump | Z | A |
| Attack | X | X |
| Magic | C | Y |
| Pause | Enter, P or Esc | Menu |
| Resume | Esc or select Resume | Menu or select Resume |
| Cycle weapons (II, when unlocked) | Page Up / Page Down | LB / RB |
| Change mode on character select | Q / E | LB / RB |

On PlayStation use **L1/R1** and on Nintendo use **L/R** to change mode. Select a character with left/right and an unlocked stage with up/down.

- **Gold Knights I** offers Normal, Hard, Invincible, Underwear and Skeleton.
- **Gold Knights II** offers Normal, Classic, Boxers and Skeleton.

Skeleton requires Arthur. The pause menu includes **Controls and help**. Use left/right to turn pages and the shoulder buttons to switch sections. Press **B** on Xbox while paused to open the quit confirmation.

## PC settings

Press **Tab** or click **PC** in the top-left corner of supported menus. You can select widescreen or original framing, change the frame rate and toggle VSync. **Alt+Enter** or **F11** toggles fullscreen. Drag a window edge to resize in 16:9.

### Custom controls

Open **Interface → Remap controls**. Choose an action and the keyboard or gamepad column. Press Enter or the bottom face button, then press the new key or button. You can also click a cell. Assigning an occupied input swaps the two actions. Press Esc or the controller's View, Share or − button to cancel. **Restore defaults** resets both columns.

Both games share the bindings. The D-pad and left stick always move your character. Menu controls, Esc, Tab, M and F11 stay fixed. Gamepad labels follow the connected controller and use Xbox names when disconnected.

### Native resolution and integer scaling

Under **Display → 3D resolution**, choose **Native 480 × 320** for the original iOS framing. Turn **Black bars (3:2)** off for widescreen at 569 × 320.

**Integer scaling** enlarges the image in whole steps with sharp pixels and centers it. At 1920 × 1080, the original 480 × 320 frame becomes 1440 × 960 at 3×. With **Auto**, integer scaling uses a 320-line source. Fixed HD and 4K modes use their selected resolution. If the source is larger than the window, the image shrinks to fit. Leave integer scaling off for smooth resizing.

Use the mouse to choose menu items, characters and stages. With touch controls visible, click the buttons or drag the D-pad. **Smaller bursts** reduces the size of selected visual effects without changing attacks.

## Languages

English is the default. Choose a launcher language in the bottom-right corner. Once you save your PC settings, the in-game language preference takes priority.

Gold Knights I includes a fan translation into Japanese. Select **Japanese** under **Game options → Language** or **PC settings → Interface → Game I language**. **Auto** follows the shared language. Changing the language of Game I leaves the shared menus and Gold Knights II unchanged.

If you own Gold Knights I Japan **1.00.00**, you can import its 38 original illustrations and text panels. At startup the launcher checks its own folder, its data folder, known US IPA folders and the last imported path. Choose **Use detected IPA** or **Import JP IPA…**, then **Apply and play** or **Build and play**. You can disable the artwork without rebuilding. The optional Japanese IPA cannot replace the US game.

## Files and troubleshooting

Select **Open folder** for the installation directory. Saves and settings live in `PC` under `%LOCALAPPDATA%\KnightInPants`. Earlier installations may use `GoldKnightsRecomp`. Keep your saves, replays and `settings.ini` when moving to another PC.

If setup fails, retry the build and check `launcher.log` and `build.log`. Remove personal paths before sharing a log.

The launcher verifies the four tool downloads against [dependencies.lock](launcher/dependencies.lock). For LLVM-MinGW it normally requests only the [ranges](launcher/compiler.ranges) containing the required [x64 files](launcher/compiler.files) and checks each range with SHA-256. If a server returns the entire compiler ZIP instead, setup checks the full archive and downloads about 210 MB in total.

## Building from source

The source repository excludes the audio files. To use the fan albums with a source build, copy the `music` folder from the Windows release to the repository root before building.

Run the following from the repository root in PowerShell.

```powershell
powershell.exe -NoProfile -File launcher\make.ps1
.\KnightInPants.exe
```

For a command-line installation, run `.\KnightInPants.exe --build "I.ipa" "II.ipa" "D:\GK-Tests"`. You can omit either IPA. Use a dedicated output folder. Exit code zero indicates success.

For a manual build, install Python 3.13 x64 and a 64-bit MinGW-w64 toolchain. Set `MINGW_BIN` to the directory containing `g++` and `windres`. Put your supported IPAs alongside `build.py` or set the paths for the games you own.

```powershell
python -m pip install -r requirements.txt
$env:MINGW_BIN = 'C:\msys64\ucrt64\bin'
$env:GK_IPA1 = 'D:\Games\I.ipa'
$env:GK_IPA2 = 'D:\Games\II.ipa'
python build.py
python tools/campaign.py PC
```

Add `--japanese "D:\Games\I-JP.ipa"` to `python build.py` to import the optional artwork. Keep `GK_IPA1` set to the US game. The executable is written to `PC\GoldKnights.exe`. Test screenshots and logs go to `build/tests/campaign`.

Run `python tools/package.py` to create the source and Windows archives and `SHA256SUMS.txt`. To package your own album masters, use `--albums PATH` with the directory layout in [tools/ost.py](tools/ost.py). Only the legacy WAV conversion option `python build.py --music` requires FFmpeg.

## License

The project's original code and documentation are available under the [MIT License](LICENSE). Third-party libraries and fonts retain their own licenses. The code license does not cover the original games, their assets, or either fan album.

## Credits

The original games, characters and logos belong to Capcom and their respective owners. Original game graphics and music are read from your own IPA. This fan project is unaffiliated with Capcom. No game IPA or compiled game executable is included. Original online services are unavailable. PC extras are separate from campaign progress.

Third-party notices are included for [SDL3](vendor/SDL3/LICENSE.txt), [libusb](vendor/SDL3/libusb-LICENSE.txt), [BIZ UDGothic](vendor/BIZUDGothic/OFL.txt) and [minimp3](vendor/minimp3/LICENSE). The libusb source archive is in `vendor/SDL3`.
