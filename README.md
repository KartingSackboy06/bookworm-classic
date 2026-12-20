# Bookworm Classic | PlayStation Vita Edition
A PlayStation Vita port of Bookworm Classic.  
Not affiliated with PopCap, EA or Sony.

<p align="center">
  <img width="541" height="156" alt="Bookworm-Logo" src="https://github.com/user-attachments/assets/1b43ec7e-9bae-4ba0-941d-a47b1cb4fa20" />
</p>

Credit to [aidrum](https://github.com/aidrum/bookworm-enhanced) for the Bookworm iOS decompilation ported to MonoGame. This build translates the source code of Bookworm Enhanced to C++ to be natively playable on the PlayStation Vita and adds custom button mapping and how to play adaptations to match these changes. Note that some there are some font and gameplay incompatibility issues with languages other than English for extended Latin characters. Credit to [rinnegatamante](https://github.com/rinnegatamante/vitagl) for vitaGL.

## Installation Prerequisites
- A Vita with HENkaku and [kubridge](https://github.com/bythos14/kubridge) installed, and `libshacccg.suprx`
  (needed by vitaGL's runtime shader compiler).

## Installation Instructions
- Download BookwormClassic.vpk from the releases page.
- Install the VPK using VitaShell.
- Download the BookwormClassic.zip folder to your PC/Mac.
  - Extracting the .zip folder gives a pre-formatted `bookworm-classic` folder.
  - Vita-specific modifications include added button prompt images.
- Copy the folder to your PS Vita using a FTP or USB transfer into `ux0:data/`
- Have fun! The game will play at 60 fps without overclocking.
  
  
## Controls & Features
| Button | Action |
|---|---|
| Touchscreen | Tap to select or deselect letter tiles. Tap Lex to scramble. |
| Touchscreen | Dragging to submit words can be enabled in the options menu. |
| CROSS (X) | Selects individual letter tiles. |
| SQUARE | Submits any valid word. (OR R TRIGGER) |
| TRIANGLE | Deselects all letter tiles. |
| CIRCLE | Deselects one letter tile. |
| SHAKE | Scrambles the letter board. (OR L TRIGGER) |
| START | Pauses the game to open the Bonus Books List. |
| SELECT | Quits to main menu from the letter board. |
| D-PAD | Navigates the letter board or menus. (OR LEFT STICK) |
| L/R BUTTONS | Cycle through menu pages. |

Current language options include English, Spanish, French, German, Italian, Swedish, or Portuguese.

## <ins>Fun Extras for Advanced Users</ins>

### Troubleshooting
- If the game shows a message asking you to copy your assets, the assets folder is either missing or misplaced.
- If the game closes without a message, check that you have the correct plug-ins installed.
- `ux0:data/bookworm-classic/log.txt` is rewritten on every run. This can provide helpful data if the game isn't working on your system for whatever reason. Build with `BOOKWORM_DEBUG=ON` for more advanced GPU tracking and a memory/fps heartbeat.
- For a fresh restart, delete the `ux0:data/bookworm-classic/save/` folder.

### Build Information
Requires Docker. From the Bookworm-Classic GitHub folder:

    sh vita/build.sh                    # release build -> build/BookwormVita.vpk
    BOOKWORM_DEBUG=ON sh vita/build.sh    # same, with verbose diagnostics in log.txt

`build.sh` rebuilds vitaGL from source (pinned commit, `NO_SPLASHSCREEN=1`) so the vitaGL logo does not appear.
The version number lives in one place, `BOOKWORM_VITA_VERSION` in `platform/bookworm_version.h`.
