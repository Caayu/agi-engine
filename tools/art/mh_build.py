# Builds one posed, textured, static humanoid GLB from MakeHuman CC0/CC-BY data
# files only (base mesh, macro targets, rig and weights JSON, .mhclo/.mhmat
# assets). No MakeHuman/MPFB code is run: every format is parsed here.
#
#   blender -b --factory-startup --python mh_build.py -- spec.json out.glb [preview.png]
#
# Coordinates: computed in MakeHuman OBJ space (decimetres, +Y up, the
# character faces +Z, its left side is +X), converted to Blender (metres,
# +Z up, facing -Y) only when the meshes are built.
import bpy, bmesh, gzip, json, math, os, sys
import numpy as np

argv = sys.argv[sys.argv.index('--') + 1:]
SPEC = json.load(open(argv[0], encoding='utf-8'))
OUT = argv[1]
PREVIEW = argv[2] if len(argv) > 2 else None

ROOT = os.environ.get('AGI_MH_ROOT', os.path.dirname(os.path.dirname(os.path.abspath(__file__))))  # holds data/ and mpfb/
DATA = os.path.join(ROOT, 'data')                                   # asset packs
MPFB = os.path.join(ROOT, 'mpfb', 'mpfb2-2.0.18', 'src', 'mpfb', 'data')  # base mesh, targets, rigs (CC0)


# ---------------------------------------------------------------- OBJ / formats
def load_obj(path):
    v, vt, faces, groups = [], [], [], []
    group = ''
    with open(path, encoding='utf-8', errors='replace') as f:
        for line in f:
            if line.startswith('v '):
                p = line.split(); v.append((float(p[1]), float(p[2]), float(p[3])))
            elif line.startswith('vt '):
                p = line.split(); vt.append((float(p[1]), float(p[2])))
            elif line.startswith('g '):
                group = line[2:].strip()
            elif line.startswith('f '):
                vi, ti = [], []
                for tok in line.split()[1:]:
                    parts = tok.split('/')
                    vi.append(int(parts[0]) - 1)
                    ti.append(int(parts[1]) - 1 if len(parts) > 1 and parts[1] else -1)
                faces.append((vi, ti)); groups.append(group)
    return np.array(v, dtype=np.float64), np.array(vt if vt else [(0, 0)], dtype=np.float64), faces, groups


def load_target(path):
    idx, d = [], []
    opener = gzip.open if path.endswith('.gz') else open
    with opener(path, 'rt') as f:
        for line in f:
            p = line.split()
            if len(p) == 4 and not line.startswith('#'):
                idx.append(int(p[0])); d.append((float(p[1]), float(p[2]), float(p[3])))
    return np.array(idx, dtype=np.int64), np.array(d, dtype=np.float64).reshape(-1, 3)


def parse_mhmat(path):
    m = {'dir': os.path.dirname(path), 'transparent': False, 'diffuseColor': (1, 1, 1)}
    for line in open(path, encoding='utf-8', errors='replace'):
        p = line.strip().split(None, 1)
        if len(p) < 2 or p[0].startswith('//') or p[0].startswith('#'):
            continue
        k, val = p[0], p[1].strip()
        if k == 'diffuseTexture':
            m['diffuse'] = val
        elif k == 'transparent':
            m['transparent'] = val.lower() == 'true'
        elif k == 'alphaToCoverage' and val.lower() == 'true':
            m['transparent'] = True
        elif k == 'diffuseColor':
            m['diffuseColor'] = tuple(float(x) for x in val.split()[:3])
    return m


def parse_mhclo(path):
    c = {'dir': os.path.dirname(path), 'refs': [], 'delete': [], 'scale': {}, 'name': os.path.basename(path)}
    in_verts = in_delete = False
    for raw in open(path, encoding='utf-8', errors='replace'):
        line = raw.strip()
        if not line or line.startswith('#'):
            continue
        p = line.split()
        key = p[0]
        if key == 'verts':
            in_verts, in_delete = True, False; continue
        if key == 'delete_verts':
            in_verts, in_delete = False, True; continue
        if in_delete:
            # "a b c - d" ranges
            toks = line.replace('-', ' - ').split(); i = 0
            while i < len(toks):
                if i + 2 < len(toks) and toks[i + 1] == '-':
                    c['delete'].extend(range(int(toks[i]), int(toks[i + 2]) + 1)); i += 3
                else:
                    try: c['delete'].append(int(toks[i]))
                    except ValueError: pass
                    i += 1
            continue
        if in_verts:
            try:
                nums = [float(x) for x in p]
            except ValueError:
                pass  # a key line inside the section (some files put 'material' there)
            else:
                if len(nums) == 1:
                    c['refs'].append((int(nums[0]), int(nums[0]), int(nums[0]), 1.0, 0.0, 0.0, 0.0, 0.0, 0.0))
                elif len(nums) >= 9:
                    c['refs'].append((int(nums[0]), int(nums[1]), int(nums[2]), *nums[3:9]))
                continue
        if key == 'obj_file':
            c['obj'] = os.path.join(c['dir'], p[1])
        elif key == 'material':
            c['material'] = os.path.join(c['dir'], p[1])
        elif key in ('x_scale', 'y_scale', 'z_scale'):
            c['scale'][key[0]] = (int(p[1]), int(p[2]), float(p[3]))
        elif key == 'z_depth':
            c['z_depth'] = int(p[1])
    return c


# ---------------------------------------------------------------- body shape
base_v, base_vt, base_faces, base_groups = load_obj(os.path.join(MPFB, '3dobjs', 'base.obj'))
B = base_v.copy()


def part_weights(value, parts):
    """MakeHuman macro: piecewise linear between named targets."""
    w = {}
    for lo, hi, low, high in parts:
        if lo <= value <= hi:
            t = (value - max(lo, 0.0)) / (min(hi, 1.0) - max(lo, 0.0))
            t = min(max(t, 0.0), 1.0)
            w[low] = w.get(low, 0.0) + 1.0 - t
            w[high] = w.get(high, 0.0) + t
            return w
    return w


macro = SPEC.get('macro', {})
g = macro.get('gender', 0.5); a = macro.get('age', 0.5); mu = macro.get('muscle', 0.5); we = macro.get('weight', 0.5)
h = macro.get('height', 0.5)
GW = {'female': 1.0 - g, 'male': g}
AW = part_weights(a, [(0.0, 0.1875, 'baby', 'child'), (0.1875, 0.5, 'child', 'young'), (0.5, 1.0, 'young', 'old')])
MW = part_weights(mu, [(0.0, 0.5, 'minmuscle', 'averagemuscle'), (0.5, 1.0, 'averagemuscle', 'maxmuscle')])
WW = part_weights(we, [(0.0, 0.5, 'minweight', 'averageweight'), (0.5, 1.0, 'averageweight', 'maxweight')])
HW = {'minheight': max(0.0, (0.5 - h) / 0.5), 'maxheight': max(0.0, (h - 0.5) / 0.5)}
MD = os.path.join(MPFB, 'targets', 'macrodetails')


def apply_target(path, weight):
    if weight < 1e-4 or not os.path.exists(path):
        return
    idx, d = load_target(path)
    if len(idx):
        B[idx] += weight * d


for gk, gw in GW.items():
    for ak, aw in AW.items():
        apply_target(os.path.join(MD, f'caucasian-{gk}-{ak}.target.gz'), gw * aw)
        for mk, mw in MW.items():
            for wk, ww in WW.items():
                base_w = gw * aw * mw * ww
                apply_target(os.path.join(MD, f'universal-{gk}-{ak}-{mk}-{wk}.target.gz'), base_w)
                for hk, hw in HW.items():
                    apply_target(os.path.join(MD, 'height', f'{gk}-{ak}-{mk}-{wk}-{hk}.target.gz'), base_w * hw)
for extra in SPEC.get('targets', []):  # [relative path under targets/, weight]
    apply_target(os.path.join(MPFB, 'targets', extra[0]), extra[1])

# ---------------------------------------------------------------- rig + weights
rig = json.load(open(os.path.join(MPFB, 'rigs', 'standard', 'rig.game_engine.json')))
wjs = json.load(open(os.path.join(MPFB, 'rigs', 'standard', 'weights.game_engine.json')))['weights']
bones = list(rig.keys())
bone_index = {b: i for i, b in enumerate(bones)}
group_verts = {}
for (vi, _), grp in zip(base_faces, base_groups):
    group_verts.setdefault(grp, set()).update(vi)


def joint_pos(spec):
    if spec['strategy'] == 'CUBE':
        vs = sorted(group_verts.get(spec['cube_name'], []))
        if vs:
            return B[vs].mean(axis=0)
    elif spec['strategy'] == 'MEAN' and spec.get('vertex_indices'):
        return B[spec['vertex_indices']].mean(axis=0)
    elif spec['strategy'] == 'VERTEX':
        return B[spec['vertex_index']].copy()
    dp = spec['default_position']  # Blender space, metres: back to OBJ space
    return np.array([dp[0], dp[2], -dp[1]]) * 10.0


heads = np.array([joint_pos(rig[b]['head']) for b in bones])
tails = np.array([joint_pos(rig[b]['tail']) for b in bones])
W = np.zeros((len(B), len(bones)))
for b, lst in wjs.items():
    if b in bone_index:
        for vi, w in lst:
            W[vi, bone_index[b]] += w
s = W.sum(axis=1, keepdims=True)
# Helper geometry (tights, skirt, hair helpers) has no weights in the rig file:
# it takes the weights of the nearest weighted vertex, or a garment fitted to
# it would collapse to the origin when posed.
weighted = np.where(s[:, 0] > 0)[0]; unweighted = np.where(s[:, 0] == 0)[0]
for chunk in np.array_split(unweighted, max(1, len(unweighted) // 48)):
    if len(chunk) == 0: continue
    d2 = ((B[chunk][:, None, :] - B[weighted][None, :, :]) ** 2).sum(axis=2)
    W[chunk] = W[weighted[d2.argmin(axis=1)]]
s = W.sum(axis=1, keepdims=True); s[s == 0] = 1.0; W /= s

# ---------------------------------------------------------------- pose (FK in rest world frame)
def rot(axis, deg):
    axis = np.asarray(axis, dtype=np.float64); axis = axis / np.linalg.norm(axis)
    t = math.radians(deg); c, s_ = math.cos(t), math.sin(t); x, y, z = axis
    return np.array([[c + x * x * (1 - c), x * y * (1 - c) - z * s_, x * z * (1 - c) + y * s_],
                     [y * x * (1 - c) + z * s_, c + y * y * (1 - c), y * z * (1 - c) - x * s_],
                     [z * x * (1 - c) - y * s_, z * y * (1 - c) + x * s_, c + z * z * (1 - c)]])


def resolve_axis(b, ax):
    d = tails[bone_index[b]] - heads[bone_index[b]]; d = d / (np.linalg.norm(d) + 1e-9)
    if ax == 'flex':      # bend forward (elbow, knee-like): perpendicular to the bone and to the side axis
        return np.cross(d, np.array([0.0, 0.0, 1.0]))
    if ax == 'curl':      # fingers towards the palm (the palm faces -Y in the rest pose)
        return np.cross(d, np.array([0.0, 1.0, 0.0]))
    if ax == 'twist':
        return d
    return np.asarray(ax, dtype=np.float64)


pose = SPEC.get('pose', [])  # [bone, axis ([x,y,z] | "flex" | "twist"), degrees]
local = {b: np.eye(3) for b in bones}
for b, ax, deg in pose:
    if b in local:
        local[b] = rot(resolve_axis(b, ax), deg) @ local[b]
M = {}   # bone -> (R, t): x' = R x + t
order = []
def visit(b):
    if b in M: return
    par = rig[b]['parent']
    if par: visit(par)
    Rl = local[b]; hd = heads[bone_index[b]]
    R0, t0 = (np.eye(3), np.zeros(3))
    if par: R0, t0 = M[par]
    # local: rotate about rest head; then parent
    Rb = R0 @ Rl
    tb = R0 @ (hd - Rl @ hd) + t0
    M[b] = (Rb, tb); order.append(b)
for b in bones: visit(b)
Rs = np.stack([M[b][0] for b in bones]); Ts = np.stack([M[b][1] for b in bones])


def skin(points, weights):
    out = np.zeros_like(points)
    for bi in range(len(bones)):
        w = weights[:, bi]
        nz = w > 1e-6
        if nz.any():
            out[nz] += w[nz, None] * (points[nz] @ Rs[bi].T + Ts[bi])
    return out


# ---------------------------------------------------------------- assets
meshes = []   # dicts: name, verts(OBJ space, posed), uvs per corner, faces, material
deleted = set()


def fit_asset(clo):
    v, vt, faces, _ = load_obj(clo['obj'])
    refs = np.array(clo['refs'], dtype=np.float64)
    n = min(len(refs), len(v))
    r = refs[:n, :3].astype(np.int64); wts = refs[:n, 3:6]; off = refs[:n, 6:9]
    scale = np.ones(3)
    for ax_i, ax in enumerate('xyz'):
        if ax in clo['scale']:
            i1, i2, den = clo['scale'][ax]
            scale[ax_i] = abs(B[i1, ax_i] - B[i2, ax_i]) / den
    pts = (wts[:, 0:1] * B[r[:, 0]] + wts[:, 1:2] * B[r[:, 1]] + wts[:, 2:3] * B[r[:, 2]]) + off * scale
    # Fitting weights may extrapolate (10.3, -3.7, -5.7): blend bone weights only
    # with the non-negative part, or a vertex gets a weight of 2 on one bone.
    cw = np.clip(wts, 0.0, None); cs = cw.sum(axis=1, keepdims=True)
    lone = (cs[:, 0] <= 1e-9); cw[lone, np.argmax(np.abs(wts[lone]), axis=1)] = 1.0; cw /= cw.sum(axis=1, keepdims=True)
    bw = cw[:, 0:1] * W[r[:, 0]] + cw[:, 1:2] * W[r[:, 1]] + cw[:, 2:3] * W[r[:, 2]]
    s = bw.sum(axis=1, keepdims=True); s[s == 0] = 1.0; bw /= s
    return pts, vt, [f for f in faces if max(f[0]) < n], bw


def add_asset(kind, rel, mat_override=None, tex_size=1024, color=None, texture=None, uv_scale=None, keep_alpha=False):
    path = os.path.join(DATA, rel)
    if os.path.isdir(path):
        path = os.path.join(path, [f for f in os.listdir(path) if f.endswith('.mhclo')][0])
    clo = parse_mhclo(path)
    pts, vt, faces, bw = fit_asset(clo)
    deleted.update(clo['delete'])
    matp = mat_override and os.path.join(DATA, mat_override) or clo.get('material')
    mat = parse_mhmat(matp) if matp and os.path.exists(matp) else {'dir': clo['dir']}
    if texture:  # a fabric of our choice instead of the garment's own print
        mat = dict(mat); mat['fabric'] = os.path.abspath(os.path.join(ROOT, texture)); mat['fabricScale'] = uv_scale or 1.0
        uv_scale = None
    meshes.append({'name': kind + '_' + os.path.splitext(clo['name'])[0], 'v': skin(pts, bw), 'vt': vt, 'faces': faces,
                   'mat': mat, 'tex': tex_size, 'cutout': kind != 'eyes',
                   'two_sided': kind != 'eyes', 'color': color, 'uvScale': uv_scale})


eyes = SPEC.get('eyes', 'brown')
add_asset('eyes', 'eyes/low-poly/low-poly.mhclo', f'eyes/materials/{eyes}.mhmat', 256)
add_asset('eyebrows', SPEC.get('eyebrows', 'eyebrows/eyebrow001/eyebrow001.mhclo'), None, 512, SPEC.get('browColor'))
add_asset('eyelashes', 'eyelashes/eyelashes01/eyelashes01.mhclo', None, 256)
if SPEC.get('hair'):
    add_asset('hair', SPEC['hair'], SPEC.get('hairMaterial'), 512, SPEC.get('hairColor'))
for c in SPEC.get('clothes', []):
    if isinstance(c, str):
        c = {'path': c}
    add_asset(c.get('kind', 'clothes'), c['path'], c.get('material'), c.get('tex', 512 if c.get('kind') == 'beard' else 1024), c.get('color'),
              c.get('texture'), c.get('uvScale'), c.get('cutout', False))

# Body: the 'body' group, minus what the clothes hide.
body_faces = [f for f, grp in zip(base_faces, base_groups) if grp == 'body' and not (deleted & set(f[0]))]
used = sorted({i for f in body_faces for i in f[0]})
remap = {o: n for n, o in enumerate(used)}
skin_mat = parse_mhmat(os.path.join(DATA, SPEC['skin']))
meshes.insert(0, {'name': 'body', 'v': skin(B[used], W[used]), 'vt': base_vt,
                  'faces': [([remap[i] for i in f[0]], f[1]) for f in body_faces],
                  'mat': skin_mat, 'tex': SPEC.get('skinTex', 1024), 'cutout': False, 'two_sided': False, 'color': SPEC.get('skinTint')})

# ---------------------------------------------------------------- Blender scene
bpy.ops.wm.read_factory_settings(use_empty=True)
ground = min(m['v'][:, 1].min() for m in meshes)
images = {}


def load_image(mat, size, tint):
    tex = mat.get('diffuse')
    if not tex:
        return None
    path = tex if os.path.isabs(tex) else os.path.join(mat['dir'], tex)
    if not os.path.exists(path):
        path = os.path.join(mat['dir'], os.path.basename(tex))
    if not os.path.exists(path):
        print('missing texture', path); return None
    key = (path, size, tuple(tint) if tint else None, mat.get('fabric'))
    if key in images:
        return images[key]
    img = bpy.data.images.load(path)
    w, hh = img.size
    if max(w, hh) > size:
        img.scale(size, max(1, int(hh * size / w)))
    if mat.get('fabric'):
        # Weave a fabric of our choice into the garment's own UV space: the
        # garment keeps its shape (alpha) and its seams and folds (luminance).
        fw = bpy.data.images.load(mat['fabric']); fw_w, fw_h = fw.size
        fab = np.array(fw.pixels[:]).reshape(fw_h, fw_w, 4)
        W_, H_ = img.size
        org = np.array(img.pixels[:]).reshape(H_, W_, 4)
        k = mat.get('fabricScale', 1.0)
        ys = (np.arange(H_) * k * fw_h / H_).astype(np.int64) % fw_h
        xs = (np.arange(W_) * k * fw_w / W_).astype(np.int64) % fw_w
        rgb = fab[ys][:, xs, :3]
        lum = org[:, :, 0] * 0.3 + org[:, :, 1] * 0.59 + org[:, :, 2] * 0.11
        op = org[:, :, 3] > 0.5
        mean = float(lum[op].mean()) if op.any() else 0.5
        shade = np.clip(lum / max(mean, 1e-3), 0.4, 1.6) ** 0.5
        org[:, :, :3] = rgb
        img.pixels[:] = np.clip(org, 0, 1).ravel()
        bpy.data.images.remove(fw)
    if tint:
        px = np.array(img.pixels[:]).reshape(-1, 4)
        if len(tint) == 4 and tint[3] > 0:  # "dye": keep the weave or the strands, give the colour
            lum = px[:, 0] * 0.3 + px[:, 1] * 0.59 + px[:, 2] * 0.11
            opaque = px[:, 3] > 0.5
            mean = float(lum[opaque].mean()) if opaque.any() else float(lum.mean())
            contrast = tint[3]
            px[:, :3] = (1.0 + (lum[:, None] / max(mean, 1e-3) - 1.0) * contrast)
        px[:, :3] *= np.array(tint[:3])[None, :]
        img.pixels[:] = np.clip(px, 0, 1).ravel()
    img.name = os.path.splitext(os.path.basename(path))[0] + ('_t' if tint else '')
    # Only what has holes keeps an alpha channel (PNG); the rest ships as JPEG.
    a = np.array(img.pixels[:])[3::4]
    img['agi_cutout'] = bool((a < 0.5).any())
    if not img['agi_cutout']:
        # The glTF exporter keeps a PNG source as PNG: write a JPEG and use that.
        tmp = os.path.join(ROOT, 'out', 'tmp_jpg'); os.makedirs(tmp, exist_ok=True)
        jp = os.path.join(tmp, SPEC['name'] + '_' + img.name + '.jpg')  # per person: builds run side by side
        img.filepath_raw = jp; img.file_format = 'JPEG'
        bpy.context.scene.render.image_settings.quality = 85
        img.save()
        name = img.name; bpy.data.images.remove(img)
        img = bpy.data.images.load(jp); img.name = name; img['agi_cutout'] = False
    images[key] = img
    return img


for m in meshes:
    v = m['v']
    bv = [(float(p[0]) * 0.1, float(-p[2]) * 0.1, float(p[1] - ground) * 0.1) for p in v]
    me = bpy.data.meshes.new(m['name'])
    me.from_pydata(bv, [], [f[0] for f in m['faces']])
    me.update()
    uv = me.uv_layers.new(name='UVMap')
    li = 0
    for poly, f in zip(me.polygons, m['faces']):
        for k, loop in enumerate(poly.loop_indices):
            ti = f[1][k] if k < len(f[1]) else -1
            uv.data[loop].uv = tuple(m['vt'][ti]) if 0 <= ti < len(m['vt']) else (0.0, 0.0)
    for p in me.polygons:
        p.use_smooth = True
    ob = bpy.data.objects.new(m['name'], me)
    bpy.context.scene.collection.objects.link(ob)
    mat = bpy.data.materials.new(m['name'] + '_mat')
    mat.use_nodes = True
    bsdf = mat.node_tree.nodes.get('Principled BSDF')
    bsdf.inputs['Roughness'].default_value = 0.85
    if 'Specular IOR Level' in bsdf.inputs:
        bsdf.inputs['Specular IOR Level'].default_value = 0.2
    img = load_image(m['mat'], m['tex'], m['color'])
    if img is not None:
        tn = mat.node_tree.nodes.new('ShaderNodeTexImage'); tn.image = img
        mat.node_tree.links.new(tn.outputs['Color'], bsdf.inputs['Base Color'])
        if m.get('uvScale'):
            uvn = mat.node_tree.nodes.new('ShaderNodeUVMap'); uvn.uv_map = 'UVMap'
            mp = mat.node_tree.nodes.new('ShaderNodeMapping'); mp.vector_type = 'POINT'
            mp.inputs['Scale'].default_value = (m['uvScale'], m['uvScale'], 1.0)
            mat.node_tree.links.new(uvn.outputs['UV'], mp.inputs['Vector'])
            mat.node_tree.links.new(mp.outputs['Vector'], tn.inputs['Vector'])
        if m['cutout'] and img.get('agi_cutout', False):
            mat.node_tree.links.new(tn.outputs['Alpha'], bsdf.inputs['Alpha'])
    else:
        dc = m['mat'].get('diffuseColor', (1, 1, 1))
        bsdf.inputs['Base Color'].default_value = (*dc, 1.0)
    mat.use_backface_culling = not m['two_sided']
    me.materials.append(mat)

def posed_head(bone):
    Rb, tb = M[bone]; hd = heads[bone_index[bone]]
    return Rb @ hd + tb


def to_blender(p):
    return (float(p[0]) * 0.1, float(-p[2]) * 0.1, float(p[1] - ground) * 0.1)


def textured_material(name, tex_path, tint=None, uv=None, rough=0.8):
    mat = bpy.data.materials.new(name); mat.use_nodes = True
    bsdf = mat.node_tree.nodes.get('Principled BSDF'); bsdf.inputs['Roughness'].default_value = rough
    if tex_path:
        img = load_image({'dir': ROOT, 'diffuse': os.path.abspath(os.path.join(ROOT, tex_path))}, 1024, tint)
        tn = mat.node_tree.nodes.new('ShaderNodeTexImage'); tn.image = img
        mat.node_tree.links.new(tn.outputs['Color'], bsdf.inputs['Base Color'])
        if uv:
            uvn = mat.node_tree.nodes.new('ShaderNodeUVMap')
            mp = mat.node_tree.nodes.new('ShaderNodeMapping'); mp.inputs['Scale'].default_value = (uv[0], uv[1], 1.0)
            mat.node_tree.links.new(uvn.outputs['UV'], mp.inputs['Vector']); mat.node_tree.links.new(mp.outputs['Vector'], tn.inputs['Vector'])
    elif tint:
        bsdf.inputs['Base Color'].default_value = (*tint, 1.0)
    return mat


def add_prop(p):
    hand = np.array(to_blender(posed_head(p.get('bone', 'hand_r'))))
    off = np.array(p.get('offset', [0, 0, 0])); at = hand + off
    if p['type'] == 'spear':
        length = p.get('length', 2.15)
        bpy.ops.mesh.primitive_cylinder_add(vertices=10, radius=0.017, depth=length, location=(at[0], at[1], length * 0.5))
        shaft = bpy.context.active_object; shaft.name = 'prop_spear_shaft'
        shaft.data.materials.append(textured_material('spear_wood', p.get('wood'), (0.75, 0.62, 0.48), (0.2, 3.0)))
        bpy.ops.mesh.primitive_cone_add(vertices=4, radius1=0.035, radius2=0.0, depth=0.30, location=(at[0], at[1], length + 0.15))
        head = bpy.context.active_object; head.name = 'prop_spear_head'; head.scale = (1.0, 0.35, 1.0)
        head.data.materials.append(textured_material('spear_iron', None, (0.30, 0.31, 0.33), None, 0.4))
        bpy.ops.mesh.primitive_cylinder_add(vertices=8, radius=0.022, depth=0.08, location=(at[0], at[1], length - 0.02))
        ferrule = bpy.context.active_object; ferrule.name = 'prop_spear_socket'
        ferrule.data.materials.append(textured_material('spear_socket', None, (0.22, 0.22, 0.24), None, 0.5))
    elif p['type'] == 'book':
        if p.get('palm'):  # lying open-handed on the palm, long side along the hand
            side = p.get('bone', 'hand_l')[-1]
            knuckle = np.array(to_blender(posed_head('middle_01_' + side)))
            at = 0.5 * (hand + knuckle) + np.array([0.0, 0.0, p.get('lift', 0.035)])
            d = knuckle - hand; yaw = math.degrees(math.atan2(d[1], d[0]))
            p['rot'] = [0, 0, yaw]
        bpy.ops.mesh.primitive_cube_add(size=1.0, location=tuple(at))
        book = bpy.context.active_object; book.name = 'prop_book'
        book.scale = tuple(p.get('size', [0.17, 0.05, 0.24])); book.rotation_euler = tuple(math.radians(a) for a in p.get('rot', [0, 0, 0]))
        book.data.materials.append(textured_material('book_leather', p.get('leather'), (0.55, 0.32, 0.20), (1.0, 1.0)))
    for o in bpy.context.selected_objects:
        for poly in o.data.polygons:
            poly.use_smooth = False


for p in SPEC.get('props', []):
    add_prop(p)

os.makedirs(os.path.dirname(os.path.abspath(OUT)), exist_ok=True)
bpy.ops.export_scene.gltf(filepath=OUT, export_format='GLB', export_yup=True, export_apply=True,
                          export_texcoords=True, export_normals=True, export_materials='EXPORT',
                          export_animations=False, export_skins=False, export_morph=False,
                          export_image_format='AUTO', export_jpeg_quality=85)
tri = sum(len(me.loop_triangles) if me.calc_loop_triangles() is None else 0 for me in bpy.data.meshes)
hmax = max(o.bound_box[i][2] for o in bpy.data.objects for i in range(8))
print('MHBUILD', SPEC.get('name'), 'meshes', len(meshes), 'height_m %.3f' % hmax, 'verts', sum(len(o.data.vertices) for o in bpy.data.objects), 'tris', tri)

if PREVIEW:
    sc = bpy.context.scene
    cam = bpy.data.objects.new('cam', bpy.data.cameras.new('cam'))
    sc.collection.objects.link(cam); sc.camera = cam
    tgt = bpy.data.objects.new('tgt', None); sc.collection.objects.link(tgt); tgt.location = tuple(SPEC.get('previewTarget', [0.0, 0.0, 0.95]))
    view = SPEC.get('previewView', [1.6, -3.2, 1.25])
    cam.location = tuple(view)
    tc = cam.constraints.new('TRACK_TO'); tc.target = tgt; tc.track_axis = 'TRACK_NEGATIVE_Z'; tc.up_axis = 'UP_Y'
    cam.data.lens = 50
    sun = bpy.data.objects.new('sun', bpy.data.lights.new('sun', 'SUN'))
    sun.data.energy = 3.5; sun.rotation_euler = (math.radians(50), 0, math.radians(30))
    sc.collection.objects.link(sun)
    world = bpy.data.worlds.new('w'); sc.world = world; world.use_nodes = True
    world.node_tree.nodes['Background'].inputs['Color'].default_value = (0.35, 0.38, 0.42, 1)
    sc.render.engine = 'BLENDER_EEVEE' if 'BLENDER_EEVEE' in [e.identifier for e in bpy.types.RenderSettings.bl_rna.properties['engine'].enum_items] else 'BLENDER_EEVEE_NEXT'
    sc.render.resolution_x, sc.render.resolution_y = 700, 1000
    sc.render.filepath = PREVIEW
    bpy.ops.render.render(write_still=True)
