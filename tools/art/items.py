# Items the player finds on the ground and the sword in the hand, built in Blender from
# shapes and Poly Haven CC0 photographs (and two CC0 Poly Haven models), in metres.
#   blender -b --factory-startup --python items.py -- outdir [names...]
# An item lies as it would rest: origin at the centre of its base, glTF +Y up, its long
# side along glTF Z (Blender -Y). The scene draws items at kItemModelScale (1.3), so an
# item is authored 1/1.3 of its size in the world. The held sword is authored at
# combat::BladeShape's default measures, the guard at the origin, the blade along glTF +Z.
import bpy, bmesh, math, os, sys, tempfile
import numpy as np
from mathutils import Vector, Matrix

argv = sys.argv[sys.argv.index('--') + 1:]
OUT = argv[0]; ONLY = set(argv[1:])
HERE = os.path.dirname(os.path.abspath(__file__))
DL = os.environ.get('AGI_ART_DL', os.path.join(HERE, 'dl'))
PH = os.path.join(os.environ.get('AGI_REPO', os.path.join(HERE, '..', '..')), 'assets', 'village', 'ph')
TMP = os.environ.get('AGI_ART_TMP', os.path.join(tempfile.gettempdir(), 'agi_items')); os.makedirs(TMP, exist_ok=True)  # derived textures
SCALE = 1.3  # kItemModelScale


# ---------------------------------------------------------------- textures

def tex(tid):
    d = os.path.join(DL, tid)
    return os.path.join(d, [f for f in os.listdir(d) if f.endswith('.jpg')][0])


def save(name, rgb, alpha=None):
    path = os.path.join(TMP, name + ('.png' if alpha is not None else '.jpg'))
    H, W = rgb.shape[:2]
    img = bpy.data.images.new(name, W, H, alpha=alpha is not None)
    a = alpha if alpha is not None else np.ones((H, W), np.float32)
    img.pixels[:] = np.dstack([np.clip(rgb, 0, 1), a[..., None]]).ravel()
    img.filepath_raw = path; img.file_format = 'PNG' if alpha is not None else 'JPEG'
    bpy.context.scene.render.image_settings.quality = 88
    img.save(); bpy.data.images.remove(img)
    return path


def photo(tid, size=512):
    img = bpy.data.images.load(tex(tid)); img.scale(size, size)
    px = np.array(img.pixels[:], np.float32).reshape(size, size, 4)[..., :3]
    bpy.data.images.remove(img)
    return px


def noise(n, scales=(4, 8, 16, 32, 64), seed=1):
    """Tileable value noise in [0, 1], n x n."""
    rng = np.random.default_rng(seed); out = np.zeros((n, n), np.float32); w = 1.0; tot = 0.0
    for s in scales:
        g = rng.random((s, s)).astype(np.float32)
        x = np.arange(n) * s / n; i0 = np.floor(x).astype(int); f = x - i0; f = f * f * (3 - 2 * f)
        i1 = (i0 + 1) % s
        a = g[i0][:, i0] * (1 - f)[None, :] + g[i0][:, i1] * f[None, :]
        b = g[i1][:, i0] * (1 - f)[None, :] + g[i1][:, i1] * f[None, :]
        out += w * (a * (1 - f)[:, None] + b * f[:, None]); tot += w; w *= 0.6
    return out / tot


def metal(name, rgb, contrast, rust=0.0, brushed=0.05, seed=2):
    """Steel or iron from a photograph of weathered sheet metal: its light and dark kept
    (pits and wear), its colour replaced, some of the rust left, fine streaks along u."""
    path = os.path.join(TMP, name + '.jpg')
    if os.path.exists(path):
        return path
    px = photo('rusty_metal_02')
    lum = px @ np.array([0.3, 0.59, 0.11], np.float32)
    f = 1.0 + (lum / lum.mean() - 1.0) * contrast
    out = f[..., None] * np.array(rgb, np.float32)[None, None, :]
    out = out * (1 - rust) + px * np.array(rgb, np.float32).mean() * 1.4 * rust
    rng = np.random.default_rng(seed)
    streak = rng.normal(0, 1, (out.shape[0], 1)).astype(np.float32)
    streak = np.repeat(streak, out.shape[1], 1) + 0.35 * rng.normal(0, 1, out.shape[:2]).astype(np.float32)
    out *= (1 + brushed * streak)[..., None]
    return save(name, out)


def dyed(tid, name, rgb, contrast=0.35):
    path = os.path.join(TMP, name + '.jpg')
    if os.path.exists(path):
        return path
    px = photo(tid)
    lum = px @ np.array([0.3, 0.59, 0.11], np.float32)
    f = 1.0 + (lum / max(lum.mean(), 1e-3) - 1.0) * contrast
    return save(name, f[..., None] * np.array(rgb, np.float32)[None, None, :])


def crust():
    path = os.path.join(TMP, 'bread_crust.jpg')
    if os.path.exists(path):
        return path
    n = 512; a = noise(n, (4, 8, 16), 7); b = noise(n, (32, 64, 128, 256), 8)
    bake = np.clip(0.35 + 0.9 * (a - 0.5) + 0.5 * (b - 0.5), 0, 1)
    light = np.array([0.80, 0.58, 0.30], np.float32); dark = np.array([0.42, 0.22, 0.08], np.float32)
    rgb = light[None, None, :] * (1 - bake[..., None]) + dark[None, None, :] * bake[..., None]
    flour = (noise(n, (64, 128, 256), 9) > 0.72).astype(np.float32) * 0.35 * (1 - bake)
    rgb = rgb * (1 - flour[..., None]) + 0.92 * flour[..., None]
    return save('bread_crust', rgb)


def cork():
    path = os.path.join(TMP, 'cork.jpg')
    if os.path.exists(path):
        return path
    n = 256; a = noise(n, (16, 32, 64, 128), 11)
    speck = (noise(n, (128, 256), 12) > 0.66).astype(np.float32)
    rgb = np.array([0.62, 0.46, 0.30], np.float32)[None, None, :] * (0.8 + 0.4 * a[..., None]) * (1 - 0.35 * speck[..., None])
    return save('cork', rgb)


def glass(name, rgb):
    """Dark coloured glass, the colour of what it holds; two pale streaks where a window
    would shine on it (u runs round the bottle), small seeds of air."""
    path = os.path.join(TMP, name + '.jpg')
    if os.path.exists(path):
        return path
    n = 256; u = np.linspace(0, 1, n, endpoint=False)[None, :].repeat(n, 0)
    hi = np.exp(-((u - 0.16) / 0.025) ** 2) * 0.55 + np.exp(-((u - 0.22) / 0.012) ** 2) * 0.3
    seeds = (noise(n, (64, 128), 13) > 0.8).astype(np.float32) * 0.12
    body = np.array(rgb, np.float32)[None, None, :] * (0.75 + 0.25 * noise(n, (4, 8), 14)[..., None])
    out = body + (hi + seeds)[..., None] * np.array([0.9, 0.9, 0.85], np.float32)[None, None, :]
    return save(name, out)


# ---------------------------------------------------------------- scene helpers

MATS = {}
def mat(key, path=None, rough=0.85, metallic=0.0, rgb=(1, 1, 1)):
    if key in MATS:
        return MATS[key]
    m = bpy.data.materials.new(key); m.use_nodes = True
    b = m.node_tree.nodes.get('Principled BSDF')
    b.inputs['Roughness'].default_value = rough; b.inputs['Metallic'].default_value = metallic
    b.inputs['Base Color'].default_value = (*rgb, 1)
    if path:
        tn = m.node_tree.nodes.new('ShaderNodeTexImage'); tn.image = bpy.data.images.load(path, check_existing=True)
        m.node_tree.links.new(tn.outputs['Color'], b.inputs['Base Color'])
    MATS[key] = m
    return m


def reset():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    MATS.clear()


def obj(name, me):
    o = bpy.data.objects.new(name, me); bpy.context.scene.collection.objects.link(o)
    return o


def apply(o, mods=True):
    bpy.context.view_layer.objects.active = o
    for x in bpy.data.objects: x.select_set(False)
    o.select_set(True)
    if mods:
        for m in list(o.modifiers):
            bpy.ops.object.modifier_apply(modifier=m.name)
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    o.select_set(False)
    return o


def smooth(o, levels=1, shade=True):
    m = o.modifiers.new('sub', 'SUBSURF'); m.levels = levels; m.render_levels = levels
    apply(o)
    for p in o.data.polygons: p.use_smooth = shade
    return o


def box_uv(o, m, metres=1.0):
    """A material and box-projected UVs in world metres."""
    me = o.data; me.materials.clear(); me.materials.append(m)
    bm = bmesh.new(); bm.from_mesh(me); uv = bm.loops.layers.uv.verify(); s = 1.0 / metres
    for f in bm.faces:
        n = f.normal; ax = max(range(3), key=lambda i: abs(n[i]))
        for l in f.loops:
            p = l.vert.co
            u, v = (p.x, p.y) if ax == 2 else (p.y, p.z) if ax == 0 else (p.x, p.z)
            l[uv].uv = (u * s, v * s)
    bm.to_mesh(me); bm.free()
    return o


def lathe(name, profile, m, segs=24, metres=0.25, axis='Z', wobble=None, caps=True):
    """A solid of revolution of (radius, height) pairs, bottom to top; u runs round it."""
    me = bpy.data.meshes.new(name); bm = bmesh.new(); uv = bm.loops.layers.uv.verify()
    rings = []
    for (r, h) in profile:
        ring = []
        for k in range(segs):
            a = 2 * math.pi * k / segs; rr = r * (wobble(a, h) if wobble else 1.0)
            ring.append(bm.verts.new((rr * math.cos(a), rr * math.sin(a), h)))
        rings.append(ring)
    run = [0.0]
    for (r0, h0), (r1, h1) in zip(profile, profile[1:]):
        run.append(run[-1] + math.hypot(r1 - r0, h1 - h0))
    circ = 2 * math.pi * max(r for r, _ in profile)
    for i in range(len(rings) - 1):
        for k in range(segs):
            k1 = (k + 1) % segs
            f = bm.faces.new((rings[i][k], rings[i][k1], rings[i + 1][k1], rings[i + 1][k]))
            us = (k / segs, (k + 1) / segs)
            for l, (uu, vv) in zip(f.loops, ((us[0], run[i]), (us[1], run[i]), (us[1], run[i + 1]), (us[0], run[i + 1]))):
                l[uv].uv = (uu * circ / metres, vv / metres)
    for ring, (r, h) in ((rings[0], profile[0]), (rings[-1], profile[-1])):
        if caps and r > 1e-4:
            f = bm.faces.new(ring if ring is rings[-1] else list(reversed(ring)))
            for l in f.loops:
                l[uv].uv = (l.vert.co.x / metres, l.vert.co.y / metres)
    bm.normal_update(); bm.to_mesh(me); bm.free()
    o = obj(name, me); me.materials.append(m)
    for p in me.polygons: p.use_smooth = True
    if axis == 'Y':
        o.rotation_euler.x = math.radians(-90); apply(o, False)
    return o


def cube(name, size, at=(0, 0, 0), rot=(0, 0, 0)):
    bpy.ops.mesh.primitive_cube_add(size=1.0, location=at, rotation=[math.radians(a) for a in rot])
    o = bpy.context.active_object; o.name = name; o.scale = size
    return apply(o)


def sphere(name, radii, at=(0, 0, 0), segs=24, rings=12):
    bpy.ops.mesh.primitive_uv_sphere_add(segments=segs, ring_count=rings, radius=1.0, location=at)
    o = bpy.context.active_object; o.name = name; o.scale = radii
    return apply(o)


def tube(name, points, radius, m, segs=8, metres=0.1):
    """A cord along a polyline (a closed loop when the last point is the first)."""
    curve = bpy.data.curves.new(name, 'CURVE'); curve.dimensions = '3D'
    sp = curve.splines.new('POLY'); sp.points.add(len(points) - 1)
    for p, c in zip(sp.points, points): p.co = (*c, 1)
    curve.bevel_depth = radius; curve.bevel_resolution = max(1, segs // 4)
    o = obj(name, curve)
    bpy.context.view_layer.objects.active = o; o.select_set(True)
    bpy.ops.object.convert(target='MESH'); o = bpy.context.active_object
    return box_uv(apply(o), m, metres)


def meshes():
    return [o for o in bpy.data.objects if o.type == 'MESH']


def verts_world():
    pts = []
    for o in meshes():
        mw = o.matrix_world
        pts += [mw @ v.co for v in o.data.vertices]
    return np.array([[p.x, p.y, p.z] for p in pts], np.float32)


def transform_all(M):
    for o in meshes():
        o.matrix_world = M @ o.matrix_world
        apply(o, False)


def rest(axis):
    """Tip the item about one horizontal axis until it rests on the ground the way it would:
    on the edge of the lower hull (in that plane) under its centre."""
    P = verts_world()
    a = 1 if axis == 'X' else 0               # the coordinate along which it tips
    pts = sorted(set((round(float(p[a]), 5), round(float(p[2]), 5)) for p in P))
    hull = []
    for p in pts:                             # lower hull, monotone chain
        while len(hull) >= 2 and (hull[-1][0] - hull[-2][0]) * (p[1] - hull[-2][1]) - (hull[-1][1] - hull[-2][1]) * (p[0] - hull[-2][0]) <= 0:
            hull.pop()
        hull.append(p)
    c = float(P[:, a].mean())
    for p, q in zip(hull, hull[1:]):
        if p[0] <= c <= q[0]:
            ang = math.atan2(q[1] - p[1], q[0] - p[0])
            if axis == 'X':
                transform_all(Matrix.Rotation(-ang, 4, 'X'))
            else:
                transform_all(Matrix.Rotation(ang, 4, 'Y'))
            break


def settle():
    """Centre the item over the origin and put its lowest point on the ground."""
    P = verts_world(); lo, hi = P.min(0), P.max(0)
    transform_all(Matrix.Translation((-(lo[0] + hi[0]) / 2, -(lo[1] + hi[1]) / 2, -lo[2])))


def export(name, parts=False):
    out = os.path.join(OUT, name + '.gltf')
    ms = meshes()
    if not parts:
        for o in bpy.data.objects: o.select_set(False)
        for o in ms: o.select_set(True)
        if len(ms) > 1:
            bpy.context.view_layer.objects.active = ms[0]; bpy.ops.object.join()
        for o in meshes(): o.name = name
    bpy.ops.export_scene.gltf(filepath=out, export_format='GLTF_SEPARATE', export_texture_dir='tex', export_yup=True,
                              export_apply=True, export_animations=False, export_image_format='AUTO')
    P = verts_world(); lo, hi = P.min(0), P.max(0)
    tris = sum(sum(len(p.vertices) - 2 for p in o.data.polygons) for o in meshes())
    # glTF extents: x, y (Blender z), z (Blender y); halves at kItemModelScale
    half = ((hi[0] - lo[0]) / 2 * SCALE, (hi[2] - lo[2]) / 2 * SCALE, (hi[1] - lo[1]) / 2 * SCALE)
    print('ITEM %-18s tris %5d  half@1.3 {%.3f, %.3f, %.3f}' % (name, tris, *half))


# ---------------------------------------------------------------- materials

STEEL = lambda: mat('steel', metal('steel', (0.62, 0.63, 0.65), 0.12, 0.0, 0.05), 0.28, 0.9)
OLD_STEEL = lambda: mat('old_steel', metal('old_steel', (0.42, 0.40, 0.38), 0.55, 0.45, 0.03, 3), 0.6, 0.6)
IRON = lambda: mat('iron', metal('iron', (0.24, 0.24, 0.25), 0.45, 0.06, 0.03, 4), 0.55, 0.8)
FITTING = lambda: mat('fitting', metal('fitting', (0.36, 0.36, 0.37), 0.35, 0.0, 0.03, 6), 0.4, 0.9)
BRONZE = lambda: mat('bronze', metal('bronze', (0.55, 0.40, 0.20), 0.35, 0.0, 0.02, 7), 0.4, 0.9)
LEATHER = lambda: mat('leather', tex('brown_leather'), 0.75)
DARK_LEATHER = lambda: mat('dark_leather', dyed('brown_leather', 'dark_leather', (0.20, 0.12, 0.07), 0.55), 0.7)
GRIP = lambda: mat('grip_leather', dyed('brown_leather', 'grip_leather', (0.16, 0.10, 0.06), 0.6), 0.7)
LINEN = lambda: mat('linen', dyed('rough_linen', 'undyed_linen', (0.62, 0.55, 0.44), 0.45), 0.95)
TWINE = lambda: mat('twine', dyed('rough_linen', 'twine', (0.55, 0.45, 0.30), 0.6), 0.95)
WOOD = lambda: mat('handle_wood', tex('rough_wood'), 0.8)


# ---------------------------------------------------------------- the sword

def sword_parts(blade_m, fit_m, grip_m, L=1.35, HW=0.036, HT=0.008):
    """Guard at the origin, blade along Blender -Y (glTF +Z), flat along X, thin along Z.
    A lenticular blade with a fuller that runs out before the point; curved quillons; a
    leather-wrapped grip; a wheel pommel. Names: steel_* take the colour of the sword kind."""
    me = bpy.data.meshes.new('steel_blade'); bm = bmesh.new()
    # half-section, from the edge round to the edge: (x / hw, z / ht)
    full = [(1.0, 0.0), (0.62, 0.78), (0.34, 1.0), (0.2, 0.62), (0.0, 0.55), (-0.2, 0.62), (-0.34, 1.0), (-0.62, 0.78),
            (-1.0, 0.0), (-0.62, -0.78), (-0.34, -1.0), (-0.2, -0.62), (0.0, -0.55), (0.2, -0.62), (0.34, -1.0), (0.62, -0.78)]
    plain = [(x, 0.0 if z == 0 else math.copysign(1.0 - 0.75 * max(0.0, abs(x) - 0.34) / 0.66, z)) for x, z in full]
    stations = [(0.0, 1.0, 1.0, 1.0), (0.04, 1.0, 1.0, 1.0), (0.35, 0.96, 0.98, 1.0), (0.72, 0.88, 0.9, 0.6),
                (0.86, 0.8, 0.85, 0.0), (0.95, 0.62, 0.75, 0.0), (1.0, 0.0, 0.3, 0.0)]
    rings = []
    for t, w, th, fuller in stations:
        if w == 0.0:
            rings.append(bm.verts.new((0, -L * t, 0))); continue
        ring = []
        for (x, z), (_, zp) in zip(full, plain):
            zz = z * fuller + zp * (1 - fuller)
            ring.append(bm.verts.new((x * HW * w, -L * t, zz * HT * th)))
        rings.append(ring)
    n = len(full)
    for a, b in zip(rings, rings[1:]):
        if isinstance(b, list):
            for k in range(n):
                bm.faces.new((a[k], a[(k + 1) % n], b[(k + 1) % n], b[k]))
        else:
            for k in range(n):
                bm.faces.new((a[k], a[(k + 1) % n], b))
    bm.faces.new(list(reversed(rings[0])))
    bm.normal_update(); bm.to_mesh(me); bm.free()
    blade = obj('steel_blade', me)
    for p in me.polygons: p.use_smooth = True
    # UVs along the blade: u across (x), v along (y), so the brushing runs lengthwise
    me.materials.append(blade_m)
    bm = bmesh.new(); bm.from_mesh(me); uv = bm.loops.layers.uv.verify()
    for f in bm.faces:
        for l in f.loops:
            l[uv].uv = (l.vert.co.y * 1.6, l.vert.co.x * 4.0 + (0.5 if l.vert.co.z < 0 else 0.0))
    bm.to_mesh(me); bm.free()

    # Quillons: a bar that curves towards the blade and thins to rounded ends.
    bpy.ops.mesh.primitive_cube_add(size=1.0); g = bpy.context.active_object; g.name = 'steel_guard'
    g.scale = (0.17, 0.026, 0.03); apply(g)
    bm = bmesh.new(); bm.from_mesh(g.data)
    bmesh.ops.subdivide_edges(bm, edges=[e for e in bm.edges if abs(e.verts[0].co.x - e.verts[1].co.x) > 0.1], cuts=8)
    for v in bm.verts:
        s = abs(v.co.x) / 0.085
        v.co.y -= 0.016 * s * s
        v.co.z *= 1.0 - 0.35 * s
    bm.to_mesh(g.data); bm.free()
    smooth(g, 1); box_uv(g, fit_m, 0.2)

    # Grip: leather wound round in bands, swelling a little in the middle.
    prof = []
    for i in range(25):
        t = i / 24; h = 0.016 + t * 0.17
        r = 0.0155 + 0.0025 * math.sin(math.pi * t) + 0.0009 * math.cos(2 * math.pi * t * 9)
        prof.append((r, h))
    lathe('grip_leather', prof, grip_m, 16, 0.08, 'Y')  # lathe 'Y' runs to +Y: away from the blade
    # Pommel: a wheel with a chamfered rim, its axis across the blade (X), and the peened tang.
    wheel = lathe('steel_pommel', [(0.0, -0.012), (0.022, -0.012), (0.03, -0.006), (0.031, 0.0), (0.03, 0.006), (0.022, 0.012), (0.0, 0.012)], fit_m, 28, 0.1)
    wheel.rotation_euler.y = math.radians(90); wheel.location.y = 0.186 + 0.026; apply(wheel, False)
    collar = lathe('steel_collar', [(0.0, 0.0), (0.019, 0.0), (0.02, 0.006), (0.0, 0.006)], fit_m, 16, 0.1, 'Y')
    collar.location.y = 0.180; apply(collar, False)
    return blade


def sword():
    reset()
    sword_parts(STEEL(), FITTING(), GRIP())
    out = os.path.join(OUT, 'sword.gltf')
    bpy.ops.export_scene.gltf(filepath=out, export_format='GLTF_SEPARATE', export_texture_dir='tex', export_yup=True,
                              export_apply=True, export_animations=False, export_image_format='AUTO')
    print('ITEM sword parts', [o.name for o in meshes()], 'tris', sum(len(o.data.polygons) for o in meshes()))


def item_sword(name, blade_m, fit_m, grip_m, length=1.015):
    reset()
    sword_parts(blade_m(), fit_m(), grip_m())
    P = verts_world(); s = length / float(P[:, 1].max() - P[:, 1].min())
    transform_all(Matrix.Scale(s, 4))
    rest('X'); rest('Y'); settle(); export(name)


# ---------------------------------------------------------------- from Poly Haven models

def from_model(name, path, length, cap=2500, roll=0.0):
    """A CC0 model laid on the ground: its longest side along the item's length, its
    thinnest up, scaled to `length`, tipped until it rests."""
    reset()
    bpy.ops.import_scene.gltf(filepath=path)
    ms = meshes()
    for o in bpy.data.objects: o.select_set(False)
    for o in ms: o.select_set(True)
    bpy.context.view_layer.objects.active = ms[0]
    if len(ms) > 1: bpy.ops.object.join()
    o = meshes()[0]
    bpy.ops.object.parent_clear(type='CLEAR_KEEP_TRANSFORM'); apply(o, False)
    for x in [x for x in bpy.data.objects if x.type != 'MESH']: bpy.data.objects.remove(x)
    tris = sum(len(p.vertices) - 2 for p in o.data.polygons)
    if tris > cap:
        m = o.modifiers.new('dec', 'DECIMATE'); m.ratio = cap / tris; m.use_collapse_triangulate = True; apply(o)
    P = verts_world(); ext = P.max(0) - P.min(0)
    order = list(np.argsort(ext))           # thinnest .. longest
    up, _, longest = order[0], order[1], order[2]
    basis = np.zeros((3, 3))
    basis[1, longest] = 1.0                 # longest -> Blender Y
    basis[2, up] = 1.0                      # thinnest -> Blender Z
    basis[0] = np.cross(basis[1], basis[2])
    M = Matrix(basis.tolist()).to_4x4()
    transform_all(M)
    if roll:
        transform_all(Matrix.Rotation(math.radians(roll), 4, 'Y'))
    P = verts_world(); transform_all(Matrix.Scale(length / float(P[:, 1].max() - P[:, 1].min()), 4))
    rest('X'); rest('Y'); settle(); export(name)


# ---------------------------------------------------------------- armour and clothes

def helm():
    """A nasal helm of four riveted plates under bands, a brow band and a nose guard."""
    reset()
    iron, band = IRON(), FITTING()
    A, B, H, Z0 = 0.118, 0.138, 0.155, 0.035
    dome = sphere('dome', (A, B, H), (0, 0, Z0), 32, 16)
    bm = bmesh.new(); bm.from_mesh(dome.data)
    bmesh.ops.delete(bm, geom=[v for v in bm.verts if v.co.z < Z0 - 1e-4], context='VERTS')
    bm.to_mesh(dome.data); bm.free()
    sol = dome.modifiers.new('sol', 'SOLIDIFY'); sol.thickness = 0.004; sol.offset = -1; apply(dome)
    for p in dome.data.polygons: p.use_smooth = True
    box_uv(dome, iron, 0.25)
    for k in range(4):                       # bands from the brow over the crown
        a0 = k * math.pi / 2
        b = sphere('band%d' % k, (A * 1.035, B * 1.035, H * 1.03), (0, 0, Z0), 64, 16)
        bm = bmesh.new(); bm.from_mesh(b.data)
        kill = []
        for v in bm.verts:
            ang = math.atan2(v.co.y / B, v.co.x / A)
            d = abs((ang - a0 + math.pi) % (2 * math.pi) - math.pi)
            w = 0.07 * (1.0 + 0.6 * (1 - (v.co.z - Z0) / H))
            if v.co.z < Z0 + 0.024 or d > w:
                kill.append(v)
        bmesh.ops.delete(bm, geom=kill, context='VERTS'); bm.to_mesh(b.data); bm.free()
        sol = b.modifiers.new('sol', 'SOLIDIFY'); sol.thickness = 0.003; apply(b)
        for p in b.data.polygons: p.use_smooth = True
        box_uv(b, band, 0.2)
    lathe('rim', [(A * 1.04, Z0 - 0.002), (A * 1.065, Z0 + 0.002), (A * 1.065, Z0 + 0.026), (A * 1.035, Z0 + 0.03)], band, 48, 0.2,
          wobble=lambda a, h: 1.0 / math.sqrt(math.cos(a) ** 2 + (math.sin(a) * A / B) ** 2), caps=False)
    for k in range(16):                      # rivets on the brow band
        a = 2 * math.pi * k / 16; r = 1.0 / math.sqrt(math.cos(a) ** 2 + (math.sin(a) * A / B) ** 2) * A * 1.07
        box_uv(sphere('rivet%d' % k, (0.005, 0.005, 0.005), (r * math.cos(a), r * math.sin(a), Z0 + 0.014), 8, 4), band, 0.05)
    nose = cube('nose', (0.026, 0.006, 0.075), (0, -B * 1.07, Z0 - 0.012))
    bm = bmesh.new(); bm.from_mesh(nose.data)
    for v in bm.verts:
        if v.co.z < Z0 - 0.02: v.co.x *= 0.75
    bm.to_mesh(nose.data); bm.free(); smooth(nose, 1); box_uv(nose, band, 0.1)
    rest('X'); settle(); export('item_helm')


def cap():
    """A cap of four leather panels stitched with raised seams over a rolled brim."""
    reset()
    lea, dark = LEATHER(), DARK_LEATHER()
    A, B, H, Z0 = 0.118, 0.135, 0.135, 0.03
    dome = sphere('dome', (A, B, H), (0, 0, Z0), 32, 16)
    bm = bmesh.new(); bm.from_mesh(dome.data)
    bmesh.ops.delete(bm, geom=[v for v in bm.verts if v.co.z < Z0 - 1e-4], context='VERTS')
    for v in bm.verts:                         # soft leather: a little slack between the seams
        ang = math.atan2(v.co.y, v.co.x); v.co.z -= 0.004 * (1 + math.cos(4 * ang)) * math.sin(math.pi * min(1, (v.co.z - Z0) / H))
    bm.to_mesh(dome.data); bm.free()
    sol = dome.modifiers.new('sol', 'SOLIDIFY'); sol.thickness = 0.004; sol.offset = -1; apply(dome)
    for p in dome.data.polygons: p.use_smooth = True
    box_uv(dome, lea, 0.3)
    for k in range(4):
        a = k * math.pi / 2 + math.pi / 4
        pts = []
        for i in range(13):
            t = i / 12 * math.pi / 2; e = 1.02
            pts.append((A * e * math.cos(t) * math.cos(a), B * e * math.cos(t) * math.sin(a), Z0 + H * e * math.sin(t)))
        tube('seam%d' % k, pts, 0.0035, dark, 6, 0.05)
    ring = [(A * 1.03 * math.cos(2 * math.pi * i / 40), B * 1.03 * math.sin(2 * math.pi * i / 40), Z0 + 0.006) for i in range(41)]
    tube('brim', ring, 0.011, dark, 10, 0.08)
    settle(); export('item_cap')


def outline(pts, n=72, centre=(0.0, -0.1)):
    """A closed outline (normalised x, y; star-shaped about `centre`), smoothed by
    Catmull-Rom and sampled at n equal angles about the centre: [(angle, radius)]."""
    full = pts + [(-x, y) for x, y in reversed(pts[1:-1])]
    dense = []
    m = len(full)
    for i in range(m):
        p0, p1, p2, p3 = (np.array(full[(i + k) % m]) for k in (-1, 0, 1, 2))
        for t in np.linspace(0, 1, 8, endpoint=False):
            dense.append(0.5 * ((2 * p1) + (-p0 + p2) * t + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t * t + (-p0 + 3 * p1 - 3 * p2 + p3) * t ** 3))
    c = np.array(centre); d = np.array(dense) - c
    ang = np.arctan2(d[:, 1], d[:, 0]); rad = np.hypot(d[:, 0], d[:, 1])
    order = np.argsort(ang); ang, rad = ang[order], rad[order]
    want = np.linspace(-math.pi, math.pi, n, endpoint=False)
    return [(a, float(np.interp(a, ang, rad, period=2 * math.pi))) for a in want]


def shell(name, pts, W, Lh, height, m, rings=10, metres=0.3, thick=0.006, wrinkle=0.0, seed=1):
    """A plate or a garment laid flat: the outline filled with rings about its centre,
    raised by height(xn, yn); the neck toward glTF +Z (Blender -Y). Returns the object and
    a function giving its top surface."""
    rng = np.random.default_rng(seed); ph = rng.uniform(0, 6.28, 4)
    def top(xn, yn):
        z = height(xn, yn)
        if wrinkle:
            z += wrinkle * (math.sin(xn * 9 + ph[0] + yn * 3) * math.sin(yn * 7 + ph[1]) + 0.5 * math.sin(xn * 17 + yn * 13 + ph[2]))
        return z
    o_ = outline(pts); cx, cy = 0.0, -0.1
    me = bpy.data.meshes.new(name); bm = bmesh.new()
    centre = bm.verts.new((cx * W, -cy * Lh, top(cx, cy)))
    grid = []
    for i in range(1, rings + 1):
        t = i / rings; ring = []
        for a, r in o_:
            xn, yn = cx + t * r * math.cos(a), cy + t * r * math.sin(a)
            ring.append(bm.verts.new((xn * W, -yn * Lh, top(xn, yn))))
        grid.append(ring)
    n = len(o_)
    for k in range(n):
        bm.faces.new((centre, grid[0][(k + 1) % n], grid[0][k]))
    for a, b in zip(grid, grid[1:]):
        for k in range(n):
            bm.faces.new((a[k], a[(k + 1) % n], b[(k + 1) % n], b[k]))
    bm.normal_update()
    for f in bm.faces:
        if f.normal.z < 0: f.normal_flip()
    bm.to_mesh(me); bm.free()
    o = obj(name, me)
    sol = o.modifiers.new('sol', 'SOLIDIFY'); sol.thickness = thick; sol.offset = -1; apply(o)
    for p in o.data.polygons: p.use_smooth = True
    box_uv(o, m, metres)
    rim = [(t_r[1] * math.cos(t_r[0]) * W, -(cy + t_r[1] * math.sin(t_r[0])) * Lh) for t_r in o_]
    return o, top, [(x, y, top(x / W, -y / Lh)) for x, y in rim]


BREAST = [(0.0, -1.0), (0.55, -0.97), (0.82, -0.84), (0.88, -0.45), (0.92, -0.05), (0.96, 0.22), (0.8, 0.36),
          (0.67, 0.56), (0.6, 0.8), (0.55, 0.98), (0.4, 1.0), (0.3, 0.86), (0.15, 0.77), (0.0, 0.74)]
VEST = [(0.0, -1.0), (0.5, -1.0), (0.86, -0.95), (0.9, -0.5), (0.92, -0.05), (0.98, 0.3), (0.82, 0.42),
        (0.7, 0.62), (0.64, 0.86), (0.6, 1.0), (0.42, 1.0), (0.3, 0.84), (0.12, 0.7), (0.0, 0.66)]


def cuirass():
    """A breastplate set down front up, as one leaves armour:
    hammered iron with a rolled rim, a low ridge down the middle, buckled leather straps."""
    reset()
    iron, lea, fit = IRON(), DARK_LEATHER(), FITTING()
    W, Lh, D = 0.20, 0.245, 0.15
    h = lambda xn, yn: D * max(0.0, 1 - min(xn * xn, 1.0)) ** 0.5 * (0.8 + 0.2 * math.cos(math.pi * 0.5 * yn)) + \
        D * 0.03 * max(0.0, 1 - abs(xn) / 0.2) * max(0.0, 1 - abs(yn))
    o, top, rim = shell('plate', BREAST, W, Lh, h, iron, 12, 0.3, 0.005)
    tube('rim', rim + [rim[0]], 0.0045, fit, 8, 0.1)
    for sx in (-1, 1):
        for yn, ln in ((0.84, 0.09),):
            x = sx * 0.58
            s = cube('strap', (0.032, ln, 0.004), (x * W, -yn * Lh, top(x, yn) + 0.003)); box_uv(s, lea, 0.1)
            b = cube('buckle', (0.03, 0.022, 0.005), (x * W, -(yn - 0.16) * Lh, top(x, yn - 0.16) + 0.004)); box_uv(b, fit, 0.05)
        s = cube('side', (0.07, 0.028, 0.004), (sx * W * 1.02, Lh * 0.2, 0.006), (0, -sx * 8, 0)); box_uv(s, lea, 0.1)
    for k in range(-3, 4):
        xn = k * 0.22
        box_uv(sphere('r', (0.006, 0.006, 0.004), (xn * W, Lh * 0.84, top(xn, -0.84) + 0.003), 8, 4), fit, 0.05)
    settle(); export('item_cuirass')


def jerkin():
    """A leather jerkin laid out flat, open down the front and laced, a turned collar."""
    reset()
    lea, dark, fit = LEATHER(), DARK_LEATHER(), FITTING()
    W, Lh = 0.21, 0.25
    h = lambda xn, yn: 0.022 + 0.018 * max(0.0, 1 - xn * xn)
    o, top, rim = shell('jerkin', VEST, W, Lh, h, lea, 10, 0.35, 0.012, 0.004, 4)
    tube('hem', rim + [rim[0]], 0.004, dark, 6, 0.1)
    tube('opening', [(0.0, Lh * 0.98, top(0, -0.98) + 0.002), (0.0, -Lh * 0.62, top(0, 0.62) + 0.002)], 0.0035, dark, 6, 0.05)
    for k in range(5):                        # laced across the opening
        y = Lh * (0.5 - k * 0.24)
        z = top(0, -y / Lh) + 0.004
        tube('lace%d' % k, [(-0.028, y, z), (0.028, y - 0.03, z)], 0.0025, dark, 6, 0.05)
        for sx in (-1, 1):
            box_uv(sphere('eye', (0.0045, 0.0045, 0.003), (sx * 0.03, y - (0.03 if sx > 0 else 0), z - 0.001), 8, 4), fit, 0.05)
    col = [(0.42 * W * math.cos(t), -(1.0 - 0.32 * math.sin(t)) * Lh, 0.0) for t in np.linspace(0.0, math.pi, 15)]
    col = [(x, y, top(x / W, -y / Lh) + 0.006) for x, y, _ in col]
    tube('collar', col, 0.009, dark, 8, 0.1)
    settle(); export('item_jerkin')


def folded(name, m, w, l, h, flap, seed=3, metres=0.3):
    """A cloth folded in three and set down: a soft slab, the last fold lying on top."""
    rng = np.random.default_rng(seed); ph = rng.uniform(0, 6.28, 4)
    def slab(nm, size, at, lift):
        o = cube(nm, size, at)
        bm = bmesh.new(); bm.from_mesh(o.data)
        bmesh.ops.subdivide_edges(bm, edges=bm.edges[:], cuts=4, use_grid_fill=True)
        for v in bm.verts:
            top = v.co.z > at[2]
            v.co.z += (lift if top else 0.3 * lift) * (math.sin(v.co.x * 37 + ph[0] + v.co.y * 11) * math.sin(v.co.y * 19 + ph[1]) + 0.4 * math.sin(v.co.x * 61 + ph[2]))
            v.co.x += 0.006 * math.sin(v.co.y * 29 + ph[3])
        bm.to_mesh(o.data); bm.free()
        smooth(o, 1); box_uv(o, m, metres)
        return o
    slab(name + '_body', (w, l, h * 0.6), (0, 0, h * 0.3), 0.004)
    slab(name + '_fold', (w * 0.97, l * flap, h * 0.42), (0, l * (0.5 - flap / 2) * 0.98, h * 0.78), 0.005)


def cloak():
    reset()
    wool = mat('cloak_wool', dyed('rough_linen', 'cloak_blue', (0.16, 0.21, 0.32), 0.45), 0.95)
    trim = mat('cloak_trim', dyed('rough_linen', 'cloak_trim', (0.42, 0.36, 0.24), 0.5), 0.95)
    w, l, h = 0.44, 0.60, 0.06
    folded('cloak', wool, w, l, h, 0.5, seed=6, metres=0.25)
    t = cube('trim', (w * 0.985, 0.022, h * 0.5), (0, -l * 0.495, h * 0.33)); smooth(t, 1); box_uv(t, trim, 0.2)
    ring = [(0.04 * math.cos(2 * math.pi * i / 32), 0.15 + 0.04 * math.sin(2 * math.pi * i / 32), h * 0.99 + 0.003) for i in range(30)]
    tube('brooch', ring, 0.0055, BRONZE(), 8, 0.05)
    tube('pin', [(-0.055, 0.132, h * 0.99 + 0.007), (0.065, 0.172, h * 0.99 + 0.007)], 0.0032, BRONZE(), 6, 0.05)
    settle(); export('item_cloak')


def glove(sx, lea, plate):
    """One glove lying palm down, fingers along -Y; iron scales over the back and the fingers."""
    made = []
    hand = cube('hand', (0.088, 0.10, 0.034), (0, 0, 0.02)); smooth(hand, 1); made.append(hand)
    for i, (x, ln) in enumerate([(-0.031, 0.07), (-0.0105, 0.08), (0.0105, 0.076), (0.031, 0.06)]):
        f = cube('finger', (0.02, ln + 0.03, 0.02), (x, -0.035 - ln / 2, 0.013), (3, 0, 0)); smooth(f, 1); made.append(f)
        box_uv(f, lea, 0.15)
        for j in range(3):                     # a scale on each joint of the finger
            yj = -0.05 - j * ln / 3.2
            s = cube('fscale', (0.019, ln / 3.6, 0.004), (x, yj, 0.024 - j * 0.002), (-6, 0, 0)); smooth(s, 1); box_uv(s, plate, 0.08); made.append(s)
    th = cube('thumb', (0.022, 0.065, 0.021), (-sx * 0.055, -0.02, 0.013), (0, 0, -sx * 35)); smooth(th, 1); box_uv(th, lea, 0.15); made.append(th)
    box_uv(hand, lea, 0.15)
    cuff = lathe('cuff', [(0.04, 0.0), (0.042, 0.02), (0.05, 0.075), (0.052, 0.08), (0.046, 0.08), (0.044, 0.06), (0.0, 0.06)], lea, 20, 0.2, 'Y')
    cuff.scale = (1.05, 1.0, 0.5); cuff.location = (0, 0.04, 0.02); apply(cuff, False); made.append(cuff)
    for k in range(3):                         # plates over the back of the hand
        s = cube('scale', (0.084 - k * 0.006, 0.036, 0.004), (0, 0.028 - k * 0.028, 0.036 - k * 0.0015), (-7, 0, 0)); smooth(s, 1); box_uv(s, plate, 0.1); made.append(s)
    for o in made:
        o.location.x += sx * 0.075; o.rotation_euler.z = math.radians(sx * 8); apply(o, False)


def gauntlets():
    reset()
    lea, plate = DARK_LEATHER(), IRON()
    glove(-1, lea, plate); glove(1, lea, plate)
    settle(); export('item_gauntlets')


def boot(sx, lea, dark):
    made = []
    foot = cube('foot', (0.085, 0.22, 0.075), (0, -0.045, 0.045))
    bm = bmesh.new(); bm.from_mesh(foot.data)
    bmesh.ops.subdivide_edges(bm, edges=bm.edges[:], cuts=2, use_grid_fill=True)
    for v in bm.verts:                         # the toe lower and narrower than the heel
        t = max(0.0, -v.co.y / 0.155)
        v.co.z = 0.01 + (v.co.z - 0.01) * (1 - 0.45 * t)
        v.co.x *= 1 - 0.15 * t
    bm.to_mesh(foot.data); bm.free(); smooth(foot, 2); box_uv(foot, lea, 0.2); made.append(foot)
    shaft = lathe('shaft', [(0.05, 0.04), (0.047, 0.12), (0.049, 0.2), (0.051, 0.215)], lea, 20, 0.25, caps=False,
                  wobble=lambda a, h: 1.0 + 0.04 * math.sin(3 * a + h * 60) * (h - 0.04) / 0.2)
    turn = lathe('turn', [(0.051, 0.19), (0.057, 0.205), (0.058, 0.232), (0.054, 0.24), (0.046, 0.238), (0.044, 0.215), (0.0, 0.205)],
                 dark, 20, 0.2, wobble=lambda a, h: 1.0 + 0.035 * math.sin(4 * a + 1.3))
    for o in (shaft, turn):
        o.scale = (0.9, 1.05, 1); o.location = (0, 0.035, 0); apply(o, False); made.append(o)
    sole = cube('sole', (0.09, 0.225, 0.014), (0, -0.045, 0.007)); smooth(sole, 1); box_uv(sole, dark, 0.2); made.append(sole)
    for o in made:
        o.location.x += sx * 0.07; o.rotation_euler.z = math.radians(-sx * 6); apply(o, False)


def boots():
    reset()
    lea, dark = LEATHER(), DARK_LEATHER()
    boot(-1, lea, dark); boot(1, lea, dark)
    settle(); export('item_boots')


def potion(name, glass_rgb, wax_rgb):
    reset()
    gm = mat(name + '_glass', glass(name + '_glass', glass_rgb), 0.08, 0.0)
    wax = mat(name + '_wax', None, 0.45, 0.0, wax_rgb)
    prof = [(0.0, 0.0), (0.03, 0.0), (0.045, 0.006), (0.052, 0.025), (0.053, 0.05), (0.048, 0.075), (0.035, 0.095),
            (0.019, 0.112), (0.0165, 0.125), (0.0165, 0.152), (0.02, 0.156), (0.02, 0.163), (0.0155, 0.166)]
    lathe('bottle', prof, gm, 28, 0.1)
    lathe('cork', [(0.0, 0.15), (0.0135, 0.15), (0.0145, 0.172), (0.0155, 0.19), (0.0, 0.19)], mat('cork', cork(), 0.9), 16, 0.05)
    lathe('wax', [(0.0215, 0.158), (0.0215, 0.168), (0.0175, 0.186), (0.0165, 0.193), (0.0, 0.196)], wax, 20, 0.05,
          wobble=lambda a, h: 1.0 + 0.08 * max(0.0, math.sin(5 * a)) * (0.168 - h) / 0.01 if h < 0.168 else 1.0)
    for z in (0.131, 0.137):
        ring = [(0.0175 * math.cos(2 * math.pi * i / 20), 0.0175 * math.sin(2 * math.pi * i / 20), z) for i in range(21)]
        tube('twine', ring, 0.0016, TWINE(), 6, 0.03)
    tube('tag', [(0.0175, 0.0, 0.134), (0.03, -0.004, 0.11), (0.036, -0.006, 0.085)], 0.0012, TWINE(), 6, 0.03)
    lathe('label', [(0.0545, 0.034), (0.0548, 0.048), (0.0538, 0.062)], LINEN(), 28, 0.08, caps=False)
    settle(); export(name)


def bread():
    reset()
    m = mat('crust', crust(), 0.9)
    crumb = mat('crumb', dyed('rough_linen', 'crumb', (0.86, 0.74, 0.52), 0.25), 0.95)
    loaf = sphere('loaf', (0.08, 0.145, 0.07), (0, 0, 0.0), 32, 16)
    bm = bmesh.new(); bm.from_mesh(loaf.data)
    for v in bm.verts:
        if v.co.z < 0.012: v.co.z = 0.012 * (0.4 + 0.6 * max(v.co.z / 0.07 + 1, 0))   # a flat underside
        for c in (-0.07, 0.0, 0.07):                     # three slashes across the top
            d = (v.co.y - c) - 0.5 * v.co.x
            if v.co.z > 0.035 and abs(d) < 0.012:
                v.co.z -= 0.012 * (1 - abs(d) / 0.012)
    bm.to_mesh(loaf.data); bm.free()
    for p in loaf.data.polygons: p.use_smooth = True
    box_uv(loaf, m, 0.2)
    loaf.data.materials.append(crumb)
    for p in loaf.data.polygons:
        c = p.center
        if c.z > 0.04 and any(abs((c.y - k) - 0.5 * c.x) < 0.006 for k in (-0.07, 0.0, 0.07)):
            p.material_index = 1
    settle(); export('item_bread')


def ingot():
    reset()
    m = mat('ingot_iron', metal('ingot', (0.30, 0.29, 0.29), 0.5, 0.12, 0.02, 9), 0.5, 0.8)
    me = bpy.data.meshes.new('ingot'); bm = bmesh.new()
    lo = [(-0.055, -0.125), (0.055, -0.125), (0.055, 0.125), (-0.055, 0.125)]
    hi = [(-0.04, -0.105), (0.04, -0.105), (0.04, 0.105), (-0.04, 0.105)]
    a = [bm.verts.new((x, y, 0.0)) for x, y in lo]; b = [bm.verts.new((x, y, 0.055)) for x, y in hi]
    bm.faces.new(list(reversed(a))); bm.faces.new(b)
    for k in range(4): bm.faces.new((a[k], a[(k + 1) % 4], b[(k + 1) % 4], b[k]))
    bm.to_mesh(me); bm.free()
    o = obj('ingot', me)
    bv = o.modifiers.new('bev', 'BEVEL'); bv.width = 0.006; bv.segments = 2; apply(o)
    box_uv(o, m, 0.15)
    # a second bar beside the first: one does not buy a single bar of iron
    o2 = o.copy(); o2.data = o.data.copy(); bpy.context.scene.collection.objects.link(o2)
    o.location.x = -0.058; apply(o, False)
    o2.rotation_euler = (0, 0, math.radians(5)); o2.location = (0.058, 0.01, 0.0); apply(o2, False)
    settle(); export('item_ingot')


def pouch():
    reset()
    lea, dark = LEATHER(), DARK_LEATHER()
    prof = [(0.0, 0.0), (0.035, 0.002), (0.06, 0.02), (0.068, 0.05), (0.062, 0.08), (0.04, 0.1), (0.022, 0.112),
            (0.02, 0.118), (0.03, 0.135), (0.036, 0.15), (0.03, 0.152)]
    lathe('bag', prof, lea, 28, 0.12, wobble=lambda a, h: 1.0 + (0.18 * math.sin(9 * a) if h > 0.115 else 0.03 * math.sin(3 * a + 1)))
    ring = [(0.0225 * math.cos(2 * math.pi * i / 20), 0.0225 * math.sin(2 * math.pi * i / 20), 0.113) for i in range(21)]
    tube('cord', ring, 0.003, dark, 6, 0.05)
    tube('end', [(0.022, 0.0, 0.113), (0.05, 0.01, 0.07), (0.06, 0.015, 0.03), (0.075, 0.02, 0.004)], 0.0028, dark, 6, 0.05)
    settle(); export('item_pouch')


def anvil():
    """A horned anvil: a hardened face, a heel with a hardy hole, a waist and four feet."""
    reset()
    iron, face = IRON(), mat('anvil_face', metal('anvil_face', (0.42, 0.42, 0.43), 0.25, 0.0, 0.08, 10), 0.25, 0.9)
    top = cube('top', (0.40, 0.17, 0.08), (-0.02, 0, 0.27));
    bv = top.modifiers.new('bev', 'BEVEL'); bv.width = 0.008; bv.segments = 2; apply(top); box_uv(top, iron, 0.3)
    plate = cube('face', (0.36, 0.15, 0.004), (-0.03, 0, 0.311)); box_uv(plate, face, 0.3)
    hole = cube('hardy', (0.022, 0.022, 0.003), (-0.17, 0.0, 0.3135)); box_uv(hole, mat('hole', None, 1.0, 0.0, (0.02, 0.02, 0.02)), 0.1)
    horn = lathe('horn', [(0.072, 0.0), (0.066, 0.04), (0.052, 0.09), (0.034, 0.14), (0.015, 0.18), (0.0, 0.2)], iron, 20, 0.2)
    horn.scale = (1.0, 1.0, 1.0); horn.rotation_euler.y = math.radians(90); horn.location = (0.18, 0, 0.285); apply(horn, False)
    bm = bmesh.new(); bm.from_mesh(horn.data)
    for v in bm.verts:                          # flat on top, curving down to the point
        t = max(0.0, (v.co.x - 0.18) / 0.2)
        if v.co.z > 0.285: v.co.z = 0.285 + (v.co.z - 0.285) * 0.38
        v.co.z -= 0.035 * t * t
    bm.to_mesh(horn.data); bm.free(); box_uv(horn, iron, 0.3)
    waist = cube('waist', (0.24, 0.12, 0.13), (-0.02, 0, 0.165))
    bm = bmesh.new(); bm.from_mesh(waist.data)
    bmesh.ops.subdivide_edges(bm, edges=[e for e in bm.edges if abs(e.verts[0].co.z - e.verts[1].co.z) > 0.05], cuts=3)
    for v in bm.verts:
        t = abs(v.co.z - 0.165) / 0.065; v.co.x = -0.02 + (v.co.x + 0.02) * (0.72 + 0.28 * t * t); v.co.y *= 0.75 + 0.25 * t * t
    bm.to_mesh(waist.data); bm.free(); box_uv(waist, iron, 0.3)
    base = cube('base', (0.40, 0.24, 0.10), (-0.03, 0, 0.05))
    bm = bmesh.new(); bm.from_mesh(base.data)
    for v in bm.verts:
        if v.co.z > 0.05: v.co.x = -0.03 + (v.co.x + 0.03) * 0.62; v.co.y *= 0.6
    bm.to_mesh(base.data); bm.free()
    bv = base.modifiers.new('bev', 'BEVEL'); bv.width = 0.01; bv.segments = 2; apply(base); box_uv(base, iron, 0.3)
    for o in (top, plate, hole, horn, waist, base):
        for p in o.data.polygons: p.use_smooth = o is horn
    settle(); export('item_anvil')


JOBS = {
    'sword': sword,
    'item_sword': lambda: item_sword('item_sword', STEEL, FITTING, GRIP),
    'item_sword_old': lambda: item_sword('item_sword_old', OLD_STEEL, BRONZE, DARK_LEATHER),
    'item_axe': lambda: from_model('item_axe', os.path.join(PH, 'axe.glb'), 0.62),
    'item_mace': lambda: from_model('item_mace', os.path.join(PH, 'mace.glb'), 0.70),
    'item_dagger': lambda: from_model('item_dagger', os.path.join(DL, 'ornate_medieval_dagger', 'ornate_medieval_dagger_1k.gltf'), 0.36),
    'item_helm': helm, 'item_cap': cap, 'item_cuirass': cuirass, 'item_jerkin': jerkin, 'item_cloak': cloak,
    'item_gauntlets': gauntlets, 'item_boots': boots,
    'item_potion_red': lambda: potion('item_potion_red', (0.34, 0.04, 0.05), (0.55, 0.08, 0.06)),
    'item_potion_blue': lambda: potion('item_potion_blue', (0.05, 0.10, 0.34), (0.10, 0.20, 0.55)),
    'item_potion_green': lambda: potion('item_potion_green', (0.10, 0.26, 0.10), (0.22, 0.45, 0.16)),
    'item_potion_amber': lambda: potion('item_potion_amber', (0.42, 0.22, 0.04), (0.70, 0.42, 0.08)),
    'item_bread': bread, 'item_ingot': ingot, 'item_pouch': pouch, 'item_anvil': anvil,
}
for k, f in JOBS.items():
    if not ONLY or k in ONLY:
        try:
            f()
        except Exception:
            import traceback; print('FAIL', k, traceback.format_exc())
