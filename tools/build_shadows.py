"""Builds the shadow files (.6ds) the game never shipped, from the shadow models (.4ds) it did.

    python tools/build_shadows.py [--src H:/HD2_Unpacked] [--out mods/shadows] [--check] [--list]
                                  [--preview DIR] [--force] [NAME ...]

How the game finds a shadow: a model "X" placed in a mission gets one when MODELS holds "sX.6ds"
(C_GEffectsModule::CreateShadow, 0x004894e0; soldiers all share shdpuppet.6ds). The game ships 10
of them, but its MODELS folder also holds the shadow models they were made from, "sX.4ds", for some
70 vehicles and aircraft: among them the SAS jeep (sla_jeepsas) and the Opel with the FlaK
(sla_OpelFAf), which so have no shadow in the game.

The .6ds is a plain conversion of the .4ds, and this tool makes it as the game's own files were made
(--check rebuilds the 10 shipped ones byte for byte):
    "6DS\\0", u16 version 0x0C, the .4ds's 8-byte time stamp,
    u16 vertices, u16 indices, u16 parts,
    the vertices: of each mesh frame in turn (level 0), the first 16 bytes of each (x, y, z, and the
        normal's x, which nothing reads),
    the indices: each frame's face groups' in turn, counted from the frame's first vertex,
    the parts: of each mesh frame, i32 vertices, i32 faces, u8 length and its name.
A part's vertices are in the space of the vehicle's frame of the same name, and follow it
(I3D_shadow::SetSource / UpdateCasters, ls3df/src/i3d/shadow.cpp): a wheel's part turns with the
wheel, a door's with the door, and a part whose frame is off (or missing) casts nothing. The shadow
model's own frame transforms are not used.

For each shadow model without a shipped .6ds (or the NAMEs given: "la_jeepsas" or "sla_jeepsas"),
the tool checks that every part names a frame of the vehicle (names are compared exactly, as the
engine does) and measures how well the shadow covers the vehicle: the outlines of both, seen from
above and from the side, as the share of the vehicle's outline the shadow covers and the share of
the shadow's that falls on the vehicle. A shadow model whose parts name no frame of its vehicle is
left out; --force writes the others that fit poorly too.

Outputs (OUT/MODELS): sX.6ds for each shadow model that passes. --preview DIR writes DIR/sX.png: the
vehicle and its shadow model side by side, from above and from the side, in the same framing.
--list prints the table without writing anything.
"""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hd2_4ds as h  # noqa: E402
import render4ds as r  # noqa: E402

VERSION_6DS = 0x0C
GRID = 0.025                    # metres per cell of the outline comparison
MIN_COVER = 0.70                # the least share of the vehicle's outline a good shadow covers (the shipped: 76 %)
MIN_ON = 0.70                   # the least share of the shadow's outline on the vehicle (the shipped: 76 %)


# ---- the conversion ----------------------------------------------------------------------------

def mesh_frames(m):
    """The shadow model's parts: its frames with a mesh of their own, in file order."""
    return [f for f in m['frames'] if f['type'] == h.FRAME_VISUAL and f.get('lods')]


def convert(m):
    """The .6ds of a shadow model, as the game's own were made."""
    vertices = bytearray()
    indices = bytearray()
    parts = []
    for f in mesh_frames(m):
        lod = f['lods'][0]
        n = len(lod['vertices']) // 32
        for i in range(n):
            vertices += lod['vertices'][32 * i:32 * i + 16]
        faces = 0
        for g in lod['groups']:
            indices += g['faces']
            faces += len(g['faces']) // 6
        parts.append((f['name'], n, faces))
    nv, ni = len(vertices) // 16, len(indices) // 2
    if nv > 0xffff or ni > 0xffff or len(parts) > 0xffff:
        raise ValueError('too big for a .6ds: %d vertices, %d indices' % (nv, ni))
    out = bytearray(b'6DS\0') + struct.pack('<H', VERSION_6DS) + m['stamp']
    out += struct.pack('<3H', nv, ni, len(parts)) + vertices + indices
    for name, n, faces in parts:
        b = name.encode('latin1')
        out += struct.pack('<2iB', n, faces, len(b)) + b
    return bytes(out)


# ---- the game's files --------------------------------------------------------------------------

def model_files(src):
    """MODELS' files by lower-case name."""
    d = os.path.join(src, 'MODELS')
    return d, {f.lower(): f for f in os.listdir(d)}


def shadow_models(files):
    """(shadow model file, vehicle model file) for every "sX.4ds" with a model "X.4ds"."""
    out = []
    for low, name in sorted(files.items()):
        if low.startswith('s') and low.endswith('.4ds') and low[1:] in files:
            out.append((name, files[low[1:]]))
    return out


# ---- the fit -----------------------------------------------------------------------------------

def outline(tris, axes):
    """The cells (GRID) a set of triangles covers, seen along the third axis."""
    a0, a1 = axes
    cells = set()
    for t in tris:
        p = [(v[a0] / GRID, v[a1] / GRID) for v in t[:3]]
        x0, x1 = int(min(q[0] for q in p)) - 1, int(max(q[0] for q in p)) + 1
        y0, y1 = int(min(q[1] for q in p)) - 1, int(max(q[1] for q in p)) + 1
        (ax, ay), (bx, by), (cx, cy) = p
        den = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy)
        if abs(den) < 1e-12:
            continue
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                px, py = x + 0.5, y + 0.5
                l1 = ((by - cy) * (px - cx) + (cx - bx) * (py - cy)) / den
                l2 = ((cy - ay) * (px - cx) + (ax - cx) * (py - cy)) / den
                if l1 >= -1e-6 and l2 >= -1e-6 and 1 - l1 - l2 >= -1e-6:
                    cells.add((x, y))
    return cells


def shadow_triangles(shadow, vehicle_wm, frame_index):
    """The shadow model's triangles placed on the vehicle (each part in its frame's space)."""
    tris = []
    for f in mesh_frames(shadow):
        i = frame_index.get(f['name'])
        if i is None:
            continue
        lod = f['lods'][0]
        vb = lod['vertices']
        verts = [r.xform(struct.unpack_from('<3f', vb, k * 32), vehicle_wm[i]) for k in range(len(vb) // 32)]
        for g in lod['groups']:
            fb = g['faces']
            for k in range(0, len(fb), 6):
                a, b, c = struct.unpack_from('<3H', fb, k)
                tris.append((verts[a], verts[b], verts[c], 1, i))
    return tris


def assess(shadow, vehicle):
    """Parts that name no frame, frames named twice, and the outlines' fit from above and the side."""
    names = [f['name'] for f in vehicle['frames']]
    frame_index = {}
    twice = set()
    for i, n in enumerate(names):
        if n in frame_index:
            twice.add(n)
        frame_index.setdefault(n, i)
    parts = mesh_frames(shadow)
    missing = [f['name'] for f in parts if f['name'] not in frame_index]
    vehicle_tris, wm = r.triangles(vehicle, 0)
    tris = shadow_triangles(shadow, wm, frame_index)
    fit = {}
    for view, axes in (('top', (0, 2)), ('side', (2, 1))):
        a = outline(vehicle_tris, axes)
        b = outline(tris, axes)
        both = len(a & b)
        fit[view] = (both / len(a) if a else 0.0, both / len(b) if b else 0.0)
    return {
        'parts': len(parts),
        'faces': sum(sum(len(g['faces']) // 6 for g in f['lods'][0]['groups']) for f in parts),
        'missing': missing,
        'twice': sorted(n for n in twice if any(f['name'] == n for f in parts)),
        'fit': fit,
        'tris': (vehicle_tris, tris),
    }


def good(a):
    """A shadow that covers most of its vehicle and lies on it, from above and from the side. (Parts that
    name no frame do not count against it: the engine leaves them out, and so did some of the shipped.)"""
    return all(cover >= MIN_COVER and on >= MIN_ON for cover, on in a['fit'].values())


def preview(path, a, title):
    vehicle_tris, tris = a['tris']
    every = [p for t in vehicle_tris + tris for p in t[:3]]
    box = [min(p[k] for p in every) for k in range(3)] + [max(p[k] for p in every) for k in range(3)]
    size = 360
    panels = [r.render(vehicle_tris, [], 'top', size, box, title), r.render(tris, [], 'top', size, box, 'SHADOW'),
              r.render(vehicle_tris, [], 'side', size, box, title), r.render(tris, [], 'side', size, box, 'SHADOW')]
    canvas = [[(255, 255, 255)] * (size * 2) for _ in range(size * 2)]
    for k, im in enumerate(panels):
        ox, oy = (k % 2) * size, (k // 2) * size
        for y in range(size):
            canvas[oy + y][ox:ox + size] = im[y]
            canvas[oy + y][ox] = (180, 180, 180)
    r.write_png(path, canvas)


# ---- main --------------------------------------------------------------------------------------

def check(models, files):
    """Every shipped .6ds rebuilt from its .4ds: True when all are identical."""
    ok = True
    for low, name in sorted(files.items()):
        if not low.endswith('.6ds'):
            continue
        source = files.get(low[:-4] + '.4ds')
        shipped = open(os.path.join(models, name), 'rb').read()
        if not source:
            print('%-24s no shadow model' % name)
            ok = False
            continue
        same = convert(h.load(os.path.join(models, source))) == shipped
        print('%-24s from %-24s %s' % (name, source, 'identical' if same else 'DIFFERENT'))
        ok &= same
    return ok


def main(argv):
    def option(name, default=None):
        if name in argv:
            i = argv.index(name)
            value = argv[i + 1]
            del argv[i:i + 2]
            return value
        return default

    def flag(name):
        if name in argv:
            argv.remove(name)
            return True
        return False

    src = option('--src', 'H:/HD2_Unpacked')
    out = option('--out', 'mods/shadows')
    preview_dir = option('--preview')
    listing, force, checking = flag('--list'), flag('--force'), flag('--check')
    models, files = model_files(src)
    if checking:
        return 0 if check(models, files) else 1
    wanted = {n.lower().removesuffix('.4ds').removesuffix('.6ds') for n in argv}
    rows = []
    soldiers = []
    for shadow_file, vehicle_file in shadow_models(files):
        stem = shadow_file[:-4]
        shipped = (stem.lower() + '.6ds') in files
        if wanted and stem.lower() not in wanted and stem.lower()[1:] not in wanted:
            continue
        if shipped and not wanted:
            continue
        try:
            shadow = h.load(os.path.join(models, shadow_file))
            vehicle = h.load(os.path.join(models, vehicle_file))
        except NotImplementedError as e:
            # (Skinned models: soldiers, whose shadow is shdpuppet whatever their model, CreateShadow.)
            if str(e) in ('visual type %d' % h.VIS_SINGLEMESH, 'visual type %d' % h.VIS_SINGLEMORPH):
                soldiers.append(stem)
            else:
                rows.append((stem, vehicle_file, None, 'unreadable: %s' % e))
            continue
        except (EOFError, ValueError) as e:
            rows.append((stem, vehicle_file, None, 'unreadable: %s' % e))
            continue
        if not mesh_frames(shadow):
            rows.append((stem, vehicle_file, None, 'no mesh'))
            continue
        a = assess(shadow, vehicle)
        rows.append((stem, vehicle_file, a, 'shipped' if shipped else ''))
        if preview_dir:
            os.makedirs(preview_dir, exist_ok=True)
            preview(os.path.join(preview_dir, stem + '.png'), a, vehicle_file[:-4])
    print('%-22s %-22s %5s %5s  %-11s %-11s %s' % ('shadow', 'vehicle', 'parts', 'faces', 'top', 'side', 'notes'))
    written = 0
    for stem, vehicle_file, a, note in rows:
        if a is None:
            print('%-22s %-22s %s' % (stem, vehicle_file, note))
            continue
        notes = [note] if note else []
        if a['missing']:
            notes.append('no frame for: ' + ', '.join(a['missing']))
        if a['twice']:
            notes.append('frames named twice: ' + ', '.join(a['twice']))
        fit = ['%3.0f%% %3.0f%%' % (100 * cover, 100 * on) for cover, on in (a['fit']['top'], a['fit']['side'])]
        matched = a['parts'] - len(a['missing'])
        write = matched > 0 and (good(a) or force) and not listing
        if not good(a) and matched:
            notes.append('poor fit' + ('' if force else ' (not written: --force)'))
        if write:
            os.makedirs(os.path.join(out, 'MODELS'), exist_ok=True)
            data = convert(h.load(os.path.join(models, stem + '.4ds')))
            open(os.path.join(out, 'MODELS', stem + '.6ds'), 'wb').write(data)
            written += 1
            notes.append('written')
        print('%-22s %-22s %5d %5d  %-11s %-11s %s' % (stem, vehicle_file[:-4], a['parts'], a['faces'], fit[0], fit[1],
                                                     '; '.join(notes)))
    if soldiers:
        print('(%d shadow models of soldiers left out: soldiers all use shdpuppet.6ds)' % len(soldiers))
    print('(top / side: the share of the vehicle\'s outline the shadow covers, the share of the shadow\'s on '
          'the vehicle)')
    if not listing:
        print('%d written to %s' % (written, os.path.join(out, 'MODELS')))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
