#!/usr/bin/env python3
"""Packs the built port into zip files for a release, in dist/:

    uqm-0.8.0-3ds-<date>-cia.zip    uqm.cia (the installable title, with all
                                    the game's content in it)
    uqm-0.8.0-3ds-<date>-3dsx.zip   3ds/uqm/uqm.3dsx, laid out as on the SD
                                    card, for the Homebrew Launcher

Each also holds README.txt (what to do with it) and UQM's COPYING (the
licenses: the code GPL v2, the content CC BY-NC-SA 2.5).

    tools/make-release.py [--date YYYY-MM-DD]

Build first: ./docker-build.sh and ./tools/make-cia.sh (release builds,
without DEBUG_TOOLS). The script refuses a debug build.
"""

import argparse
import datetime
import os
import sys
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, '..')

README = """The Ur-Quan Masters for Nintendo 3DS
=====================================

A port of The Ur-Quan Masters 0.8.0, the open-source version of Star
Control II, to the Nintendo 3DS. Release {date}.

uqm.cia  (the -cia zip)
    Install it with FBI or another CIA installer; it then starts from the
    HOME menu. It carries everything: the game data, the 3DO voices and
    music, and the Precursors' remixes (about 390 MB; installing takes a
    few minutes). Nothing else needs to go on the SD card, except:

uqm.3dsx  (the -3dsx zip)
    For the Homebrew Launcher: copy the 3ds folder to the root of the SD
    card. This one does not carry the game data: put the content package
    (uqm-0.8.0-content.uqm, from The Ur-Quan Masters 0.8.0 on SourceForge,
    project "sc2") in sdmc:/3ds/uqm/content/packages/, and any add-ons in
    sdmc:/3ds/uqm/content/addons/.

Either way
    - Sound needs the DSP firmware, sdmc:/3ds/dspfirm.cdc (dump it from
      your console with DSP1). Without it the game plays silently.
    - Settings and saved games are kept in sdmc:/3ds/uqm/userdata/.
    - sdmc:/3ds/uqm/uqm.log tells what happened in the last run.
    - New 3DS recommended: the game uses its extra speed and third core.

Controls: the bottom screen shows them (main menu). In short: A fire /
select, B special / back, Start game menu (in a campaign battle: escape;
in a Super Melee battle: quit), Select pause, touch the star map to pick
a star.

Licenses (see COPYING): the program is free software under the GNU GPL,
version 2 or later; its source is in the repository this release belongs
to. The content -- voiceovers, dialogue, graphics, sounds and music -- is
copyright 1992, 1993, 2002 Toys for Bob, Inc. or its respective creators
(the remixes: the Precursors), and is used under the Creative Commons
Attribution-NonCommercial-ShareAlike 2.5 license, which also allows it to
be copied freely as part of a distribution of The Ur-Quan Masters. This
is a fan port, not made or endorsed by Toys for Bob.
"""


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    ap.add_argument('--date', default=datetime.date.today().isoformat())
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

    readme = README.format(date=args.date).replace('\n', '\r\n')
    dist = os.path.join(ROOT, 'dist')
    os.makedirs(dist, exist_ok=True)
    base = 'uqm-0.8.0-3ds-%s' % args.date.replace('-', '')

    for kind, files in (('cia', [(cia, 'uqm.cia')]),
                        ('3dsx', [(dsx, '3ds/uqm/uqm.3dsx')])):
        out = os.path.join(dist, '%s-%s.zip' % (base, kind))
        tmp = out + '.tmp'
        with zipfile.ZipFile(tmp, 'w', zipfile.ZIP_DEFLATED) as z:
            for src, name in files:
                z.write(src, name)
            z.writestr('README.txt', readme)
            z.write(copying, 'COPYING.txt')
        os.replace(tmp, out)
        print('%s  %.1f MB' % (os.path.relpath(out, ROOT),
                               os.path.getsize(out) / 1e6))


if __name__ == '__main__':
    main()
