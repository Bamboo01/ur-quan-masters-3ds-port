# Porting notes: The Ur-Quan Masters on the Nintendo 3DS

The long record of how the port works and what was found while making
it, subsystem by subsystem: building, the `.cia`, the SD card layout,
controls, the 60 frames a second, loading, the music on the DSP, the
bottom screen, Super Melee over the network, and the status of each
console report. For what the project is, how to install and build it,
and the main findings in short, see the [README](../README.md).

Paths and commands here are relative to the repository's root.

## Building

You need Docker. The build runs in the official `devkitpro/devkitarm`
image, so no local devkitPro install is needed. The container mounts the
repo at `/work`, which also avoids `make`'s trouble with the spaces in
this folder's path.

```sh
./docker-build.sh -j8                       # -> uqm.3dsx
./docker-build.sh -j8 DEBUG_TOOLS=1         # debug build, see "Debug tools"
./docker-build.sh clean
```

With a local devkitPro install (`DEVKITARM` set), plain `make` also works
from a path without spaces.

### An installable title (.cia)

```sh
./tools/make-cia.sh                         # -> uqm.cia, with everything
./tools/make-cia.sh --no-addons             # the game data only
./tools/make-cia.sh --from left             # fleet as on the title card
./tools/make-cia.sh --cci                   # also build/cia/uqm.cci
./tools/make-cia.sh --still-banner          # the banner does not move
```

`uqm.cia` installs to the HOME menu (with FBI or similar) with its own
icon and banner, and carries all of the game's content in its RomFS: the
game data and the add-ons (the voices, the 3DO music and the four remix
discs; see "Voices and music"). The script takes whichever add-on packs
`tools/get-content.sh` has put in `downloads/`; with all of them the
title is about 390 MB, so FBI takes a few minutes to install it. Nothing
then needs to go on the SD card but `dspfirm.cdc` for sound; the game
keeps its settings and saves in `sdmc:/3ds/uqm/userdata/`. With
`--no-addons` the title carries only the game data (about 13 MB) and
takes the add-ons from `sdmc:/3ds/uqm/content/addons/`. `--cci` also
writes `build/cia/uqm.cci`, the same title as a cartridge image, which
emulators start without installing.

The icon is UQM's own application icon, the Ur-Quan Dreadnought. The
banner is the flagship and her escorts over "The Ur-Quan Masters", both
lifted off the game's title card, on a clear background (the HOME menu
shows through), and selecting the title plays the flagship's victory
tune. The title card is not in this repo, so the script needs the content
package (looked for in `downloads/`, or set `UQM_CONTENT`). Another title
can take the place of the card's: any picture with transparency, in
`downloads/banner-title.png` or where `UQM_BANNER_TITLE` says. The packing
tools (makerom, bannertool and pycgfx, at pinned revisions, and Python
3.12) are built into a Docker image the first time, which takes a few
minutes.

The banner moves: the fleet jumps in from the right over the title, the
lead escorts first, then the flagship, then the rest, each group fast
with a hard brake; it holds, and before the animation starts over, every
10 seconds, it flies on out to the left in the same order.
`build/cia/art/preview.gif` shows the plan. On the card the fleet flies
to the right; coming in from the right it is mirrored to face the way it
flies, and `--from left` keeps it as the card has it.

`tools/cia/banner_art.py` cuts the title and three groups of ships off
the card as separate pictures and sets the timing; `tools/cia/banner_model.py`
makes them into a 3D banner model, four flat pictures with position
keys, converted by [pycgfx](https://github.com/skyfloogle/pycgfx), and
bannertool wraps it with the tune. The HOME menu is particular about
banner models, and no emulator shows them, so the model keeps to what
banners made the same way were seen to play on a console (see the notes
at the top of `banner_model.py`). One thing there rests on a guess: the
HOME menu turns every banner model about the vertical axis once every
10 seconds, which would carry the ships round in a circle instead of
straight across while they fly. Their keys go round the other way to
cancel that, and which way is right has not been seen yet. If the fleet
comes in on a curve, or swings toward or away from the viewer, pack again
with `--banner-spin -1` (or `0`, no correction); once in place it is
unaffected either way. `--still-banner` gives the still picture instead,
as before.

`platform/3ds/uqm.rsf` says what the title may do (SD card, sound,
sockets, local wireless) and holds its unique ID, `0xF5C21`; change that
if it clashes with a title you have installed.

## SD card layout

The game data is **not** in this repo; it comes from the SourceForge
`sc2` project. The `.cia` carries it (see above); the `.3dsx` needs it on
the SD card. `tools/get-content.sh` downloads it and, given the game's
folder on the card, puts everything in place:

```sh
./tools/get-content.sh --install /path/to/sd/3ds/uqm all
./tools/get-content.sh --install /path/to/sd/3ds/uqm content voice
```

```
sdmc:/3ds/uqm/uqm.3dsx
sdmc:/3ds/uqm/content/version                      <- uqm-0.8.0/content/version
sdmc:/3ds/uqm/content/packages/uqm-0.8.0-content.uqm
sdmc:/3ds/uqm/content/addons/                      <- the optional add-ons, below
sdmc:/3ds/uqm/userdata/                            <- created on first run (config, saves)
sdmc:/3ds/uqm/uqm.log                              <- log of the last run
sdmc:/3ds/dspfirm.cdc                              <- needed for sound on real hardware
```

Without `dspfirm.cdc` the game runs silently instead of exiting. Dump it
with the DSP1 homebrew.

With the `.cia`, nothing in `content/` is used (unless the title was
packed with `--no-addons`; it then takes `content/addons/`).

The `version` file only marks the content folder. If it is missing, the
folder is used anyway as long as the content package is in
`content/packages/` (or straight in `content/`). If the game finds no
game data at all, it says so on the top screen, with what it did find on
the card, and waits for a button before closing.

### Voices and music

The game itself comes with the PC version's music and no speech. Three
add-ons change that; the `.cia` carries them, and the `.3dsx` uses each
as soon as its files are in `content/addons/`. Each has a switch under
Setup → Sound:

| Add-on (`get-content.sh` name) | Files | Size | Switch |
|---|---|---|---|
| Voice acting (`voice`) | `uqm-0.8.0-voice.uqm` | 115 MB | Speech |
| The 3DO version's music (`3domusic`) | `uqm-0.8.0-3domusic.uqm` | 19 MB | 3DO Remixes |
| The Precursors' modern remixes (`remix`) | `uqm-remix-disc1.uqm`, `-disc2`, `-disc3`, `-disc4-1` | 240 MB | UQM Remixes |

Where more than one has a tune, the remixes win over the 3DO music, and
either over the PC music. The remix packs also give the main menu music,
which it otherwise lacks. Upstream leaves the remixes switched off until
asked; this port uses them when they are installed.

In Setup, Left and Right only move the highlight along a row: **A**
makes the choice. The sound switches take effect the next time the game
is started.

### Azahar (emulator)

Azahar's virtual SD is `%APPDATA%\Azahar\sdmc\`; set it up as above.
`tools/run-azahar.ps1` copies the fresh `uqm.3dsx` there, boots it, and
prints `uqm.log`. Its window screenshot only works when the Azahar window
is actually visible on the desktop. The reliable way to see the screen is
a `DEBUG_TOOLS=1` build (below).

With Azahar's default keyboard mapping: A=`A`, B=`S`, X=`Z`, Y=`X`,
D-pad=`T`/`F`/`G`/`H`, L/R=`Q`/`W`, Start=`M`, Select=`N`, and the Circle
Pad is on the arrow keys.

### Debug tools

A `DEBUG_TOOLS=1` build adds:
- **Screen dumps**: the game's framebuffer (the top screen) is saved as
  `sdmc:/3ds/uqm/shot0-9.bmp` once a second (rolling).
- **Scripted input**: if `sdmc:/3ds/uqm/autoinput.txt` exists, its button
  presses are played back, so a test can run unattended. One step per
  line, `<ms since previous step> <action>`; actions are `up` `down`
  `left` `right` (D-pad), `a` `b` `x` `y` `l` `r` `start` `select` `zl`
  `zr`, `hold <button> <ms>` (hold any of those), `press <button>` and
  `release <button>` (held while the script goes on), `tap <x> <y>`
  (touch the bottom screen), `drag <x> <y> <x> <y> ...` (touch events
  along a path), `pen <x> <y> <x> <y> ...` (made-up touch screen
  readings along a path for the notebook, see "Notebook"), `shot <name>` (save `<name>.bmp` for the
  game's top-screen picture, `<name>_lcd.bmp` for what the top LCD's
  framebuffer holds, and `<name>_bot.bmp` for the bottom screen), `burst <name> <n>` (save
  the next n pictures of the top screen, up to 16, as `<name>_00.bmp`...
  and log when each went out, with what the in-between frame code did
  meanwhile), `mark <text>` (log line) and `end`. At the end of the
  file the script waits for more lines, so a running game can be driven
  step by step by appending to it (Select pauses the game in between).
  For example, this starts a Super Melee battle from a cold boot:

  ```
  10000 down
  400 down
  400 a
  3000 a
  3000 a
  3000 a
  2000 shot battle
  ```
- **Load timing**: every resource that takes 20 ms or more is logged with
  its SD-card call count, bytes and time.
- **Frame rate**: once a second, the log gets the pictures shown, the
  game steps, the pictures drawn in between (and left out because the
  last one was not shown yet), how long the main thread took to draw
  a picture, and the game thread's time for each battle step and for each
  bottom-screen picture.
- **A third way to connect** in the Super Melee network dialog, "Test:
  local stream over UDP": the code local wireless play uses, run between
  two emulators on one PC (which have no local wireless).

### Test saves

`tools/make-test-saves.py <a save from Sol> <save folder>` writes four
saved games (slots 40 to 43) that start in parts of the campaign which
take a while to reach: at the Earth starbase with money to spend, in
orbit around Mars with landers aboard, and about to fight the Sa-Matra in
a fully fitted flagship, once as it is and once with running away
allowed (the Starbase on your side, no bomb aboard), to try the escape. See the comment at its top for how a 0.8.0 save
is laid out.

## Controls (defaults)

On first run the port writes `userdata/override.cfg` (menus) and
`userdata/flight.cfg` (ships). Delete them to restore these defaults, or
rebind ship controls under Setup → Controls. A file that still holds an
older build's defaults is replaced with the current ones; an edited file
is left alone.

| 3DS | Menus | Flight / combat |
|---|---|---|
| D-pad / Circle Pad | move | turn / thrust (up) |
| A | select | weapon |
| B | cancel; cancel text entry | special |
| X | remove ship (Super Melee fleet), search and next match (star map), ship spin (shipyard) | |
| Y | backspace (text entry); put the flagship in a Super Melee fleet slot | |
| L / R | page up/down, zoom out/in | zoom the bottom screen's star map out/in |
| ZL / ZR | home / end (text entry cursor) | |
| Start | cancel (game menu) | escape; in Super Melee, quit |
| Select | pause | |

In a campaign battle Start is the flagship's escape (it turns red, then
warps out; the original's rules: only once the Starbase is on your side,
and not with the bomb aboard). In a Super Melee battle, where nobody can
run away, Start asks whether to quit the battle, as F10 does on a PC
(back to the Super Melee menu); B in the Super Melee menu leaves Super
Melee.

Text (save names, captain and ship names, team names, the star search,
a network address) is typed on the keyboard that the bottom screen shows
meanwhile, or with the buttons: Up/Down pick the letter, L/R change its
case, Left/Right move the cursor, Y deletes, A accepts and B cancels.

## Frame rate

UQM moves everything a step at a time: 24 steps a second in battle and
HyperSpace, 30 in a solar system, as on a PC. Speeds, turning and weapons
are all counted in steps, so the steps cannot come more often without
changing the game, and network play keeps two machines in step by
counting them. Upstream draws one picture per step. This port draws one
at every refresh of the 3DS screen, 60 a second, in battle (Super Melee
and the campaign), HyperSpace and QuasiSpace, and solar-system flight.

The pictures in between show everything between the last two places the
game put it, so everything is shown one step late (1/24 second in
battle): it moves evenly from one real position to the next. Turning,
firing and anything new show at once. Nothing the game keeps is changed:
the pictures are drawn from a copy of the list of what is on screen, and
the steps come exactly as often as before, so the game plays the same,
at the same speed, and network play with a PC is unaffected.

An earlier version guessed ahead instead, from each thing's velocity, so
as not to be late. On a console that made things shake: whenever a
guess was off (a turn, a bounce, the view's own coarse scrolling), the
next step put it right with a jump back, 24 times a second.

- Something a ship has just made, by the ship (a laser from its nose, a
  shot), moves with the ship in its first step, and then on its own: the
  ship is drawn a step late, so the shot starts where the ship is drawn.
  A new laser never moves by its velocity, which UQM uses for its length
  and direction; it was being drawn a whole length back, out of the back
  of its ship. The ship is found through the element's `pParent`, which
  is a ship only in battle: in a solar system an alien fleet's element
  keeps its IP group there (ipdisp.c). An IP_GROUP is smaller than a
  STARSHIP, so `hShip` was read from the next slot of the group table:
  zero (harmless) beside a lone group such as the Zoq-Fot-Pik scout,
  but another group's data in a system with several, which stopped the
  game on an assertion (the Spathi's, after Pluto). Only pointers into
  `race_q` count now.
- A step that zooms the view, or jumps it (a ship warps in or
  teleports), is shown on its own, as before. With Setup's smooth melee
  zoom (the port's default is the stepped zoom) that means none in
  between while the view is zooming.
- If steps keep starting late (meant for the slower Old 3DS), the
  pictures in between stop for two seconds rather than slow the game
  down.

Menus, the star map, conversations, planet orbit and the lander are drawn
as upstream: when something changes, at the rates the game uses for
them.

To switch it off, add `smoothmotion = BOOLEAN:false` to
`userdata/uqm.cfg`; there is no Setup entry for it.

In Azahar (New 3DS mode) battles show 55 to 60 pictures a second instead
of 24, HyperSpace 54 to 59, and solar-system flight 58 to 60 instead of
30.

The pictures reach the top screen through `platform/3ds/present.c`, not
through SDL. devkitPro's 3DS SDL shows a picture from a thread of its
own, which uses the GPU while the main thread is copying the next picture
for it; nothing keeps the two apart, and when they meet, citro3d stops
the program. On a console that crashed Super Melee within minutes (the
emulator does not catch it). The port now copies the picture and draws
it on the screen from the main thread alone, into SDL's own render
target, and SDL's thread is never woken.

## Loading

The game data comes out of the zip packs (`.uqm`) inside the installed
title's RomFS, or on the SD card. Upstream reads them a little at a
time: the zip header of each picture, then the picture, libpng a few
bytes at a time, the Ogg decoder in chunks, and each clip of speech
opened once for every page of its subtitles. Every one of those reads
is a request to the 3DS's file system, and each request has a high
fixed cost, the more so in a RomFS, which the system decrypts and checks
4 KB at a time whatever was asked for. A font (95 pictures) took 490
requests, the starbase commander's animation 489; on a console a
conversation or a new screen stood still for seconds.

So the port reads files that are opened only for reading through a
cache (`libs/uio/stdio/stdio.c`): in 4 KB pieces, or 16 KB when the
reading goes straight on from the last piece (music, speech, files that
lie together), keeping the last 16 pieces of each open file; reads of
16 KB or more go straight through. A font now takes 2 or 3 reads, the
commander's animation 125 requests (mostly looking names up, which a
RomFS answers from memory), and the second and later openings of a
speech clip none. One lock covers these reads and uio's seek-then-read
pairs (`libs/uio/fileblock.c`), since the music thread and the game
read the same open packs.

Music and speech are decoded by a thread of their own. Decoding is heavy
for a 3DS (an Ogg Vorbis track, and the PC music's MikMod modules more
so), and that thread has to outrank the game to keep the sound going, so
on the game's core it could leave the game next to no time: on a console
with the PC music at "high" quality, Super Melee and the campaign stood
at a frame every few seconds. On a New 3DS it now runs on the third CPU
core, which the game's main thread does not share (`libs/sound/stream.c`,
`UQM3DS_StartCoreThread()`); the log says which (`sound stream decoder:
on a core of its own`). An Old 3DS has no core to spare, and the thread
stays the task upstream makes.

Starting a piece of music used to decode its first 64 buffers, about a
second and a half of it, before the game could go on: a hitch at every
change of music and every victory tune. With the decoder on its own core
the port decodes 8, and the decoder the rest, one each time round; it also
looks for work every 1/50 second instead of 1/10 when nothing is playing,
so the 8 last until it takes over. (Without a core of its own, filling
them as fast as it could kept the game from running; there the game fills
all 64, as upstream.)

Sound quality "high" plays the MikMod music as "medium" (MikMod's
high-quality mixer, with reverb and surround, took about 17 ms of every
23 ms of music on a console); medium still interpolates, at 44.1 kHz.
The log's lines are written one at a time (`libs/log/uqmlog.c`): with
threads on two cores, lines from both ran into each other.

`uqm.log` notes, in every build, loads of 150 ms or more (the first 60)
with how many reads they made, music that took 100 ms or more to start,
anything that held the game up for a third of a second (see "Status"),
and, for each piece of streamed music or speech, every 10 seconds of it,
how long decoding a second of it took (`[3ds] decoding ...: N ms for
each second of sound`; the first 40).

## The PC music on the DSP

The game's own music (the PC version's, when the 3DO music and the
remixes are off, and the ships' victory tunes) is 63 ProTracker modules:
four channels of short instrument samples, which an Amiga's sound chip
played back at changing pitches and volumes. Upstream renders them with
MikMod, mixing every channel in software, sample by sample, which a 3DS
can ill afford. The port plays them as an Amiga did: the 3DS's DSP has
24 voices that resample and mix in hardware, and four of them (channels
20 to 23; SDL's sound is on channel 0) play a module's four channels,
each from the instrument's sample in memory, looping it as the module
says. The CPU only works out, 50 times a second, what each channel plays
next (`platform/3ds/modplay.c`, a ProTracker player that makes no sound
itself; `platform/3ds/moddsp.c` hands its results to the DSP, from a
thread of its own on the New 3DS's third core). `libs/sound/music.c`
gives the DSP every module the music system loads and plays it there
when it is played as music; play, stop, pause, volume, fades and "is the
victory tune over" work as before. Ogg music (3DO, remixes) and speech
still stream.

It plays the modules as MikMod does where the two differ from
ProTracker: notes in seven octaves (a third of UQM's modules use notes
outside ProTracker's three), and pitch by the PC trackers' rule (8363 Hz
at period 428, 0.9% above an Amiga's). Checked against MikMod's own
output for the same modules, decoded by the game in the emulator:
`tools/modtest/render.c` plays a module through `modplay.c` the way the
DSP does and writes a WAV file. All 63 modules against libopenmpt: median
correlation of the loudness over time 1.000, of the spectrum 0.997, the
worst 0.94; six against MikMod's output: same lengths (to 0.03 s), the
same pitch, loudness over time 0.94 to 1.00, and the level matched. In
the emulator the four voices play (the debug build logs them), the music
starts and ends as it should, and battles run at 54 to 59 frames a
second. What a console's DSP makes of it has not been heard yet.

Differences: the DSP interpolates its own way (polyphase), and notes
above 4 times the DSP's rate (a few clicks in three modules) are held to
it. The conversation screen's oscilloscope, when nobody is speaking,
showed the music; with the music on the DSP there is nothing to show
and it stays flat. `dspmusic = BOOLEAN:false` in `userdata/uqm.cfg`
puts MikMod back.

The music on the DSP is outside UQM's sound sources, so everything that
asks whether music is playing has to ask the DSP player too. `PLRPlaying`
did from the start; `SoundPlaying` (in `libs/sound/sound.c`, behind
`WaitForSoundEnd (TFBSOUND_WAIT_ALL)`) did not until the first console
report: the red alert jingle at the start of an encounter
(`InitEncounter`, which waits for it to end and then stops the music)
was stopped as soon as it started. Paused music counts as not playing,
as with UQM's own streams. In Azahar this only shows with the PC music
chosen and a `dspfirm.cdc` (a dummy one does) on its SD card: without
one, the music falls back to MikMod.

A jump back in the song order (effect Bxx) is followed whether or not
the music loops, as UQM's MikMod does (UQM sets its `loop` on in
`modaud.c`); the end of the order list is what ends music that does not
loop. Until the eighth report `modplay.c` ended such music at its first
jump back, and two modules played once have one: the ending's
`victoryf.mod` (order 19 jumps back to 9) went quiet after 147 s, at
"...but that day...", where on the PC it plays on until the slides are
over; the intro's `introx.mod` (order 15 back to 7) the same. The other
ten modules with a jump back are conversation and orbit music, which
loop anyway.

## Bottom screen

The game draws its one 320×240 screen on the top LCD. The bottom LCD
shows a companion picture built from the game's own art and drawing code
(`platform/3ds/bottom.c`):

- **During a campaign**: the star map, drawn by the star map screen's own
  routine, so it has the fuel-range circle, the spheres of influence you
  have learned about and the auto-pilot course, with the flagship marked
  by the star map cursor. Beside it is a status column: fuel and tank
  size, crew and capacity, RU, landers, the auto-pilot distance and the
  fuel the trip needs (red if you do not have it), escort icons, and the
  cargo hold by element with the cargo screen's icons.
- **In battle, Super Melee or campaign**, **in Super Melee's fleet
  editor**, and **on the outfitting screen** (at the starbase, or as the
  Super Melee flagship editor): ship cards, described below.
- **In the campaign's last battle**: the Sa-Matra (below).
- **While the game asks for text**: a keyboard (below).
- **Elsewhere** (main menu, intro): a card listing the 3DS controls over
  the credits starfield, with a line under its title naming the add-ons
  the game loaded (voices, 3DO music, remixes) and any that are switched
  on in Setup but were not found on the SD card.

On the star map:

- **Touch a star** to pick it: a yellow box marks it, and the status
  column shows its name, how far it is and the fuel the trip takes, in
  place of the auto-pilot's. Touching empty space drops the pick.
- **Touch the picked star again** to set the auto-pilot to it, as
  choosing it on the star map screen does. This works while flying (in a
  solar system, the flagship then heads straight out of it, as it does
  after the star map screen), not in QuasiSpace.
- **L / R** zoom the map out and in while flying (whole map → 4× → 8×,
  centred on the flagship). They are not used in flight otherwise; in
  menus they keep paging, and on the star map screen they zoom that map.
- **Touch the status column** for the controls card, and touch again to
  go back.

The star map is not redrawn while the game cannot say where the flagship
is (at the starbase, during an encounter or battle); the last one stays
up. In battle the crew figure is the one from before the fight, as the
game only writes it back afterwards.

### Ship cards

A card says what a ship is and does, laid out after the ship
specification screen of the first Star Control: a picture of the ship on
squared paper with a line from each of its two weapons to its name, and
eight bar gauges (crew, battery, recharge, thrust, turn, speed, range,
damage). Under its name is a one-line summary, as in the PC version's
ship picker. Each weapon has the button it is on (A or B, by the default
controls), what it does, and what it takes from the battery or the crew;
some ships have a note in yellow about something neither button covers
(the Chmmr's satellites, the Pkunk's rebirth).

- **Super Melee's fleet editor and ship picker**: a full-screen card for
  the ship the status panel on the top screen shows. On an empty slot,
  the team name or a menu button, the controls card is shown instead.
- **In battle** (Super Melee and the campaign): two half-screen cards,
  the top player's ship above the bottom player's, in the order of the
  status panel. They show the weapons and the gauges, with the captain's
  name, but not the summary and the note. While a side picks its next
  ship, its half shows the ship under the cursor ("NEXT SHIP?"), next to
  the ship it will face. In the campaign, a ship's crew is what it went
  into the battle with, which for escorts may be short of a full
  complement; the flagship's is its crew and the captain.
- **On the outfitting screen**: the flagship's full card, which follows
  the design as modules go in and out. At the starbase it is the
  campaign's flagship; in the Super Melee flagship editor, the design
  being edited, by Super Melee's rules (every crew pod full).

Crew, battery, recharge, thrust, turn and speed are worked out from the
numbers the game itself plays by, so for the flagship they follow its
design (as do its weapons). Crew is what a ship sets out with. Range and
damage are ratings set by hand from each weapon's figures, since a beam,
a homing missile and a charged shot cannot be measured alike; the
Mmrnmhrm's gauges are for its X-wing form. The texts are written for this
port (`platform/3ds/shipcard.c`). The cards do not change during a fight:
the live crew and battery are on the top screen.

The flagship's figures come from its own ship code: the port has it
build the design in question without a battle and reads the result
(`MeleeFlagship_setPreview()` in `platform/3ds/meleeflag.c`), so
whatever the game would make of a design, the card shows.

### The Sa-Matra

The last battle has a screen of its own: the Sa-Matra (its battle
picture, doubled), and under it its eight shield generators in a row,
each spinning as it does in the battle (the frame the battle shows, so a
damaged one turns slower) and going dark when it is destroyed, with what
that means for its force field. The count is the one the Sa-Matra's own
code keeps.

Only the generators are drawn again as they spin (12 times a second):
the rest of the screen is drawn when the count changes, the rows the
generators take are kept, and each time they are put back, the
generators drawn over them, and only those rows handed on
(`drawBossView` in `bottom.c`). Drawing all of it each time cost the
game thread 9.6 ms in the emulator's New 3DS mode, about a frame in
three on an Old 3DS, so that this one battle ran slow; now 1.8 ms, and
in the emulator the battle went from 47 to 57 frames a second.

### Keyboard

While the game asks for text, the bottom screen is a keyboard: digits,
letters, `-`, `.`, `'` and space, with SHIFT (on for the first letter,
then off after one capital, as on a phone), DEL, a cursor left and right,
CANCEL and DONE. The text itself is where the game always shows it, on
the top screen. The buttons keep working as before.

### Notebook

A NOTES tab sits in the top right-hand corner of every bottom-screen
picture; the right-hand texts of the title bars that were there moved
left (or, on the full ship card and the Sa-Matra's screen, to the left
side). Touching it opens a notebook over the whole bottom screen: 20
lined pages to write on by hand, with PEN, ERASER, CLEAR (a second touch
within 2.5 s wipes the page), `<` and `>`, and CLOSE where the tab was.
It is worked by touch alone, so the buttons keep driving the game: the
answers in a conversation can be picked with it open.

It runs entirely on the main thread (`notebook.c`): the buttons take
SDL's touch events from the event loop, and the picture is put together
and copied to the LCD there, at most 60 times a second, so the ink keeps
up with the stylus whatever the game thread is doing.

The ink does not come from those events. The first version drew from
SDL's mouse motion events, which come once a pass of the main loop (30
to 60 a second), joined with straight lines; on a console the user found
it "horrendous": every curve came out as corners. Now each pass reads
all the readings the HID module took since the last pass (about 234 a
second; it keeps the last eight, in HID shared memory, the touch screen
part at word 42: index of the newest entry at word 4, entries of x | y <<
16 and a "down" word from word 8). After a pass longer than the eight
last (34 ms) it takes all eight. Each touch's readings go through:

- a median of three, which takes out single stray readings;
- a "1 euro" filter (Casiez et al.): a low-pass whose cutoff rises with
  the stylus's speed, 6 Hz at rest and 0.1 Hz more per pixel a second,
  so a slow stylus is smoothed hard (the screen's jitter of a pixel goes)
  and a fast one barely lags;
- a round tip of radius 1.05 (a line two pixels wide) put down every half
  pixel, at fractions of a pixel; on lifting, the line is drawn on to the
  last reading, which the filter lags behind.

A single "up" reading in the middle of a touch (a light touch on a
resistive screen) does not lift the pen: it takes two in a row. A touch
that starts off the page (on a button, or the tab that opened the
notebook) never writes. The debug build's scripted input has `pen x y x
y ...`, which feeds made-up readings, a pixel off at random, at that rate
(the emulator's own touch screen cannot be driven from a script). The main thread does not draw
with UQM's graphics library, so the game thread draws the labels once
(the title bar, the four states of the button row, and the glyphs of the
page number) into a picture that the notebook copies from. While the
notebook is open no tap reaches the bottom screen's other uses; when it
closes, the last picture the game thread made goes back up.

Pages are one bit a pixel in memory (20 x 8 KB), and on the SD card as
two-colour BMPs, `userdata/notes/pageNN.bmp`, which open on a PC: written
when a page is turned, when the notebook closes, 2 s after the stylus is
lifted, and on going to the HOME menu, to sleep or quitting (the APT
hook). A page wiped clean has its file removed. A file that is not one
the game wrote (say, saved over on a PC in another format) is not read;
the log says so.

### How it reaches the LCD

SDL only owns the top screen. The game thread
draws the picture into an off-screen frame with the normal UQM graphics
calls (from `DoInput`, so in every screen of the game) whenever something
shown has changed, checked four times a second (sixteen while the
keyboard is up); the main loop then copies it to the bottom framebuffer
through libctru. SDL reports the touch screen as a mouse; those events
are taken out of the queue before UQM's input code sees them (it used to
answer a tap on the main menu with a "mouse not supported" box), and
queued for the game thread, which takes the keyboard's one at a time so
that keys act in the order touched. A key does its work by putting a
character where a real keyboard's would go, or by making a button's press
seen by the text entry, which runs next in the same pass of the input
loop.

## Super Melee over the network

In Super Melee each side has a `NET...` button next to its control box.
Both players press the one for the *other* player's side (normally the
top one). The dialog that opens has:

- **Play over**: *Wi-Fi network* (both consoles on the same access point)
  or *local wireless* (console to console, no access point). The system
  offers one at a time: local wireless takes the Wi-Fi hardware away from
  the access point until the game is over.
- **Rules**: *original* or *with flagships* (below). The host chooses;
  whoever joins plays by the host's rules.
- **Net delay**: frames of input delay, as upstream.
- **Host a game**, and under it **Join ...** for every game found, named
  after the host's console. Nobody types an address.
- **Enter an address...** (Wi-Fi only): upstream's dialog, for games
  across the internet (forward port 21837 to the host) or to join a PC.

When the status line says the other player is connected, both fleets are
shared; edit them, then both choose **Battle!**. While a connection is
being made, B or Start cancels (the box says "press space").

How it works, in `platform/3ds/`:

- **Wi-Fi** is upstream's TCP network play. `lobby.c` adds the finding:
  a host waiting for its opponent announces itself with a UDP broadcast
  on port 21838 once a second, and the dialog lists what it hears. A PC
  running stock UQM 0.8.0 does not announce or listen, but can host or
  join a game by address, by the original rules.
- **Local wireless** (`netlocal.c`) has no TCP: the system's local
  wireless service delivers single packets and may drop them. A small
  reliable stream on top of the packets stands in for the TCP connection,
  and `libs/network` treats it as one more socket.

What the first tries between two consoles showed (2026-12), and what
changed:

- **Battles over local wireless stood still for up to half a second at
  a time.** When the other side's input for a frame is late, UQM waits
  for it with a 500 ms timeout. A TCP socket's `poll()` returns the
  moment data comes in, but the stream is not something `poll()` knows,
  and the port's `select()` looked at it once and then slept the whole
  timeout. It now waits in steps of 4 ms, looking at the stream after
  each, and a step ends early when a packet arrives (`select3DS()` in
  `netmanager_bsd.c`, `UQM3DS_Stream_Wait()`).
- **Lost packets cost a frame or more each.** Whenever there is new data
  to send and everything not yet acknowledged fits in one packet, it is
  all sent again with the new data, so a lost packet is made good by the
  next one (a battle sends a few dozen bytes a frame); the receiver takes
  the part of a packet past what it has. Resending after silence still
  backs that up, after 80 ms instead of 150. Measured between two
  emulators with 10% loss, 40 ms lag and up to 30 ms jitter each way
  (`netsim.txt`, below): a battle at 24 steps a second, as without loss,
  where it ran at about 12 before; no loss of sync in either run.
- **Local wireless games dropped after a while.** The stream only sent,
  acknowledged and kept the other side hearing from it when the game
  thread looked at the network; any 8 s without that (a screen with no
  network code, a long load) and the other side gave up. The stream now
  has a thread of its own that does all that every 5 ms or as soon as a
  packet arrives, as a system's TCP does; the game thread's calls share
  a lock with it.
- **Wi-Fi: the game was found, but joining it timed out.** What the
  system's `getaddrinfo()` gives for "any address of this machine" is
  used upstream as the address to listen on; an emulator answers with
  the PC's own, so this was never tried with the console's. The port now
  listens on the IPv4 any-address itself, and logs each step of hosting
  and joining (`[3ds] network:` lines: the port listened on, who was
  accepted, where it connects, connected, refused, or no answer). Each
  attempt to connect now waits 6 s for an answer instead of 2 (a phone's
  hotspot and the console's Wi-Fi power saving may be slow with the first
  packets). Not yet confirmed on consoles.
- Debug builds can make the test link (the stream over UDP between two
  emulators) lose, delay and reorder packets: `/3ds/uqm/netsim.txt` with
  `drop <percent>`, `lag <ms>`, `jitter <ms>`, read when the link opens.
  The stream logs how many packets it sent, resent and received when it
  closes, and why it gave up on the other side if it did.

### The flagship in Super Melee

The flagship can be put in a fleet: in the fleet editor, **Y** places it
in the selected slot (the ship picker's 5×5 grid is full, so it is not in
there). It is worth what it is made of: 2 points for the hull, and a
point for every 1,000 RU its parts cost at the Starbase or from the
Melnorme (a thruster or a turning jet half a point; a crew pod, dynamo or
ion gun 2; a Shiva furnace, fusion blaster or point defense 4; tracking 5;
a Hellbore cannon 6). The default design comes to 30, one loaded with
Hellbore cannons to around 70. The value shows in the fleet totals, on
its card and in battle, each side's flagship by its own design (in a
network game the designs are exchanged on connecting, so both sides
count the same). Its design is edited from the main menu:
touch **Super Melee flagship editor** on the bottom screen. The editor is
the starbase's outfitting screen cut down to what matters in a battle: it
opens on the module slots (Up/Down choose thrusters, turning jets or
modules, Left/Right the slot; A fits a module, choosing it with
Left/Right, or empties the slot), and B leaves it, saving the design.
There is no menu, no fuel, landers or money, and no captain or crew
count; fuel tanks, storage bays and landers are not on offer, as they
make no difference in a fight. Every module the Melnorme sell is. The
line under the flagship gives its crew instead of its fuel capacity, and
the bottom screen shows the flagship's card, which follows the design as
it changes. The design is kept in `userdata/flagship.cfg`.

Against the computer both sides fly your design. In a network game played
by the **with flagships** rules each side flies its own player's design,
which the consoles exchange on connecting. Stock UQM knows neither the
ship nor the packet, so the two rules announce different protocol
versions and refuse each other; by the **original** rules flagships are
taken out of the fleets when the connection is made, and Y does nothing
until it is closed.

## Status

On a console (three reports so far, the later ones on a New 3DS XL): the
installed `.cia` starts, reads and writes the SD card, plays the
campaign, and plays Super Melee. Found there and fixed since:
- The first `.cia` stopped at startup for want of the game data on the
  card and then crashed in SDL; the `.cia` now carries the game data,
  and a game that finds none says on the screen what is missing.
- Super Melee crashed after a few ships: SDL's two threads using the GPU
  at once (see "Frame rate"). The picture now reaches the screen without
  SDL's thread.
- The flagship editor crashed when opened from the main menu before any
  game had been started or loaded: it set up a campaign for the
  outfitting screen without the list of stars, which only starting a
  game used to set.
- Battle and HyperSpace shook at 60 frames a second (things guessed
  ahead and put back); they are now drawn between their real positions.
- Network texts in Super Melee named keyboard keys ("Press SPACE to
  cancel"); they, and Setup's controls texts, now name 3DS buttons.
- No voices in the campaign: the add-ons were expected on the SD card.
  The `.cia` now carries all of them, voices included. The bottom
  screen's controls card (main menu) also lists the add-ons the game
  loaded and any switched on in Setup but not found.
- The frame rate fell to seconds a frame with the flagship in a Super
  Melee battle. Not seen in the emulator, with the flagship fighting the
  computer at 55 to 60 frames a second. The game now writes a line to
  `uqm.log` whenever something holds it up for a third of a second or
  more, saying whether it was the game's screen or the bottom screen.
- "The Super Melee ship select is off center": both ship pickers are
  centered on the part of the screen they cover (the battle area and the
  fleet area, left of the status panel); what was meant is not yet
  clear.
- Third report, with everything in the `.cia`: every load stood still,
  for seconds at the start of each line of speech, and a moment when a
  ship won a battle. The game read its files in thousands of tiny
  pieces, each a request to the system, and a request costs a console
  far more than the emulator lets on (see "Loading"); and each new piece
  of music decoded a second and a half of itself before the game went
  on. Both are changed. Measured in the emulator: a font now takes 2 or
  3 reads of the file instead of 490, the starbase commander 125 file
  requests instead of 489, and the battle runs on while the victory tune
  starts.
- Super Melee had no way out with B: upstream, B there starts editing
  the teams. B now leaves Super Melee, as Quit (at the bottom of the
  right-hand column) does; LEFT still goes into the teams.
- Fifth report: no way out of a Super Melee battle (now Start, see
  "Controls"); the flagship's Super Melee value now follows its design;
  the campaign escape (Start) checked in the emulator, in the last battle
  with running away allowed (`tools/make-test-saves.py`'s slot 43): the
  flagship turns red and makes for the edge; the Sa-Matra's generators
  spin on the bottom screen.
- Fourth report: Super Melee and the campaign at next to 0 frames a
  second. The console had the PC music (no 3DO music, no remixes) at
  "high" quality: MikMod's most expensive mixing, on the music thread,
  which outranks the game, now also filling buffers as fast as it could
  after each new piece of music. The music thread now runs on the New
  3DS's third core, and "high" plays the MikMod music as "medium" (see
  "Loading"). The flagship's slowdown in Super Melee (second report) was
  probably this as well: its victory tune is a MikMod module.
- Lasers drawn from the middle of their ship (the Chmmr's): every new
  laser was drawn a whole length back in the frames between steps (see
  "Frame rate").
- The PC music now plays on the DSP's voices instead of through MikMod
  (see "The PC music on the DSP"): next to no CPU for it at all. Not yet
  heard on a console.
- Sixth report (Old 3DS XL): going into the Spathi's star system after
  meeting Fwiffo crashed the game (the 60 fps code, see "Frame rate").
  Then: local wireless battles slow and dropping, Wi-Fi games that could
  not be joined (see "Super Melee over the network").
- Seventh report: the red alert jingle before an encounter did not play
  (the DSP music was not counted as playing, see "The PC music on the
  DSP"), and writing in the notebook was all corners (it drew from the
  event loop's touch events; it now reads every reading of the touch
  screen and smooths them, see "Notebook"). Both checked in the
  emulator: the jingle played to its end on the DSP; scripted pen
  readings with a pixel of jitter drew round circles and loops.
- Eighth report (a whole campaign): the fight with the Sa-Matra ran
  slow, alone of all battles (its bottom screen was drawn in full 12
  times a second, see "The Sa-Matra"; checked in the emulator, 47 to 57
  frames a second); the ending's music stopped at "...but that day..."
  (the DSP player ended it at a jump back, see "The PC music on the
  DSP"; checked by playing the module through `modplay.c`, which now
  goes on past 400 s); and the music in orbit was always the same. That
  last one is the PC music: its five orbit themes are all
  `base/nav/orbit.mod`, as in the PC game; the 3DO music and the
  remixes have five different ones.

The new versions of all of these have not been on a console yet.

Verified in Azahar (New 3DS mode):
- Menu and flight controls on the 3DS buttons, including X to remove a
  ship from a Super Melee fleet and B to cancel text entry
- Super Melee: fleet screen, ship pick, battle
- Campaign from a new game: intro (skippable), Sol interplanetary flight
  and zoom, flight menus, cargo list, star map (cursor, zoom, setting the
  auto-pilot), auto-pilot out of Sol into hyperspace, an encounter with
  conversation, campaign combat, death and game over back to the main
  menu, pause
- Campaign from the test saves: the Earth starbase (commander
  conversation with replies, outfitting, shipyard, departing); planet
  orbit, the scans, sending a lander down, driving it and lifting off;
  the briefing before and the battle against the Sa-Matra
- Save (name entry, new slot and overwriting a slot) and load
- Bottom screen: controls card, star map at all three zooms, status
  column, touch; in Sol, hyperspace, conversation, combat, at the
  starbase and in orbit; comes back after Setup → Display is switched to
  Fullscreen
- Setup → Graphics → Display: choosing Fullscreen is saved and applied
  without trouble
- The music add-ons: with the 3DO music installed the game plays it
  (seen for Sol and the orbit themes); with the remix packs installed and
  UQM Remixes on, it plays those instead (main menu, intro, Sol, orbit);
  the Setup switches are saved
- The flagship in Super Melee: placing it in a fleet, a battle against
  the computer. The editor: opening it (also with the button touched
  many times over), straight onto the module slots; fitting a gun to the
  tail mount and removing a crew pod, with the line under the flagship
  and the bottom screen's card following; fuel tanks, storage bays and
  landers skipped; no prices, menu, fuel, captain, crew count or money
  shown; B saving the design and leaving, back to a fully redrawn main
  menu that stays put; the saved design then used in a battle
- Ship cards in Super Melee: the full card of all 25 ships and the
  flagship, in the fleet editor and the ship picker; the two half cards
  in a battle against the computer, with the flagship on one side; the
  card of the ship under the cursor while picking the next ship; back to
  the controls card on a menu button
- Ship cards in the campaign: the flagship's card at the starbase's
  outfitting screen, following a gun bought there, and the map and
  status back after leaving it; in a battle, the flagship's half card
  (seen against the Sa-Matra, before its own screen replaced the cards
  there)
- The Sa-Matra's screen in the last battle: its picture, eight lit
  generators and the count
- The star map by touch: a star picked (box, name, distance and fuel in
  the column), the auto-pilot set by touching it again while flying in
  Sol (course drawn, the flagship heading out); L and R zooming the map
  while flying
- The keyboard: up for the star search on the star map screen, a star's
  name typed with it (capital first, then lower case) and the cursor
  jumping to that star, DONE ending the search
- 60 frames a second (see "Frame rate"): Super Melee against the computer
  and between two computer players for two minutes, through ships dying,
  the pick-a-ship box, new ships warping in and zoom changes; flight in
  Sol and out into HyperSpace. Steps stayed at 24 and 30 a second.
  Captured runs of consecutive pictures show ships, shots, the Orz turret
  and the stars moving on a little in each, and nothing drawn twice or
  out of place; the steps' own corrections are within a pixel or so.
  With `smoothmotion = BOOLEAN:false` the game is back to 24 in battle
- Network Super Melee between two emulator instances on one PC: hosting
  and finding the game in the dialog over Wi-Fi; fleets shared; a battle
  played on both; by the flagship rules, flagship against flagship, in
  step on both screens; by the original rules, flagships removed on
  connecting
- The voice add-on: found, and its speech tracks loaded and stepped
  through in time with the subtitles in a conversation
- The .cia: makerom accepts it, and the same title packed as a cartridge
  image (`build/cia/uqm.cci`, which the emulator starts without an
  install step), with the whole content folder hidden from the SD card,
  plays from what it carries: main menu, Super Melee, a battle, the
  remixed music, and the starbase commander's conversation spoken by
  the voice add-on
- Boots, finds content in the `.uqm` zip, creates config/save dirs
- Joystick detected (10 buttons, 1 hat, 4 axes); default bindings written
- Missing audio falls back to silence

Not yet verified / known gaps:
- **Audio**: Azahar reported no audio device (no `dspfirm.cdc`), so
  nothing has been heard, the voices included. On real hardware, also
  check that sound survives sleep mode and a trip to the HOME menu: SDL's
  audio driver switches itself off when the DSP is cancelled and has no
  code to switch back on
- **Real hardware**, especially **Old 3DS** speed and memory
- **Local wireless between two consoles.** The stream code and its hookup
  to the game were run over UDP between two emulators, and in one
  emulator local wireless starts, searches, hosts and shuts down without
  complaint; two emulators cannot find each other that way, so finding
  and joining a local wireless game has never been seen to work
- Network play on real consoles and against a PC build of UQM; what
  happens when the connection drops or a console sleeps in mid-battle
- On the planet orbit and scan screens the emulator dropped button
  presses shorter than about a quarter of a second, which other screens
  take; that suggests a low frame rate there. Not measured
- HOME-button suspend and sleep mode: the game now pauses itself (clock
  and music) when the system suspends it, but the emulator cannot
  exercise that
- Setup → Controls: once a rebind is started the next button pressed
  becomes the binding; there is no way to back out
- Select pauses everywhere, including in the middle of typing a name
- Ship cards have not been seen in a network game. The weapon buttons on
  them are the default ones, A and B, whatever Setup → Controls says
- Campaign battle cards have been seen only in the battle against the
  Sa-Matra (whose own screen has since replaced them there): not yet in
  an ordinary encounter, with escorts, or with the campaign's ship picker
  showing the ship under its cursor
- The Sa-Matra's generators going dark one by one: the test flagship
  never managed to destroy one, so the count has only been seen at 8 of 8
- The keyboard has been used for the star search only, not yet for save,
  ship, captain or team names or a network address (all go through the
  same text entry)
- The animated banner has not been seen on a console (the emulator does
  not show banners): whether this HOME menu plays it, and which way
  `--banner-spin` has to be; see "An installable title" above. The
  .cia with all the content in it (about 390 MB) has not been installed
  on a console yet either
- What Fullscreen looks like. According to SDL's code it stretches the
  picture to the full 400×240 of the top screen; the frame dumps used
  for testing are taken before that, so it has not been seen
- The 60 frames a second on real hardware, and above all whether an Old
  3DS keeps up: the emulator draws as fast in its Old 3DS mode, so the
  safeguard that stops the in-between frames when steps start late has
  not been seen at work. Also not yet seen with it: a campaign battle
  (the same code as Super Melee), QuasiSpace, network play (each console
  draws its own pictures between the same steps), and Setup's smooth
  melee zoom

Ideas for later: touch in menus, a point cost for the flagship that
follows its design.

## How the port is put together

| Path | What it is |
|---|---|
| `uqm-0.8.0/` | Upstream 0.8.0 source, with small `UQM_3DS`-guarded patches |
| `patches/uqm-0.8.0-3ds.patch` | Every upstream change, against the pristine tarball (`tools/make-patch.sh`) |
| `platform/3ds/config_unix.h` | Hand-written stand-in for build.sh's generated config (SD paths, newlib features) |
| `platform/3ds/uqm3ds.c` | 3DS glue: stack and heap sizes, New 3DS speedup, SD folders, default bindings, suspend/sleep hook, thread ID, bottom-screen blit and touch state, the wait for a screen refresh, the startup error screen, debug screenshots, frame-rate log and scripted input |
| `platform/3ds/present.c`, `present.v.pica` | Puts the game's picture on the top screen with the GPU, from the main thread (instead of SDL's thread) |
| `platform/3ds/modplay.c`, `moddsp.c` | The PC music's modules played by the DSP's voices: a ProTracker player, and what hands it to the DSP |
| `tools/modtest/render.c` | Plays a module through `modplay.c` into a WAV file on a PC, for checking it against MikMod |
| `platform/3ds/texts.c` | Game and Setup texts that name keyboard keys, put in 3DS buttons |
| `platform/3ds/bottom.c` | What the bottom screen shows (star map and its touch controls, ship status, controls card, the flagship editor button, which ship cards, the keyboard, the NOTES tab) |
| `platform/3ds/notebook.c` | The notebook: pages, touch, drawing and saving, on the main thread |
| `platform/3ds/shipcard.c` | The ship cards: the texts and ratings for each ship, and how a card is drawn; the Sa-Matra's screen |
| `platform/3ds/lobby.c` | The Super Melee network dialog: finding and hosting games |
| `platform/3ds/netlocal.c` | Local wireless play, and the reliable stream it runs on |
| `platform/3ds/meleeflag.c` | The flagship as a Super Melee ship: its design, icons and editor |
| `tools/make-test-saves.py` | Saved games for testing the later parts of the campaign |
| `tools/get-content.sh` | Downloads the game data and add-ons and puts them on an SD card |
| `tools/make-release.py` | Puts the release files in `dist/`: `uqm.cia` and the Homebrew Launcher zip with the content |
| `tools/make-cia.sh`, `tools/cia/` | Packs the port as an installable title with the game's content in it: the packing tools' image, the banner and icon artwork, the animated banner model, the packing steps |
| `platform/3ds/uqm.rsf` | The installed title's identity and permissions, for makerom |
| `sources.mk` | Source list generated from upstream `Makeinfo` files (`make sources`) |
| `Makefile` | devkitPro-style build; replaces upstream `build.sh` |

Build configuration: SDL 1.2 "pure" graphics, built-in MixSDL mixer,
Tremor (integer Ogg Vorbis), bundled libmikmod, zip content, SDL threads,
IPv4 netplay, no OpenGL, plain-C scalers.

Memory and stack (`uqm3ds.c`): the main thread gets a 128 KiB stack
instead of libctru's 32 KiB (it runs SDL video and UQM's whole draw
queue), and the linear heap is fixed at 16 MB so that `malloc` gets the
rest; by default libctru gives about half of an Old 3DS's memory to the
linear heap, which UQM barely uses.

Upstream changes, all marked `[3DS port]`:
- `uqm.c`: 3DS defaults (320×240, step zoom in melee, 22 kHz sound on an
  Old 3DS, remixed music on), log to SD, cope with `argc == 0`, hooks into `uqm3ds.c` and
  `bottom.c`; include `alarm.h` without NETPLAY (GCC 14 error). The
  resolution is forced to 320×240 with no scaler whatever `uqm.cfg` says,
  since anything else selects the 640×480 backend. When asked to quit,
  the game thread gets 5 seconds to stop rather than 2000 passes of the
  main loop (well under a second here)
- `uqm/setupmenu.c`: resolution, aspect, scaler and scanline choices are
  left out of Setup → Graphics for the same reason
- `libs/threads/sdl/sdlthreads.c`: devkitPro's 3DS SDL returns the kernel
  thread ID from `SDL_ThreadID()` but stores either that or the libctru
  `Thread` pointer for `SDL_GetThreadID()`, depending on which of the new
  thread and its creator runs last, so the per-thread lookup failed and
  crashed at the first screen flush. Each thread now records its own
  libctru `Thread` pointer when it starts and is looked up by that
- `libs/graphics/sdl/sdl_common.c`: touch-screen "mouse" events go to the
  bottom screen instead of UQM's input code; SDL's arrow cursor is hidden
- `uqm/gameinp.c`, `uqm/starcon.c`: bottom-screen update from the input
  loop; tell it when a campaign starts and ends
- `uqm/planets/pstarmap.c`: `UQM3DS_DrawStarMap()`, which runs the star
  map screen's drawing routine against another context and view
- `uqm/supermelee/melee.c`: the empty "special" case in the fleet editor
  is compiled out, as X is both "special" and "delete" and it would
  swallow the press
- The flagship in Super Melee: `uqm/master.c` appends it to the ship
  list (after the sorted ships, which keep their numbers);
  `supermelee/meleeship.h`, `meleesetup.c`, `buildpick.c`, `pickmele.c`
  and `melee.c` accept it in fleets; `uqm/ship.c` and
  `ships/sis_ship/sis_ship.c` build it from the design of the side it is
  spawned for, or from any design whose figures are wanted (without
  reporting crew back to the campaign or marking it the bomb carrier);
  `uqm/shipstat.c` names it on the status panel; `uqm/outfit.c` and
  `uqm/restart.c` let the outfitting screen be opened from the main menu
  as its editor, and `uqm/outfit.c` and `uqm/sis.c` cut that screen down
  to the module slots there (no menu, landers, fuel, money, prices,
  captain or crew count; the crew in place of the fuel capacity)
- Ship cards: `uqm/master.h` and `master.c` keep each ship's handling
  figures in the master ship list, next to the crew and battery sizes
  that were already there; `supermelee/melee.c`, `pickmele.c` and
  `uqm/pickship.c` tell the bottom screen which ship the status panel
  shows and which one a side has under its cursor when picking;
  `uqm/outfit.c` tells it when the outfitting screen is up
- 60 frames a second: `uqm/process.c` keeps a copy of each step's
  display list, works out how everything in it moves, and draws it in
  between (`Tween_Wait()`); `uqm/battle.c` (battle and HyperSpace) and
  `uqm/planets/solarsys.c` (solar systems) wait for the next step with
  `Tween_Wait()` instead of sleeping; `uqm/galaxy.c` says how far the
  background stars scroll; `options.c`, `options.h` and `uqm.c` read
  `smoothmotion` from `uqm.cfg`; debug builds count pictures in
  `libs/graphics/sdl/sdl_common.c` and time them in `uqm.c`
- Bottom-screen star map and keyboard: `uqm/planets/pstarmap.c` gives
  the map's arithmetic to the bottom screen; `uqm/starcon.c` (HyperSpace)
  and `uqm/planets/solarsys.c` (solar systems) say when the flagship is
  flying; `uqm/getchar.c` says when text is being asked for, and
  `libs/input/sdl/input.c` takes the keyboard's characters
- Network rules and local wireless: `supermelee/netplay/` (the rules in
  `netoptions.h`, the protocol version they announce, the flagship design
  packet, what happens to flagships on connecting, and in `nc_connect.ci`
  a connection that is a local wireless stream instead of a TCP socket);
  `uqm/cnctdlg.c` hands the `NET...` buttons to `lobby.c`
- `uqm/save.c`, `libs/uio/uiostream.c`: a save is written to
  `uqmsave.NN.tmp` and renamed over the old one once complete, and a
  failed final write (card full) is reported; upstream empties the old
  save before writing, so a flat battery mid-save would lose it
- `libs/network/`: netplay on libctru's sockets. `network_bsd.c` starts
  the system's socket service; `socket/socket_bsd.c` copes with the
  missing `<netinet/ip.h>` and `SO_KEEPALIVE`, and presents the local
  wireless stream as a socket; `netmanager/netmanager_bsd.c` waits with
  `poll()`, because libctru's `select()` fails when asked to wait on
  nothing, which UQM does on every frame of the Super Melee screen, and
  it is also where the stream is polled and a hosted game kept announced;
  `connect/connect.c` accepts "would block" as the answer to a
  non-blocking `connect()` that is under way, which upstream took for a
  failed connection, so joining a game never completed
- The game data inside the `.cia`: `options.c` looks for it in
  `romfs:/content` first (`uqm3ds.c` opens the RomFS), and then takes the
  add-ons from the SD card; `libs/uio/stdio/stdio.c` treats a top-level
  name ending in `:` as a device, `romfs:/`, rather than as `/romfs:`
- The top screen's picture: `libs/graphics/sdl/pure.c` hands it to
  `platform/3ds/present.c` instead of calling `SDL_UpdateRect()` (and
  waits after setting a video mode for SDL's thread to finish the one
  picture SDL shows itself)
- Texts: `uqm/setup.c` and `uqm/setupmenu.c` pass the game's and Setup's
  string tables through `platform/3ds/texts.c`; `uqm/setup.c` also tells
  the bottom screen which add-ons it loaded
- `uqm/gameinp.c`: notes in the log anything that holds the game up for a
  third of a second or more
- Loading (see "Loading"): `libs/uio/stdio/stdio.c` and `stdio.h` (the
  read cache), `libs/uio/fileblock.c` (the lock on seek-then-read),
  `libs/sound/stream.c` and `sndintrn.h` (music starts with 8 buffers;
  the music thread fills the rest and looks for work more often),
  `libs/resource/getres.c` (slow loads in the log)
- `uqm/supermelee/melee.c`: B in the Super Melee menu leaves it
- `libs/sound/music.c`: modules played by the DSP (`platform/3ds/moddsp.c`);
  `options.c`, `options.h`, `uqm.c`: the `dspmusic` setting
- `libs/sound/stream.c`: the decoder on a core of its own (New 3DS);
  what decoding costs, in the log;
  `libs/sound/decoders/modaud.c`: "high" quality as "medium";
  `libs/log/uqmlog.c`: one log line at a time
- Startup without game data: `options.c` takes the content folder without
  its `version` file if a content package is there, also mounts a
  package put straight into `content/`, and otherwise logs what goes
  where; `libs/log/msgbox_stub.c` shows UQM's fatal-error box (which
  comes up when startup fails) on the top screen through `uqm3ds.c`;
  `libs/graphics/sdl/sdl1_common.c` does not call `SDL_Quit()` when no
  video mode was set, as devkitPro's 3DS SDL crashes in it then
- `libs/uio/stdio/stdio.c`: cache failed SD lookups. uio checks the plain
  `content/` dir before the `.uqm` package for every file it opens, and a
  failed `stat()` on the SD card costs ~10 ms in Azahar, so every file
  open paid for one (in Azahar a font took 3.3 s to load; now 0.18 s).
  Cleared on any create/rename/delete through uio. Debug builds also time
  SD calls here
- `libs/resource/getres.c`: debug-build load timing
- `libs/sound/decoders/oggaud.c`: newer Tremor API (`vf.os` is a struct)
- `libs/sound/audiocore.c`: fall back to no sound instead of exiting
- `libs/file/dirs.c`: no `getpwuid` on 3DS

## Releases

```sh
./docker-build.sh && ./tools/make-cia.sh   # release builds (no DEBUG_TOOLS)
python3 tools/make-release.py              # -> dist/
```

`tools/make-release.py` puts two files in `dist/`: a copy of `uqm.cia`,
not zipped (zipping saved 2%, and FBI can install a bare `.cia` from a
link or QR code), and a zip for the Homebrew Launcher laid out as on the
SD card: `3ds/uqm/uqm.3dsx`, `3ds/uqm/content/` with the content package
and every add-on from `downloads/` (the `.uqm` packs stored, not
recompressed), a `README.txt` for players and UQM's `COPYING`.
`--no-content` leaves the content out. It refuses a debug build.
`docs/qr-cia.png` (made with segno) encodes
`https://github.com/Bamboo01/ur-quan-masters-3ds-port/releases/latest/download/uqm.cia`
for FBI's Remote Install; it needs every release to carry an asset named
`uqm.cia` and not to be a pre-release.

## License

UQM's source is GPL v2 (see `uqm-0.8.0/COPYING`); this port's code is
under the same license. The content (voiceovers, dialogue, graphics,
sounds and music, including the 3DO packs and the Precursors' remixes) is
copyright Toys for Bob or its creators and is used under CC BY-NC-SA 2.5;
UQM's terms also allow it to be copied freely as part of a distribution of
The Ur-Quan Masters, which is how the `.cia` carries it. None of it is in
this repository: `tools/get-content.sh` fetches it.
