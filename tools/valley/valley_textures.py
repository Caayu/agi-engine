# The Northern Valley: textures made offline from Poly Haven CC0 sources.
#   blender -b --factory-startup --python valley_textures.py -- <dl> <out> [parts...]
#   parts: atlas sky trees plants (all when none is given)
# <dl>: Poly Haven downloads (tools/art/fetch.js layout: <dl>/<id>/...). <out>: assets/valley/tex.
#
#   atlas   ground_near.jpg, ground_far.jpg: 2 x 2 atlases of tiling ground layers for the
#           terrain's splat shading (LitForward.hlsl, splatLayer): each quadrant holds the
#           layer scaled to 7/8 of it and a border of 1/16 on every side that continues the
#           layer's own wrap, so mip filtering never reads a neighbour.
#   sky     sky.jpg: the upper part of an equirectangular pure-sky panorama (u = azimuth,
#           v = 0 at the zenith, the horizon at 0.9 of the height). Prints the sun's direction
#           and the colour of the horizon (used for the fog) as JSON.
#   trees   tree_<name>.png: four orthographic views (0, 45, 90, 135 degrees) of one real
#           conifer model side by side, albedo only, transparent background, for the radial
#           cards of the valley's trees. Prints each tree's height and half width.
#   plants  plants.png: grass, fern and shrub clumps rendered side-on into a strip atlas.
import bpy, json, math, os, sys
import numpy as np
from mathutils import Vector

argv = sys.argv[sys.argv.index('--') + 1:]
DL, OUT = argv[0], argv[1]
PARTS = set(argv[2:]) or {'atlas', 'sky', 'trees', 'plants'}
os.makedirs(OUT, exist_ok=True)


def find(tid, pattern='diff'):
    d = os.path.join(DL, tid)
    for root, _, files in os.walk(d):
        for f in files:
            if f.endswith('.jpg') and (pattern in f or pattern == ''):
                return os.path.join(root, f)
    for root, _, files in os.walk(d):
        for f in files:
            if f.endswith('.jpg'):
                return os.path.join(root, f)
    raise FileNotFoundError(tid)


def load_rgb(path, size):
    img = bpy.data.images.load(path, check_existing=False)
    img.scale(size, size)
    px = np.array(img.pixels[:], dtype=np.float32).reshape(size, size, 4)[:, :, :3]
    bpy.data.images.remove(img)
    return px  # rows bottom to top (Blender order)


def grade(px, sat=1.0, gain=1.0, tint=(1, 1, 1), gamma=1.0):
    lum = px @ np.array([0.2126, 0.7152, 0.0722], dtype=np.float32)
    out = lum[..., None] + (px - lum[..., None]) * sat
    out = np.clip(out * gain * np.array(tint, dtype=np.float32), 0, 1)
    return out ** gamma


def save(px, path, alpha=None, quality=90):
    h, w = px.shape[:2]
    img = bpy.data.images.new(os.path.basename(path), w, h, alpha=alpha is not None)
    rgba = np.ones((h, w, 4), dtype=np.float32)
    rgba[:, :, :3] = px
    if alpha is not None:
        rgba[:, :, 3] = alpha
    img.pixels = rgba.ravel()
    img.filepath_raw = path
    img.file_format = 'PNG' if path.endswith('.png') else 'JPEG'
    try:
        img.save(quality=quality)
    except TypeError:
        img.save()
    bpy.data.images.remove(img)
    print('WROTE', path, w, h)


# ------------------------------------------------------------------ atlas
def atlas(name, layers, quad=1024):
    border = quad // 16
    inner = quad - 2 * border
    out = np.zeros((2 * quad, 2 * quad, 3), dtype=np.float32)
    # Quadrant order matches the shader: tile (0,0) layer 0, (1,0) layer 1, (0,1) layer 2, (1,1) layer 3,
    # with v growing downwards in the image (glTF/D3D): image row 0 is the top.
    for i, (tid, kw) in enumerate(layers):
        px = grade(load_rgb(find(tid), inner), **kw)[::-1]  # to top-to-bottom rows
        idx = (np.arange(quad) - border) % inner
        tile = px[idx][:, idx]
        tx, ty = i % 2, i // 2
        out[ty * quad:(ty + 1) * quad, tx * quad:(tx + 1) * quad] = tile
        print('LAYER', name, i, tid, [round(float(v), 3) for v in px.reshape(-1, 3).mean(0)])
    save(out[::-1], os.path.join(OUT, name + '.jpg'))


if 'atlas' in PARTS:
    atlas('ground_near', [
        ('leafy_grass',       dict(sat=0.95, gain=0.80, tint=(0.84, 1.0, 0.74))),   # meadow
        ('forest_leaves_04',  dict(sat=0.55, gain=0.66, tint=(0.90, 0.94, 0.84))),  # spruce needles
        ('stony_dirt_path',   dict(sat=0.85, gain=1.02)),                           # trodden path
        ('mossy_rock',        dict(sat=0.70, gain=0.95)),                           # lichen granite
    ])
    atlas('ground_far', [
        ('leafy_grass',       dict(sat=0.9, gain=0.78, tint=(0.84, 1.0, 0.74))),
        ('mud_forest',        dict(sat=0.55, gain=0.85, tint=(0.86, 1.0, 0.84))),   # dark ground under the forest
        ('lichen_rock',       dict(sat=0.55, gain=1.15)),                           # mountain rock
        ('snow_02',           dict(sat=0.30, gain=0.97, tint=(0.95, 0.97, 1.0))),
    ])


# ------------------------------------------------------------------ sky
if 'sky' in PARTS:
    src = os.path.join(DL, '..', 'sky', os.environ.get('AGI_SKY', 'kloppenheim_06_puresky') + '.jpg')
    img = bpy.data.images.load(os.path.abspath(src))
    W, H = img.size
    px = np.array(img.pixels[:], dtype=np.float32).reshape(H, W, 4)[::-1, :, :3]  # top-to-bottom
    bpy.data.images.remove(img)
    # Sun: the brightest smoothed spot of the upper half.
    upper = px[: H // 2]
    lum = upper @ np.array([0.2126, 0.7152, 0.0722], dtype=np.float32)
    k = 9
    pad = np.pad(lum, k, mode='edge')
    sm = sum(pad[k + dy:k + dy + lum.shape[0], k + dx:k + dx + lum.shape[1]] for dy in range(-k, k + 1, 3) for dx in range(-k, k + 1, 3))
    sy, sx = np.unravel_index(np.argmax(sm), sm.shape)
    u, v = (sx + 0.5) / W, (sy + 0.5) / H
    az = (u - 0.5) * 2 * math.pi          # the dome maps u = 0.5 + atan2(x, z) / 2 pi
    el = (0.5 - v) * math.pi
    sun_to = [math.sin(az) * math.cos(el), math.sin(el), math.cos(az) * math.cos(el)]
    horizon = px[int(H * 0.47):int(H * 0.5)].reshape(-1, 3).mean(0)
    zenith = px[: int(H * 0.15)].reshape(-1, 3).mean(0)
    # Keep down to 5 degrees under the horizon: v in [0, 0.5278] of the panorama.
    cut = int(H * (0.5 + 5 / 180))
    keep = px[:cut]
    out_w, out_h = 4096, int(4096 * cut / W)
    img2 = bpy.data.images.new('sky', keep.shape[1], keep.shape[0])
    rgba = np.ones((keep.shape[0], keep.shape[1], 4), dtype=np.float32); rgba[:, :, :3] = keep[::-1]
    img2.pixels = rgba.ravel(); img2.scale(out_w, out_h)
    img2.filepath_raw = os.path.join(OUT, 'sky.jpg'); img2.file_format = 'JPEG'; img2.save()
    print('SKY', json.dumps({'sun_toward': sun_to, 'sun_uv': [u, v], 'elevation_deg': math.degrees(el), 'azimuth_deg': math.degrees(az),
                             'horizon_srgb': [float(c) for c in horizon], 'zenith_srgb': [float(c) for c in zenith],
                             'v_max': cut / H, 'size': [out_w, out_h]}))


# ------------------------------------------------------------------ renders
def reset():
    bpy.ops.wm.read_factory_settings(use_empty=True)


def gltf_path(tid):
    d = os.path.join(DL, tid)
    return os.path.join(d, [f for f in os.listdir(d) if f.endswith('.gltf')][0])


def setup_render(w, h):
    sc = bpy.context.scene
    sc.render.engine = 'BLENDER_WORKBENCH'
    sc.display.shading.light = 'FLAT'
    sc.display.shading.color_type = 'TEXTURE'
    sc.render.film_transparent = True
    sc.render.resolution_x = w; sc.render.resolution_y = h
    sc.render.resolution_percentage = 100
    sc.render.image_settings.file_format = 'PNG'; sc.render.image_settings.color_mode = 'RGBA'
    sc.view_settings.view_transform = 'Standard'
    cam = bpy.data.objects.new('cam', bpy.data.cameras.new('cam')); sc.collection.objects.link(cam); sc.camera = cam
    cam.data.type = 'ORTHO'
    return sc, cam


def render_to_array(sc, path):
    sc.render.filepath = path
    bpy.ops.render.render(write_still=True)
    img = bpy.data.images.load(path)
    w, h = img.size
    px = np.array(img.pixels[:], dtype=np.float32).reshape(h, w, 4)
    bpy.data.images.remove(img)
    return px  # bottom-to-top rows


def bleed(px):
    # Transparent texels take the mean colour of the opaque ones (no dark halo in the mips).
    a = px[:, :, 3]
    solid = a > 0.5
    if solid.any():
        mean = px[:, :, :3][solid].mean(0)
        px[:, :, :3][~solid] = mean
    return px


def densify(px):
    # The models' twigs are alpha-blended and thin: as cut-out cards they would read as a sparse,
    # pale larch. Thicken the coverage by one texel, harden the alpha and grade the needles towards
    # the dark, slightly blue green of a Norwegian spruce in the shade of its own crown.
    a = px[:, :, 3]
    grown = a.copy()
    for dy, dx in ((1, 0), (-1, 0), (0, 1), (0, -1)):
        grown = np.maximum(grown, np.roll(np.roll(a, dy, 0), dx, 1) * 0.85)
    src = px[:, :, :3].copy()
    for dy, dx in ((1, 0), (-1, 0), (0, 1), (0, -1)):
        nb = np.roll(np.roll(px, dy, 0), dx, 1)
        take = (a < 0.3) & (nb[:, :, 3] > 0.3)
        src[take] = nb[:, :, :3][take]
    alpha = np.clip((grown - 0.05) / 0.30, 0, 1)
    lum = src @ np.array([0.2126, 0.7152, 0.0722], dtype=np.float32)
    green = (src[:, :, 1] > src[:, :, 0] * 1.02)  # needles, not bark
    graded = src.copy()
    graded[green] = (lum[green][:, None] + (src[green] - lum[green][:, None]) * 1.05) * np.array([0.58, 0.68, 0.60], dtype=np.float32)
    graded[~green] = src[~green] * 0.82
    out = px.copy(); out[:, :, :3] = np.clip(graded, 0, 1); out[:, :, 3] = alpha
    return out


def mesh_bounds(objs):
    pts = [o.matrix_world @ Vector(c) for o in objs for c in o.bound_box]
    return (Vector((min(p.x for p in pts), min(p.y for p in pts), min(p.z for p in pts))),
            Vector((max(p.x for p in pts), max(p.y for p in pts), max(p.z for p in pts))))


def tree_views(tid, names, view_w=512, view_h=1024):
    info = {}
    for idx, base in enumerate(names):
        reset()
        bpy.ops.import_scene.gltf(filepath=gltf_path(tid))
        meshes = [o for o in bpy.data.objects if o.type == 'MESH']
        # Each variant is one node (a mesh with several primitives); its parts share the node.
        keep = [o for o in meshes if o.name.startswith(base)]
        for o in meshes:
            if o not in keep:
                bpy.data.objects.remove(o, do_unlink=True)
        lo, hi = mesh_bounds(keep)
        cx, cy = (lo.x + hi.x) / 2, (lo.y + hi.y) / 2
        # The trunk: the centre of the lowest metre of vertices.
        base_pts = [o.matrix_world @ v.co for o in keep for v in o.data.vertices if (o.matrix_world @ v.co).z < lo.z + 1.0]
        if base_pts:
            cx = sum(p.x for p in base_pts) / len(base_pts); cy = sum(p.y for p in base_pts) / len(base_pts)
        height = hi.z - lo.z
        radius = max(max(abs(hi.x - cx), abs(lo.x - cx)), max(abs(hi.y - cy), abs(lo.y - cy)))
        sc, cam = setup_render(view_w, view_h)
        cam.data.ortho_scale = max(height * 1.01, 2 * radius * 1.03 * view_h / view_w)  # spans the image height (the longer side)
        sheet = np.zeros((view_h, view_w * 4, 4), dtype=np.float32)
        for k, ang in enumerate((0, 45, 90, 135)):
            a = math.radians(ang)
            d = Vector((-math.sin(a), math.cos(a), 0))  # where a camera rotated (90, 0, a) looks; its right is (cos a, sin a, 0)
            cam.location = Vector((cx, cy, lo.z + height / 2)) - d * 50
            cam.rotation_euler = (math.radians(90), 0, a)
            px = render_to_array(sc, os.path.join(OUT, '_view.png'))
            sheet[:, k * view_w:(k + 1) * view_w] = px
        sheet = densify(sheet)
        sheet = bleed(sheet)
        out = os.path.join(OUT, f'tree_{tid.split("_")[0]}_{idx}.png')
        save(sheet[:, :, :3], out, alpha=sheet[:, :, 3])
        # What one view spans in metres: the camera's ortho width (vertical: the height of the image).
        span_h = cam.data.ortho_scale if view_h >= view_w else cam.data.ortho_scale * view_h / view_w
        span_w = span_h * view_w / view_h
        info[os.path.basename(out)] = {'height': height, 'radius': radius, 'view_w_m': span_w, 'view_h_m': span_h,
                                       'base_offset_m': (lo.z + height / 2) - span_h / 2 - lo.z}
    os.remove(os.path.join(OUT, '_view.png'))
    return info


if 'trees' in PARTS:
    info = {}
    info.update(tree_views('fir_tree_01', ['fir_tree_01_a', 'fir_tree_01_b', 'fir_tree_01_c']))
    info.update(tree_views('pine_tree_01', ['pine_tree_01_a', 'pine_tree_01_b', 'pine_tree_01_c']))
    with open(os.path.join(OUT, 'trees.json'), 'w') as f:
        json.dump(info, f, indent=1)
    print('TREES', json.dumps(info))


if 'plants' in PARTS:
    # Strip atlas, 2048 x 1024: row 0 (top) grass clumps, row 1 ferns, nettles and shrubs.
    rows = [[('grass_medium_01', 4), ('grass_medium_02', 4)], [('fern_02', 4), ('nettle_plant', 2), ('shrub_02', 1), ('shrub_04', 1)]]
    sheet = np.zeros((1024, 2048, 4), dtype=np.float32)
    meta = []
    for r, row in enumerate(rows):
        total = sum(n for _, n in row)
        cw = 2048 // total
        col = 0
        for tid, n in row:
            reset()
            bpy.ops.import_scene.gltf(filepath=gltf_path(tid))
            meshes = [o for o in bpy.data.objects if o.type == 'MESH']
            groups = sorted(meshes, key=lambda o: o.name)
            # n clumps: pick n mesh objects spread over the set (or the whole set once when it is one plant)
            picks = [groups[int(i * len(groups) / n)] for i in range(n)] if len(groups) >= n else [None] * n
            for pick in picks:
                for o in meshes:
                    o.hide_render = (pick is not None and o is not pick)
                objs = [pick] if pick is not None else meshes
                lo, hi = mesh_bounds(objs)
                sc, cam = setup_render(cw, 512)
                hgt = hi.z - lo.z; wid = max(hi.x - lo.x, hi.y - lo.y)
                cam.data.ortho_scale = (max(wid, hgt * cw / 512) if cw >= 512 else max(hgt, wid * 512 / cw)) * 1.04
                cam.location = Vector(((lo.x + hi.x) / 2, lo.y - 20, (lo.z + hi.z) / 2))
                cam.rotation_euler = (math.radians(90), 0, 0)
                # Keep the base of the plant on the bottom edge of its cell.
                span_h = cam.data.ortho_scale * (512 / cw if cw >= 512 else 1.0)
                cam.location.z = lo.z + span_h / 2 - 0.002
                px = render_to_array(sc, os.path.join(OUT, '_view.png'))
                y0 = (1 - r) * 512  # Blender rows are bottom-to-top: row 0 (top) is the upper half
                sheet[y0:y0 + 512, col:col + cw] = px
                meta.append({'tid': tid, 'row': r, 'u0': col / 2048, 'u1': (col + cw) / 2048, 'height_m': hgt, 'width_m': wid,
                             'span_h_m': span_h, 'span_w_m': span_h * cw / 512})
                col += cw
    sheet = bleed(sheet)
    save(sheet[:, :, :3], os.path.join(OUT, 'plants.png'), alpha=sheet[:, :, 3])
    os.remove(os.path.join(OUT, '_view.png'))
    with open(os.path.join(OUT, 'plants.json'), 'w') as f:
        json.dump(meta, f, indent=1)
    print('PLANTS', json.dumps(meta))


# ------------------------------------------------------------------ grass (drawn)
# The top row of plants.png is replaced by eight tufts of northern meadow grass drawn blade by
# blade (the scanned grass clumps carry dark seed heads that read as dirt at a distance).
if 'grass' in PARTS:
    import random
    path = os.path.join(OUT, 'plants.png')
    img = bpy.data.images.load(path)
    W, H = img.size
    px = np.array(img.pixels[:], dtype=np.float32).reshape(H, W, 4)[::-1].copy()  # top-to-bottom
    bpy.data.images.remove(img)
    cell_w, cell_h = W // 8, H // 2
    px[:cell_h] = 0
    rnd = random.Random(7)
    palette = [(0.20, 0.27, 0.10), (0.27, 0.33, 0.13), (0.33, 0.37, 0.16), (0.38, 0.40, 0.20), (0.46, 0.43, 0.25)]
    dry = [(0.55, 0.50, 0.34), (0.62, 0.56, 0.38), (0.48, 0.42, 0.28)]
    meta = [m for m in json.load(open(os.path.join(OUT, 'plants.json'))) if m['row'] == 1]
    span_h = 0.62  # metres the cell's height stands for
    for k in range(8):
        x0 = k * cell_w
        blades = 70 + 30 * (k % 3)
        tall = 0.55 + 0.4 * rnd.random()
        for b in range(blades):
            base_x = x0 + cell_w * (0.5 + rnd.gauss(0, 0.11))
            length = cell_h * tall * (0.35 + 0.65 * rnd.random() ** 0.7)
            lean = rnd.gauss(0, 0.32) + (base_x - (x0 + cell_w / 2)) / cell_w * 0.9
            bend = rnd.gauss(0, 0.35)
            col = np.array(rnd.choice(dry) if rnd.random() < 0.18 else rnd.choice(palette), dtype=np.float32)
            tipcol = np.minimum(col * 1.35 + 0.04, 1.0)
            width = 2.2 + 1.8 * rnd.random()
            steps = int(length / 1.5)
            for s in range(steps + 1):
                t = s / max(1, steps)
                xx = base_x + (lean * t + bend * t * t) * length * 0.55
                yy = cell_h - 1 - t * length * (1 - 0.25 * abs(bend) * t)
                r = max(0.6, width * (1 - t) ** 0.8)
                xi0, xi1 = int(max(x0, xx - r - 1)), int(min(x0 + cell_w - 1, xx + r + 1))
                yi0, yi1 = int(max(0, yy - r - 1)), int(min(cell_h - 1, yy + r + 1))
                if xi1 < xi0 or yi1 < yi0:
                    continue
                ys, xs = np.mgrid[yi0:yi1 + 1, xi0:xi1 + 1]
                d = np.hypot(xs - xx, ys - yy)
                cover = np.clip(r + 0.5 - d, 0, 1)
                shade = (0.55 + 0.45 * t)  # darker at the root
                c = (col * (1 - t) + tipcol * t) * shade
                region = px[yi0:yi1 + 1, xi0:xi1 + 1]
                a = cover[..., None]
                region[:, :, :3] = region[:, :, :3] * (1 - a) + c * a
                region[:, :, 3] = np.maximum(region[:, :, 3], cover)
        meta.append({'tid': 'drawn_grass', 'row': 0, 'u0': x0 / W, 'u1': (x0 + cell_w) / W, 'height_m': span_h * tall,
                     'width_m': span_h * cell_w / cell_h, 'span_h_m': span_h, 'span_w_m': span_h * cell_w / cell_h})
    px = bleed(px[::-1].copy())
    save(px[:, :, :3], path, alpha=px[:, :, 3])
    with open(os.path.join(OUT, 'plants.json'), 'w') as f:
        json.dump(sorted(meta, key=lambda m: (m['row'], m['u0'])), f, indent=1)
    print('GRASS', len(meta))


# ------------------------------------------------------------------ fx (drawn): flames and runes
# flame.png: two tongues of fire side by side (alpha cut-out, drawn unlit).
# runes.png: a band of carved signs (original strokes, not any real alphabet's letters) in white on
# transparency; the same picture is tinted dark (carved, extinguished) or pale blue (alight).
if 'fx' in PARTS:
    import random
    rnd = random.Random(11)
    W, H = 512, 512
    px = np.zeros((H, W, 4), dtype=np.float32)
    ys, xs = np.mgrid[0:H, 0:W].astype(np.float32)
    for cell in range(2):
        cx0 = cell * 256
        for k in range(7):
            bx = cx0 + 128 + rnd.gauss(0, 30)
            height = rnd.uniform(0.45, 0.92) * H
            width = rnd.uniform(26, 48)
            lean = rnd.gauss(0, 18)
            t = np.clip((H - 1 - ys) / height, 0, 1)  # 0 at the base, 1 at the tip
            centre = bx + lean * t * t + 6 * np.sin(t * 7 + k)
            half = width * np.clip(1 - t, 0, 1) ** 0.9 * (0.75 + 0.25 * np.sin(t * np.pi))
            inside = np.clip((half - np.abs(xs - centre)) / 4, 0, 1) * ((H - 1 - ys) < height) * (xs >= cx0) * (xs < cx0 + 256)
            core = np.clip(1 - np.abs(xs - centre) / np.maximum(half, 1), 0, 1) * (1 - t)
            col = np.stack([np.ones_like(t), 0.30 + 0.62 * core ** 0.6, 0.05 + 0.55 * core ** 2.2], -1)
            a = inside[..., None]
            px[:, :, :3] = np.maximum(px[:, :, :3], col * a)
            px[:, :, 3] = np.maximum(px[:, :, 3], inside)
    px = bleed(px[::-1].copy())
    save(px[:, :, :3], os.path.join(OUT, 'flame.png'), alpha=px[:, :, 3])
    # runes: 8 signs in a column, each a few straight strokes on a vertical stave
    W, H = 128, 1024
    rp = np.zeros((H, W, 4), dtype=np.float32)
    def stroke(x0, y0, x1, y1, r=5.0):
        d = np.hypot(x1 - x0, y1 - y0) + 1e-6
        t = np.clip(((xs2 - x0) * (x1 - x0) + (ys2 - y0) * (y1 - y0)) / d ** 2, 0, 1)
        dist = np.hypot(xs2 - (x0 + t * (x1 - x0)), ys2 - (y0 + t * (y1 - y0)))
        return np.clip(r + 0.5 - dist, 0, 1)
    ys2, xs2 = np.mgrid[0:H, 0:W].astype(np.float32)
    cov = np.zeros((H, W), dtype=np.float32)
    for i in range(8):
        y0, y1 = i * 128 + 14, i * 128 + 114
        cov = np.maximum(cov, stroke(64, y0, 64, y1))
        for _ in range(rnd.randint(1, 3)):
            ya = rnd.uniform(y0, y1 - 30); side = rnd.choice((-1, 1))
            kind = rnd.random()
            if kind < 0.4:
                cov = np.maximum(cov, stroke(64, ya, 64 + side * 40, ya + rnd.uniform(18, 40)))
            elif kind < 0.7:
                cov = np.maximum(cov, stroke(64, ya, 64 + side * 38, ya - 22))
                cov = np.maximum(cov, stroke(64 + side * 38, ya - 22, 64, ya + 10))
            else:
                cov = np.maximum(cov, stroke(64 - 36, ya, 64 + 36, ya + 26))
    rp[:, :, :3] = 1.0
    rp[:, :, 3] = cov
    rp = rp[::-1].copy()
    save(rp[:, :, :3], os.path.join(OUT, 'runes.png'), alpha=rp[:, :, 3])
    print('FX done')
