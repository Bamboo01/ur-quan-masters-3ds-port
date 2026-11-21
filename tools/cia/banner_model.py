#!/usr/bin/env python3
"""Makes the animated HOME menu banner: a 3D model (CGFX) of the layers
banner_art.py cuts out, with the fleet flying in over the title.

    banner_model.py <art dir> <out.cgfx> [--pycgfx DIR] [--spin 1|-1|0]

The scene is written as glTF (in <art dir>/model/) and turned into CGFX by
pycgfx (https://github.com/skyfloogle/pycgfx, MIT; tools/cia/Dockerfile
puts it in /opt/pycgfx). bannertool then wraps the model and the jingle
into the banner (bannertool makebanner -ci).

A HOME menu is particular about banner models, and nothing but a console
shows one (emulators do not). What it was found to play, and not, when
banners made this same way were tried on a console:

  - plain pycgfx output plays; flat quads with linear position keys on
    top-level nodes play. Rotation keys froze the system, stepped scale
    keys on child nodes crashed the HOME menu, and so did scenes of 21 or
    more nodes. So: four top-level nodes, position keys only.
  - The HOME menu turns every banner model about the vertical axis once
    every 10 seconds. A node on that axis that is a billboard (always
    turned to face the camera) stands still; one off the axis circles it.
    So every node is a billboard, and the layers are whole pictures,
    each on the axis while it is in its place.
  - pycgfx's see-through materials do not write depth: the draw order is
    set by each material's render layer (0, 1 and 3 were seen to work):
    the title first, then the flagship, then the escorts.
  - The model must be at most 512 KB.

While a layer is off the axis (flying in or out), the turn would carry it
round the axis instead of straight across. Its keys go round the other
way, every other frame, so that it is seen moving straight: --spin 1
(default) counters a turn the way other banners countered it with a
rotation of +360 degrees over the 10 s; -1 counters the other way, 0 not
at all. This assumes the turn starts with the animation, and the loop is
as long as one turn.

The camera (pycgfx's banner-camera.gltf) looks at the origin from 44.8
units away with a 30 degree field of view, so at the depth of the layers
the top screen is 40 units wide (10 pixels a unit) and shows about y -8
to 9 between the HOME menu's bars.
"""

import argparse
import importlib.util
import json
import math
import os
import struct
import sys

from PIL import Image

PICTURE = (256, 128)      # the layers banner_art.py writes
UNITS_PER_PX = 0.125      # 32 units wide: 320 pixels on the top screen,
                          # the title card's own size
CENTRE_Y = 0.5            # middle of what shows between the HOME menu's bars
SPIN_FRAMES = 600         # the HOME menu turns a model once in this time
CGFX_LIMIT = 0x80000

# Per layer (as banner_art.py numbers them): node and material name, and
# render layer.
LAYERS = [('Title', 0), ('Flagship', 1), ('Ahead', 3), ('Behind', 3)]

FLOAT, USHORT = 5126, 5123
LINEAR, CLAMP = 9729, 33071


class Gltf:
    def __init__(self):
        self.bin = bytearray()
        self.doc = {
            'asset': {'version': '2.0', 'generator': 'uqm-3ds banner_model'},
            'scene': 0, 'scenes': [{'nodes': []}], 'nodes': [],
            'meshes': [], 'materials': [], 'textures': [], 'images': [],
            'samplers': [{'magFilter': LINEAR, 'minFilter': LINEAR,
                          'wrapS': CLAMP, 'wrapT': CLAMP}],
            'accessors': [], 'bufferViews': [],
        }
        self.channels, self.samplers = [], []

    def accessor(self, fmt, values, count, kind, comp, **extra):
        while len(self.bin) % 4:
            self.bin.append(0)
        offset = len(self.bin)
        self.bin += struct.pack('<%d%s' % (len(values), fmt), *values)
        self.doc['bufferViews'].append({'buffer': 0, 'byteOffset': offset,
                                        'byteLength': len(self.bin) - offset})
        self.doc['accessors'].append(dict(
            bufferView=len(self.doc['bufferViews']) - 1, componentType=comp,
            count=count, type=kind, **extra))
        return len(self.doc['accessors']) - 1

    def material(self, name, png):
        d = self.doc
        d['images'].append({'uri': png, 'name': name})
        d['textures'].append({'source': len(d['images']) - 1, 'sampler': 0})
        d['materials'].append({
            'name': name, 'alphaMode': 'BLEND',
            'pbrMetallicRoughness': {
                'baseColorTexture': {'index': len(d['textures']) - 1},
                'metallicFactor': 0, 'roughnessFactor': 1}})
        return len(d['materials']) - 1

    def quad(self, name, material, x0, x1, y0, y1):
        """A flat quad facing the camera, with a back face as well (the same
        picture, seen from behind)."""
        pos = []
        for _ in range(2):
            for x, y in ((x0, y1), (x1, y1), (x1, y0), (x0, y0)):
                pos += [x, y, 0.0]
        normals = [0.0, 0.0, 1.0] * 4 + [0.0, 0.0, -1.0] * 4
        uv = [0, 0, 1, 0, 1, 1, 0, 1, 1, 0, 0, 0, 0, 1, 1, 1]
        attributes = {
            'POSITION': self.accessor('f', pos, 8, 'VEC3', FLOAT,
                                      min=[x0, y0, 0.0], max=[x1, y1, 0.0]),
            'NORMAL': self.accessor('f', normals, 8, 'VEC3', FLOAT),
            'TEXCOORD_0': self.accessor('f', [float(v) for v in uv], 8,
                                        'VEC2', FLOAT),
        }
        indices = self.accessor('H', [0, 3, 2, 0, 2, 1, 4, 6, 7, 4, 5, 6],
                                12, 'SCALAR', USHORT)
        self.doc['meshes'].append({'name': name, 'primitives': [{
            'attributes': attributes, 'indices': indices,
            'material': material, 'mode': 4}]})
        return len(self.doc['meshes']) - 1

    def node(self, name, mesh):
        self.doc['nodes'].append({'name': name, 'mesh': mesh,
                                  'translation': [0.0, 0.0, 0.0]})
        self.doc['scenes'][0]['nodes'].append(len(self.doc['nodes']) - 1)
        return len(self.doc['nodes']) - 1

    def track(self, node, times, positions):
        self.doc['nodes'][node]['translation'] = list(positions[0])
        flat = [c for p in positions for c in p]
        inp = self.accessor('f', times, len(times), 'SCALAR', FLOAT,
                            min=[times[0]], max=[times[-1]])
        out = self.accessor('f', flat, len(times), 'VEC3', FLOAT)
        self.samplers.append({'input': inp, 'output': out,
                              'interpolation': 'LINEAR'})
        self.channels.append({'sampler': len(self.samplers) - 1,
                              'target': {'node': node,
                                         'path': 'translation'}})

    def save(self, folder):
        d = self.doc
        d['buffers'] = [{'uri': 'banner.bin', 'byteLength': len(self.bin)}]
        if self.channels:
            d['animations'] = [{'name': 'Fleet', 'samplers': self.samplers,
                                'channels': self.channels}]
        with open(os.path.join(folder, 'banner.bin'), 'wb') as f:
            f.write(self.bin)
        path = os.path.join(folder, 'banner.gltf')
        with open(path, 'w') as f:
            json.dump(d, f, indent=1)
        return path


def texture_rows(picture):
    """The rows of the picture to keep: the 64 around what it has, or all
    128 if that does not fit, with a clear row above and below (beyond its
    edge a texture repeats its edge)."""
    h = picture.size[1]
    rows = 64
    box = picture.getchannel('A').getbbox()
    if box is None:
        return 0, h
    need_top, need_bottom = max(0, box[1] - 1), min(h, box[3] + 1)
    start = max(0, min((need_top + need_bottom - rows) // 2, h - rows))
    if start > need_top or start + rows < need_bottom:
        return 0, h
    return start, start + rows


def build_scene(art, folder, spin):
    with open(os.path.join(art, 'layers.json')) as f:
        plan = json.load(f)
    tracks = {t['layer']: t['keys'] for t in plan['tracks']}
    if plan['frames'] != SPIN_FRAMES:
        sys.exit('layers.json loops every %d frames; the HOME menu turns '
                 'every %d' % (plan['frames'], SPIN_FRAMES))
    gltf = Gltf()
    half_w = PICTURE[0] * UNITS_PER_PX / 2
    for index, png in enumerate(plan['layers']):
        name, _ = LAYERS[index]
        picture = Image.open(os.path.join(art, png)).convert('RGBA')
        if picture.size != PICTURE:
            sys.exit('%s is %dx%d, expected %dx%d'
                     % ((png,) + picture.size + PICTURE))
        top, bottom = texture_rows(picture)
        texture = '%s.png' % name.lower()
        picture.crop((0, top, PICTURE[0], bottom)).save(
            os.path.join(folder, texture))
        # Rows run down the picture, y up the screen.
        y1 = CENTRE_Y + (PICTURE[1] / 2 - top) * UNITS_PER_PX
        y0 = CENTRE_Y + (PICTURE[1] / 2 - bottom) * UNITS_PER_PX
        mesh = gltf.quad(name, gltf.material(name, texture),
                         -half_w, half_w, y0, y1)
        node = gltf.node(name, mesh)
        print('%-8s %dx%d texture, rows %d-%d' % (name, PICTURE[0],
                                                  bottom - top, top, bottom))
        if index not in tracks:
            continue
        keys = tracks[index]
        xs = [offset * PICTURE[0] * UNITS_PER_PX for _, offset in keys]
        # Keys where the layer is away from its place, and either side.
        keep = [i for i in range(len(keys))
                if i in (0, len(keys) - 1) or xs[i] or xs[i - 1] or xs[i + 1]]
        times, positions = [], []
        for i in keep:
            frame = keys[i][0]
            turn = spin * 2 * math.pi * frame / SPIN_FRAMES
            times.append(frame / 60)
            positions.append((xs[i] * math.cos(turn), 0.0,
                              -xs[i] * math.sin(turn)))
        gltf.track(node, times, positions)
        print('         %d position keys' % len(times))
    return gltf.save(folder)


def convert(pycgfx_dir, gltf_path, out_path):
    sys.path.insert(0, pycgfx_dir)
    spec = importlib.util.spec_from_file_location(
        'pycgfx_main', os.path.join(pycgfx_dir, 'main.py'))
    pycgfx = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(pycgfx)
    import gltflib
    from cgfx.sobj import BillboardMode

    scene = pycgfx.convert_gltf(
        gltflib.GLTF.load(gltf_path, load_file_resources=True))
    model = scene.data.models['COMMON']
    bones = model.skeleton.bones
    root = model.skeleton.root_bone
    for name in bones:
        if bones[name] is not root:
            bones[name].billboard_mode = BillboardMode.YAxial
    for name in model.materials:
        kind = next(k for n, k in LAYERS if name.startswith(n))
        model.materials[name].transluscency_kind = kind
    raw = pycgfx.write(scene)
    if len(raw) > CGFX_LIMIT:
        sys.exit('the banner model is %d bytes, over the HOME menu\'s %d'
                 % (len(raw), CGFX_LIMIT))
    with open(out_path, 'wb') as f:
        f.write(raw)
    print('banner model: %d KB' % (len(raw) // 1024))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    ap.add_argument('art', help='the folder banner_art.py wrote')
    ap.add_argument('out', help='the .cgfx to write')
    ap.add_argument('--pycgfx', default='/opt/pycgfx',
                    help='where pycgfx is (its main.py and cgfx/)')
    ap.add_argument('--spin', type=int, choices=(1, -1, 0), default=1,
                    help='which way to counter the HOME menu\'s turn')
    args = ap.parse_args()
    folder = os.path.join(args.art, 'model')
    os.makedirs(folder, exist_ok=True)
    convert(args.pycgfx, build_scene(args.art, folder, args.spin), args.out)


if __name__ == '__main__':
    main()
