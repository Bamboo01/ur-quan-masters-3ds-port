# The Ur-Quan Masters for Nintendo 3DS

A port of [The Ur-Quan Masters](https://sc2.sourceforge.net/) 0.8.0, the
open-source version of **Star Control II**, to the Nintendo 3DS: the full
campaign and Super Melee, with the 3DO voices and music, the Precursors'
remixes, a bottom screen that is actually useful, and battles drawn at
60 frames a second.

> **This is a vibecoded project.** Nearly all of the code, tools and
> documentation were written by an AI coding assistant (Claude, in Claude
> Code), directed and play-tested by a human on an OLD 3DS XL and in the
> Azahar emulator. It works, and a lot of care went into checking it, but
> the code has not been reviewed line by line by a person. Read it with
> that in mind, and please report what breaks.
>
> A fan project. Not made or endorsed by Toys for Bob; "Star Control" is
> their trademark, which is why the game is called The Ur-Quan Masters.

## Contents

- [Download and install](#download-and-install)
- [What's in it](#whats-in-it)
- [Controls](#controls)
- [Settings worth knowing](#settings-worth-knowing)
- [Building from source](#building-from-source)
- [Findings](#findings): what we learned the hard way
- [Known issues and untested](#known-issues-and-untested)
- [Repository layout](#repository-layout)
- [Credits and license](#credits-and-license)

For the long technical record (every subsystem, every console report,
how each problem was found), see [docs/PORTING-NOTES.md](docs/PORTING-NOTES.md).

## Download and install

The [Releases](../../releases) page has two downloads. Both are the same
game with the same content: the game data, the 3DO voices and music, and
all four Precursors remix discs.

**`uqm.cia` (recommended)** installs as a HOME menu title, with its own
icon and animated banner. Install it with FBI, either of two ways:

- **From the 3DS itself:** in FBI, choose *Remote Install → Scan QR
  Code* and scan this code. It always points at the latest release's
  `uqm.cia`. The 3DS needs an internet connection, and the download is
  about 390 MB, so it takes a while over the 3DS's Wi-Fi.

  <img src="docs/qr-cia.png" alt="QR code for the latest uqm.cia" width="200">

- **From a PC:** copy `uqm.cia` to the SD card, then in FBI choose *SD*,
  select `uqm.cia` and *Install CIA*. You can delete the file afterwards.

**`uqm-0.8.0-3ds-<date>-3dsx.zip`** is for the Homebrew Launcher. Copy
the zip's `3ds` folder to the root of the SD card, merging it with the
one already there. That puts `uqm.3dsx` and its `content` folder (about
385 MB) in `sdmc:/3ds/uqm/`; the game is then in the Homebrew Launcher's
list.

Either way:

- **Sound needs the DSP firmware**, `sdmc:/3ds/dspfirm.cdc`; dump it from
  your own console with [DSP1](https://github.com/zoogie/DSP1). Without
  it the game plays silently.
- Settings and saved games live in `sdmc:/3ds/uqm/userdata/`.
- `sdmc:/3ds/uqm/uqm.log` describes the last run: what loaded, what was
  slow, what went wrong. Send it along with a bug report.
- **A New 3DS is recommended.** The game uses its 804 MHz mode, L2 cache
  and third CPU core. An Old 3DS should start it, but has not been
  tested, and will be slower.

## What's in it

- **The whole game**: the campaign from the intro to the Sa-Matra, Super
  Melee, saving and loading, every menu on the 3DS buttons.
- **Voices and music**: the 3DO voice pack, the 3DO music and the
  Precursors' remixes, each switchable under Setup → Sound. The PC
  version's own music (tracker modules) is played by the 3DS's DSP
  hardware voices, the way an Amiga played it, at next to no CPU cost.
- **60 frames a second** in battle, HyperSpace, QuasiSpace and
  solar-system flight. The game itself still runs at its own 24 or 30
  steps a second, exactly as on a PC (so network play stays in step);
  the frames in between show everything between its last two positions.
- **The bottom screen**:
  - the star map, with touch: tap a star to see its name, distance and
    the fuel to get there, tap it again while flying to set the
    auto-pilot; L/R zoom it;
  - the flagship's status: fuel, crew, cargo, escorts;
  - a card for every ship, in the style of Star Control 1's spec cards:
    its weapons, what they do, and bar ratings (crew, battery, recharge,
    thrust, turning, speed, range, damage). Full size in the Super Melee fleet
    editor and ship picker, two half cards in battle. The descriptions are
    the Star Control II manual's own sentences (Star Control's for the
    Chenjesu and Mmrnmhrm), cut to fit; the manual has none for the
    Androsynth, whose card states plain facts;
  - a screen of its own for the last battle, with the Sa-Matra's shield
    generators spinning and going dark as they fall;
  - an on-screen keyboard wherever the game asks for text;
  - the controls, and which add-ons the game found, on the main menu;
  - a **notebook**, opened from the NOTES tab in the corner of every
    bottom screen: 20 lined pages to write on with the stylus, with a pen,
    an eraser and a CLEAR (touch it twice). It works by touch alone, so
    the game's buttons keep working while it's open: you can take notes
    mid-conversation and still pick your answers. Each page is saved as a
    picture you can open on a PC, `sdmc:/3ds/uqm/userdata/notes/pageNN.bmp`.
- **Super Melee extras**:
  - **The flagship as a melee ship**, designed in an editor (the
    starbase outfitting screen, cut down to what matters in a fight; open
    it from the main menu's bottom screen). Its point value is what its
    parts cost: 2 for the hull, plus a point per 1,000 RU of modules.
  - **Play over Wi-Fi or local wireless**, with a lobby that finds games
    by itself. "Original rules" games can also be played with UQM on a PC
    by address, using the same protocol.
- **An installable title** with an animated HOME-menu banner: the fleet
  from the title card jumps in over "The Ur-Quan Masters", to the
  flagship's victory tune.

## Controls

| 3DS | Menus | Flight and combat |
|---|---|---|
| D-pad / Circle Pad | move | turn, thrust (up) |
| A | select | fire weapon |
| B | cancel, go back | special |
| X | remove a ship from a fleet, search the star map | |
| Y | backspace; put the flagship in a fleet slot | |
| L / R | page up/down, zoom | zoom the bottom screen's star map |
| ZL / ZR (New 3DS) | home / end in text | |
| Start | cancel, game menu | **escape** in a campaign battle; **quit** in a Super Melee battle |
| Select | pause | pause |

- **Escape** (Start, campaign): the flagship turns red and warps out.
  By the original rules, only once the Starbase is on your side and not
  while carrying the bomb.
- **Leaving Super Melee**: B or Quit in its menu; in a battle, Start asks
  "Really quit?".
- **Text**: type on the bottom screen's keyboard, or with the buttons:
  Up/Down pick a letter, L/R change case, Y deletes, A accepts, B cancels.
- Ship controls can be rebound under Setup → Controls. Deleting
  `userdata/override.cfg` (menus) and `userdata/flight.cfg` (ships)
  restores the defaults.

## Settings worth knowing

In `sdmc:/3ds/uqm/userdata/uqm.cfg`, beyond what Setup offers:

| Setting | Default | What it does |
|---|---|---|
| `smoothmotion = BOOLEAN:false` | on | Turns the 60 fps in-between frames off (back to 24/30). |
| `dspmusic = BOOLEAN:false` | on | Plays the PC music through MikMod (software) instead of the DSP's voices. |

Setup → Sound → quality "high" plays the PC music like "medium": MikMod's
high-quality mixer was far too heavy for a 3DS (see [Findings](#findings)).

## Building from source

Everything builds in Docker; besides Docker you need a bash shell (Git
Bash on Windows) and Python 3.

```sh
./docker-build.sh                    # -> uqm.3dsx (devkitPro's devkitARM image)
./docker-build.sh DEBUG_TOOLS=1      # with test scripting, screenshots, fps log
./tools/get-content.sh all           # game data and add-ons -> downloads/
./tools/make-cia.sh                  # -> uqm.cia, with all of downloads/ in it
./tools/make-cia.sh --no-addons      # a 13 MB .cia; add-ons then go on the SD card
python3 tools/make-release.py        # dist/: uqm.cia and the Homebrew Launcher zip
```

- The patched UQM source is in `uqm-0.8.0/`;
  `patches/uqm-0.8.0-3ds.patch` (made by `tools/make-patch.sh`) is the
  whole change against upstream 0.8.0. The port's own code is in
  `platform/3ds/`.
- `tools/make-cia.sh` builds a second Docker image the first time, with
  makerom, bannertool, pycgfx and Python 3.12, for the title, its icon
  and its animated banner. Options: `--from left|right` (the banner
  fleet's direction), `--still-banner`, `--banner-spin N`, `--cci` (a
  cartridge image that emulators run without installing).
- No game content is in this repository; `tools/get-content.sh` fetches
  it from the official sources. `tools/make-release.py` copies `uqm.cia`
  into `dist/` and zips `uqm.3dsx` with the content from `downloads/`,
  laid out as on the SD card (`--no-content` for a 1 MB zip without it).
  The QR code in `docs/qr-cia.png` links to
  `releases/latest/download/uqm.cia`, so it keeps working as long as each
  release has an asset named exactly `uqm.cia` and is not marked as a
  pre-release.
- Testing aids: `tools/make-test-saves.py` makes saves that start at the
  Starbase, in Mars orbit, at the Sa-Matra, and at the Sa-Matra with
  escape allowed; `tools/modtest/render.c` plays a module through the DSP
  player's logic into a WAV file on a PC; debug builds read button
  scripts from `sdmc:/3ds/uqm/autoinput.txt` and dump screenshots. See
  the porting notes.

## Findings

These are the lessons that cost the most to learn. Most of them only
showed on a real console, and several are worth knowing for any 3DS
homebrew.

### The emulator is not the console

Azahar was used for nearly all testing. It runs the game well, which is
exactly why it hid most of the serious bugs:

- **File access is far cheaper in the emulator.** Each file-system
  request cost about 0.3 ms in Azahar and **2.5–3.6 ms on a New 3DS XL**,
  measured from the console's log, when reading from an installed title's
  RomFS.
- **It does not enforce thread safety on the GPU.** Two threads using
  citro3d at once ran fine in the emulator and crashed the console within
  minutes.
- **Reading through a null pointer does not fault in the emulator.** It
  does on the console.
- **CPU starvation does not show.** A thread that left the game no CPU
  time on the console ran happily in the emulator.
- **Settings differ.** The worst slowdown on the console came from a
  Setup option ("high" sound quality) that the emulator's copy didn't
  have. When a bug only shows on a console, test with *that console's*
  `uqm.cfg`.
- **No sound without `dspfirm.cdc`, even in the emulator.** Azahar's HLE
  DSP accepts a dummy 32 KB file, which is enough to test the audio code
  paths.

### Reading files: thousands of tiny reads

UQM reads its data a few bytes at a time: zip headers, libpng chunks,
Ogg pages, and each speech clip opened again for every page of
subtitles. On a PC that's free. On a 3DS every `read()` is an IPC request
to the file system, and inside an installed title's RomFS the system
decrypts and hash-checks a whole 4 KB block for each one. One font took
**490 requests**; the start of a conversation took seconds.

Fix: a per-file read cache in uio's stdio layer (4 KB pieces, 16 KB when
reading sequentially, 16 pieces per open file). The font now takes 2 or
3 reads. One recursive lock covers the cache and uio's seek-then-read
pairs, which upstream had marked `TODO: lock handle` and which threads
share.

### devkitPro's SDL 1.2 and the GPU

- `SDL_UpdateRect()` on the 3DS hands the picture to SDL's own video
  thread, which drives citro3d while the main thread also does.
  **Nothing keeps the two apart; on a console that crashes**
  (`svcBreak` in `gxCmdQueueClear`). The port draws the top screen itself
  from the main thread (`platform/3ds/present.c`), into SDL's own render
  target, `VideoSurface1`, because VRAM is full.
- The surface SDL hands the game is a shadow surface in ordinary heap
  memory, which the GPU cannot read. It has to be copied into linear
  memory before the display transfer, or the screen stays black.
- `SDL_Quit()` before any video mode is set crashes in
  `N3DS_VideoQuit()`, which writes through a screen surface it does not
  have yet. This bites when the game stops early, for example with no
  game data.

### Threads and the CPU

- **The 3DS does not share time between threads of equal priority**: one
  runs until it waits. SDL creates its threads **one priority step above
  their creator**, so UQM's music decoder outranked the game.
- When decoding got expensive, the decoder left the game almost no CPU:
  **0 fps with sound still playing.** It now runs on the **New 3DS's
  third core** (core 2; the title needs `CanAccessCore2`), beside the
  game instead of taking turns with it.
- UQM decoded the first 64 buffers of every new piece of music (about
  1.5 s of it) **on the game thread** before going on: a hitch at every
  music change and every victory tune. Now the game decodes 8 and the
  decoder thread the rest.
- MikMod's "high" quality mixer (4× oversampling, reverb, surround) cost
  an estimated 17 ms of CPU for every 23 ms of music on the console.

### Tracker music on the DSP

UQM's PC music is 63 four-channel ProTracker modules. Mixing them in
software is wasteful when the 3DS's DSP has 24 voices that resample and
mix in hardware. `platform/3ds/modplay.c` is a ProTracker player that
makes no sound itself; `moddsp.c` gives each module channel a DSP voice
(channels 20–23; SDL uses channel 0 and owns the DSP's frame callback,
so the player keeps time on its own thread). Each instrument's sample
plays straight from linear memory, its loop as a second, looping DSP
buffer.

What it took to sound like UQM's MikMod rather than ProTracker:

- **A third of the modules use notes outside ProTracker's three
  octaves.** MikMod's note table has seven, so those notes play as
  written instead of being folded into range.
- **MikMod's pitch is the PC trackers' rule**, 8363 Hz at period 428,
  about 0.9% above an Amiga's PAL clock. With the Amiga clock everything
  was audibly flat.

It was checked without ears: `tools/modtest/render.c` renders the player
to a WAV file, compared against UQM's own MikMod output dumped from the
game, and against libopenmpt. Timing, song lengths and pitch match;
loudness is calibrated to MikMod's.

### 60 frames a second

UQM moves everything in steps: 24 a second in battle, 30 in solar
systems. Speeds, weapons and network play are all counted in steps, so
steps can't come faster. The port draws frames in between:

- **Guessing ahead (extrapolating) shook visibly on the console.** Every
  wrong guess (a turn, a bounce, the camera's coarse scrolling) got
  snapped back 24 times a second. Drawing **between the last two real
  positions** (one step late) is smooth and never moves anything
  backwards.
- **UQM stores a laser's length and direction in its velocity.** Anything
  that moved new objects by their velocity drew every laser a whole
  length back, out of the back of its ship. New shots and lasers now
  move with their own ship for their first step.
- **An object's "parent" is a ship only in battle.** In a solar system,
  an alien fleet's marker keeps its fleet record there. Reading that as
  a ship crashed the game on entering the Spathi system, the first one
  with several fleets in it; one fleet alone (the Zoq-Fot-Pik scout)
  happened to read as "no ship". Only real battle ships count now.
- A zoom, a warp-in or a teleport is drawn as a plain step, with no
  frames in between.

### The installable title and its banner

- The `.cia` carries the game data in its RomFS. uio needed to learn that
  `romfs:` is a device and not a folder.
- Upstream reads the star list only once a game has started, so the
  flagship editor, opened from the main menu, read through a null
  pointer. Fine in the emulator, a crash on the console.
- **3D HOME-menu banners**, from banners built with
  [pycgfx](https://github.com/skyfloogle/pycgfx) and tried on a console:
  - The HOME menu **turns every banner model once every 10 s** about the
    vertical axis. Only billboards on that axis stand still; anything
    else orbits.
  - Linear position keys on top-level nodes and billboarding work.
    Rotation keys froze the system, and stepped scale keys on child nodes
    crashed the HOME menu.
  - Scenes of 21 or more nodes crashed; 19 played. Render layers 0, 1
    and 3 were fine. The model must stay under 512 KB.
  - The banner here moves its ships against the turn so they still fly
    straight. Which way the turn goes is a guess (`--banner-spin`).

### Smaller things

- Escaping a battle follows the original rules (Starbase allied, no
  bomb aboard). Nothing was wrong with it; it just isn't available early
  in the game.
- Upstream Super Melee had no button for "quit" (F10 on a PC), so a
  battle between two computers could not be left. Start does it now.
- A Super Melee flagship's value follows its parts, and each side counts
  by its own design. In network games the designs are exchanged on
  connecting, so both machines agree on the fleet totals.
- `uqm.log` now records slow loads (with read counts), slow music starts,
  stalls of a third of a second or more, and what decoding costs per
  second of sound. That's how most of the console-only problems were
  found.

## Known issues and untested

- **Network play between two consoles** is still being sorted out. The
  first tries found local wireless battles stalling and games dropping
  after a while, and Wi-Fi games that were found but couldn't be joined;
  fixes for all three are in, tested between two emulators (emulators
  have no local wireless, so its stream code is tested over UDP) but not
  yet on consoles. If it still fails, `uqm.log` from both consoles says
  where (`[3ds] network:` and `[3ds] local stream` lines).
- **Old 3DS**: untested, and likely slower. The 60 fps frames back off
  automatically when the game's steps start running late.
- Network play against UQM on a PC, and a connection dropping mid-battle.
- Whether sound comes back after sleep mode or a trip to the HOME menu.
  SDL's audio driver turns itself off when the DSP is cancelled.
- The banner's turn direction (see above).
- When the PC music plays on the DSP and nobody is speaking, the
  conversation screen's oscilloscope stays flat: there is no waveform to
  show.
- Setup → Controls: once a rebind starts, the next button pressed is
  taken; there's no backing out. Select pauses everywhere, even while
  typing.
- Escaping the final battle (only possible with a doctored save) goes
  to the ending, as upstream does.

## Repository layout

| Path | What |
|---|---|
| `platform/3ds/` | The port's own code: startup and system glue (`uqm3ds.c`), top-screen presenter (`present.c`), bottom screen (`bottom.c`), ship cards (`shipcard.c`), notebook (`notebook.c`), melee flagship (`meleeflag.c`), network lobby and local wireless (`lobby.c`, `netlocal.c`), DSP music (`modplay.c`, `moddsp.c`), button texts (`texts.c`), title settings (`uqm.rsf`) |
| `uqm-0.8.0/` | UQM 0.8.0's source with the port's changes, each marked `[3DS port]` |
| `patches/` | Those changes as one patch against upstream |
| `tools/` | Content download, `.cia` packing and banner, test saves, module test renderer, release files |
| `docs/PORTING-NOTES.md` | The detailed technical notes |
| `docs/qr-cia.png` | QR code of the latest release's `uqm.cia`, for FBI's Remote Install |
| `Makefile`, `sources.mk`, `docker-build.sh` | The build |

## Credits and license

- **The Ur-Quan Masters / Star Control II**: Toys for Bob (Paul Reiche
  III, Fred Ford and team), and the UQM project, who opened it up.
- **The 3DO voices and music**: Toys for Bob. **The remixes**: The
  Precursors.
- **The ship descriptions** on the cards: the Star Control and Star
  Control II manuals (Accolade / Toys for Bob), as kept by the Star
  Control archive at
  <https://www.star-control.com/hosted/scwc/species/>.
- **Tools and libraries**: devkitPro (devkitARM, libctru, citro3d, 3DS
  SDL 1.2), makerom (3DSGuy's Project_CTR), bannertool, pycgfx
  (skyfloogle), libmikmod and Tremor (via UQM), and the Azahar emulator
  for testing.
- **This port**: vibecoded with Claude (Anthropic) in Claude Code,
  directed and tested by the repository's owner.

The code is under the **GNU GPL, version 2 or later**, like UQM itself
(see `uqm-0.8.0/COPYING`). The game's content (voiceovers, dialogue,
graphics, sounds and music) is copyright Toys for Bob or its creators,
and is used under **Creative Commons BY-NC-SA 2.5**; UQM's terms also
allow it to be copied freely as part of a distribution of The Ur-Quan
Masters, which is how the `.cia` release carries it. None of that
content is in this repository. The ship descriptions quoted in
`platform/3ds/shipcard.c` come from the original games' manuals, which
UQM's licenses do not cover; they belong to their authors.
