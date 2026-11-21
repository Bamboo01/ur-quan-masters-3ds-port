#!/usr/bin/env python3
"""Makes saved games that start in parts of the campaign which are slow to
reach by playing: the Earth starbase, orbit around a planet, and the final
battle (twice: as it is, and with running away allowed, for trying the
flagship's escape). For testing the port.

    tools/make-test-saves.py <existing-save> <output-dir>

<existing-save> is any UQM 0.8.0 save taken in the Sol system (uqmsave.NN
from userdata/save). The new saves are written to <output-dir> as slots
40 to 43; existing files with those names are not overwritten unless
--force is given.

A 0.8.0 save is a 4-byte tag followed by chunks (4-byte name, 4-byte
little-endian length, data); see SaveGame() in uqm/save.c. Three chunks
are edited here:

  Summ  the flagship (SaveSisState) and what the load screen shows
  GlSt  activity, clock, position in the system (SaveGameState)
  GmSt  the game state bits; their positions are read from
        uqm/globdata.h, where ADD_GAME_STATE() lists them in order
"""

import argparse
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
GLOBDATA_H = os.path.join(HERE, '..', 'uqm-0.8.0', 'src', 'uqm', 'globdata.h')

SAVEFILE_TAG = b'UMS\x01'

# Module numbers (uqm/sis.h).
CREW_POD, STORAGE_BAY, FUEL_TANK, HIGHEFF_FUELSYS, DYNAMO_UNIT = 3, 4, 5, 6, 7
SHIVA_FURNACE, GUN_WEAPON, BLASTER_WEAPON, CANNON_WEAPON = 8, 9, 10, 11
TRACKING_SYSTEM, ANTIMISSILE_DEFENSE = 12, 13
FUSION_THRUSTER, TURNING_JETS = 1, 2
EMPTY_SLOT = 20

# CurrentActivity (uqm/globdata.h).
IN_LAST_BATTLE, IN_INTERPLANETARY = 1, 4
IN_PLANET_ORBIT, IN_STARBASE = 7, 8  # only for the load screen
START_ENCOUNTER = 1 << 10

# Offsets in the Summ chunk.
SIS_RESUNITS, SIS_FUEL, SIS_CREW = 8, 12, 16
SIS_MODULES, SIS_DRIVES, SIS_JETS, SIS_LANDERS = 22, 38, 49, 57
SIS_PLANET_NAME = 106
SUMM_ACTIVITY = 122
SUMM_NAME = 160

# Offsets in the GlSt chunk.
GLST_MODULE_COST = 3
GLST_ACTIVITY = 31
GLST_IP_PLANET, GLST_IN_ORBIT = 55, 56


def read_chunks(data):
    if data[:4] != SAVEFILE_TAG:
        sys.exit('not a UQM 0.8.0 save (no "UMS\\x01" tag)')
    chunks, pos = [], 4
    while pos + 8 <= len(data):
        size = struct.unpack_from('<I', data, pos + 4)[0]
        chunks.append([data[pos:pos + 4], bytearray(data[pos + 8:pos + 8 + size])])
        pos += 8 + size
    return chunks


def write_chunks(chunks):
    out = bytearray(SAVEFILE_TAG)
    for name, body in chunks:
        out += name + struct.pack('<I', len(body)) + body
    return bytes(out)


def chunk(chunks, name):
    for n, body in chunks:
        if n == name:
            return body
    sys.exit('save has no %s chunk' % name.decode())


def game_state_bits():
    """Name -> (first bit, number of bits), from ADD_GAME_STATE()."""
    text = open(GLOBDATA_H, encoding='latin-1').read()
    text = text[text.index('START_GAME_STATE\n'):text.index('END_GAME_STATE\n')]
    bits, pos = {}, 0
    for name, width in re.findall(r'ADD_GAME_STATE \((\w+), (\d+)\)', text):
        bits[name] = (pos, int(width))
        pos += int(width)
    return bits


def set_state(gmst, bits, name, value):
    start, width = bits[name]
    for i in range(width):
        byte, bit = divmod(start + i, 8)
        if (value >> i) & 1:
            gmst[byte] |= 1 << bit
        else:
            gmst[byte] &= ~(1 << bit) & 0xff


def fit_flagship(summ, modules):
    """Full engines and the given modules (slot -> module)."""
    summ[SIS_DRIVES:SIS_DRIVES + 11] = bytes([FUSION_THRUSTER]) * 11
    summ[SIS_JETS:SIS_JETS + 8] = bytes([TURNING_JETS]) * 8
    slots = [EMPTY_SLOT + 2] * 16
    for slot, module in modules.items():
        slots[slot] = module
    summ[SIS_MODULES:SIS_MODULES + 16] = bytes(slots)


def make(base, bits, kind):
    chunks = read_chunks(base)
    summ, glst, gmst = (chunk(chunks, n) for n in (b'Summ', b'GlSt', b'GmSt'))

    def activity(real, shown):
        struct.pack_into('<H', glst, GLST_ACTIVITY, real)
        summ[SUMM_ACTIVITY] = shown

    def name(text):
        del summ[SUMM_NAME:]
        summ.extend(text.encode('ascii'))

    struct.pack_into('<I', summ, SIS_RESUNITS, 50000)
    struct.pack_into('<I', summ, SIS_FUEL, 60 * 100)
    # Every module the Melnorme sell, at their prices (cost / 50).
    for module, cost in ((HIGHEFF_FUELSYS, 1000), (SHIVA_FURNACE, 4000),
                         (BLASTER_WEAPON, 4000), (CANNON_WEAPON, 6000),
                         (TRACKING_SYSTEM, 5000), (ANTIMISSILE_DEFENSE, 4000)):
        glst[GLST_MODULE_COST + module] = cost // 50

    if kind == 'starbase':
        # As a game saved from the starbase's own menu: an "encounter" in
        # the solar system, flagged as being the starbase.
        activity(IN_INTERPLANETARY | START_ENCOUNTER, IN_STARBASE)
        set_state(gmst, bits, 'GLOBAL_FLAGS_AND_DATA', 0xff)
        set_state(gmst, bits, 'STARBASE_AVAILABLE', 1)
        set_state(gmst, bits, 'STARBASE_VISITED', 1)
        name('TEST: starbase')
    elif kind == 'orbit':
        # In orbit around the fourth planet (Mars), with landers to send.
        activity(IN_INTERPLANETARY, IN_PLANET_ORBIT)
        glst[GLST_IP_PLANET] = 4
        glst[GLST_IN_ORBIT] = 1
        summ[SIS_LANDERS] = 3
        summ[SIS_PLANET_NAME:SIS_PLANET_NAME + 16] = b'Mars'.ljust(16, b'\0')
        fit_flagship(summ, {1: CREW_POD, 2: STORAGE_BAY, 3: FUEL_TANK})
        name('TEST: Mars orbit')
    elif kind in ('samatra', 'escape'):
        # About to fight the Sa-Matra, in a flagship fit for it. 'escape':
        # with the starbase on the player's side and no bomb aboard, which
        # is when a battle may be run away from (RunAwayAllowed() in
        # uqm/battle.c), to try the flagship's escape (START).
        activity(IN_LAST_BATTLE | START_ENCOUNTER, IN_LAST_BATTLE)
        fit_flagship(summ, {15: CANNON_WEAPON, 14: CANNON_WEAPON,
                            13: CANNON_WEAPON, 0: BLASTER_WEAPON,
                            1: CREW_POD, 2: CREW_POD, 3: CREW_POD,
                            4: CREW_POD, 5: DYNAMO_UNIT, 6: DYNAMO_UNIT,
                            7: SHIVA_FURNACE, 8: SHIVA_FURNACE,
                            9: TRACKING_SYSTEM, 10: ANTIMISSILE_DEFENSE,
                            11: FUEL_TANK})
        struct.pack_into('<H', summ, SIS_CREW, 200)
        if kind == 'escape':
            set_state(gmst, bits, 'STARBASE_AVAILABLE', 1)
            name('TEST: escape')
        else:
            name('TEST: Sa-Matra')
    else:
        raise ValueError(kind)
    return write_chunks(chunks)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    ap.add_argument('base', help='a 0.8.0 save taken in the Sol system')
    ap.add_argument('outdir', help='where to write uqmsave.40 .. 43')
    ap.add_argument('--force', action='store_true',
                    help='overwrite existing files')
    args = ap.parse_args()

    base = open(args.base, 'rb').read()
    bits = game_state_bits()
    for slot, kind in ((40, 'starbase'), (41, 'orbit'), (42, 'samatra'),
                       (43, 'escape')):
        path = os.path.join(args.outdir, 'uqmsave.%02d' % slot)
        if os.path.exists(path) and not args.force:
            print('%s exists; not overwritten (use --force)' % path)
            continue
        with open(path, 'wb') as f:
            f.write(make(base, bits, kind))
        print('%s: %s' % (path, kind))


if __name__ == '__main__':
    main()
