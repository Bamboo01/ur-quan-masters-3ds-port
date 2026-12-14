A port of [The Ur-Quan Masters](https://sc2.sourceforge.net/) 0.8.0, the open-source version of **Star Control II**, to the Nintendo 3DS. It has the full campaign and Super Melee, the 3DO voices and music, the Precursors' remixes, a useful bottom screen, and battles drawn at 60 frames a second.

> **A vibecoded project.** Nearly all of the code was written by an AI coding assistant (Claude, in Claude Code), directed and play-tested by a human on a New 3DS XL and in the Azahar emulator. Please report what breaks, with `sdmc:/3ds/uqm/uqm.log` attached.
>
> A fan project, not made or endorsed by Toys for Bob.

## Downloads

Both downloads are the same game with the same content: the game data, the 3DO voices and music, and all four Precursors remix discs.

| File | What it is |
|---|---|
| **`uqm.cia`** (recommended) | A HOME menu title with its own icon and animated banner. About 390 MB. |
| `uqm-0.8.0-3ds-20261122-3dsx.zip` | For the Homebrew Launcher, laid out as on the SD card. About 385 MB. |

## Installing

**`uqm.cia`, from the 3DS itself:** in FBI, choose *Remote Install → Scan QR Code* and scan this code. The 3DS needs an internet connection, and the download is large, so it takes a while over the 3DS's Wi-Fi.

<img src="https://raw.githubusercontent.com/Bamboo01/ur-quan-masters-3ds-port/master/docs/qr-cia.png" alt="QR code for uqm.cia" width="200">

**`uqm.cia`, from a PC:** copy it to the SD card, then in FBI choose *SD*, select `uqm.cia` and *Install CIA*. You can delete the file afterwards.

**The Homebrew Launcher zip:** copy the zip's `3ds` folder to the root of the SD card, merging it with the one already there. The game is then in the Homebrew Launcher's list.

## Before you play

- **Sound needs the DSP firmware**, `sdmc:/3ds/dspfirm.cdc`. Dump it from your own console with [DSP1](https://github.com/zoogie/DSP1). Without it the game is silent.
- **A New 3DS is recommended.** The game uses its faster CPU mode and third core. An Old 3DS should run it, but it has not been tested.
- Settings and saved games are kept in `sdmc:/3ds/uqm/userdata/`.

## What's in it

- **The whole game**: the campaign from the intro to the Sa-Matra, Super Melee, saving and loading, and every menu on the 3DS buttons.
- **Voices and music**: the 3DO voices, the 3DO music and the Precursors' remixes, each switchable under Setup → Sound. The PC version's tracker music is played by the 3DS's DSP, at next to no CPU cost.
- **60 frames a second** in battle, HyperSpace, QuasiSpace and solar systems. The game itself still steps at its original rate, so network play stays in step.
- **The bottom screen**: a touch star map (tap a star for its name, distance and fuel; tap again while flying to set the auto-pilot), the flagship's status, a card for every ship with its weapons and ratings, a screen for the Sa-Matra battle, an on-screen keyboard, and the controls.
- **Super Melee extras**: the Precursor flagship as a melee ship, with an editor and a point value set by its parts, and play over Wi-Fi or local wireless through a lobby that finds games by itself.

## Controls

| 3DS | Menus | Flight and combat |
|---|---|---|
| D-pad / Circle Pad | move | turn, thrust (up) |
| A | select | fire weapon |
| B | cancel, go back | special |
| X | remove a ship from a fleet, search the star map | |
| Y | backspace; put the flagship in a fleet slot | |
| L / R | page up/down, zoom | zoom the bottom screen's star map |
| Start | cancel, game menu | **escape** in a campaign battle; **quit** in a Super Melee battle |
| Select | pause | pause |

## Known issues and untested

- **Local wireless between two consoles** has never been seen to work. The Wi-Fi lobby was only tested between two emulators.
- **Old 3DS**: untested, and probably slower.
- Network play against UQM on a PC, and a connection dropping mid-battle.
- Whether sound comes back after sleep mode or a trip to the HOME menu.

## Licenses

The program is free software under the **GNU GPL, version 2 or later**. Its source is in this repository, at the tag of this release.

The game's content (voiceovers, dialogue, graphics, sounds and music) is copyright 1992, 1993, 2002 Toys for Bob, Inc. or its respective creators (the remixes: the Precursors). It is used under the [Creative Commons Attribution-NonCommercial-ShareAlike 2.5](https://creativecommons.org/licenses/by-nc-sa/2.5/) license, which also allows it to be copied freely as part of a distribution of The Ur-Quan Masters. **Do not sell it.**

The ship descriptions on the ship cards are quoted from the original Star Control manuals, as kept at [star-control.com](https://www.star-control.com/hosted/scwc/species/). The licenses above do not cover them.
