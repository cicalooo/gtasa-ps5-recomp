# Developing gtasa-ps5-recomp

The player's guide is the [README](../README.md). This page is for building and working on the port.

Clean-room static recompilation of *GTA: San Andreas* for the Original Xbox
(USA Rev 0, title ID 54540082), heading for PS5 homebrew. Linux host bring-up first.

No game code or data is in this repository. You supply your own dump; the lifted C
goes to `generated/` (gitignored).

## Layout

| Path | What |
|---|---|
| `analysis/54540082.toml` | Source of truth: XBE lock, symbols, lift fixes (`[lift]`), hand-written functions (`[runtime]`) |
| `analysis/salustlab_diff.md` | Spec of the SalustLab PS2-Atmosphere patches (Phase 4 port notes) |
| `analysis/xbsymdb.txt`, `analysis/switches.tsv` | Lift inputs, addresses only: XbSymbolDatabase's XDK function names (Phase 0.2) and Ghidra's switch tables |
| `tools/lift.sh` | xboxrecomp pipeline on the locked XBE (refuses any other) |
| `tools/check_lift.py` | Lift statistics and switch-table coverage check |
| `tools/check_dump.py` | For players: checks a disc image, folder or `default.xbe` is the release the port runs (the title's own check) |
| `tools/vtable_seeds.py` | Seeds vtable-only virtual methods the disassembler merged into a neighbour (run by `lift.sh`) |
| `tools/ghidra/` | Headless Ghidra scripts (query, apply symbols) |
| `src/` | Linux host: `main.c`, hand-written guest functions, D3D8LTCG glue |
| `vendor/xboxrecomp` | Toolkit, pinned at v0.19.0 |
| `patches/xboxrecomp/` | Toolkit fixes, applied in order at configure time by `tools/apply_patches.sh` (never committed into `vendor/`) |
| `tools/refresh_patch.sh` | Rewrites a toolkit patch from edits made in `vendor/xboxrecomp` |
| `ps5/` | PlayStation 5 layer: console start-up, SDL2 drivers, CMake glue, build/link/deploy tools ([`ps5/NOTICE.md`](../ps5/NOTICE.md) for where each part comes from) |
| `ps5/payload/bundle/` | The release: one payload (`gtasa-ps5.elf`) carrying the title folder; installs it, the game, waits for the home screen and starts the title |
| `ps5/payload/installer/` | The installer payload: unpacks the player's disc image at full speed and starts the title again |
| `ps5/payload/common/` | What both payloads share (starting the title) |
| `ps5/tools/package.sh` | The release: `release/gtasa-ps5-<version>.elf`, and the title folder as `release/PPSA99540-<version>.zip` |
| `ps5/tools/make_bundle.py` | Packs the title folder into the bundle payload's archive |

## Build and run (Linux)

```sh
tools/lift.sh "/path/to/game/default.xbe"          # ~3 min
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
RECOMP_PB_EXEC=1 RECOMP_FB_WINDOW=1 RECOMP_VBLANK=paced RECOMP_AC97_READY=1 \
  RECOMP_USB=1 build/gtasa_recomp "/path/to/game"
```

| Switch | What |
|---|---|
| `RECOMP_PB_EXEC=1` | Runs the title's NV2A pushbuffer on the CPU rasteriser |
| `RECOMP_PB_BACKEND=vulkan` | With `RECOMP_PB_EXEC=1`: draws it on the GPU instead (Vulkan backend, patch 0008); the window becomes a Vulkan swapchain (0009) |
| `RECOMP_RENDER_SCALE=<n>` | Vulkan: internal resolution, 1 to 6 in half steps (4.5 is 2880x2160; 6 is 3840x2880, 4K detail when shown 16:9) |
| `RECOMP_RT_NATIVE_MAX=<n>` | Vulkan: render targets of at most n x n guest pixels are drawn at 1x whatever the render scale (default 128: the ped shadows' cameras, drawn as the Xbox draws them; `0` scales every target and brings back the wedges on the ground, patch 0014) |
| `GTASA_ASPECT=16:9` | Hor+ widescreen (also `16:10`): wider camera view, 2D layer kept 4:3 in the centre, window shows 16:9 |
| `RECOMP_PRESENT_FILTER=` | Vulkan window: `nearest`, `linear` (default when scaled) or `integer` |
| `RECOMP_WINDOW_SIZE=<w>x<h>` | Window size (default 2x 640x480); `RECOMP_FULLSCREEN=1` borderless fullscreen |
| `RECOMP_FB_WINDOW=1` | Shows the frames, and movies (PVIDEO overlay), in an SDL window |
| `RECOMP_VBLANK=paced` | 60 Hz vblank interrupts; the game's frame limiter counts them |
| `RECOMP_AC97_READY=1` | Emulated MCPX APU: DirectSound, music, and the clock movies play against |
| `RECOMP_USB=1` | Emulated USB controllers: a connected controller is pad 0; add `RECOMP_KEYBOARD=1` for the keyboard on pad 0 too. The toolkit calls this name deprecated in favour of `RECOMP_DEBUG=ohci`, but its USB setup reads only `RECOMP_USB`: with `RECOMP_DEBUG=ohci` alone there is no controller |
| `GTASA_FPS=60` | 60 fps in game (default `30`, the game's own rate): the game's limiter waits one vblank a frame instead of two (`src/gta_framerate.c`), and the per-frame physics that assume 30 fps are corrected (`src/gta_physics60.c`). The pool and girlfriend minigames, and DRUGS1 indoors, still run at 30 |
| `GTASA_PHYSFIX=0` | At 60 fps, leaves the physics uncorrected (to compare) |
| `GTASA_FPS_AUTO=0` | At 60 fps, no minigame or mission falls back to 30; `=log` prints the running scripts as they change |
| `GTASA_DEBUG_WARP=x,y,z` | Test aid: once the player is outdoors, puts them at x,y,z once (`600,-2300,2` is the sea off Santa Maria Beach) |
| `GTASA_PHYSLOG=1` | Test aid: while the player swims, a line per swim state and second with the speed across and up and the swim effects kept of those asked for; a line when a climb settles faster than 0.19; the player's ground speed (on foot or driving) each half game second |
| `GTASA_ATMOS=` | `ps2`, the only mode since 2026-12-11: the PS2 colour filter, radiosity, building lighting, alpha test and display gamma (Phase 4). The Xbox and off modes were removed (no picture on the console) |
| `GTASA_RADIOSITY=0`, `GTASA_RADIOSITY_INTENSITY=<%>` | PS2 mode: radiosity off, or its strength in percent of the game's (100) |
| `GTASA_PS2_BLUR=<0..1>`, `GTASA_PS2_BLUR_OFFSET=<pe>` | The colour filter's soft term: its blur from one host pixel (0, sharp at any scale) to one guest pixel (1, as soft as the PS2); its offset in 1/16 pixel (8, the PS2's; `ini` takes the game's `stream.ini`) |
| `GTASA_PS2_LIGHTING=0/1`, `GTASA_PS2_ALPHA=0/1` | The PS2 building lighting and alpha test on their own (default: on in PS2 mode) |
| `GTASA_PS2FX_FILE=<path>` | The switches above as `KEY=VALUE` lines, read again within a second of the file changing, while the game runs |
| `GTASA_DEBUG_DARKNESS=1` | Test aid: turns the darkness filter on |
| `RECOMP_DEBUG=hostfx,hostfx_dump=<prefix>` | Test aid: logs the host effects; every 300th flip writes each one's target before and after it |
| `GTASA_HANG_SECS=<n>` | Hang report (`src/gta_hang.c`): when no game frame starts for n seconds (default 15; `0` off) and no movie plays, the game thread's registers and stack return addresses go to stderr and to `gtasa_hang_<date>-<time>.txt` in the working directory |

The Vulkan backend needs the Vulkan loader and glslang at build time
(`-DGTASA_VULKAN=OFF` leaves it out). It keeps its SPIR-V and pipeline caches
in `~/.cache/gtasa_recomp/`. Its window presents the backend's frames from the
GPU; where no Vulkan swapchain can be made (`RECOMP_VK_PRESENT=readback` asks
for this) the SDL renderer shows them read back at 640x480.

Without `RECOMP_PB_EXEC` the game runs headless with every GPU fence reported
done. Saves and caches go to `$XDG_DATA_HOME/xboxrecomp` (saves under
`UDATA/54540082`); the game folder is only read.

The host turns three toolkit switches on by default (`src/main.c`); each has a
`GTASA_<name>=0` to turn it off:

| Toolkit switch | Why |
|---|---|
| `RECOMP_EXT_VMA` | Reserves the 4 GB guest window first; otherwise the GL driver can take the range the contiguous memory needs |
| `RECOMP_HEAP_RECLAIM` | Reuses freed guest memory; the game streams constantly and ran out of 64 MB within a minute of a new game |
| `RECOMP_GUEST_LOCK` | One guest thread at a time, as on the console's single CPU; the CD-stream sync wait has a race the console's thread priorities hide |

## Build (PlayStation 5)

Needs a lifted tree (`tools/lift.sh`) and the console's dependencies beside the
repository, in `../deps` (`PS5_DEPS` overrides):
[mihawk-99/PS5_PayloadSDK](https://github.com/mihawk-99/PS5_PayloadSDK),
[mihawk-99/PS5_Vulkan](https://github.com/mihawk-99/PS5_Vulkan) with its RADV
release archive built (`make radv`, from
[mihawk-99/PS5_Mesa](https://github.com/mihawk-99/PS5_Mesa)), plus host
`clang`, `ninja` and `cmake`.

```sh
ps5/tools/build.sh          # SDK pin, SDL 2.32.10 + console drivers, glslang 16.6.0 into ../deps/.deps; builds build-ps5/
```

The result is the title folder `dist/PPSA99540/`: a signed `eboot.bin`, `sce_sys/param.json`,
`sce_module/libc.prx`, `code.bin` and `code.txt` (a copy of the program's code: the console's
code is execute-only, and the sound chip's and pads' trapped register accesses are decoded
from it), and `licenses/`. `dist/` holds the lifted game code: it is gitignored and never shared.

On the console, everything sits in `/data/homebrew/PPSA99540/`:

| Path | What |
|---|---|
| `eboot.bin`, `sce_sys/`, `sce_module/`, `code.bin`, `code.txt` | The title folder (`PS5_FTP=ftp://<console>:2120 ps5/tools/deploy.sh`) |
| `dump/` | Where your own disc goes: its files (`default.xbe`, `data/`, `models/`, ...), at the top or one folder down, or its image (`.iso`/`.xiso`, an XDVDFS image or a full disc dump) |
| `Grand Theft Auto - San Andreas/` | The installed game: the first start moves the folder or unpacks the image here (`ps5/src/install.c`) |
| `userdata/` | Saves and `settings.toml`, made on the first start |
| `payloads/gtasa-installer.elf` | The installer payload the first start sends to the payload loader |
| `.installer/` | The install's job, status and log (`installer.log`) |
| `mods/` | Mod folders (`src/gta_mods.c`) |
| `env.txt` | Optional `NAME=value` lines: any switch below (`GTASA_*`, `RECOMP_*`) |

ShadowMountPlus registers it from `/data/homebrew` by itself; it refuses a folder title
without `sce_sys/icon0.png` (the art is `ps5/tools/make-title-art.py`'s: original, 512x512
icon and 3840x2160 BC7 backgrounds) and stops retrying after two failures until a
rescan with `reset_attempts` (`POST :10101/api/v1/scan {"reset_attempts":true}`). Start
the title from the home screen. The first start installs the disc from `dump/` and
every start checks `default.xbe`: title 54540082 with the code this port was lifted
from (a SHA-256 over its sections, so dumps whose header was edited still pass);
refusals appear as console notifications. A folder is moved and the game starts. An image
is unpacked with its progress on screen (`ps5/src/install_screen.c`, a 960x540 picture
drawn on the CPU and shown through Vulkan by `ps5/src/screen_vk.c`): the title writes a
job to `.installer/job.txt` and sends `payloads/gtasa-installer.elf` to the payload loader
on 127.0.0.1:9021; the payload (`ps5/payload/installer/`, its own process, so the drive's
full speed) takes the job, unpacks with the same `install.c`, writes `.installer/status.txt`
twice a second, and once the title has shown the end and closed, starts it again
(`sceLncUtilLaunchApp`): the first start right after a long unpack in the title had no pad
input (2026-12-10). With no loader the title unpacks by itself and asks to be started
again. `ps5/tests/install_test.sh
<your dump>` tests the install on the host (folder, plain and full-disc images,
another build refused); `ps5/tests/installer_payload_test.sh <your dump>` the payload (job,
status, stop, start again); `ps5/tests/install_screen_test.sh <your dump>` the screen and the
payload together through a stand-in loader (`fake_loader.py`), then without one. The defaults there are the Vulkan backend full screen, paced vblank, sound, the
pads, `RECOMP_RENDER_SCALE=3`, `GTASA_FPS=60` and `GTASA_ASPECT=16:9` (`ps5/src/startup.c`);
`env.txt` overrides any of them. Messages go to the console's klog.

How it differs from the Linux build:

- The guest registers are one thread-local block (patch 0020): the console's titles
  have emulated TLS only, a call per access, and lifted code touches the registers in
  nearly every statement.
- Guest memory is the console's direct memory, not `mmap` (patch 0021): the 4 GB guest
  window is one reserved range, RAM one direct-memory object mapped at each mirror.
- Trapped device registers are decoded from FreeBSD's signal context, reading the
  instruction from `code.bin` (patch 0021).
- Standard error goes to klog through a pipe one thread empties a line at a time;
  it is non-blocking (`ps5/src/platform.c`), so a flood of log lines loses lines
  instead of stopping every thread that logs (that was a 4-5 s freeze in game).
- RADV is linked into the title and exports only `vk_icdGetInstanceProcAddr`; every
  `vk*` command the backend calls is a generated trampoline (`ps5/tools/vk-trampolines.py`).
- A built `eboot.bin` is GPL-3.0 as built (the SDK's platform layer and `libc.prx`);
  `link-title.sh` puts the licences and `SOURCE.txt` beside it.

## Status (Phase 6 under way, 2026-12-10)

### Phase 6: DualSense (exit gate met, 2026-12-10)

- Game state reader (`src/gta_state.c`): once a frame, what the player is doing
  (paused, cutscene, vehicle and pedals, weapon and clip), as a snapshot other
  threads copy. `GTASA_STATELOG=1` logs each change.
- Adaptive triggers (`ps5/game/triggers.c`, PS5 build): throttle and brake
  resistance by vehicle class and speed; gun clicks and automatic-fire vibration;
  released in menus, cutscenes, as a passenger and on an empty clip. Confirmed on the
  console. `PS5_TRIGGERS=0` turns them off and `PS5_TRIGGER_STRENGTH=50` halves them,
  until the settings overlay has these. Host test: `ps5/tests/triggers_test.sh`.
- Touch pad: a quick swipe right/left is next/previous weapon on foot and radio
  station in a vehicle; a swipe down opens the settings overlay; the click is the
  camera view (Xbox Back).
- Settings overlay (`src/hostui/`, drawn by the toolkit presenter's overlay hooks):
  swipe down or Options + touch pad click. Frame rate, atmosphere, radiosity,
  trigger strength and vibration change at once; resolution and aspect at the next
  start. Saved in `settings.toml` (`userdata/` on the console,
  `$XDG_CONFIG_HOME/gtasa-recomp/` on Linux); `env.txt` wins over it. Host test:
  `tests/overlay_test.sh`.
- PlayStation button prompts: the game's button sprites (`models/xbxbtns.txd`)
  are swapped for our own art through the toolkit's texture packs
  (`assets/textures/ps-buttons/`, drawn by `tools/make_ps_buttons.py`; PNG
  reader `src/hostui/texpack_host.c`, patch 0023). `GTASA_BUTTONS=xbox` or the
  overlay's "Button prompts" line keeps the game's own. Host test:
  `tests/texpack_test.sh`.
- Mods (`src/gta_mods.c`, patch 0024): `mods/<name>/` (on the console
  `/data/homebrew/PPSA99540/mods/`; on Linux `$XDG_DATA_HOME/gtasa-recomp/mods/`)
  holds files laid out as the game folder is (`text/american.gxt`,
  `models/hud.txd`, `data/timecyc.dat`, ...); the game reads them in place of
  its own, the dump unchanged. Whole files only (a model inside an `.img`
  needs a whole `.img`). `mods/<name>/textures/` is a texture pack: PNG files
  named by the key of the texture they replace, any size
  (`RECOMP_DEBUG=texrep_dump=<dir>` writes the game's textures under those
  names; optional `textures/pack.toml`: `alpha = "auto" | "original" | "png"`).
  Folders apply in name order, the first that has a file wins; a name
  starting with `.` or `_` is off; read at start. Host test:
  `tests/mods_test.sh`.
- Draw distance (`src/gta_drawdist.c`, overlay line, live): the game's LOD
  distance scale (`CRenderer::ms_lodDistScale`, 1.0 on the Xbox, the PC's
  slider 0.925-1.8): Original 1.0, Far 1.25, Farther 1.5, Farthest 1.8
  (`GTASA_DRAW_DISTANCE`). Far clip and fog stay the time cycle's. On Linux
  outside the Grove Street house: 852 draws a frame at 1.0, 1008 at 1.8.
  Traffic and pedestrians follow: the camera step (0xE13AF) is wrapped and
  TheCamera's generation multiplier (car and ped creation and removal
  distances) takes the same scale, so they no longer appear in plain view.
  The pools stay the Xbox's.

### Phase 5: PlayStation 5 (exit gate met, 2026-12-10)

The whole game cross-compiles and links for the console (patches 0020-0032, `ps5/`).
The 2.3M lines of lifted C build unchanged under the console's toolchain. The only
emulated-TLS variable the guest registers leave is the block itself.

On the console (play test, 2026-12-10): starts from the home screen, new game through
Sweet & Kendl, saved and loaded again after a restart, sound, pads with rumble.
60 fps with dips to the 40s where the camera takes in more of the city. Found on the
way:

- The USB driver's free list of transfer descriptors (0x75848C) was taken from by
  XInputSetState on the game thread while the completion DPC returned descriptors on
  the timer thread; on the console both run on one CPU at DISPATCH_LEVEL. Interleaved,
  the list broke: the pad stopped answering after a fall from a bike, and the bike
  chase crashed on descriptor 0xFFFFFFFF. `src/gta_usb.c` puts a spin lock around the
  two functions (0x374A9A takes, 0x3737C8 returns); the console's log shows the
  overlap happening and held apart.
- The toolkit's one-CPU DISPATCH gate (`RECOMP_DISPATCH_GATE`) fixes that race too,
  but on the console it hung the first cutscene (a guest thread holding the gate
  waited for the guest CPU) and is left off.
- Logging must not block: see standard error above.

The first-start install ran on the console from a folder and from an image (2026-12-10).
Open: some indoor props and
dumpsters look flat-lit; short (<300 ms) sound drop-outs now and then.

### Phase 4: PS2 atmosphere (exit gate met, 2026-12-09)

SalustLab's GTA_SA_XboxPS2Atmosphere (MIT) patches the Xbox XBE so it draws
the PS2's post effects and lighting, which they measured against a PS2
(`analysis/salustlab_diff.md`). Here the same models run without touching
the XBE, on by default (`GTASA_ATMOS=ps2`):

- **Colour filter and radiosity** (`src/gta_ps2fx.c`, toolkit patch 0018):
  wrappers on `CPostEffects::ColourFilter`, `::Radiosity` (both callers: the
  glow and the darkness filter) and `::Xbox_BlurPass` put a host-effect
  request into the game's own pushbuffer (subchannel 7), so the executor
  reaches it between the 3D scene and the HUD, and the Vulkan backend runs it
  natively on the scene target at the render resolution
  (`nv2a_vk_hostfx.inc`). The HUD and text, drawn after, stay sharp. Radiosity
  is made at the guest resolution (a quarter-resolution glow) and added to the
  full-resolution frame; the filter's soft term blurs by one host pixel
  (`GTASA_PS2_BLUR=1` makes it one guest pixel, as soft as the PS2). Radiosity
  is on, and the soft term's offset is the PS2's pe 8 (SalustLab P7).
  Checked against SalustLab's models on the exact frames before and after
  each effect (`RECOMP_DEBUG=hostfx_dump`): at 1x every pixel within +-1 for
  the filter and radiosity (noon, interior, midnight) and exactly for the
  darkness filter; at 2x radiosity within 2 on 99.8% at the guest resolution
  and the filter's colour without bias (-0.05). 60 fps holds at 2x.
- **Building lighting** (`src/gta_ps2light.c`, P4): five instruction hooks
  scale the building vertex shaders' ambient (c15, x1.8) and day/night
  prelight weights (c23, x0.91 day, x0.80 night) just before they upload.
  Measured on the ground at Grove Street, on against off: x0.98/0.91/0.91 at
  noon and x1.16/1.26/1.48 at midnight (the Always Midnight cheat), the sky
  unchanged; SalustLab's patched XBE gave 0.97/0.89/0.91 and 1.20/1.35/1.58.
- **Alpha test** (P6b): the building pipe's one draw is wrapped; an
  alpha-tested, blended mesh is drawn as its solid part (alpha >= 128, with
  Z) and then its fringe (colour only), as the PS2's test lets failing pixels
  through. Foliage is fuller with soft edges, and thin cables stay whole: at
  Grove Street 3.0-3.6% of the pixels change by more than 8 when it is
  toggled, against 1.4% between two frames with it unchanged.
- **Display gamma** (P5): the game's gamma ramp from `SetBrightness` was never
  shown, so the brightness setting did nothing. Its exponent now goes to the
  backend, which applies the ramp at each flip unless it is the identity: in
  PS2 mode (C 0.35) the default brightness is the identity, as on the PS2; in
  Xbox mode (C 0.2) it is exponent 0.85, a brighter ramp.

San Fierro in fog (the foggy weather cheat): the same models within 2 on
99.7% of the radiosity at the guest resolution, the filter without bias. In
PS2 mode the fog glows brighter over a darker road; Xbox mode is a flatter
grey. Switches can be changed while the game runs (`GTASA_PS2FX_FILE`), which
is how each A/B above was taken in one scene.

Play test (2026-12-09), fixed:

- The mission markers drew opaque white (yellowish under the PS2 filter);
  they are translucent red. The cylinder has no normals and no colours and
  is lit with the material's red; the executor drew a lit batch without
  normals unlit (toolkit patch 0019).
- At 16:9, light glows (coronas: street and billboard lights, the sun) were
  cut at the 4:3 edges or missing past them. `CCoronas::Render` marks a
  corona off screen when it leaves the 4:3 width (a hook at 0x23F8DB widens
  the test to the 16:9 screen), and the 4:3 edge cut added for the frontend
  map also cut single sprites (CSprite's quad is now left alone).

Not bugs: birds are drawn unlit in colours the game picks from light grey
to white (gta-reversed `CBirds::CreateNumberOfBirds`), so they stand out
against a darker sky; the sky brightening when the sun comes into view is
the sun's glow and flare coronas (`CCoronas::DoSunAndMoon`), whose colour
and size the time cycle sets per weather; the flare fades in while the sun
is on screen and in line of sight (at 16:9 it also faded at the 4:3 edges,
fixed above).

`GTASA_ATMOS=xbox` (the game's own Xbox effects) and `off` (neither filter
nor radiosity) were removed on 2026-12-11: on the console neither showed a
picture while the game ran, and the port keeps the PS2 look. Not done: SalustLab's unshipped grass alpha (P6c, a
`plants.dat` change for the Phase 6 `mods/` layer) and PS2 overbright.

### Phase 3: 60 fps (exit gate met on the early-game save, 2026-12-09)

`GTASA_FPS=60` runs the game at 60 fps (Phase 3.1): the game's frame limiter
waits two 60 Hz vblanks a frame in game; a wrapper on its present step makes
that one. The game's clock measures real time, so its time step halves, and
most of the game scales by it; what doesn't is corrected in
`src/gta_physics60.c` (Phase 3.2) with instruction hooks (toolkit patch 0016:
`void at_XXXXXXXX(void)` runs just before that instruction in its lifted
function), at the places Framerate Vigilante corrects on PC, found again in
the Xbox build. Corrected: swimming (surface, crawl, diving, under water), buoyancy, cars
and bikes coasting, swinging doors, helicopter rotor start, the Skimmer on
water, burnouts, walking while aiming, the siren toggle (a horn tap under
150 ms), and the speed a climb settles at on the wall top (unbounded, it
passes the landing check's limit at 60 fps and its 500-point damage above
about 94; gta-reversed's analysis). Measured in game with `GTASA_PHYSLOG`, swimming at 60 fps is within
2% of 30 in every state (uncorrected it was half). Also corrected: a ped
pushing a car, the wheel spin of distant (on-rails) cars, and swimming's
wake, bubbles and splashes, made every frame: each such call goes through
with chance k, so at 60 the game asks for ~87 a second while crawling and
~41 are made (44 at 30).
Drowning, once breath is out: each frame's damage is truncated to a whole
number, so at 60 CJ lost 9.25 health a second against 10.1 at 30; frames are
paired at 60 so each pair truncates as one 30 fps frame does (10.05).
Driving, measured (Hotring Racer, full throttle down the LS airport runway,
`GTASA_PHYSLOG` speeds): 53.1 m/s after 10 s at 30 fps, 54.8 at 60, and 54.8
at 60 with `GTASA_PHYSFIX=0`: about 2-3% more at 60, from the game's own
physics at a smaller step, not the corrections, and left as it is (the
user's call after the play test). Coasting from 54 m/s for 1.5 s: -12.4 m/s
at 30, -11.7 at 60, -15.8 at 60 uncorrected.

Play test (Phase 3.3, 2026-12-08/09): driving, the Dodo, aiming, swimming
(air lasts the same), climbing, fist and gun combat, cutscenes and the frame
rate were fine at 60 fps; Driving School and Amphibious Assault are not
reached in the test save and stay untested. The 30 Hz logic with
interpolation fallback is not built (decided 2026-12-09). Fixed from it:

- Wrong textures (map tiles drawn as rail track, Ryder in Cleaning the Hood's
  cutscene in another texture, places now and then): patch 0017. Patch 0008's
  stand-in for the fork's pacing layer reported every picture as a blended
  one between two simulation steps, so the texture and cube-map caches never
  started a new hash epoch: a texture was hashed once, on its first upload,
  and the game's later loads at the same address, size and format were never
  seen. Before: 0 rehashes in 91,200 presents; after: each bound texture once
  a flip, 59.99 fps kept at 60 at Grove Street.
- The frontend map at 16:9 showed sea tiles and its crosshair in the sides:
  it fills the whole screen with sea, draws tiles far past the screen's
  edges and masks all but its window in black, all of which the 4:3 screen
  had cut off. `CMenuManager::PrintMap` (0x11A750) is wrapped and everything
  in it is squeezed, and a squeezed rectangle is now cut at the 4:3 edges.
  The faded squares on the map are the game's own, over areas not yet visited.

### Phase 2 (exit gate met, 2026-12-08)

`RECOMP_PB_BACKEND=vulkan` draws through the Vulkan backend of the PS5
Burnout 3 port's toolkit (xenophobentx/xboxrecomp, takedawn), ported onto
v0.19.0 as patches 0008 (backend) and 0009 (window presenter, render scale);
`NOTICE-takedawn.md` in the toolkit lists its files and notices. Vertex
programs and register combiners run on the GPU as GLSL; fixed-function batches
still go through the CPU transform. Frames go from the backend's render
targets to the swapchain on the GPU, never through guest memory.

- Milestone 1 (backend): title, menus, the Johnson house and Grove Street
  render correctly; mission markers are translucent.
- Milestone 2 (presenter and scale): 1x to 5x internal resolution; at 4.5x
  (2880x2160) the game holds its 30 fps cap indoors and at Grove Street (GPU
  23% busy outdoors, RTX 3090), and at 5x indoors (outdoors not measured);
  the CPU rasteriser managed 5 fps outdoors. Patch 0010 sized the texture cache for GTA SA (it re-uploaded
  ~440 textures a frame outdoors). Movies show through the same window.
- Milestone 3 (Hor+ 16:9, `src/gta_widescreen.c`): `RwCameraSetViewWindow`
  is replaced by hand and widens the scene camera's horizontal view window by
  4/3; the game keeps drawing its 640x480 surface (now anamorphic) and the
  window shows it 16:9. RenderWare's Im2D draws are wrapped and squeezed back
  about the centre, so the HUD, radar, text and menus keep 4:3 proportions in
  a centred 4:3 area, while full-width shapes (fades, backgrounds, effects)
  stay full width (not in the frontend map, and a squeezed rectangle is cut
  at the 4:3 edges: Phase 3.3). The game's own entity culling (frustum planes built from
  its FOV) is widened to match, and its sprite projection matrix is put back
  to 4:3 so coronas and other screen-placed effects take the same squeeze as
  the HUD; both through lifter wrappers (`sub_X_gen`, found by
  `tools/lift.sh` in `src/`). Checked: the Johnson house, Grove Street, the
  help box and subtitles, the pause menu and map; 30 fps at 6x (3840x2880)
  outdoors, GPU 26% busy.
- Milestone 4 (pipeline warm-up): the backend's pipeline-key list and
  `VkPipelineCache` (`~/.cache/gtasa_recomp/`) pre-build every pipeline on
  background threads at start: on a later boot the render thread compiled
  none. A cold boot compiled 67 shaders and pipelines on the render thread,
  141 ms in all, at most 5.4 ms each (a frame is 33 ms).
  `VK_EXT_graphics_pipeline_library` is not used (decided 2026-12-08: the
  cache already removes the stutter here, and the PS5 port has no Vulkan
  pipelines).

- Play-testing fixes (2026-12-08): the Im2D squeeze is off inside
  `CPostEffects::Render` (wrapper on 0x24C268), so the heat haze samples the
  screen where it draws (the squeeze had left ghost blocks in the haze);
  closing the window stops the NV2A thread and writes the pipeline cache
  before the window and SDL go (patch 0009: the thread had kept drawing into
  Vulkan memory the driver was unloading: all three closes seen at 4.5x and
  6x crashed; three closes at 6x since, none crashed); a deleted save's folder is removed
  (patch 0011: every overwritten save had left an empty folder in UDATA); ped
  shadows draw as soft shadows, not striped colour (patch 0012: the shadow
  cameras are X8R8G8B8, whose alpha reads 1 when sampled; patch 0013: the
  executor dropped the shadow gradient, drawn a row at a time as two-vertex
  lines, and lines are now as wide as the render scale; seen at 4.5x and 6x);
  the black and magenta wedges on the ground beside a ped are gone (patch
  0014: render targets of 128x128 or less, the shadows' own, are drawn at 1x
  as on the Xbox, since scaled their edge texels were half drawn and the
  ground took the colour of stale corners; patch 0015: the NV2A's
  rasterisation rules, window positions truncated to 1/16 pixel and
  diamond-exit lines, without which those targets kept an undrawn edge that
  showed as a faint line; checked headless with every small target seeded
  white).

Known gaps: a hang after the graffiti in Tagging Up Turf was seen once
(`GTASA_HANG_SECS` reports the next one); the aiming crosshair is in place at
16:9, and cutscene letterbox bars span the width; `RECOMP_VIDEO_WIDESCREEN=1`
(the console's own widescreen setting) hangs the boot before D3D starts; flips
issued inside a pushbuffer CALL are not held to the vblank (the menus before
the title flip thousands of times a second); fixed-function batches draw
without fog, and fixed-function lines and points not at all with the Vulkan
backend (the lines GTA SA was seen drawing use vertex programs).

### Phase 1 (exit gate met, 2026-12-08)

Boots through XAPI, plays the intro movies with sound (logos, intro; Start
skips), shows the title screen and menus at 40–100 fps, and starts a new game.
The intro cutscene plays with its audio and renders correctly (A skips it).
The first mission ("Big Smoke") plays through: the Big Smoke / Sweet & Kendl
cutscene, then the bike ride from the cemetery across Los Santos (Temple, Glen
Park, Jefferson, Idlewood) to Grove Street, with "Mission passed". Dying
("Wasted", hospital respawn) works. Saving at the Johnson house writes
`UDATA/54540082/<id>/GTA_SA.xsv` (202,772 bytes), and a fresh process loads it
back to the same spot. Memory stays well inside the console's 64 MB (contiguous
high-water 39.7 MB), with no faults.

In game the CPU rasteriser manages about 5 fps. fps is measured against the
wall clock since patch 0007; earlier figures of 0.3–1 fps were CPU time.
Mission markers draw as opaque white cylinders instead of translucent red or
yellow ones (a CPU-rasteriser blend gap). Both are Phase 2 work: the Vulkan
backend replaces the CPU rasteriser. Phase 1 runs on the stock CPU pushbuffer
executor and SDL window, an approved deviation from the plan.

The toolkit fixes this needed are in `patches/xboxrecomp/` and listed in
`analysis/54540082.toml` `[runtime].upstream_issues`. `tools/lift.sh` also seeds
virtual methods reached only through a vtable (`tools/vtable_seeds.py`,
`[lift].vtable_seeds`). Without them the game corrupted its memory after the
Big Smoke cutscene.

## Release

```sh
ps5/tools/build.sh                 # dist/PPSA99540/
ps5/tools/package.sh 0.2.0         # release/gtasa-ps5-0.2.0.elf, release/PPSA99540-0.2.0.zip, .sha256 of each
```

The release is one payload, `gtasa-ps5-<version>.elf` (`ps5/payload/bundle/`, about 15 MB).
It carries the title folder as an archive (`ps5/tools/make_bundle.py`: raw deflate per file,
decoded on the console by `inflate.c`; `code.bin` is stored as the slice of `eboot.bin` it
is), and when sent to the payload loader:

1. writes the title to `/data/homebrew/PPSA99540` (or over it wherever a launcher's mount or
   the usual homebrew folders show it), each file beside and renamed over, only when
   `.installer/bundle-id` differs or a file is missing; never the game, `userdata/`,
   `mods/`, `env.txt`;
2. installs the game when missing, with `install.c` at the payload's full speed, from
   `/data/gtasa/`, the title's `dump/`, then `gtasa/` on `/mnt/usb0-7` and `/mnt/ext0-1`:
   files are renamed into place, or copied when on another file system (`install_copy_folder`;
   the source removed unless under `/mnt/`); an image is unpacked and kept;
3. waits up to 90 s for the title on the home screen (`/user/app/PPSA99540/sce_sys/param.json`),
   asking ShadowMountPlus to scan (`POST http://127.0.0.1:10101/api/v1/scan`, from its API
   documentation) every 15 s when it answers. Registering the title itself is left to the
   launcher: on firmware 12 and later ShadowMountPlus does it through hooks in the shell,
   so any launcher that scans `/data/homebrew` works and the payload depends on none;
4. starts the title (`ps5/payload/common/launch.c`, as the installer payload does).

It does nothing while the title runs. Its log is `.installer/bundle.log`. For a test of the
home-screen step on a console without touching the real title, build it under another
title ID with `EXTRA_CFLAGS='-DBUNDLE_TITLE_ID=\"PPSA99549\" -DBUNDLE_TEST_START_WITHOUT_GAME'`
from a title folder whose `param.json` carries that ID (2026-12-11: ShadowMountPlus took the
scan request, the tile appeared 11 s later and the title started).
`ps5/tests/bundle_test.sh <your dump>` tests it on the host (fresh, again, update, image,
another drive, no game, wrong game, no launcher, sent twice, damaged).

The zip is the title folder as players install it by hand: `eboot.bin`, `code.bin`/`code.txt`,
`sce_sys/`, `sce_module/`, `payloads/gtasa-installer.elf`, `assets/`, `licenses/`, an empty
`dump/` (with its README) and `mods/`, `README.md` and `VERSION.txt`. It never holds
`env.txt`, `args.txt`, saves, an installed game or any disc file (checked). With no
`env.txt` the title runs on its defaults (`ps5/src/startup.c`), which log only start-up
lines and the periodic reports.
