#!/usr/bin/env python3
"""Makes the artwork for the HOME menu banner and icon.

    banner_art.py <uqm-0.8.0-content.uqm> <output-dir>
            [--from right|left] [--title logo.png] [--icon icon.ico]

The banner is the fleet from the game's title card (base/ui/title.png in
the content package, which this repository does not contain) jumping in
over the title, on a clear background: on the HOME menu, whatever is
behind the banner shows through.

The title card has the flagship and her escorts flying across a starfield
above "The Ur-Quan Masters". The ships are lifted off it into three
layers and the title into a fourth; --title puts another picture (any
with transparency) in its place:

    layer0.png   the title
    layer1.png   the flagship
    layer2.png   the escorts ahead of her
    layer3.png   the escorts behind her

Each layer is a whole 256x128 picture, the size of a banner texture, and
transparent where it has nothing. The animated banner (banner_model.py)
draws them as stacked planes and slides layers 1 to 3 in from the side:
one group after the other jumps in and brakes hard, they hold, and before
the animation starts over (every 10 seconds) they fly on out of the other
side. layers.json has each moving layer's offset from its place, in
picture widths, every other frame (1/60 s).

On the card the fleet flies to the right. Coming in from the right it
would be flying tail first, so for "--from right" (the default) the ships
are mirrored to face the way they move; "--from left" keeps them as the
card has them.

Also written:

    banner.png    the finished picture: what a banner that does not move
                  shows, and what the animated one holds
    preview.gif   the animation as planned here, twice the size, on a
                  checkered backdrop standing for whatever is behind
                  (the arrival, then, after a pause, the departure)
    icon.png      48x48, for the HOME menu icon: UQM's own application
                  icon, the Ur-Quan Dreadnought (src/res in the source)
    flagship.mod  the flagship's victory tune, for the banner's sound

Needs Pillow.
"""

import argparse
import io
import json
import os
import sys
import zipfile

from PIL import Image, ImageChops, ImageDraw, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT_ICON = os.path.join(HERE, '..', '..', 'uqm-0.8.0', 'src', 'res',
                            'ur-quan-icon-alpha.ico')

CARD = 'base/ui/title.png'
JINGLE = 'base/ships/flagship/flagship.mod'

BANNER_SIZE = (256, 128)
# The ships are in the rows of the card above its logo, the logo in the
# rows after, down to where the Ur-Quan begins.
FLEET_ROWS = 75
LOGO_ROWS = (73, 114)
# On the banner the fleet keeps the card's width, which makes its strip
# this high; the title goes in what is left below it.
FLEET_HEIGHT = FLEET_ROWS * BANNER_SIZE[0] // 320
TITLE_BOX = (250, BANNER_SIZE[1] - FLEET_HEIGHT - 2)

# Anything at least this bright (0-255) belongs to something; a ship is a
# connected patch of at least SHIP_AREA such pixels (a star is one to
# four), once patches closer than MERGE pixels are joined (engine trails,
# the flagship's nacelles).
BRIGHT = 30
SHIP_AREA = 9
MERGE = 4
# A dark spot enclosed by a hull is filled in if it is at most this many
# pixels.
MAX_HOLE = 40

# Animation, in frames of 1/60 s. It loops every LOOP_FRAMES, which is
# also how long the HOME menu takes to turn a banner model once (see
# banner_model.py). The flagship's tune lasts 3 seconds.
LOOP_FRAMES = 600
# (layer, first frame, last frame, starting offset in picture widths):
# each group jumps in fast and brakes hard, one after the other.
MOVES = (
    (2, 0, 40, 1.15),
    (1, 22, 66, 1.30),
    (3, 48, 96, 1.45),
)
# (layer, first frame, last frame, final offset): at the end of the loop
# they pick up speed and fly on out of the other side, in the same order,
# so that the next loop can bring them in again.
LEAVES = (
    (2, 520, 560, -1.15),
    (1, 538, 582, -1.30),
    (3, 552, 600, -1.45),
)


def components(mask):
    """Connected patches of set pixels (8 neighbours) in an 'L' image.

    Returns a list of sets of (x, y)."""
    w, h = mask.size
    px = mask.load()
    seen = [[False] * w for _ in range(h)]
    out = []
    for y0 in range(h):
        for x0 in range(w):
            if not px[x0, y0] or seen[y0][x0]:
                continue
            patch, stack = set(), [(x0, y0)]
            seen[y0][x0] = True
            while stack:
                x, y = stack.pop()
                patch.add((x, y))
                for dx in (-1, 0, 1):
                    for dy in (-1, 0, 1):
                        nx, ny = x + dx, y + dy
                        if 0 <= nx < w and 0 <= ny < h \
                                and px[nx, ny] and not seen[ny][nx]:
                            seen[ny][nx] = True
                            stack.append((nx, ny))
            out.append(patch)
    return out


def brightness(image):
    r, g, b = image.split()
    return ImageChops.lighter(ImageChops.lighter(r, g), b)


def find_ships(band):
    """The ships in the top of the card, as masks ('L' images the size of
    the band, 255 where the ship and its glow are), largest first."""
    bright = brightness(band).point(lambda v: 255 if v >= BRIGHT else 0)
    # Join the parts of one ship, and take the dim glow around it along.
    joined = bright.filter(ImageFilter.MaxFilter(2 * MERGE + 1))

    bright_px = bright.load()
    ships = []
    for patch in components(joined):
        area = sum(1 for (x, y) in patch if bright_px[x, y])
        if area < SHIP_AREA:
            continue  # a star
        mask = Image.new('L', band.size, 0)
        mpx = mask.load()
        for (x, y) in patch:
            mpx[x, y] = 255
        ships.append((area, mask))
    ships.sort(key=lambda s: -s[0])
    return [mask for _, mask in ships]


def paint(size, patches):
    mask = Image.new('L', size, 0)
    px = mask.load()
    for patch in patches:
        for (x, y) in patch:
            px[x, y] = 255
    return mask


def hulls_and_stars(band):
    """Two masks the size of the band.

    The first is 255 where the band has something solid: the bright
    pixels of the ships, the gaps between them closed, and small dark
    spots they enclose (outlines, windows) filled in; left as they are,
    those would be holes one sees the HOME menu through. Large enclosed
    areas, like the space between the flagship's hull and her nacelles,
    stay clear.

    The second is 255 on the stars: bright specks too small to be part of
    a ship. On the card they are scenery; next to a ship lifted off it
    they would be dirt."""
    bright = brightness(band).point(lambda v: 255 if v >= BRIGHT else 0)
    specks = components(bright)
    stars = paint(band.size, [p for p in specks if len(p) < SHIP_AREA])
    parts = paint(band.size, [p for p in specks if len(p) >= SHIP_AREA])

    closed = parts.filter(ImageFilter.MaxFilter(3)).filter(
        ImageFilter.MinFilter(3))
    w, h = closed.size
    canvas = Image.new('L', (w + 2, h + 2), 0)
    canvas.paste(closed, (1, 1))
    ImageDraw.floodfill(canvas, (0, 0), 128)  # everything outside
    inside = canvas.point(lambda v: 255 if v == 0 else 0).crop(
        (1, 1, w + 1, h + 1))
    small = paint(band.size, [p for p in components(inside)
                              if len(p) <= MAX_HOLE])
    solid = ImageChops.lighter(closed, small)
    # A star touching a hull is part of the picture of the ship.
    stars = ImageChops.subtract(stars, solid.filter(ImageFilter.MaxFilter(3)))
    return solid, stars.filter(ImageFilter.MaxFilter(3))


def lift(band, masks, solid, stars):
    """An RGBA picture the size of the band holding the ships the masks
    cover: opaque hulls, and the glow and engine trails around them
    fading out with their brightness instead of ending in a box."""
    if not masks:
        return Image.new('RGBA', band.size, (0, 0, 0, 0))
    cover = masks[0]
    for m in masks[1:]:
        cover = ImageChops.lighter(cover, m)
    glow = brightness(band).point(lambda v: min(255, v * 5))
    glow = ImageChops.subtract(glow, stars)
    alpha = ImageChops.multiply(ImageChops.lighter(glow, solid), cover)
    layer = band.convert('RGBA')
    layer.putalpha(alpha)
    return layer


def centre_x(mask):
    box = mask.getbbox()
    return (box[0] + box[2]) / 2


def clear_edge(layer):
    """A layer slides by moving its texture; beyond the edge of a texture
    its edge pixels repeat, so they must be clear."""
    w, h = layer.size
    out = Image.new('RGBA', (w, h), (0, 0, 0, 0))
    out.paste(layer.crop((1, 1, w - 1, h - 1)), (1, 1))
    return out


def ease_out(t):
    return 1 - (1 - t) ** 4


def ease_in(t):
    return t ** 4


def offset_at(layer, frame):
    """How far from its place a layer is at a frame, in picture widths
    (positive: on the side the fleet comes in from)."""
    _, first, last, start = next(m for m in MOVES if m[0] == layer)
    _, out_first, out_last, end = next(m for m in LEAVES if m[0] == layer)
    if frame <= first:
        return start
    if frame < last:
        return start * (1 - ease_out((frame - first) / (last - first)))
    if frame <= out_first:
        return 0.0
    if frame < out_last:
        return end * ease_in((frame - out_first) / (out_last - out_first))
    return end


def compose(layers, frame, direction):
    w, h = BANNER_SIZE
    out = layers[0].copy()
    for move in MOVES:
        dx = round(offset_at(move[0], frame) * w) * direction
        shifted = Image.new('RGBA', (w, h), (0, 0, 0, 0))
        shifted.paste(layers[move[0]], (dx, 0))
        out = Image.alpha_composite(out, shifted)
    return out


def checkerboard(size, square=16):
    board = Image.new('RGB', size, (118, 126, 140))
    draw = ImageDraw.Draw(board)
    for y in range(0, size[1], square):
        for x in range(0, size[0], square):
            if (x // square + y // square) % 2:
                draw.rectangle((x, y, x + square - 1, y + square - 1),
                               fill=(98, 106, 120))
    return board


def write_preview(layers, direction, path):
    """The arrival at 30 frames a second, a pause on the fleet holding
    (shortened), then the departure."""
    scale = 2
    size = (BANNER_SIZE[0] * scale, BANNER_SIZE[1] * scale)
    backdrop = checkerboard(size)
    arrival = list(range(0, 100, 2))
    departure = list(range(510, LOOP_FRAMES + 1, 2))
    frames = []
    for frame in arrival + departure:
        picture = compose(layers, frame, direction).resize(
            size, Image.NEAREST)
        shot = backdrop.copy()
        shot.paste(picture, (0, 0), picture)
        frames.append(shot)
    # One palette for every frame, or the colours flicker.
    palette = frames[len(arrival) - 1].quantize(colors=255,
                                                method=Image.MEDIANCUT)
    frames = [f.quantize(palette=palette, dither=Image.NONE) for f in frames]
    durations = [33] * len(frames)
    durations[len(arrival) - 1] = 1500
    frames[0].save(path, save_all=True, append_images=frames[1:],
                   duration=durations, loop=0)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    ap.add_argument('content', help='the content package (.uqm, a zip)')
    ap.add_argument('outdir')
    ap.add_argument('--from', dest='side', choices=('right', 'left'),
                    default='right',
                    help='the side the fleet jumps in from')
    ap.add_argument('--title', help='a picture with transparency to put '
                    'under the fleet instead of the title on the card')
    ap.add_argument('--icon', default=DEFAULT_ICON,
                    help='the icon (default: UQM\'s own, the Dreadnought)')
    args = ap.parse_args()
    os.makedirs(args.outdir, exist_ok=True)

    with zipfile.ZipFile(args.content) as z:
        card = Image.open(io.BytesIO(z.read(CARD))).convert('RGB')
        jingle = z.read(JINGLE)
    if card.size != (320, 240):
        sys.exit('%s is %dx%d, expected 320x240' % ((CARD,) + card.size))

    band = card.crop((0, 0, card.width, FLEET_ROWS))
    ships = find_ships(band)
    if len(ships) < 2:
        sys.exit('found %d ship(s) on the title card; the thresholds in '
                 'this script no longer fit it' % len(ships))
    flagship, escorts = ships[0], ships[1:]
    mid = centre_x(flagship)
    ahead = [m for m in escorts if centre_x(m) > mid]
    behind = [m for m in escorts if centre_x(m) <= mid]

    solid, stars = hulls_and_stars(band)
    groups = [lift(band, g, solid, stars)
              for g in ([flagship], ahead, behind)]
    if args.side == 'right':
        # Facing the way they fly.
        groups = [im.transpose(Image.FLIP_LEFT_RIGHT) for im in groups]
    direction = 1 if args.side == 'right' else -1

    if args.title:
        title = Image.open(args.title).convert('RGBA')
    else:
        # The card's own logo, lifted off it the same way as the ships.
        # (The band starts above the logo; the ships reaching into it
        # from above are cut off with it.)
        logo_band = card.crop((0, LOGO_ROWS[0], card.width, LOGO_ROWS[1]))
        logo_solid, logo_stars = hulls_and_stars(logo_band)
        letters = [m for m in find_ships(logo_band)
                   if m.getbbox()[3] > FLEET_ROWS - LOGO_ROWS[0] + 10]
        title = lift(logo_band, letters, logo_solid, logo_stars)

    w, h = BANNER_SIZE
    layers = [Image.new('RGBA', BANNER_SIZE, (0, 0, 0, 0))]
    title = title.crop(title.getbbox())
    scale = min(TITLE_BOX[0] / title.width, TITLE_BOX[1] / title.height)
    title = title.resize((round(title.width * scale),
                          round(title.height * scale)), Image.LANCZOS)
    layers[0].paste(title, ((w - title.width) // 2,
                            FLEET_HEIGHT + (h - FLEET_HEIGHT
                                            - title.height) // 2))
    for im in groups:
        layer = Image.new('RGBA', BANNER_SIZE, (0, 0, 0, 0))
        layer.paste(im.resize((w, FLEET_HEIGHT), Image.LANCZOS), (0, 0))
        layers.append(clear_edge(layer))
    for i, im in enumerate(layers):
        im.save(os.path.join(args.outdir, 'layer%d.png' % i))

    compose(layers, LOOP_FRAMES // 2, direction).save(
        os.path.join(args.outdir, 'banner.png'))
    write_preview(layers, direction, os.path.join(args.outdir, 'preview.gif'))

    # The icon. A HOME menu icon has no transparency; black shows the
    # Dreadnought off best.
    ico = Image.open(args.icon)
    if 'sizes' in ico.info:
        ico.size = max(ico.info['sizes'])
    ico = ico.convert('RGBA').resize((48, 48), Image.LANCZOS)
    icon = Image.new('RGBA', (48, 48), (0, 0, 0, 255))
    icon.alpha_composite(ico)
    icon.convert('RGB').save(os.path.join(args.outdir, 'icon.png'))

    with open(os.path.join(args.outdir, 'flagship.mod'), 'wb') as f:
        f.write(jingle)

    with open(os.path.join(args.outdir, 'layers.json'), 'w') as f:
        json.dump({
            'frames': LOOP_FRAMES,
            'direction': direction,
            'layers': ['layer%d.png' % i for i in range(len(layers))],
            # Offsets to the right (+) or left (-), in picture widths.
            'tracks': [{'layer': m[0], 'keys': [
                [frame, offset_at(m[0], frame) * direction]
                for frame in range(0, LOOP_FRAMES + 1, 2)]}
                for m in MOVES],
        }, f)

    print('%d ships found: flagship, %d ahead, %d behind; fleet enters '
          'from the %s; title: %s' % (len(ships), len(ahead), len(behind),
                                      args.side,
                                      args.title or 'from the card'))


if __name__ == '__main__':
    main()
