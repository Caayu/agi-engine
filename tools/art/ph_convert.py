# Poly Haven glTF -> game GLB (base colour only), with Blender's own importer/exporter.
#   blender -b --factory-startup --python ph_convert.py -- list  dl_dir id...
#   blender -b --factory-startup --python ph_convert.py -- export job.json
# job.json: [{"id": "...", "out": "path.glb", "objects": ["name", ...] | null, "maxTris": 8000,
#             "tex": 1024, "recentre": true}]
import bpy, json, os, sys, math, re, traceback
import numpy as np

argv = sys.argv[sys.argv.index('--') + 1:]
HERE = os.path.dirname(os.path.abspath(__file__))


def load(id_):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    d = os.path.join(os.environ.get('AGI_ART_DL', os.path.join(HERE, 'dl')), id_)
    g = [f for f in os.listdir(d) if f.endswith('.gltf')][0]
    bpy.ops.import_scene.gltf(filepath=os.path.join(d, g))
    return [o for o in bpy.data.objects if o.type == 'MESH']


def tris(o):
    return sum(len(p.vertices) - 2 for p in o.data.polygons)


def world_bounds(objs):
    pts = []
    for o in objs:
        for c in o.bound_box:
            pts.append(o.matrix_world @ __import__('mathutils').Vector(c))
    a = np.array([[p.x, p.y, p.z] for p in pts])
    return a.min(axis=0), a.max(axis=0)


if argv[0] == 'list':
    for id_ in argv[1:]:
        objs = load(id_)
        print('LIST', id_)
        for o in objs:
            lo, hi = world_bounds([o])
            print('   ', o.name, 'tris', tris(o), 'size %.2f %.2f %.2f' % tuple(hi - lo), 'at %.2f %.2f %.2f' % tuple((lo + hi) / 2),
                  'mats', [m.name for m in o.data.materials])
    sys.exit(0)

jobs = json.load(open(argv[1]))
def run(job):
    objs = load(job['id'])
    keep = job.get('objects')
    for o in list(objs):
        if keep and o.name not in keep:
            bpy.data.objects.remove(o, do_unlink=True)
    objs = [o for o in bpy.data.objects if o.type == 'MESH']
    # Bake transforms into the meshes, so decimation and recentring see world space.
    for o in objs:
        o.select_set(True); bpy.context.view_layer.objects.active = o
    bpy.ops.object.transform_apply(location=False, rotation=True, scale=True)
    total = sum(tris(o) for o in objs)
    cap = job.get('maxTris', 0)
    if cap and total > cap:
        ratio = cap / total
        for o in objs:
            m = o.modifiers.new('dec', 'DECIMATE'); m.ratio = max(ratio, 0.002); m.use_collapse_triangulate = True
            bpy.context.view_layer.objects.active = o
            bpy.ops.object.modifier_apply(modifier='dec')
    if job.get('recentre', True):
        lo, hi = world_bounds(objs)
        shift = __import__('mathutils').Vector(((lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, lo[2]))
        for o in objs:
            o.location -= shift
    # Base colour only: drop every other image node; images shrink to the cap,
    # opaque ones become JPEG sources (the exporter keeps a PNG source as PNG).
    tex = job.get('tex', 1024)
    done = set()
    for o in objs:
        for mat in o.data.materials:
            if not mat or not mat.use_nodes or mat.name in done:
                continue
            done.add(mat.name)
            nt = mat.node_tree
            bsdf = next((n for n in nt.nodes if n.type == 'BSDF_PRINCIPLED'), None)
            base_img = next((n for n in nt.nodes if n.type == 'TEX_IMAGE' and n.image and re.search('diff|col|albedo|base', n.image.name, re.I)), None)
            if base_img is None and bsdf and bsdf.inputs['Base Color'].is_linked:
                n = bsdf.inputs['Base Color'].links[0].from_node
                while n and n.type != 'TEX_IMAGE' and n.inputs and any(i.is_linked for i in n.inputs):
                    n = next(i.links[0].from_node for i in n.inputs if i.is_linked)
                if n and n.type == 'TEX_IMAGE':
                    base_img = n
            for n in list(nt.nodes):
                if n.type == 'TEX_IMAGE' and (base_img is None or n.name != base_img.name):
                    nt.nodes.remove(n)
            if base_img is not None:
                nt.links.new(base_img.outputs['Color'], bsdf.inputs['Base Color'])  # straight, no mix nodes left between
                img = base_img.image
                w, h = img.size
                if max(w, h) > tex:
                    img.scale(tex, max(1, int(h * tex / w)))
                a = np.array(img.pixels[:])[3::4]
                cut = bool((a < 0.5).any()) and bsdf.inputs['Alpha'].is_linked
                if not cut:
                    tmp = os.path.join(HERE, 'tmp_jpg'); os.makedirs(tmp, exist_ok=True)
                    jp = os.path.join(tmp, job['id'] + '_' + img.name.replace('.', '_') + '.jpg')
                    img.filepath_raw = jp; img.file_format = 'JPEG'
                    bpy.context.scene.render.image_settings.quality = 85
                    img.save()
                    base_img.image = bpy.data.images.load(jp)
                    if bsdf.inputs['Alpha'].is_linked:
                        nt.links.remove(bsdf.inputs['Alpha'].links[0])
    out = job['out']
    os.makedirs(os.path.dirname(out), exist_ok=True)
    bpy.ops.export_scene.gltf(filepath=out, export_format='GLB', export_yup=True, export_apply=True,
                              export_animations=False, export_image_format='AUTO', export_jpeg_quality=85,
                              use_selection=False)
    lo, hi = world_bounds(objs)
    print('EXPORT', job['id'], '->', os.path.basename(out), 'tris', sum(tris(o) for o in objs), 'size %.2f %.2f %.2f' % tuple(hi - lo),
          'kb', os.path.getsize(out) // 1024)


for job in jobs:
    try:
        run(job)
    except Exception:
        print('FAIL', job['id'], traceback.format_exc())
