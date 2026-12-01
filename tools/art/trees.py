# Game conifers from Poly Haven CC0 sources:
#   1. the fir_sapling model is rendered side-on (albedo only, transparent background) into
#      a branch card texture;
#   2. trees are built from a bark-textured tapered trunk and whorls of those cards
#      (cut-out), a few hundred triangles each.
#   blender -b --factory-startup --python trees.py -- outdir
import bpy, bmesh, math, os, random, sys
from mathutils import Vector, Matrix

argv = sys.argv[sys.argv.index('--') + 1:]
OUT = argv[0]
HERE = os.path.dirname(os.path.abspath(__file__))
DL = os.environ.get('AGI_ART_DL', os.path.join(HERE, 'dl'))  # Poly Haven downloads (fetch.js)
TEX = os.path.join(OUT, 'tex'); os.makedirs(TEX, exist_ok=True)
CARD = os.path.join(TEX, 'fir_branch_card.png')


def jpg(tid):
    d = os.path.join(DL, tid); return os.path.join(d, [f for f in os.listdir(d) if f.endswith('.jpg')][0])


# ---------------------------------------------------------------- 1. branch card
if not os.path.exists(CARD):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    d = os.path.join(DL, 'fir_sapling')
    bpy.ops.import_scene.gltf(filepath=os.path.join(d, [f for f in os.listdir(d) if f.endswith('.gltf')][0]))
    for o in list(bpy.data.objects):
        if o.type == 'MESH' and o.name != 'fir_sapling_a':
            bpy.data.objects.remove(o, do_unlink=True)
    o = bpy.data.objects['fir_sapling_a']
    o.location = (0, 0, 0)
    bb = [o.matrix_world @ Vector(c) for c in o.bound_box]
    zmin = min(p.z for p in bb); zmax = max(p.z for p in bb)
    xs = [p.x for p in bb]; cx = (min(xs) + max(xs)) / 2
    sc = bpy.context.scene
    cam = bpy.data.objects.new('cam', bpy.data.cameras.new('cam')); sc.collection.objects.link(cam); sc.camera = cam
    cam.data.type = 'ORTHO'; h = zmax - zmin; cam.data.ortho_scale = h * 1.02
    cam.location = (cx, -5.0, (zmin + zmax) / 2); cam.rotation_euler = (math.radians(90), 0, 0)
    sc.render.engine = 'BLENDER_WORKBENCH'
    sc.display.shading.light = 'FLAT'; sc.display.shading.color_type = 'TEXTURE'
    sc.render.film_transparent = True
    sc.render.resolution_x = 512; sc.render.resolution_y = 1024
    sc.render.image_settings.file_format = 'PNG'; sc.render.image_settings.color_mode = 'RGBA'
    sc.view_settings.view_transform = 'Standard'
    sc.render.filepath = CARD
    bpy.ops.render.render(write_still=True)
    print('CARD', CARD)


# ---------------------------------------------------------------- 2. trees
def card_material():
    if 'fir_branches' in bpy.data.materials:
        return bpy.data.materials['fir_branches']
    mat = bpy.data.materials.new('fir_branches'); mat.use_nodes = True
    bsdf = mat.node_tree.nodes.get('Principled BSDF'); bsdf.inputs['Roughness'].default_value = 0.9
    tn = mat.node_tree.nodes.new('ShaderNodeTexImage'); tn.image = bpy.data.images.load(CARD, check_existing=True)
    mat.node_tree.links.new(tn.outputs['Color'], bsdf.inputs['Base Color'])
    mat.node_tree.links.new(tn.outputs['Alpha'], bsdf.inputs['Alpha'])
    mat.use_backface_culling = False
    return mat


def bark_material():
    if 'pine_bark' in bpy.data.materials:
        return bpy.data.materials['pine_bark']
    mat = bpy.data.materials.new('pine_bark'); mat.use_nodes = True
    bsdf = mat.node_tree.nodes.get('Principled BSDF'); bsdf.inputs['Roughness'].default_value = 0.9
    tn = mat.node_tree.nodes.new('ShaderNodeTexImage'); tn.image = bpy.data.images.load(jpg('pine_bark'), check_existing=True)
    mat.node_tree.links.new(tn.outputs['Color'], bsdf.inputs['Base Color'])
    return mat


def build_tree(name, height, radius, crown_base, spread, whorl_step, seed, cards_per_whorl=6, trunk_top=None, r_top=None):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    rnd = random.Random(seed)
    me = bpy.data.meshes.new(name); bm = bmesh.new()
    uv = bm.loops.layers.uv.new('UVMap')
    # trunk: tapered 8-sided cylinder, bark tiled every metre of height
    # The lower trunk is the collider of the scene exactly (archetype_cone: radius at 0 and at trunk_top, 8 sides from +Z).
    sides = 8; rings = 6
    zs = [0.0, trunk_top] + [trunk_top + (height * 0.97 - trunk_top) * k / (rings - 1) for k in range(1, rings)]
    rs = [radius, r_top] + [r_top * (1.0 - k / (rings - 1)) + 0.03 * (k / (rings - 1)) for k in range(1, rings)]
    verts = []
    for r in range(rings + 1):
        z = zs[r]; rad = rs[r]
        ring = [bm.verts.new((rad * math.cos(2 * math.pi * k / sides), rad * math.sin(2 * math.pi * k / sides), z)) for k in range(sides + 1)]
        verts.append(ring)
    for r in range(rings):
        for k in range(sides):
            f = bm.faces.new((verts[r][k], verts[r][k + 1], verts[r + 1][k + 1], verts[r + 1][k]))
            f.material_index = 0
            for loop, (kk, rr) in zip(f.loops, ((k, r), (k + 1, r), (k + 1, r + 1), (k, r + 1))):
                loop[uv].uv = (kk / sides * 1.5, zs[rr] * 0.8)
    # whorls of branch cards: base at the trunk, tip outward and drooping
    z = crown_base
    while z < height - 0.6:
        t = (z - crown_base) / max(height - crown_base, 1e-3)
        length = spread * (1.0 - t) ** 0.85 + 0.35
        n = cards_per_whorl if t < 0.75 else 4
        phase = rnd.random() * 2 * math.pi
        for k in range(n):
            ang = phase + 2 * math.pi * k / n + rnd.uniform(-0.25, 0.25)
            droop = math.radians(rnd.uniform(8, 22) - 6 * t)
            L = length * rnd.uniform(0.85, 1.12); W = L * 0.95
            d = Vector((math.cos(ang) * math.cos(droop), math.sin(ang) * math.cos(droop), -math.sin(droop)))
            side = Vector((-math.sin(ang), math.cos(ang), 0.0))
            # tilt the card around its own axis a little so whorls do not look like fans
            roll = rnd.uniform(-0.5, 0.5)
            up = d.cross(side).normalized()
            side = (side * math.cos(roll) + up * math.sin(roll)).normalized()
            base = Vector((0, 0, z)) + d * (radius * (1 - t) * 0.5)
            p = [base - side * W * 0.5, base + side * W * 0.5, base + side * W * 0.5 + d * L, base - side * W * 0.5 + d * L]
            vs = [bm.verts.new(q) for q in p]
            f = bm.faces.new(vs); f.material_index = 1
            for loop, c in zip(f.loops, ((0, 0), (1, 0), (1, 1), (0, 1))):
                loop[uv].uv = c
        z += whorl_step * rnd.uniform(0.85, 1.15)
    # crown: two crossed cards standing up
    for a in (0.0, math.pi / 2):
        side = Vector((math.cos(a), math.sin(a), 0)); top = height; b = height - 1.6
        p = [Vector((0, 0, b)) - side * 0.45, Vector((0, 0, b)) + side * 0.45, Vector((0, 0, top)) + side * 0.45, Vector((0, 0, top)) - side * 0.45]
        vs = [bm.verts.new(q) for q in p]; f = bm.faces.new(vs); f.material_index = 1
        for loop, c in zip(f.loops, ((0, 0), (1, 0), (1, 1), (0, 1))):
            loop[uv].uv = c
    bm.to_mesh(me); bm.free()
    me.materials.append(bark_material()); me.materials.append(card_material())
    for p in me.polygons:
        p.use_smooth = p.material_index == 0
    ob = bpy.data.objects.new(name, me); bpy.context.scene.collection.objects.link(ob)
    # Foliage normals lean outward and up: the cards shade like a crown, not like boards.
    me.update()
    normals = []
    for loop in me.loops:
        v = me.vertices[loop.vertex_index].co
        poly_mat = None
        normals.append(None)
    for poly in me.polygons:
        for li in poly.loop_indices:
            v = me.vertices[me.loops[li].vertex_index].co
            if poly.material_index == 1:
                n = Vector((v.x, v.y, 0.0)); n = (n.normalized() if n.length > 1e-4 else Vector((0, 0, 1))) + Vector((0, 0, 0.9))
                normals[li] = n.normalized()
            else:
                normals[li] = Vector((v.x, v.y, 0.0)).normalized() if Vector((v.x, v.y)).length > 1e-5 else Vector((0, 0, 1))
    me.normals_split_custom_set(normals)
    out = os.path.join(OUT, name + '.gltf')
    bpy.ops.export_scene.gltf(filepath=out, export_format='GLTF_SEPARATE', export_texture_dir='tex', export_yup=True,
                              export_apply=True, export_animations=False, export_image_format='AUTO', export_normals=True)
    print('TREE', name, 'tris', sum(len(p.vertices) - 2 for p in me.polygons))


build_tree('fir_tall', 13.0, 0.34, 2.9, 3.2, 0.26, 11, 10, 4.59, 0.153)
build_tree('fir_medium', 9.0, 0.25, 2.4, 2.6, 0.25, 23, 9, 3.15, 0.1125)
build_tree('fir_young', 5.0, 0.12, 0.7, 1.6, 0.22, 37, 8, 1.6, 0.07)
