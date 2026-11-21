#!/usr/bin/env python3
"""Puts the files of a release in dist/:

    uqm.cia                          the installable title, with all the
                                     game's content in it (a copy of the
                                     built ./uqm.cia, not zipped, so that
                                     FBI can install it from a link or QR
                                     code)
    uqm-0.8.0-3ds-<date>-3dsx.zip    for the Homebrew Launcher, laid out as
                                     on the SD card: 3ds/uqm/uqm.3dsx and
                                     3ds/uqm/content/ with the game data and
                                     the add-ons (voices, 3DO music,
                                     remixes), plus README.txt and UQM's
                                     COPYING

    tools/make-release.py [--date YYYY-MM-DD] [--no-content]

--no-content leaves the game data out of the zip (about 1 MB then; the
player puts the content in place, see README.txt).

The game data comes from downloads/ (UQM_CONTENT to point elsewhere), as
for tools/make-cia.sh: the content package uqm-*-content.uqm and, next to
it, the add-ons uqm-*-voice.uqm, uqm-*-3domusic.uqm and uqm-remix-*.uqm
(tools/get-content.sh fetches them).

Build first: ./docker-build.sh and ./tools/make-cia.sh (release builds,
without DEBUG_TOOLS). The script refuses a debug build.
"""

import argparse
import datetime
import glob
import os
import shutil
import sys
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..'))

README = """The Ur-Quan Masters for Nintendo 3DS
=====================================

A port of The Ur-Quan Masters 0.8.0, the open-source version of Star
Control II, to the Nintendo 3DS. Release {date}.
https://github.com/Bamboo01/ur-quan-masters-3ds-port

This zip is the Homebrew Launcher version (uqm.3dsx).
{install}
Then start "The Ur-Quan Masters" from the Homebrew Launcher.

(The other download, uqm.cia, is the same game as a HOME menu title with
everything inside it: install it with FBI instead of using this zip.)

Good to know
    - Sound needs the DSP firmware, sdmc:/3ds/dspfirm.cdc (dump it from
      your console with DSP1). Without it the game plays silently.
    - Settings and saved games are kept in sdmc:/3ds/uqm/userdata/.
    - sdmc:/3ds/uqm/uqm.log tells what happened in the last run; send it
      along with a bug report.
    - New 3DS recommended: the game uses its extra speed and third core.
      An Old 3DS should run it, but has not been tested.

Controls: the bottom screen shows them (main menu). In short: A fire /
select, B special / back, Start game menu (in a campaign battle: escape;
in a Super Melee battle: quit), Select pause, touch the star map to pick
a star.

Licenses (see COPYING.txt): the program is free software under the GNU
GPL, version 2 or later; its source is in the repository above. The
content -- voiceovers, dialogue, graphics, sounds and music -- is
copyright 1992, 1993, 2002 Toys for Bob, Inc. or its respective creators
(the remixes: the Precursors), and is used under the Creative Commons
Attribution-NonCommercial-ShareAlike 2.5 license, which also allows it to
be copied freely as part of a distribution of The Ur-Quan Masters. Do not
sell it. The ship descriptions on the ship cards are quoted from the
original Star Control manuals, which these licenses do not cover. This is
a fan port, not made or endorsed by Toys for Bob.
"""

INSTALL_FULL = """
Copy the "3ds" folder in this zip to the root of your SD card (merge it
with the one already there). That puts the game, its data and the add-ons
(3DO voices, 3DO music, the Precursors' remixes) in sdmc:/3ds/uqm/.
"""

INSTALL_BARE = """
Copy the "3ds" folder in this zip to the root of your SD card (merge it
with the one already there). This zip does not carry the game data: put
the content package (uqm-0.8.0-content.uqm, from The Ur-Quan Masters
0.8.0 on SourceForge, project "sc2") in sdmc:/3ds/uqm/content/packages/,
and any add-ons in sdmc:/3ds/uqm/content/addons/.
"""


def find_content():
    """The content package and the add-ons, as (path, name in zip)."""
    where = os.environ.get('UQM_CONTENT') or os.path.join(ROOT, 'downloads')
    if os.path.isfile(where):
        package, where = where, os.path.dirname(where)
    else:
        found = sorted(glob.glob(os.path.join(where, 'uqm-*-content.uqm')))
        if not found:
            sys.exit('no content package (uqm-*-content.uqm) in %s; run '
                     'tools/get-content.sh, set UQM_CONTENT, or use '
                     '--no-content' % where)
        package = found[-1]
    files = [(os.path.join(ROOT, 'uqm-0.8.0', 'content', 'version'),
              '3ds/uqm/content/version'),
             (package, '3ds/uqm/content/packages/'
              + os.path.basename(package))]
    for pattern in ('uqm-*-voice.uqm', 'uqm-*-3domusic.uqm',
                    'uqm-remix-*.uqm'):
        for path in sorted(glob.glob(os.path.join(where, pattern))):
            files.append((path, '3ds/uqm/content/addons/'
                          + os.path.basename(path)))
    return files


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    ap.add_argument('--date', default=datetime.date.today().isoformat())
    ap.add_argument('--no-content', action='store_true',
                    help='leave the game data out of the 3dsx zip')
    args = ap.parse_args()

    cia = os.path.join(ROOT, 'uqm.cia')
    dsx = os.path.join(ROOT, 'uqm.3dsx')
    copying = os.path.join(ROOT, 'uqm-0.8.0', 'COPYING')
    for path in (cia, dsx, copying):
        if not os.path.isfile(path):
            sys.exit('missing: %s (build first)' % os.path.relpath(path, ROOT))
    with open(os.path.join(ROOT, 'build', 'uqm.elf'), 'rb') as f:
        if b'autoinput' in f.read():
            sys.exit('build/uqm.elf is a debug build (DEBUG_TOOLS=1); '
                     'build a release first')

    content = [] if args.no_content else find_content()
    readme = README.format(
        date=args.date,
        install=INSTALL_BARE if args.no_content else INSTALL_FULL)
    readme = readme.replace('\n', '\r\n')

    dist = os.path.join(ROOT, 'dist')
    os.makedirs(dist, exist_ok=True)
    base = 'uqm-0.8.0-3ds-%s' % args.date.replace('-', '')

    # The title, as it is.
    out = os.path.join(dist, 'uqm.cia')
    shutil.copyfile(cia, out + '.tmp')
    os.replace(out + '.tmp', out)
    print('%s  %.1f MB' % (os.path.relpath(out, ROOT),
                           os.path.getsize(out) / 1e6))

    # The Homebrew Launcher zip. The .uqm packs are zips of Ogg files
    # already: stored, not compressed again.
    out = os.path.join(dist, '%s-3dsx.zip' % base)
    with zipfile.ZipFile(out + '.tmp', 'w', zipfile.ZIP_DEFLATED) as z:
        z.write(dsx, '3ds/uqm/uqm.3dsx')
        for src, name in content:
            z.write(src, name, compress_type=zipfile.ZIP_STORED
                    if name.endswith('.uqm') else zipfile.ZIP_DEFLATED)
        z.writestr('README.txt', readme)
        z.write(copying, 'COPYING.txt')
    os.replace(out + '.tmp', out)
    print('%s  %.1f MB' % (os.path.relpath(out, ROOT),
                           os.path.getsize(out) / 1e6))
    for src, name in content:
        print('    ' + name)


if __name__ == '__main__':
    main()
