# Builds one dressed, textured MakeHuman human WITH its game_engine skeleton and
# skin (not frozen) and real animation clips retargeted offline. AGI Motion's
# playable character.
#
#   blender -b --factory-startup --python mh_skinned.py -- spec.json clips.json out.glb [preview_dir]
#
# clips.json (tools/art/motion_clips.json) lists the sources (a glTF library or
# BVH motion capture, each with its SHA-256, checked before use) and the clips
# cut from them; paths are relative to $AGI_ART_SOURCES. M5's command line
# (`spec.json ual.glb out.glb`) still works: a .glb in place of clips.json is
# M5's seven UAL clips.
#
# Geometry comes from mh_build.py (same data, same fitting, same textures), run
# unchanged except for three in-memory patches (keep the per-mesh bone weights,
# write temporary JPEGs to our own folder, and an empty pose: the bind pose is
# the MakeHuman rest). Nothing of MakeHuman/MPFB is executed; files are data.
#
# Retarget (any source -> game_engine), world space, per mapped bone:
#   target_world(t) = C(t) * source_world(t) * inverse(source_ref) * target_ref
# source_ref = the source rest; target_ref = the MakeHuman rest with each limb
# bone turned by the shortest arc that points it where the matching source bone
# points (each map names the source joint pair of each direction), so both
# references are the same posture (A-pose against T-pose). Leaf bones take
# their parent's alignment. Trunk, neck, head and clavicles are not pointed
# (REST_MATCH, M6.1): each skeleton places those joints its own way; their
# reference is the same person's mean walking posture (a source's "neutral"),
# which shows the MakeHuman rest. Bones with no source (fingers; the hands of
# CMU) take a relaxed hand between UAL's open A_TPose and its idle fist (a
# clip's "hand"). Arms are kept out of the villager's dressed trunk
# (arm_clearance). C(t) turns the source about the
# vertical so its hips face the model's front, and (inPlace) removes the
# travel: loops lose their straight-line progression and are centred on the
# capsule, one-shots are anchored on one frame. Only the pelvis translates:
# the hips offset scaled by the ratio of leg lengths, plus one vertical
# constant per clip that puts the planted toe at its rest height. Loops are
# closed: the mismatch between their ends is spread over the cycle.
import bpy, hashlib, json, math, os, sys, tempfile
import numpy as np
from mathutils import Matrix, Quaternion, Vector

argv = sys.argv[sys.argv.index('--') + 1:]
SPEC_PATH, CLIPS_PATH, OUT = argv[0], argv[1], argv[2]
PREVIEW = argv[3] if len(argv) > 3 else None
HERE = os.path.dirname(os.path.abspath(__file__))

if CLIPS_PATH.lower().endswith('.glb'):  # M5: seven UAL clips at 30 fps
    manifest = {'fps': 30, 'sources': {'ual': {'file': os.path.abspath(CLIPS_PATH), 'kind': 'glb', 'map': 'rigify', 'fps': 30}},
                'clips': [{'name': n, 'source': 'ual', 'action': n, 'loop': n.endswith('_Loop'), 'inPlace': 'none',
                           'gait': n in ('Walk_Loop', 'Jog_Fwd_Loop', 'Sprint_Loop'), 'groundFix': n != 'Roll'}
                          for n in ['Idle_Loop', 'Walk_Loop', 'Jog_Fwd_Loop', 'Sprint_Loop', 'Roll', 'Sword_Attack', 'Spell_Simple_Shoot']],
                'relaxed': None}
    SRC_ROOT = ''
else:
    manifest = json.load(open(CLIPS_PATH, encoding='utf-8'))
    SRC_ROOT = os.environ.get('AGI_ART_SOURCES', '')
    if not SRC_ROOT:
        raise RuntimeError('set AGI_ART_SOURCES to the folder that holds the sources of ' + CLIPS_PATH)
FPS = int(manifest.get('fps', 60))

# ---------------------------------------------------------------- geometry (mh_build.py)
spec = json.load(open(SPEC_PATH, encoding='utf-8'))
spec['pose'] = []          # bind pose = MakeHuman rest
spec.pop('props', None)    # no prop: an attachment is a separate contract
work = tempfile.mkdtemp(prefix='agi_mh_skinned_')
spec_tmp = os.path.join(work, 'spec.json')
json.dump(spec, open(spec_tmp, 'w', encoding='utf-8'))

src = open(os.path.join(HERE, 'mh_build.py'), encoding='utf-8').read()
for old, new in [
    ("meshes.append({'name': kind + '_'", "meshes.append({'bw': bw, 'name': kind + '_'"),
    ("meshes.insert(0, {'name': 'body', 'v': skin(B[used], W[used]),", "meshes.insert(0, {'bw': W[used], 'name': 'body', 'v': skin(B[used], W[used]),"),
    ("tmp = os.path.join(ROOT, 'out', 'tmp_jpg')", "tmp = AGI_TMP_JPG"),
]:
    assert src.count(old) == 1, 'mh_build.py changed: ' + old
    src = src.replace(old, new)
ns = {'__name__': 'mh_build', '__file__': os.path.join(HERE, 'mh_build.py'), 'AGI_TMP_JPG': os.path.join(work, 'jpg')}
saved_argv = sys.argv
sys.argv = [saved_argv[0], '--', spec_tmp, os.path.join(work, 'static.glb')]
exec(compile(src, os.path.join(HERE, 'mh_build.py'), 'exec'), ns)
sys.argv = saved_argv
meshes, bones, heads, tails, rig, ground = ns['meshes'], ns['bones'], ns['heads'], ns['tails'], ns['rig'], ns['ground']


def to_blender(p):
    return Vector((float(p[0]) * 0.1, float(-p[2]) * 0.1, float(p[1] - ground) * 0.1))


# ---------------------------------------------------------------- armature + skin
scene = bpy.context.scene
scene.render.fps = FPS
arm_data = bpy.data.armatures.new('Villager')
arm = bpy.data.objects.new('Villager', arm_data)
scene.collection.objects.link(arm)
bpy.context.view_layer.objects.active = arm
bpy.ops.object.mode_set(mode='EDIT')
for i, b in enumerate(bones):
    eb = arm_data.edit_bones.new(b)
    eb.head = to_blender(heads[i]); eb.tail = to_blender(tails[i])
    if (eb.tail - eb.head).length < 1e-4:
        eb.tail = eb.head + Vector((0, 0, 0.05))
    eb.roll = float(rig[b].get('roll', 0.0))
for b in bones:
    par = rig[b]['parent']
    if par:
        arm_data.edit_bones[b].parent = arm_data.edit_bones[par]
        arm_data.edit_bones[b].use_connect = False
bpy.ops.object.mode_set(mode='OBJECT')

influences = 0
for m in meshes:
    ob = bpy.data.objects[m['name']]
    bw = np.asarray(m['bw'], dtype=np.float64)
    assert bw.shape == (len(ob.data.vertices), len(bones)), (m['name'], bw.shape, len(ob.data.vertices))
    groups = [ob.vertex_groups.new(name=b) for b in bones]
    top = np.argsort(-bw, axis=1)[:, :4]
    for v in range(bw.shape[0]):
        idx = top[v]; w = bw[v, idx]; w = np.where(w > 1e-4, w, 0.0)
        s = w.sum()
        if s <= 0: raise RuntimeError('vertex without weight in ' + m['name'])
        w = w / s
        for k in range(4):
            if w[k] > 0:
                groups[idx[k]].add([v], float(w[k]), 'REPLACE'); influences += 1
    ob.parent = arm
    mod = ob.modifiers.new('Armature', 'ARMATURE'); mod.object = arm
print('SKIN', len(meshes), 'meshes', influences, 'influences')

# ---------------------------------------------------------------- target rig facts
# Direction of a target bone: from its joint to a chosen child joint.
CHILD = {'pelvis': 'spine_01', 'spine_01': 'spine_02', 'spine_02': 'spine_03', 'spine_03': 'neck_01', 'neck_01': 'head'}
for t in 'lr':
    CHILD.update({f'clavicle_{t}': f'upperarm_{t}', f'upperarm_{t}': f'lowerarm_{t}', f'lowerarm_{t}': f'hand_{t}',
                  f'hand_{t}': f'middle_01_{t}', f'thigh_{t}': f'calf_{t}', f'calf_{t}': f'foot_{t}', f'foot_{t}': f'ball_{t}'})
    for f in ('index', 'middle', 'ring', 'pinky', 'thumb'):
        CHILD[f'{f}_01_{t}'] = f'{f}_02_{t}'; CHILD[f'{f}_02_{t}'] = f'{f}_03_{t}'

tgt_rest = {b: arm_data.bones[b].matrix_local.copy() for b in bones}  # armature at the origin
def tgt_head(b): return tgt_rest[b].translation
order = []
def visit(b):
    if b in order: return
    par = rig[b]['parent']
    if par: visit(par)
    order.append(b)
for b in bones: visit(b)
local_rest = {b: (tgt_rest[rig[b]['parent']].inverted() @ tgt_rest[b]) if rig[b]['parent'] else tgt_rest[b] for b in bones}
for pb in arm.pose.bones:
    pb.rotation_mode = 'QUATERNION'
arm.animation_data_create()
tgt_leg = (tgt_head('calf_l') - tgt_head('thigh_l')).length + (tgt_head('foot_l') - tgt_head('calf_l')).length
rest_toe = tgt_head('ball_l').z
SWAP = {}
for b in bones:
    if b.endswith('_l'): SWAP[b] = b[:-2] + '_r'
    elif b.endswith('_r'): SWAP[b] = b[:-2] + '_l'
    else: SWAP[b] = b
MIRROR = Matrix.Diagonal((-1.0, 1.0, 1.0, 1.0))

# ---------------------------------------------------------------- maps (target bone -> source bone, direction pair)
def rigify_map():
    m = {'pelvis': 'DEF-hips', 'spine_01': 'DEF-spine.001', 'spine_02': 'DEF-spine.002', 'spine_03': 'DEF-spine.003',
         'neck_01': 'DEF-neck', 'head': 'DEF-head'}
    for s, t in (('L', 'l'), ('R', 'r')):
        m.update({f'clavicle_{t}': f'DEF-shoulder.{s}', f'upperarm_{t}': f'DEF-upper_arm.{s}', f'lowerarm_{t}': f'DEF-forearm.{s}',
                  f'hand_{t}': f'DEF-hand.{s}', f'thigh_{t}': f'DEF-thigh.{s}', f'calf_{t}': f'DEF-shin.{s}',
                  f'foot_{t}': f'DEF-foot.{s}', f'ball_{t}': f'DEF-toe.{s}'})
        for f in ('index', 'middle', 'ring', 'pinky'):
            for n in (1, 2, 3): m[f'{f}_0{n}_{t}'] = f'DEF-f_{f}.0{n}.{s}'
        for n in (1, 2, 3): m[f'thumb_0{n}_{t}'] = f'DEF-thumb.0{n}.{s}'
    return {b: (s, (s, m[CHILD[b]]) if b in CHILD and CHILD[b] in m else None) for b, s in m.items()}


def cmu_map():  # cgspeed's BVH of the CMU database; hands carry no usable data
    m = {'pelvis': ('Hips', ('Hips', 'Spine')), 'spine_01': ('LowerBack', ('LowerBack', 'Spine')),
         'spine_02': ('Spine', ('Spine', 'Spine1')), 'spine_03': ('Spine1', ('Spine1', 'Neck1')),
         'neck_01': ('Neck1', ('Neck1', 'Head')), 'head': ('Head', None)}
    for s, t in (('Left', 'l'), ('Right', 'r')):
        m.update({f'clavicle_{t}': (f'{s}Shoulder', (f'{s}Shoulder', f'{s}Arm')), f'upperarm_{t}': (f'{s}Arm', (f'{s}Arm', f'{s}ForeArm')),
                  f'lowerarm_{t}': (f'{s}ForeArm', (f'{s}ForeArm', f'{s}Hand')), f'thigh_{t}': (f'{s}UpLeg', (f'{s}UpLeg', f'{s}Leg')),
                  f'calf_{t}': (f'{s}Leg', (f'{s}Leg', f'{s}Foot')), f'foot_{t}': (f'{s}Foot', (f'{s}Foot', f'{s}ToeBase')),
                  f'ball_{t}': (f'{s}ToeBase', None)})
    return m


def xsens_map():  # 100STYLE (Xsens BVH)
    m = {'pelvis': ('Hips', ('Hips', 'Chest')), 'spine_01': ('Chest', ('Chest', 'Chest2')),
         'spine_02': ('Chest2', ('Chest2', 'Chest3')), 'spine_03': ('Chest4', ('Chest4', 'Neck')),
         'neck_01': ('Neck', ('Neck', 'Head')), 'head': ('Head', None)}
    for s, t in (('Left', 'l'), ('Right', 'r')):
        m.update({f'clavicle_{t}': (f'{s}Collar', (f'{s}Collar', f'{s}Shoulder')), f'upperarm_{t}': (f'{s}Shoulder', (f'{s}Shoulder', f'{s}Elbow')),
                  f'lowerarm_{t}': (f'{s}Elbow', (f'{s}Elbow', f'{s}Wrist')), f'hand_{t}': (f'{s}Wrist', None),
                  f'thigh_{t}': (f'{s}Hip', (f'{s}Hip', f'{s}Knee')), f'calf_{t}': (f'{s}Knee', (f'{s}Knee', f'{s}Ankle')),
                  f'foot_{t}': (f'{s}Ankle', (f'{s}Ankle', f'{s}Toe')), f'ball_{t}': (f'{s}Toe', None)})
    return m


MAPS = {'rigify': rigify_map, 'cmu': cmu_map, 'xsens': xsens_map}

# Bones whose rest already is the source's rest posture (upright trunk, level
# shoulders, head looking ahead in both): their joints are placed differently
# by each skeleton (CMU's clavicle starts at the spine, MakeHuman's at the
# sternum; the necks curve differently), so pointing them where the source's
# point copies the source skeleton's conventions, not the person's posture.
# They take the source's rotation from its rest as it is (M6 aligned them too:
# head tilted back 16-25 deg, shoulders raised; manifest "alignTrunk": true).
REST_MATCH = set() if manifest.get('alignTrunk') else \
    {'pelvis', 'spine_01', 'spine_02', 'spine_03', 'neck_01', 'head', 'clavicle_l', 'clavicle_r'}


def sha256(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for chunk in iter(lambda: f.read(1 << 20), b''): h.update(chunk)
    return h.hexdigest()


class Source:
    def __init__(self, key, d):
        self.key = key
        path = d['file'] if os.path.isabs(d['file']) else os.path.join(SRC_ROOT, d['file'])
        if not os.path.isfile(path): raise RuntimeError(f'source {key}: missing {path}')
        digest = sha256(path)
        if d.get('sha256') and d['sha256'] != digest:
            raise RuntimeError(f'source {key}: {path} has SHA-256 {digest}, the manifest says {d["sha256"]}')
        self.sha = digest
        # A glTF's actions are keyed in the scene's frames at import time (FPS here).
        self.fps = float(FPS) if d['kind'] == 'glb' else float(d.get('fps', 30))
        before = set(bpy.data.objects)
        if d['kind'] == 'glb':
            bpy.ops.import_scene.gltf(filepath=path)
        else:
            bpy.ops.import_anim.bvh(filepath=path, global_scale=float(d['scale']), rotate_mode='NATIVE', axis_forward='-Z',
                                    axis_up='Y', update_scene_fps=False, update_scene_duration=False, use_fps_scale=False)
        imported = [o for o in bpy.data.objects if o not in before]
        self.arm = [o for o in imported if o.type == 'ARMATURE'][0]
        for o in imported:
            if o.type == 'MESH': bpy.data.objects.remove(o, do_unlink=True)
        ad = self.arm.animation_data
        for t in ad.nla_tracks: t.mute = True
        self.kind = d['kind']
        self.bvh_action = ad.action if d['kind'] == 'bvh' else None
        self.map = MAPS[d['map']]()
        self.map = {t: v for t, v in self.map.items() if t in bones}
        for t, (s, pair) in self.map.items():
            if s not in self.arm.data.bones: raise RuntimeError(f'source {key}: no bone {s} for {t}')
        self.rest = {b.name: (self.arm.matrix_world @ b.matrix_local) for b in self.arm.data.bones}
        self.rest_inv = {s: self.rest[s].to_3x3().normalized().inverted() for s, _ in self.map.values()}
        head = lambda s: self.rest[s].translation
        leg = (head(self.map['calf_l'][0]) - head(self.map['thigh_l'][0])).length + \
              (head(self.map['foot_l'][0]) - head(self.map['calf_l'][0])).length
        self.ratio = tgt_leg / leg
        self.rest_match = set() if (d.get('trunk') == 'align' or manifest.get('alignTrunk')) else REST_MATCH
        # Alignment of the target rest onto this source's rest, per target bone.
        align = {}
        def alignment(b):
            if b in align: return align[b]
            if b in self.rest_match:
                q = Quaternion()
            elif b in self.map and self.map[b][1] is not None and b in CHILD:
                a, c = self.map[b][1]
                d_t = (tgt_head(CHILD[b]) - tgt_head(b)).normalized()
                d_s = (head(c) - head(a)).normalized()
                q = d_t.rotation_difference(d_s)
            else:
                par = rig[b]['parent']
                q = alignment(par) if par and par in self.map else Quaternion()
            align[b] = q
            return q
        self.tgt_ref = {b: alignment(b).to_matrix() @ tgt_rest[b].to_3x3() for b in self.map}
        print(f'ALIGN {key} ' + ' '.join(f'{b}={math.degrees(alignment(b).angle):.1f}' for b in self.map))
        print(f'SOURCE {key} {d["kind"]} {os.path.basename(path)} sha256 {digest} leg ratio {self.ratio:.4f} '
              f'({len(self.map)} bones mapped)')

    def use(self, action_name=None):
        ad = self.arm.animation_data
        act = bpy.data.actions[action_name] if action_name else self.bvh_action
        ad.action = act
        if hasattr(ad, 'action_slot') and len(act.slots): ad.action_slot = act.slots[0]
        return act

    def set_time(self, t):
        """Source time t (s) -> scene frame of the source's action (BVH frame 0 is Blender frame 1)."""
        f = t * self.fps + (1.0 if self.kind == 'bvh' else 0.0)
        scene.frame_set(int(math.floor(f)), subframe=f - math.floor(f))

    def world(self, s):
        return self.arm.matrix_world @ self.arm.pose.bones[s].matrix


sources = {k: Source(k, d) for k, d in manifest['sources'].items()}


def hips_facing(src):
    """Horizontal forward of the source's hips now (Blender: Z up)."""
    l, r = src.map['thigh_l'][0], src.map['thigh_r'][0]
    right = src.world(r).translation - src.world(l).translation
    f = Vector((0, 0, 1)).cross(Vector((right.x, right.y, 0)))
    return f.normalized() if f.length > 1e-6 else Vector((0, -1, 0))


def mean_quat(qs):
    acc = Vector((0, 0, 0, 0)); ref = qs[0]
    for q in qs:
        q = q if q.dot(ref) >= 0 else -q
        acc += Vector((q.w, q.x, q.y, q.z))
    return Quaternion((acc[0], acc[1], acc[2], acc[3])).normalized()


# Neutral posture of a source: the mean, over a stretch of the same person
# walking ("neutral": {"source", "frames"}), of each rest-matched bone's
# turn from the skeleton's rest, facing the model's front. That walk then
# shows the target's rest (trunk upright, head level, shoulders down) and every
# clip of that person keeps only its departure from it: the convention of where
# a skeleton puts its joints cancels, the person's motion stays.
for key, d in manifest['sources'].items():
    nd = d.get('neutral')
    if not nd: continue
    src, ref = sources[key], sources[nd['source']]
    worst = max((src.rest[s].to_3x3().normalized().to_quaternion().rotation_difference(
        ref.rest[s].to_3x3().normalized().to_quaternion()).angle for s, _ in src.map.values() if s in ref.rest), default=0.0)
    if math.degrees(worst) > 1.0:
        raise RuntimeError(f'neutral of {key}: {nd["source"]} has another skeleton (rests differ by {math.degrees(worst):.1f} deg)')
    act = ref.use(nd.get('action'))
    a, b = nd['frames'] if 'frames' in nd else act.frame_range
    ts = [a / ref.fps + (b - a) / ref.fps * k / 60 for k in range(61)]
    fsum = Vector((0, 0, 0))
    for t in ts:
        ref.set_time(t); fsum += hips_facing(ref)
    Cn = Matrix.Rotation(-math.atan2(fsum.x, -fsum.y), 3, 'Z')
    turns = {}
    for tb in src.rest_match:
        if tb not in src.map or tb not in ref.map: continue
        s = ref.map[tb][0]
        qs = []
        for t in ts:
            ref.set_time(t); qs.append((Cn @ ref.world(s).to_3x3().normalized() @ ref.rest_inv[s]).to_quaternion())
        qn = mean_quat(qs)
        src.tgt_ref[tb] = qn.inverted().to_matrix() @ tgt_rest[tb].to_3x3()
        turns[tb] = math.degrees(qn.angle)
    print(f'NEUTRAL {key} from {nd["source"]} {a}-{b}: ' + ' '.join(f'{b2}={v:.1f}' for b2, v in sorted(turns.items())))


def solve(src, C, hips_offset, relaxed):
    """Target pose (armature space) for the source's current frame. C: 3x3 correction (yaw);
    hips_offset: the pelvis translation to use (already corrected, scaled)."""
    P = {}
    for b in order:
        par = rig[b]['parent']
        parentP = P[par] if par else Matrix.Identity(4)
        if b in src.map:
            s = src.map[b][0]
            rot = C @ src.world(s).to_3x3().normalized() @ src.rest_inv[s] @ src.tgt_ref[b]
            pos = hips_offset if b == 'pelvis' else (parentP @ local_rest[b]).translation
            P[b] = Matrix.Translation(pos) @ rot.to_4x4()
        elif relaxed and b in relaxed:
            P[b] = parentP @ relaxed[b]
        else:
            P[b] = parentP @ local_rest[b]
    return P


def to_basis(P):
    out = {}
    for b in order:
        par = rig[b]['parent']
        out[b] = local_rest[b].inverted() @ P[par].inverted() @ P[b] if par else tgt_rest[b].inverted() @ P[b]
    return out


def from_basis(B):
    P = {}
    for b in order:
        par = rig[b]['parent']
        P[b] = (P[par] @ local_rest[b] @ B[b]) if par else (tgt_rest[b] @ B[b])
    return P


# ---------------------------------------------------------------- relaxed hands (UAL)
# Bones with no data (fingers; CMU's hands) take a relaxed hand: their locals
# from the UAL, retargeted. M6 used UAL's Idle_Loop as it is, a closed fist on
# every clip. Since M6.1 a clip names how closed its hand is ("hand", 0 = the
# open hand of UAL's A_TPose, 1 = the idle's fist): a hand at rest is half
# closed, and each finger curls a little more than the one before it (index to
# little finger), the thumb less, as a relaxed hand does. The wrist keeps the
# idle's turn.
def hand_locals(r, action):
    rs = sources[r['source']]
    rs.use(action); rs.set_time(0.0)
    hz = rs.world(rs.map['pelvis'][0]).translation
    P0 = solve(rs, Matrix.Identity(3), Vector((hz.x, hz.y, hz.z)) * rs.ratio, None)
    out = {}
    for b in bones:
        par = rig[b]['parent']
        if par and (b.split('_0')[0] in ('index', 'middle', 'ring', 'pinky', 'thumb') or b.startswith('hand_')):
            out[b] = P0[par].inverted() @ P0[b]
    return out


FINGER_CURL = {'index': 0.85, 'middle': 0.95, 'ring': 1.05, 'pinky': 1.15, 'thumb': 0.6}
relaxed_closed = relaxed_open = None
if manifest.get('relaxed'):
    r = manifest['relaxed']
    relaxed_closed = hand_locals(r, r['action'])
    relaxed_open = hand_locals(r, r['open']) if r.get('open') else None
    print('RELAXED', len(relaxed_closed), 'bones from', r['source'], r['action'], 'open', r.get('open'))


def relaxed_hand(k):
    """Relaxed hand locals, k of the way from open to the fist (None: the fist)."""
    if relaxed_closed is None: return None
    if k is None or relaxed_open is None: return relaxed_closed
    out = {}
    for b, M in relaxed_closed.items():
        if b.startswith('hand_'):
            out[b] = M; continue
        w = min(1.0, k * FINGER_CURL[b.split('_0')[0]])
        q = relaxed_open[b].to_quaternion().slerp(M.to_quaternion(), w)
        out[b] = Matrix.Translation(M.translation) @ q.to_matrix().to_4x4()
    return out


# ---------------------------------------------------------------- arm clearance (the villager's own body)
# A capture keeps the angles of a person's arms, not the room between their
# arms and their body. The villager is broader than the people captured (hip
# joints 0.24 m apart against CMU's 0.17-0.19; a tunic over it), so the same
# angles put elbows and forearms 1-7 cm inside the dressed trunk (M6.1 report:
# idle 2.1, walk 2.4, jog 4.0, running jump 6.7) and the arms read as glued to
# it. Where (and only where) an arm would be inside, the whole arm turns out
# about the shoulder, about the chest's forward axis, by the least angle that
# leaves it the manifest's "armMargin" (m) clear of the surface; the angle is
# smoothed over time (loops wrap) so it never steps. Elbow angle, swing and
# timing stay the capture's. Measured on the skinned, dressed mesh, from the
# lower quarter of the upper arm down ("armFrom": above it shoulder and sleeve
# meet the trunk by design) and without the hands (the tunic gives way to
# them). BVH clips only; a clip's "clearance" overrides it.
ARM_MARGIN = float(manifest.get("armMargin", 0.0))
ARM_MAX = math.radians(30.0)
rest_inv_np = np.array([np.array(tgt_rest[b].inverted()) for b in bones])
_torso, _arm = {'p': [], 'n': [], 'w': [], 'd': []}, {s: {'p': [], 'w': []} for s in 'lr'}
for m in meshes:
    ob = bpy.data.objects[m['name']]
    Mw = np.array(ob.matrix_world)
    bw = np.asarray(m['bw'], dtype=np.float64)
    bw = bw / np.maximum(bw.sum(1, keepdims=True), 1e-9)
    co = np.array([tuple(v.co) for v in ob.data.vertices]) @ Mw[:3, :3].T + Mw[:3, 3]
    no = np.array([tuple(v.normal) for v in ob.data.vertices]) @ Mw[:3, :3].T
    dom = bw.argmax(1)
    for i in range(0, len(co), 3):
        b = bones[dom[i]]
        if b in ('pelvis', 'spine_01', 'spine_02', 'spine_03'):
            # Cloth is single-sided and some of its normals face in: point them away from the spine.
            radial = co[i] - np.array(tgt_rest[b].translation); radial[2] = 0.0
            nn = no[i] if np.dot(no[i][:2], radial[:2]) >= 0 else -no[i]
            _torso['p'].append(co[i]); _torso['n'].append(nn); _torso['w'].append(bw[i]); _torso['d'].append(dom[i])
        else:
            for s in 'lr':
                # Hands are left out: where they meet the tunic's skirt the cloth gives way.
                if b in (f'upperarm_{s}', f'lowerarm_{s}'):
                    if b == f'upperarm_{s}':  # the shoulder's own surface meets the trunk by design
                        h, t = tgt_rest[b].translation, tgt_rest[f'lowerarm_{s}'].translation
                        u = np.array(t - h); along = np.dot(co[i] - np.array(h), u) / np.dot(u, u)
                        if along < float(manifest.get("armFrom", 0.75)): continue
                    _arm[s]['p'].append(co[i]); _arm[s]['w'].append(bw[i])
for k in _torso: _torso[k] = np.array(_torso[k])
for s in 'lr':
    for k in _arm[s]: _arm[s][k] = np.array(_arm[s][k])
print('CLEARANCE model', len(_torso['p']), 'trunk points', {s: len(_arm[s]['p']) for s in 'lr'}, 'arm points')


def _skin(P, pts, w):
    S = np.array([np.array(P[b]) for b in bones]) @ rest_inv_np          # (B,4,4)
    h = np.concatenate([pts, np.ones((len(pts), 1))], 1)                  # (N,4)
    return np.einsum('nb,bij,nj->ni', w, S[:, :3, :], h)


def _clearance(kd, tp, tn, pts):
    """Least signed distance of the arm's points from the trunk's surface (negative: inside)."""
    worst = 1e9
    for p in pts:
        near = kd.find_n(Vector(p), 3)
        co, i, d = near[0]
        n = sum((Vector(tn[j]) for _, j, _ in near), Vector()).normalized()
        sd = (Vector(p) - co).dot(n)
        worst = min(worst, sd)
    return worst


def arm_clearance(frames, loop):
    """Turn each arm out where the dressed trunk needs it; returns (deg before smoothing max, applied mean, depth before)."""
    from mathutils.kdtree import KDTree
    n = len(frames)
    need = {s: np.zeros(n) for s in 'lr'}
    sign = {}
    depth0 = {s: 1e9 for s in 'lr'}
    Ps = []
    for k, fr in enumerate(frames):
        P = from_basis({bn: Matrix.Translation(fr[bn][1]) @ fr[bn][0].to_matrix().to_4x4() for bn in bones})
        Ps.append(P)
        tp = _skin(P, _torso['p'], _torso['w'])
        R = np.array([np.array(P[b].to_3x3() @ tgt_rest[b].to_3x3().inverted()) for b in bones])
        tn = np.einsum('nij,nj->ni', R[_torso['d']], _torso['n'])
        kd = KDTree(len(tp))
        for i, p in enumerate(tp): kd.insert(Vector(p), i)
        kd.balance()
        fwd = (P['spine_03'].to_3x3() @ tgt_rest['spine_03'].to_3x3().inverted() @ Vector((0, -1, 0))).normalized()
        for s in 'lr':
            ap = _skin(P, _arm[s]['p'], _arm[s]['w'])
            pivot = np.array(P[f'upperarm_{s}'].translation)
            if s not in sign:  # outward: the elbow moves away from the chest
                el = Vector(P[f'lowerarm_{s}'].translation); c = P['spine_03'].translation
                sg = 1.0 if (Matrix.Rotation(0.1, 3, fwd) @ (el - Vector(pivot)) + Vector(pivot) - c).length > (el - c).length else -1.0
                sign[s] = sg
            def clear_at(th):
                Rm = np.array(Matrix.Rotation(sign[s] * th, 3, fwd))
                return _clearance(kd, tp, tn, (ap - pivot) @ Rm.T + pivot)
            c0 = clear_at(0.0)
            depth0[s] = min(depth0[s], c0)
            if c0 >= ARM_MARGIN: continue
            lo, hi = 0.0, ARM_MAX
            if clear_at(hi) < ARM_MARGIN: need[s][k] = hi; continue
            for _ in range(7):
                mid = 0.5 * (lo + hi)
                if clear_at(mid) >= ARM_MARGIN: hi = mid
                else: lo = mid
            need[s][k] = hi
    out = {}
    for s in 'lr':
        a = need[s]
        if a.max() <= 0: out[s] = (0.0, 0.0, depth0[s]); continue
        # Hold each need a little (max over +-3 samples), then smooth (gaussian, 4 samples).
        idx = np.arange(n)
        def at(j): return a[j % n] if loop else a[min(max(j, 0), n - 1)]
        held = np.array([max(at(k + d) for d in range(-3, 4)) for k in idx])
        g = np.exp(-0.5 * (np.arange(-10, 11) / 4.0) ** 2); g /= g.sum()
        def hat(j): return held[j % n] if loop else held[min(max(j, 0), n - 1)]
        sm = np.array([sum(g[d + 10] * hat(k + d) for d in range(-10, 11)) for k in idx])
        for k, fr in enumerate(frames):
            if sm[k] <= 1e-5: continue
            P = Ps[k]
            pivot = P[f'upperarm_{s}'].translation
            fwd = (P['spine_03'].to_3x3() @ tgt_rest['spine_03'].to_3x3().inverted() @ Vector((0, -1, 0))).normalized()
            R = Matrix.Rotation(sign[s] * float(sm[k]), 4, fwd)
            Pua = Matrix.Translation(pivot) @ R @ Matrix.Translation(-pivot) @ P[f'upperarm_{s}']
            par = rig[f'upperarm_{s}']['parent']
            B = local_rest[f'upperarm_{s}'].inverted() @ P[par].inverted() @ Pua
            fr[f'upperarm_{s}'] = (B.to_quaternion().normalized(), fr[f'upperarm_{s}'][1])
        out[s] = (math.degrees(a.max()), math.degrees(sm.mean()), depth0[s])
    return out


# ---------------------------------------------------------------- clips
report = {}
made = []
target_actions = {}
gaits = []


def qpow(q, k):
    """q^k for a unit quaternion (scales its angle)."""
    axis, angle = q.to_axis_angle()
    if angle > math.pi: angle -= 2 * math.pi
    return Quaternion(axis, angle * k)


for clip in manifest['clips']:
    name = clip['name']
    src = sources[clip['source']]
    act = src.use(clip.get('action'))
    if 'frames' in clip:
        a, b = clip['frames']
        t0, t1 = a / src.fps, b / src.fps
    else:
        a, b = act.frame_range
        t0, t1 = a / src.fps, b / src.fps
    n = max(1, int(round((t1 - t0) * FPS)))
    times = [t0 + (t1 - t0) * k / n for k in range(n + 1)]
    mirror = bool(clip.get('mirror', False))
    in_place = clip.get('inPlace', 'trend' if src.kind == 'bvh' else 'none')
    # Facing: the mean forward of the hips over the clip turned onto the model front (-Y).
    if src.kind == 'bvh':
        fsum = Vector((0, 0, 0)); hips = []
        for t in times:
            src.set_time(t); fsum += hips_facing(src); hips.append(src.world(src.map['pelvis'][0]).translation.copy())
        yaw = math.atan2(fsum.x, -fsum.y)  # angle of fsum from -Y (counter-clockwise positive)
        yaw += math.radians(clip.get('extraYaw', 0.0))
        C = Matrix.Rotation(-yaw, 3, 'Z')
        # Hips path in the corrected frame.
        hp = [C @ h for h in hips]
        if in_place == 'trend':
            trend = [hp[0] + (hp[-1] - hp[0]) * (k / n) for k in range(n + 1)]
            off = [Vector((h.x - tr.x, h.y - tr.y, h.z)) for h, tr in zip(hp, trend)]
            mx = sum(o.x for o in off) / len(off); my = sum(o.y for o in off) / len(off)
            off = [Vector((o.x - mx, o.y - my, o.z)) for o in off]
        elif in_place == 'anchor':
            k0 = {'first': 0, 'last': n}.get(clip.get('anchor', 'last'), 0)
            off = [Vector((h.x - hp[k0].x, h.y - hp[k0].y, h.z)) for h in hp]
        else:
            off = [Vector((h.x, h.y, h.z)) for h in hp]
        # Vertical: hips height above the source floor (lowest toe over the clip).
        lows = []
        for t in times:
            src.set_time(t); lows.append(min(src.world(src.map[f'ball_{s}'][0]).translation.z for s in 'lr'))
        floor_z = min(lows)
        off = [Vector((o.x, o.y, o.z - floor_z)) * src.ratio for o in off]
    else:
        C = Matrix.Identity(3)
        off = []
        for t in times:
            src.set_time(t); h = src.world(src.map['pelvis'][0]).translation
            off.append(Vector((h.x, h.y, h.z)) * src.ratio)  # UAL: feet at 0, in place
    hand = relaxed_hand(clip.get('hand'))
    # Pass 1: target basis per sample.
    frames = []
    for k, t in enumerate(times):
        src.set_time(t)
        P = solve(src, C, off[k], hand)
        if mirror:
            P = {bn: MIRROR @ P[SWAP[bn]] @ MIRROR for bn in bones}
        Bk = to_basis(P)
        frames.append({bn: (Bk[bn].to_quaternion().normalized(), Bk[bn].translation.copy()) for bn in bones})
    # Sign continuity.
    for bn in bones:
        for k in range(1, len(frames)):
            q, tr = frames[k][bn]
            if frames[k - 1][bn][0].dot(q) < 0: frames[k][bn] = (-q, tr)
    # Amplitude (an authored adaptation, reported): q' = mean * (mean^-1 q)^gain.
    amp = clip.get('amplify')
    if amp:
        for bn in amp['bones']:
            acc = Vector((0, 0, 0, 0)); ref = frames[0][bn][0]
            for fr in frames:
                q = fr[bn][0]; q = q if q.dot(ref) >= 0 else -q
                acc += Vector((q.w, q.x, q.y, q.z))
            mean = Quaternion((acc[0], acc[1], acc[2], acc[3])).normalized()
            for fr in frames:
                q, tr = fr[bn]
                fr[bn] = ((mean @ qpow(mean.inverted() @ q, amp['gain'])).normalized(), tr)
    # Bend (authored, reported): forward pitch of whole bones about the character's
    # right axis, in degrees; children follow. A sprint leans its trunk.
    bend = clip.get('bend')
    if bend:
        for fr in frames:
            B = {bn: Matrix.Translation(fr[bn][1]) @ fr[bn][0].to_matrix().to_4x4() for bn in bones}
            for bn, deg in bend.items():
                P = from_basis(B)
                par = rig[bn]['parent']
                base = (P[par] @ local_rest[bn]) if par else tgt_rest[bn]
                rot = base.to_3x3().inverted() @ Matrix.Rotation(math.radians(deg), 3, 'X') @ P[bn].to_3x3()
                B[bn] = Matrix.Translation(B[bn].translation) @ rot.to_4x4()
            for bn in bend:
                fr[bn] = (B[bn].to_quaternion().normalized(), fr[bn][1])
    # Loop closure.
    seam_before = 0.0
    seam_bones = []
    if clip.get('loop'):
        first, last = frames[0], frames[-1]
        for bn in bones:
            qe = last[bn][0].inverted() @ first[bn][0]
            deg = math.degrees(2 * math.acos(min(1.0, abs(qe.w))))
            seam_bones.append((round(deg, 2), bn))
            seam_before = max(seam_before, deg)
            te = first[bn][1] - last[bn][1]
            for k, fr in enumerate(frames):
                w = k / n
                q, tr = fr[bn]
                fr[bn] = ((q @ Quaternion().slerp(qe, w)).normalized(), tr + te * w)
    # Arms clear of the villager's trunk (see arm_clearance).
    clear = arm_clearance(frames, bool(clip.get('loop'))) if clip.get('clearance', src.kind == 'bvh') else None
    # Ground: the lowest toe of the clip at its rest height.
    lowest = 1e9
    for fr in frames:
        P = from_basis({bn: Matrix.Translation(fr[bn][1]) @ fr[bn][0].to_matrix().to_4x4() for bn in bones})
        lowest = min(lowest, P['ball_l'].translation.z, P['ball_r'].translation.z)
    lift = (rest_toe - lowest) if clip.get('groundFix', True) else 0.0
    lift_local = tgt_rest['pelvis'].to_3x3().inverted() @ Vector((0, 0, lift))
    # Keys.
    tgt_act = bpy.data.actions.new('AGI_' + name)
    target_actions[name] = tgt_act
    arm.animation_data.action = tgt_act
    for k, fr in enumerate(frames):
        for bn in bones:
            pb = arm.pose.bones[bn]
            q, tr = fr[bn]
            pb.rotation_quaternion = q
            pb.keyframe_insert('rotation_quaternion', frame=k)
            if bn == 'pelvis':
                pb.location = tr + lift_local
                pb.keyframe_insert('location', frame=k)
    arm.animation_data.action = None
    report[name] = {'source': clip['source'], 'sha256': src.sha, 'frames': n, 'duration_s': n / FPS,
                    'source_range_s': [t0, t1], 'pelvis_lift_m': lift, 'mirror': mirror, 'inPlace': in_place,
                    'loop_seam_before_deg': seam_before, 'seam_worst': sorted(seam_bones, reverse=True)[:4], 'amplify': amp, 'bend': bend, 'leg_ratio': src.ratio,
                    'arm_clearance': {s: {'need_max_deg': v[0], 'mean_deg': v[1], 'depth_before_m': v[2]} for s, v in clear.items()} if clear else None,
                    'hand': clip.get('hand')}
    if clip.get('gait'): gaits.append(name)
    made.append(name)
    print('CLIP', name, n, 'frames', 'lift %.4f m' % lift, 'seam %.2f deg' % seam_before,
          'arms ' + ' '.join(f'{s}: depth {v[2] * 100:.1f} cm, out max {v[0]:.1f} mean {v[1]:.1f} deg' for s, v in clear.items()) if clear else '')

# ---------------------------------------------------------------- measurements on the target
def play(clip):
    ad = arm.animation_data
    act = target_actions[clip]
    ad.action = act
    if hasattr(ad, 'action_slot') and len(act.slots): ad.action_slot = act.slots[0]
    return int(round(act.frame_range[0])), int(round(act.frame_range[1]))


def bone_world(b):
    return (arm.matrix_world @ arm.pose.bones[b].matrix).translation.copy()


for clip in made:
    f0, f1 = play(clip)
    scene.frame_set(f0); first = {b: arm.pose.bones[b].matrix.copy() for b in bones}
    scene.frame_set(f1); seam = max(max(abs(x) for row in (arm.pose.bones[b].matrix - first[b]) for x in row) for b in bones)
    report[clip]['loop_seam'] = seam
    if clip in gaits:
        track = {}
        for side in 'lr':
            pts = []
            for f in range(f0, f1 + 1):
                scene.frame_set(f); pts.append(bone_world('ball_' + side))
            track[side] = pts
        lowest = min(p.z for pts in track.values() for p in pts)
        speeds = []
        for side, pts in track.items():
            run = []
            for k, p in enumerate(pts + [Vector((0, 0, 1e9))]):
                if p.z < lowest + 0.015:
                    run.append(k); continue
                if len(run) >= 3:
                    a, b2 = pts[run[0]], pts[run[-1]]
                    speeds.append((b2.y - a.y) * FPS / (run[-1] - run[0]))
                run = []
        speeds.sort()
        g = speeds[len(speeds) // 2] if speeds else float('nan')
        report[clip]['ground_speed_mps'] = g
        report[clip]['cycle_distance_m'] = g * report[clip]['duration_s']
        report[clip]['stances'] = len(speeds)
    arm.animation_data.action = None
report['_rest'] = {'toe_joint_z_m': rest_toe, 'leg_m': tgt_leg, 'fps': FPS}
print('REPORT', json.dumps(report))

# ---------------------------------------------------------------- previews (Workbench, textured)
if PREVIEW:
    os.makedirs(PREVIEW, exist_ok=True)
    scene.render.engine = 'BLENDER_WORKBENCH'
    scene.display.shading.light = 'STUDIO'
    scene.display.shading.color_type = 'TEXTURE'
    scene.render.resolution_x, scene.render.resolution_y = 240, 360
    scene.render.film_transparent = False
    cam = bpy.data.objects.new('cam', bpy.data.cameras.new('cam')); scene.collection.objects.link(cam); scene.camera = cam
    cam.data.type = 'ORTHO'; cam.data.ortho_scale = 2.9
    views = {'front': (Vector((0, -6, 0.95)), (math.radians(90), 0, 0)),
             'side': (Vector((6, 0, 0.95)), (math.radians(90), 0, math.radians(90)))}
    for clip in made:
        f0, f1 = play(clip)
        frames = [f0 + round(i * (f1 - f0) / 6) for i in range(7)]
        tiles = []
        for vname, (loc, rot) in views.items():
            cam.location = loc; cam.rotation_euler = rot
            row = []
            for f in frames:
                scene.frame_set(f)
                path = os.path.join(work, f'{clip}_{vname}_{f}.png'); scene.render.filepath = path
                bpy.ops.render.render(write_still=True)
                img = bpy.data.images.load(path); px = np.array(img.pixels[:]).reshape(360, 240, 4); bpy.data.images.remove(img)
                row.append(px)
            tiles.append(np.concatenate(row, axis=1))
        sheet = np.concatenate(tiles[::-1], axis=0)  # Blender pixels are bottom-up
        out = bpy.data.images.new(clip, sheet.shape[1], sheet.shape[0])
        out.pixels[:] = sheet.ravel(); out.filepath_raw = os.path.join(PREVIEW, clip + '.png'); out.file_format = 'PNG'; out.save()
        bpy.data.images.remove(out)
        arm.animation_data.action = None

# ---------------------------------------------------------------- export
for s in sources.values():
    bpy.data.objects.remove(s.arm, do_unlink=True)
for a in list(bpy.data.actions):
    if a not in target_actions.values(): bpy.data.actions.remove(a)
# One NLA track per clip, named as the clip: the exporter writes one glTF animation per track.
for clip in made:
    act = target_actions[clip]; act.name = clip
    track = arm.animation_data.nla_tracks.new(); track.name = clip
    strip = track.strips.new(clip, int(round(act.frame_range[0])), act)
    if getattr(strip, 'action', None) is None: raise RuntimeError('NLA strip without action: ' + clip)
    if hasattr(strip, 'action_slot') and strip.action_slot is None and len(act.slots): strip.action_slot = act.slots[0]
arm.animation_data.action = None
for o in list(bpy.data.objects):
    if o.type not in ('ARMATURE', 'MESH'): bpy.data.objects.remove(o, do_unlink=True)
bpy.ops.object.select_all(action='DESELECT')
for o in bpy.data.objects: o.select_set(True)
scene.frame_set(0)
os.makedirs(os.path.dirname(os.path.abspath(OUT)), exist_ok=True)
bpy.ops.export_scene.gltf(filepath=OUT, export_format='GLB', export_yup=True, export_apply=False,
                          export_texcoords=True, export_normals=True, export_materials='EXPORT',
                          export_skins=True, export_all_influences=False, export_morph=False,
                          export_animations=True, export_animation_mode='NLA_TRACKS', export_force_sampling=True,
                          export_frame_step=1, export_optimize_animation_size=False,
                          export_image_format='AUTO', export_jpeg_quality=85)
print('MHSKINNED', OUT, os.path.getsize(OUT), 'bytes', 'clips', made)
