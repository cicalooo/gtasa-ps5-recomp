# San Andreas for PS5 (Xbox recomp)

**Grand Theft Auto: San Andreas, the Original Xbox version, recompiled to run natively on a jailbroken PS5.** The game's own code runs as PS5 code, not in an emulator, and draws through the PS5's GPU.

> **Early release.** The game plays from a new game through the early Los Santos missions on the developer's console. Expect rough edges, and see [Known issues](#known-issues).

## What's in it

- 60 fps (the Xbox ran at 30), with the physics that assumed 30 fps corrected. The pool and girlfriend minigames still run at 30.
- 16:9 widescreen that shows more to the sides, with the HUD kept in place. 1440p by default, 1920p as an option.
- The PS2 look: its colour filter, radiosity glow, building lighting and gamma.
- DualSense:
  - PlayStation button prompts;
  - adaptive triggers for the pedals and for each kind of gun;
  - vibration;
  - touch pad swipes for weapons and radio stations.
- A settings screen for frame rate, draw distance, triggers, vibration, resolution and more.
- Mod folders: drop-in replacement files and texture packs, without touching your game files.
- Installs from your own disc's files or disc image, with progress on screen.

## Which version of the game you need

> **Only one version works:** *Grand Theft Auto: San Andreas* for the **Original Xbox**, the **USA (NTSC-U) release**, title ID **54540082**, the disc released in June 2005 (its `default.xbe` was built on 2005-05-10).

The port runs that disc's own program, translated to PS5 code, so it needs exactly that program. Any other version is refused, including other Xbox regions or printings and other platforms.

| Works | Doesn't work |
|---|---|
| Original Xbox, USA (NTSC-U), title ID 54540082 | Original Xbox PAL (Europe) or Japanese discs |
| As the disc's files, or as a disc image: an Xbox file-system image (`.xiso`, as extract-xiso makes it) or a full disc dump (`.iso`) | Any other USA printing whose program differs from the first release (untested; refused if it differs) |
| A dump whose `default.xbe` header was edited (region or media flags), as long as the program inside is unchanged | The PS2, PC, mobile, Xbox 360 / PS3 / PS4 re-releases, and the Definitive Edition |
| | A `default.xbe` with patched code (trainers, other mods baked in): use `mods/` instead |

**Check your copy before you copy it to the PS5.** On a PC with Python 3, run [`tools/check_dump.py`](tools/check_dump.py) on your disc image, the folder with your disc's files, or `default.xbe`:

```sh
python3 check_dump.py "San Andreas.iso"
YES: the USA Original Xbox release (54540082): this port runs it
```

It runs the same check the PS5 title runs at every start: the title ID, then a SHA-256 over the program's code and data sections (`e8b4f02d1a6caeb22b9f1dc4a1a453d851ba5f0bce3249d7b4defbed77f24646`). The header is left out of that hash, so an edited header still passes. On the console, a refused copy is not installed, and the title says why (on the install screen, or in a notification).

No game files come with this port. You need your own disc.

## What you need

- **A jailbroken PS5 that runs homebrew apps from `/data/homebrew/`.** That means a homebrew setup that adds folder titles to the home screen (for example ShadowMountPlus), and a way to copy files to the console (FTP).
- **A payload loader on port 9021 (etaHEN, elfldr or any other).** Recommended. With one, the install runs at the drive's full speed (about 30 seconds for the whole game on the console's internal drive) and the game starts by itself when it's done. Without one, the install is slower and you start the game again yourself.
- **Your own copy of the game, the version [above](#which-version-of-the-game-you-need):** the USA Original Xbox release, as the disc's files or a disc image.
- **Free space:** the installed game takes about 3 GB. An image needs that much free beside it while it installs, and can be deleted afterwards.

## Install

1. Download `PPSA99540-<version>.zip` from the Releases page. Copy the `PPSA99540` folder from it to `/data/homebrew/` on your PS5.
2. Check your copy with `tools/check_dump.py` ([above](#which-version-of-the-game-you-need)). Then put it in `/data/homebrew/PPSA99540/dump/`, in one of these forms:
   - the disc's files (`default.xbe`, `data`, `models`, `audio`, ...), at the top of `dump/` or in one folder inside it;
   - the disc image, for example `dump/San Andreas.iso`.
3. Start **San Andreas (Xbox recomp)** from the home screen. If it doesn't appear, ask your homebrew launcher to scan again.
4. The first start installs the game:
   - **Files** are moved into place at once, and the game starts.
   - **An image** is unpacked, with a progress screen showing how much is done, the speed and the time left.
     - With a payload loader running, the title closes when the install finishes and starts again by itself.
     - Without one, it tells you to start it again from the home screen.

   You can delete the image afterwards.

Every start checks the installed game. If something is wrong, a notification says what.

### Updating

Copy the new `PPSA99540` folder over the old one. These stay:
- the installed game (`Grand Theft Auto - San Andreas/`);
- your saves and settings (`userdata/`);
- your mods (`mods/`).

## Playing

| DualSense | Xbox pad | |
|---|---|---|
| Cross, Circle, Square, Triangle | A, B, X, Y | |
| L1, R1 | Black, White | |
| L2, R2 | Left, right trigger | Adaptive triggers on foot and in vehicles |
| Options | Start | Pause menu |
| Touch pad click | Back | Camera view |
| Touch pad swipe right / left | | Next / previous weapon on foot, radio station in a vehicle |
| Touch pad swipe down, or Options + touch pad click | | Settings |

The game's own menus show PlayStation buttons. The original Xbox prompts are a setting.

### Settings

Swipe down on the touch pad, or press Options together with a touch pad click. Changes are saved in `userdata/settings.toml`.

| Setting | Choices | |
|---|---|---|
| Frame rate | 60 fps, 30 fps | |
| Radiosity glow | On, Off | |
| Adaptive triggers | Medium, High, Off, Low | |
| Vibration | Full, Off, Half | |
| Draw distance | Original, Far, Farther, Farthest | Traffic and people appear farther out too |
| Resolution | 3x (1440p), 4x (1920p), 1x, 2x | At the next start |
| Button prompts | PlayStation, Xbox | At the next start |
| Aspect | 16:9 wide, 4:3 original | At the next start |

Advanced: `/data/homebrew/PPSA99540/env.txt` can hold `NAME=value` lines that override any switch (see [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md)). Leave it out for normal play.

### Mods

Put each mod in its own folder in `/data/homebrew/PPSA99540/mods/<name>/`, laid out as the game folder is (`text/american.gxt`, `models/hud.txd`, `data/timecyc.dat`, ...). The game reads those files in place of its own. Your installed game is never changed.

- **Order:** folders apply in name order, and the first one with a given file wins.
- **Turning a mod off:** start its folder name with `.` or `_`.
- **Texture packs:** `mods/<name>/textures/` holds PNG files named after the texture they replace.

## Known issues

- **Frame rate:** busy streets and chases can dip into the 40s and 50s. The game's own work per frame is the limit there.
- **Lighting:** some indoor props and dumpsters look flat-lit.
- **Sound:** short sound drop-outs now and then, and an occasional crackle in ambient sound.
- **Tested range:** only what an early save reaches has been played on the console. Later missions are untested.

## Reporting a problem

Say what you were doing, your settings, and whether a payload loader was running. The title writes its messages to the console's kernel log (klog). A klog viewer captures them.

## Building from source

Everything that builds the title is in this repository:
- [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md) covers lifting the game's code from your own `default.xbe`, building for Linux and the PS5, and how the port works;
- the installer payload is in [`ps5/payload/installer/`](ps5/payload/installer);
- the PS5 layer is in [`ps5/`](ps5).

Nothing from the game is stored here. Building needs your own `default.xbe`.

## Credits

- **[sp00nznet/xboxrecomp](https://github.com/sp00nznet/xboxrecomp)**: the static recompilation toolkit this port is built with (MIT). This port pins v0.19.0 and carries its changes as patches in `patches/xboxrecomp/`.
- **[xenophobentx/xboxrecomp](https://github.com/xenophobentx/xboxrecomp)** (branch `takedawn`) and its contributors: the Vulkan backend for the GPU (MIT).
- **[griches/PS5_Burnout3](https://github.com/griches/PS5_Burnout3)**: the PS5 layer this port's console start-up, SDL drivers and build tools are adapted from (MIT).
- **[mihawk-99](https://github.com/mihawk-99)**:
  - [PS5_PayloadSDK](https://github.com/mihawk-99/PS5_PayloadSDK) with its PS5 platform layer;
  - [PS5_Vulkan](https://github.com/mihawk-99/PS5_Vulkan);
  - [PS5_Mesa](https://github.com/mihawk-99/PS5_Mesa), the PS5 Vulkan driver (RADV).
- **[ps5-payload-dev](https://github.com/ps5-payload-dev)**: the PS5 payload SDK.
- **[SalustLab/GTA_SA_XboxPS2Atmosphere](https://github.com/SalustLab/GTA_SA_XboxPS2Atmosphere)**: the reference for the PS2 look, rebuilt here as native effects (MIT). Their PS2 models follow SkyGfx.
- **[elripalda/gta4-ps5](https://github.com/elripalda/gta4-ps5)**: the model for this release and its installer payload. No code was taken from it.
- [SDL](https://github.com/libsdl-org/SDL) (including the 8x8 font from its test library), [glslang](https://github.com/KhronosGroup/glslang), and the other projects whose licences are in the title's `licenses/` folder.

## Licence

The code written for this port is under the [MIT licence](LICENSE). Code taken from other projects keeps its own licence (`ps5/NOTICE.md`). A built title links GPL-3.0 parts (the payload SDK's platform layer and `libc.prx`) and is GPL-3.0 as built; its `licenses/` folder has the texts and says where the source is.

*An unofficial fan project, not affiliated with or endorsed by Rockstar Games, Take-Two Interactive, Microsoft or Sony. Grand Theft Auto and San Andreas are trademarks of Take-Two Interactive. No game files are included: you need your own copy of the game.*
