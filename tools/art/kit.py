# Village kit: simple pieces built from primitives and Poly Haven CC0 photographs,
# in metres, origin at the base centre, +Z (glTF) forward.
#   blender -b --factory-startup --python kit.py -- outdir [names...]
import bpy, bmesh, math, os, sys
import numpy as np
from mathutils import Vector, Matrix

argv = sys.argv[sys.argv.index('--') + 1:]
OUT = argv[0]; ONLY = set(argv[1:])
HERE = os.path.dirname(os.path.abspath(__file__))
DL = os.environ.get('AGI_ART_DL', os.path.join(HERE, 'dl'))  # Poly Haven downloads (fetch.js)
PH = os.path.join(os.environ.get('AGI_REPO', os.path.join(HERE, '..', '..')), 'assets', 'village', 'ph')
TMP = os.path.join(HERE, 'tmp_kit'); os.makedirs(TMP, exist_ok=True)


def tex(tid):
    d = os.path.join(DL, tid); return os.path.join(d, [f for f in os.listdir(d) if f.endswith('.jpg')][0])


def dyed(tid, name, rgb, contrast=0.35):
    """A copy of a fabric photograph dyed to a colour (weave kept), saved as JPEG."""
    path = os.path.join(TMP, name + '.jpg')
    if not os.path.exists(path):
        img = bpy.data.images.load(tex(tid))
        px = np.array(img.pixels[:]).reshape(-1, 4)
        lum = px[:, 0] * 0.3 + px[:, 1] * 0.59 + px[:, 2] * 0.11
        f = 1.0 + (lum / max(lum.mean(), 1e-3) - 1.0) * contrast
        px[:, :3] = f[:, None] * np.array(rgb)[None, :]
        img.pixels[:] = np.clip(px, 0, 1).ravel()
        img.filepath_raw = path; img.file_format = 'JPEG'
        bpy.context.scene.render.image_settings.quality = 88
        img.save(); bpy.data.images.remove(img)
    return path


MATS = {}
def mat(key, path, rough=0.85, alpha=False):
    if key in MATS:
        return MATS[key]
    m = bpy.data.materials.new(key); m.use_nodes = True
    b = m.node_tree.nodes.get('Principled BSDF'); b.inputs['Roughness'].default_value = rough
    if path:
        tn = m.node_tree.nodes.new('ShaderNodeTexImage'); tn.image = bpy.data.images.load(path, check_existing=True)
        m.node_tree.links.new(tn.outputs['Color'], b.inputs['Base Color'])
        if alpha:
            m.node_tree.links.new(tn.outputs['Alpha'], b.inputs['Alpha'])
    m.use_backface_culling = not alpha
    MATS[key] = m
    return m


def colour(key, rgb, rough=0.5):
    if key in MATS:
        return MATS[key]
    m = bpy.data.materials.new(key); m.use_nodes = True
    b = m.node_tree.nodes.get('Principled BSDF'); b.inputs['Base Color'].default_value = (*rgb, 1); b.inputs['Roughness'].default_value = rough
    MATS[key] = m
    return m


def reset():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    MATS.clear()


def finish(o, m, metres=1.0, two_sided=False):
    """Bake the object's transform, give it a material and world-scaled box UVs."""
    bpy.context.view_layer.objects.active = o; o.select_set(True)
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    o.select_set(False)
    me = o.data; me.materials.clear(); me.materials.append(m)
    bm = bmesh.new(); bm.from_mesh(me); uv = bm.loops.layers.uv.verify()
    s = 1.0 / metres
    for f in bm.faces:
        n = f.normal; ax = max(range(3), key=lambda i: abs(n[i]))
        for l in f.loops:
            p = l.vert.co
            u, v = (p.x, p.y) if ax == 2 else (p.y, p.z) if ax == 0 else (p.x, p.z)
            l[uv].uv = (u * s, v * s)
    bm.to_mesh(me); bm.free()
    return o


def box(size, at, m, metres=1.0, rot=(0, 0, 0)):
    bpy.ops.mesh.primitive_cube_add(size=1.0, location=at, rotation=[math.radians(a) for a in rot])
    o = bpy.context.active_object; o.scale = size
    return finish(o, m, metres)


def cyl(r, depth, at, m, metres=1.0, rot=(0, 0, 0), verts=10):
    bpy.ops.mesh.primitive_cylinder_add(vertices=verts, radius=r, depth=depth, location=at, rotation=[math.radians(a) for a in rot])
    o = bpy.context.active_object
    return finish(o, m, metres)


def plane(w, h, at, m, rot=(0, 0, 0), metres=1.0):
    bpy.ops.mesh.primitive_plane_add(size=1.0, location=at, rotation=[math.radians(a) for a in rot])
    o = bpy.context.active_object; o.scale = (w, h, 1)
    return finish(o, m, metres)


def import_glb(path, at=(0, 0, 0), scale=1.0, rot_z=0.0):
    before = set(bpy.data.objects)
    bpy.ops.import_scene.gltf(filepath=path)
    new = [o for o in bpy.data.objects if o not in before and o.type == 'MESH']
    for o in new:
        o.location = Vector(at) + o.location * scale
        o.scale = o.scale * scale
        o.rotation_euler.z += math.radians(rot_z)
    return new


def export(name):
    out = os.path.join(OUT, name + '.gltf')
    meshes = [o for o in bpy.data.objects if o.type == 'MESH']
    for o in bpy.data.objects: o.select_set(False)
    for o in meshes: o.select_set(True)
    if len(meshes) > 1:
        bpy.context.view_layer.objects.active = meshes[0]
        bpy.ops.object.join()
    for o in bpy.data.objects:
        if o.type == 'MESH': o.name = name
    bpy.ops.export_scene.gltf(filepath=out, export_format='GLTF_SEPARATE', export_texture_dir='tex', export_yup=True,
                              export_apply=True, export_animations=False, export_image_format='AUTO')
    tris = sum(sum(len(p.vertices) - 2 for p in o.data.polygons) for o in bpy.data.objects if o.type == 'MESH')
    print('KIT', name, 'tris', tris)


# Blender's Z is up; glTF +Z (the scene's forward) is Blender -Y.
WOOD = lambda: mat('rough_wood', tex('rough_wood'))
DARK = lambda: mat('dark_planks', tex('dark_planks'))
PLANKS = lambda: mat('weathered_planks', tex('weathered_planks'))
BARK = lambda: mat('pine_bark', tex('pine_bark'))
IRON = lambda: colour('iron', (0.16, 0.16, 0.17), 0.45)
STONE = lambda: mat('aerial_rocks_02', tex('aerial_rocks_02'))


def stall(name, cloth_path):
    reset()
    W, D = 1.6, 1.0
    for x in (-W / 2 + 0.05, W / 2 - 0.05):
        box((0.08, 0.08, 2.25), (x, D / 2 - 0.05, 1.125), WOOD())        # front posts (toward -Y = forward)
        box((0.08, 0.08, 1.95), (x, -D / 2 + 0.05, 0.975), WOOD())
    for y in (-D / 2 + 0.05, D / 2 - 0.05):
        pass
    box((W, D * 0.9, 0.06), (0, 0, 0.86), PLANKS(), 1.2)                  # counter top
    box((W - 0.1, 0.04, 0.78), (0, -D / 2 + 0.07, 0.43), PLANKS(), 1.2)   # front board
    box((W - 0.1, D * 0.85, 0.04), (0, 0, 0.18), PLANKS(), 1.2)           # low shelf
    # awning: a sloped cloth from the back (2.25 m) down to the front (1.95 m), overhanging
    cloth = mat(os.path.basename(cloth_path), cloth_path, 0.95)
    ang = math.degrees(math.atan2(0.30, D))
    plane(W + 0.3, D + 0.45, (0, -0.15, 2.12), cloth, (ang, 0, 0), 1.0)
    plane(W + 0.3, 0.28, (0, -D / 2 - 0.42, 1.86), cloth, (90, 0, 0), 1.0)  # front valance
    MATS[os.path.basename(cloth_path)].use_backface_culling = False
    export(name)


def fence():
    reset()
    L = 2.0
    for x in (-L / 2, L / 2):
        box((0.11, 0.11, 1.05), (x, 0, 0.525), BARK(), 1.0)
    for z in (0.42, 0.82):
        cyl(0.04, L + 0.18, (0, 0, z), WOOD(), 1.0, (0, 90, 0), 8)
    export('fence_rail')


def fence_gate():
    reset()
    L = 2.0
    for x in (-L / 2, L / 2):
        box((0.13, 0.13, 1.2), (x, 0, 0.6), BARK(), 1.0)
    for z in (0.3, 0.75):
        box((L - 0.2, 0.05, 0.09), (0, 0, z), PLANKS(), 1.0)
    box((0.06, 0.05, 1.1), (0, 0, 0.55), PLANKS(), 1.0, (0, 38, 0))
    export('fence_gate_rail')


def lantern_post():
    reset()
    box((0.14, 0.14, 2.7), (0, 0, 1.35), DARK(), 1.2)
    box((0.08, 0.7, 0.08), (0, -0.3, 2.55), DARK(), 1.2)
    box((0.06, 0.06, 0.4), (0, -0.05, 2.35), DARK(), 1.2, (35, 0, 0))
    for o in import_glb(os.path.join(PH, 'wooden_lantern.glb'), (0, -0.58, 1.95), 1.0):
        pass
    box((0.02, 0.02, 0.12), (0, -0.58, 2.47), IRON(), 1.0)
    export('lantern_post')


def cart():
    reset()
    box((1.0, 1.8, 0.06), (0, 0, 0.72), PLANKS(), 1.2)
    for x in (-0.5, 0.5):
        box((0.05, 1.8, 0.35), (x, 0, 0.92), PLANKS(), 1.2)
    for y in (-0.9, 0.9):
        box((1.0, 0.05, 0.35), (0, y, 0.92), PLANKS(), 1.2)
    for x in (-0.6, 0.6):
        cyl(0.55, 0.08, (x, 0.15, 0.55), DARK(), 1.0, (0, 90, 0), 16)
        cyl(0.12, 0.12, (x, 0.15, 0.55), IRON(), 1.0, (0, 90, 0), 8)
    cyl(0.035, 1.3, (0, 0.15, 0.55), DARK(), 1.0, (0, 90, 0), 8)            # axle
    for x in (-0.38, 0.38):
        box((0.06, 1.6, 0.06), (x, -1.6, 0.62), WOOD(), 1.0, (-8, 0, 0))     # shafts, forward
    export('cart')


def banner(path):
    reset()
    cyl(0.05, 3.0, (0, 0, 1.5), DARK(), 1.0, verts=8)
    cyl(0.025, 0.9, (0, -0.06, 2.9), DARK(), 1.0, (0, 90, 0), 6)
    cloth = mat('banner_cloth', path, 0.95)
    plane(0.8, 1.7, (0, -0.08, 2.03), cloth, (90, 0, 0), 1.0)
    cloth.use_backface_culling = False
    export('banner')


def sails():
    reset()
    cloth = mat('sail_cloth', dyed('hessian_230', 'sail_hessian', (0.78, 0.72, 0.6), 0.3), 0.95)
    cloth.use_backface_culling = False
    cyl(0.25, 0.4, (0, 0, 0), DARK(), 1.0, (90, 0, 0), 10)
    for k in range(4):
        a = k * 90 + 15
        o_arm = box((0.12, 0.12, 4.4), (0, -0.1, 0), WOOD(), 1.0)
        o_arm.select_set(True); bpy.context.view_layer.objects.active = o_arm
        o_arm.data.transform(Matrix.Translation((0, 0, 2.2)))
        o_arm.data.transform(Matrix.Rotation(math.radians(a), 4, 'Y'))
        sail = plane(0.9, 3.4, (0, 0, 0), cloth, (90, 0, 0), 1.0)
        sail.data.transform(Matrix.Translation((0.5, 0, 2.6)))
        sail.data.transform(Matrix.Rotation(math.radians(a), 4, 'Y'))
        sail.location.y = -0.14
    export('mill_sails')


def woodpile():
    reset()
    bark = BARK(); ends = mat('rough_wood', tex('rough_wood'))
    import random
    rnd = random.Random(5)
    for row in range(4):
        n = 6 - row
        for i in range(n):
            x = (i - (n - 1) / 2) * 0.27 + rnd.uniform(-0.02, 0.02)
            z = 0.13 + row * 0.23
            o = cyl(0.12 + rnd.uniform(-0.02, 0.015), 1.0 + rnd.uniform(-0.1, 0.1), (x, rnd.uniform(-0.05, 0.05), z), bark, 0.6, (90, 0, rnd.uniform(-4, 4)), 8)
    export('woodpile')


def grindstone():
    reset()
    for x in (-0.28, 0.28):
        box((0.07, 0.5, 0.07), (x, 0, 0.45), WOOD(), 1.0, (0, 0, 0))
        box((0.07, 0.07, 0.9), (x, 0.2, 0.45), WOOD(), 1.0, (15, 0, 0))
        box((0.07, 0.07, 0.9), (x, -0.2, 0.45), WOOD(), 1.0, (-15, 0, 0))
    cyl(0.36, 0.11, (0, 0, 0.86), STONE(), 0.8, (0, 90, 0), 18)
    cyl(0.025, 0.8, (0, 0, 0.86), IRON(), 1.0, (0, 90, 0), 6)
    box((0.03, 0.03, 0.22), (0.4, 0, 0.78), IRON(), 1.0)
    export('grindstone')


def trough():
    reset()
    box((1.4, 0.5, 0.04), (0, 0, 0.06), DARK(), 1.0)
    for y in (-0.23, 0.23):
        box((1.4, 0.04, 0.45), (0, y, 0.26), DARK(), 1.0)
    for x in (-0.68, 0.68):
        box((0.04, 0.5, 0.45), (x, 0, 0.26), DARK(), 1.0)
    plane(1.32, 0.42, (0, 0, 0.4), colour('water', (0.05, 0.07, 0.08), 0.1))
    export('trough')


def counter():
    reset()
    box((3.2, 0.7, 1.0), (0, 0, 0.5), DARK(), 1.2)
    box((3.35, 0.85, 0.07), (0, 0, 1.035), PLANKS(), 1.4)
    box((3.2, 0.05, 0.15), (0, -0.37, 0.08), WOOD(), 1.0)
    export('counter')


def sacks():
    reset()
    m = mat('sack', dyed('hessian_230', 'sack_hessian2', (0.50, 0.42, 0.31), 0.45), 0.95)
    for i, (x, y, z, r) in enumerate([(-0.3, 0, 0.25, 10), (0.32, 0.05, 0.25, -8), (0.0, 0.02, 0.62, 25)]):
        bpy.ops.mesh.primitive_uv_sphere_add(segments=12, ring_count=8, radius=0.3, location=(x, y, z))
        o = bpy.context.active_object; o.scale = (1.0, 0.72, 0.62); o.rotation_euler.z = math.radians(r)
        finish(o, m, 0.8)
    export('sacks')


def herb_rack():
    reset()
    for x in (-0.9, 0.9):
        box((0.06, 0.06, 1.9), (x, 0.3, 0.95), WOOD(), 1.0, (10, 0, 0))
        box((0.06, 0.06, 1.9), (x, -0.3, 0.95), WOOD(), 1.0, (-10, 0, 0))
    cyl(0.03, 2.0, (0, 0, 1.85), WOOD(), 1.0, (0, 90, 0), 6)
    herb = mat('herbs', dyed('hessian_230', 'herb_bundle', (0.33, 0.42, 0.22), 0.6), 0.95)
    for i in range(7):
        x = -0.75 + i * 0.25
        bpy.ops.mesh.primitive_cone_add(vertices=7, radius1=0.09, radius2=0.02, depth=0.4, location=(x, 0, 1.6), rotation=(math.pi, 0, 0))
        finish(bpy.context.active_object, herb, 0.3)
        box((0.01, 0.01, 0.06), (x, 0, 1.82), colour('string', (0.6, 0.5, 0.35)), 1.0)
    export('herb_rack')


def flame_texture():
    path = os.path.join(TMP, 'flame_card.png')
    if os.path.exists(path):
        return path
    W, H = 256, 256
    y, x = np.mgrid[0:H, 0:W].astype(np.float32)
    u = (x / (W - 1)) * 2 - 1; v = y / (H - 1)            # v = 0 at the bottom of the image
    rng = np.random.default_rng(3)
    tongues = np.zeros(W, np.float32)
    for k in range(7):
        c = rng.uniform(-0.7, 0.7); w = rng.uniform(0.12, 0.25); h = rng.uniform(0.55, 1.0)
        tongues = np.maximum(tongues, h * np.clip(1 - ((u[0] - c) / w) ** 2, 0, 1))
    top = tongues[None, :] * (1 - 0.25 * np.abs(u))
    a = np.clip((top - v) * 4.0, 0, 1) * np.clip(1 - np.abs(u) * 1.05, 0, 1)
    heat = np.clip(1 - v / np.maximum(top, 1e-3), 0, 1)
    r = np.ones_like(a); g = 0.35 + 0.6 * heat; b = 0.08 + 0.4 * heat ** 3
    img = bpy.data.images.new('flame_card', W, H, alpha=True)
    img.pixels[:] = np.stack([r, g, b, a], axis=-1).ravel()
    img.filepath_raw = path; img.file_format = 'PNG'; img.save()
    return path


def fire():
    reset()
    m = mat('flame', flame_texture(), 1.0, alpha=True)
    for a in (0, 60, 120):
        plane(0.8, 0.75, (0, 0, 0.38), m, (90, 0, a))
    embers = colour('embers', (0.9, 0.3, 0.05), 0.9)
    for i, (x, y) in enumerate([(-0.15, 0.05), (0.12, -0.1), (0.05, 0.15), (-0.05, -0.12)]):
        cyl(0.05, 0.5, (x, y, 0.05), embers, 1.0, (0, 90, i * 45), 6)
    export('fire')


def sword():
    """The player's sword, at combat::BladeShape's default dimensions: the guard at the
    origin, the blade along glTF +Z (Blender -Y), its width along X, its thickness along
    Blender Z. Part names say what takes the colour of the sword kind (steel_*)."""
    reset()
    L, HW, HT = 1.35, 0.036, 0.008
    steel = colour('steel_blade', (0.78, 0.79, 0.81), 0.28)
    dark = colour('steel_fittings', (0.55, 0.55, 0.57), 0.35)
    me = bpy.data.meshes.new('steel_blade'); bm = bmesh.new()
    rings = []
    for s, hw, ht in ((0.0, HW, HT), (0.25, HW * 0.97, HT), (0.9, HW * 0.86, HT * 0.9), (1.18, HW * 0.72, HT * 0.8)):
        rings.append([bm.verts.new((x, -s, z)) for (x, z) in ((hw, 0), (0, ht), (-hw, 0), (0, -ht))])
    tip = bm.verts.new((0, -L, 0))
    for a, b in zip(rings, rings[1:]):
        for k in range(4):
            bm.faces.new((a[k], a[(k + 1) % 4], b[(k + 1) % 4], b[k]))
    for k in range(4):
        bm.faces.new((rings[-1][k], rings[-1][(k + 1) % 4], tip))
    bm.faces.new(list(reversed(rings[0])))
    bm.to_mesh(me); bm.free()
    for p in me.polygons: p.use_smooth = False
    ob = bpy.data.objects.new('steel_blade', me); bpy.context.scene.collection.objects.link(ob); me.materials.append(steel)
    g = box((0.17, 0.032, 0.032), (0, 0, 0), dark, 1.0); g.name = 'steel_guard'
    for v in g.data.vertices:  # a slight curve of the quillons towards the blade
        v.co.y -= 0.012 * (abs(v.co.x) / 0.085) ** 2
    grip = cyl(0.017, 0.18, (0, 0.10, 0), mat('grip_leather', tex('brown_leather'), 0.8), 0.25, (90, 0, 0), 10); grip.name = 'grip_leather'
    bpy.ops.mesh.primitive_uv_sphere_add(segments=12, ring_count=8, radius=0.028, location=(0, 0.21, 0))
    pm = bpy.context.active_object; pm.scale = (1.0, 0.7, 1.0); finish(pm, dark, 1.0); pm.name = 'steel_pommel'
    out = os.path.join(OUT, 'sword.gltf')
    bpy.ops.export_scene.gltf(filepath=out, export_format='GLTF_SEPARATE', export_texture_dir='tex', export_yup=True,
                              export_apply=True, export_animations=False, export_image_format='AUTO')
    print('KIT sword parts', [o.name for o in bpy.data.objects if o.type == 'MESH'])


JOBS = {
    'sword': sword,
    'fire': fire,
    'stall_a': lambda: stall('stall_a', dyed('rough_linen', 'awning_red', (0.50, 0.17, 0.12), 0.4)),
    'stall_b': lambda: stall('stall_b', dyed('rough_linen', 'awning_green', (0.25, 0.33, 0.24), 0.4)),
    'fence_rail': fence, 'fence_gate_rail': fence_gate, 'lantern_post': lantern_post, 'cart': cart,
    'banner': lambda: banner(dyed('rough_linen', 'banner_red', (0.42, 0.10, 0.08), 0.45)),
    'mill_sails': sails, 'woodpile': woodpile, 'grindstone': grindstone, 'trough': trough, 'counter': counter,
    'sacks': sacks, 'herb_rack': herb_rack,
}
for k, f in JOBS.items():
    if not ONLY or k in ONLY:
        try:
            f()
        except Exception:
            import traceback; print('FAIL', k, traceback.format_exc())
