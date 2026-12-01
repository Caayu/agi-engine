# Re-dresses the procedural village models (VillageAssetBuilder GLBs) with Poly Haven
# CC0 photographs: same triangles, new materials and UVs in metres (box projection).
#   blender -b --factory-startup --python retexture.py -- jobs.json
# Each job: {"src": ".../models/x.glb", "out": ".../art/x.gltf",
#            "mats": [[texture_id, metres_per_tile, [r,g,b]?], ...]   (index = builder material index)
#            "floor": [texture_id, metres, material_index]?   horizontal faces of that material, low
#            "vcolor": "terrain"?}
# Textures are written once into <out dir>/tex/<id>.jpg (shared by every model).
import bpy, bmesh, json, os, sys, math
from mathutils import Vector, noise

argv = sys.argv[sys.argv.index('--') + 1:]
HERE = os.path.dirname(os.path.abspath(__file__))
DL = os.environ.get('AGI_ART_DL', os.path.join(HERE, 'dl'))  # Poly Haven downloads (fetch.js)


def tex_path(tid):
    d = os.path.join(DL, tid)
    return os.path.join(d, [f for f in os.listdir(d) if f.endswith('.jpg')][0])


def material(tid, tint):
    name = 'art_' + tid + ('' if not tint else '_%02x%02x%02x' % tuple(int(c * 255) for c in tint))
    if name in bpy.data.materials:
        return bpy.data.materials[name]
    mat = bpy.data.materials.new(name); mat.use_nodes = True
    bsdf = mat.node_tree.nodes.get('Principled BSDF')
    bsdf.inputs['Roughness'].default_value = 0.85
    img = bpy.data.images.load(tex_path(tid), check_existing=True); img.name = tid
    tn = mat.node_tree.nodes.new('ShaderNodeTexImage'); tn.image = img
    mat.node_tree.links.new(tn.outputs['Color'], bsdf.inputs['Base Color'])  # tints live in the .scene (archetype_tint)
    return mat


def box_uv(bm, faces, metres, uv_layer):
    """World-space box projection: each face takes the plane of its dominant normal axis."""
    s = 1.0 / metres
    for f in faces:
        n = f.normal; ax = max(range(3), key=lambda i: abs(n[i]))
        for loop in f.loops:
            p = loop.vert.co
            if ax == 2:   u, v = p.x, p.y          # Blender Z is up: floors, roofs
            elif ax == 0: u, v = p.y, p.z
            else:         u, v = p.x, p.z
            loop[uv_layer].uv = (u * s, v * s)


def run(job):
    job['src'] = os.path.expandvars(job['src']); job['out'] = os.path.expandvars(job['out'])
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=job['src'])
    objs = [o for o in bpy.data.objects if o.type == 'MESH']
    for o in objs:
        me = o.data
        old = [m.name for m in me.materials]
        bm = bmesh.new(); bm.from_mesh(me)
        uv = bm.loops.layers.uv.active or bm.loops.layers.uv.new('UVMap')
        new_mats = []
        for i, spec in enumerate(job['mats']):
            if spec is None:
                new_mats.append(me.materials[i]); continue
            new_mats.append(material(spec[0], spec[2] if len(spec) > 2 else None))
        floor = job.get('floor')
        if floor:
            new_mats.append(material(floor[0], floor[3] if len(floor) > 3 else None))
        floor_index = len(new_mats) - 1 if floor else -1
        for f in bm.faces:
            mi = f.material_index
            if floor and mi == floor[2] and f.normal.z > 0.9 and f.calc_center_median().z < 0.6:
                f.material_index = floor_index
        groups = {}
        for f in bm.faces:
            groups.setdefault(f.material_index, []).append(f)
        for mi, faces in groups.items():
            if mi == floor_index:
                box_uv(bm, faces, floor[1], uv)
            elif mi < len(job['mats']) and job['mats'][mi] is not None:
                box_uv(bm, faces, job['mats'][mi][1], uv)
        bm.to_mesh(me); bm.free()
        for i, m in enumerate(new_mats):  # in place: clearing the slots would reset every face to slot 0
            if i < len(me.materials):
                me.materials[i] = m
            else:
                me.materials.append(m)
        if job.get('vcolor') == 'terrain':
            for old_ca in list(me.color_attributes):  # the builder's white colours would be exported first
                me.color_attributes.remove(old_ca)
            ca = me.color_attributes.new('Col', 'BYTE_COLOR', 'POINT')
            for v in me.vertices:
                p = v.co
                a = noise.noise(Vector((p.x * 0.035, p.y * 0.035, 0.3)))   # meadow patches
                b = noise.noise(Vector((p.x * 0.11, p.y * 0.11, 2.7)))     # small variation
                t = max(0.0, min(1.0, 0.5 + 0.55 * a + 0.25 * b))
                green = (0.80, 1.0, 0.62); dry = (1.0, 0.94, 0.70)
                c = [green[k] * (1 - t) + dry[k] * t for k in range(3)]
                c = [min(1.0, x * 0.95) for x in c]
                ca.data[v.index].color = (*c, 1.0)
            me.color_attributes.active_color = ca
    out = job['out']
    os.makedirs(os.path.dirname(out), exist_ok=True)
    kw = dict(filepath=out, export_format='GLTF_SEPARATE', export_texture_dir='tex', export_yup=True,
              export_apply=True, export_animations=False, export_image_format='AUTO')
    try:
        bpy.ops.export_scene.gltf(**kw, export_vertex_color='ACTIVE' if job.get('vcolor') else 'NONE')
    except TypeError:
        bpy.ops.export_scene.gltf(**kw)
    print('RETEX', os.path.basename(job['src']), '->', os.path.basename(out), 'mats', [m.name for m in bpy.data.materials if m.users])


for job in json.load(open(argv[0])):
    try:
        run(job)
    except Exception as e:
        import traceback; print('FAIL', job['src'], traceback.format_exc())
