# Builds one dressed, textured MakeHuman human WITH its game_engine skeleton and
# skin (not frozen) and real animation clips retargeted offline from Quaternius'
# Universal Animation Library (CC0). AGI Motion's first playable character.
#
#   blender -b --factory-startup --python mh_skinned.py -- spec.json ual.glb out.glb [preview_dir]
#
# Geometry comes from mh_build.py (same data, same fitting, same textures), run
# unchanged except for three in-memory patches (keep the per-mesh bone weights,
# write temporary JPEGs to our own folder, and an empty pose: the bind pose is
# the MakeHuman rest). Nothing of MakeHuman/MPFB is executed; files are data.
#
# Retarget (Rigify DEF-* -> game_engine), world space, per bone:
#   target_world(t) = source_world(t) * inverse(source_ref) * target_ref
# source_ref = the UAL rest (a T-pose, equal to its A_TPose clip); target_ref =
# the MakeHuman rest with each bone turned by the shortest arc that points it
# where the matching UAL bone points (directions taken joint to child joint),
# so both references are the same posture. Leaf bones take their parent's
# alignment. Only the pelvis translates: the UAL hips offset from rest, scaled
# by the ratio of hip heights. The UAL loops are in place and closed (first
# frame == last frame); both are verified and reported.
import bpy, json, math, os, runpy, sys, tempfile
import numpy as np
from mathutils import Matrix, Quaternion, Vector

argv = sys.argv[sys.argv.index('--') + 1:]
SPEC_PATH, UAL, OUT = argv[0], argv[1], argv[2]
PREVIEW = argv[3] if len(argv) > 3 else None
HERE = os.path.dirname(os.path.abspath(__file__))
CLIPS = ['Idle_Loop', 'Walk_Loop', 'Jog_Fwd_Loop', 'Sprint_Loop', 'Roll', 'Sword_Attack', 'Spell_Simple_Shoot']
LOCOMOTION = ['Walk_Loop', 'Jog_Fwd_Loop', 'Sprint_Loop']
FPS = 30  # UAL was authored at 30 fps: its keys land on whole frames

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

# ---------------------------------------------------------------- source (UAL)
before = set(bpy.data.objects)
bpy.ops.import_scene.gltf(filepath=UAL)
imported = [o for o in bpy.data.objects if o not in before]
src_arm = [o for o in imported if o.type == 'ARMATURE'][0]
for o in imported:
    if o.type == 'MESH': bpy.data.objects.remove(o, do_unlink=True)
src_ad = src_arm.animation_data
for t in src_ad.nla_tracks:
    t.mute = True

MAP = {'DEF-hips': 'pelvis', 'DEF-spine.001': 'spine_01', 'DEF-spine.002': 'spine_02', 'DEF-spine.003': 'spine_03',
       'DEF-neck': 'neck_01', 'DEF-head': 'head'}
for s, t in (('L', 'l'), ('R', 'r')):
    MAP.update({f'DEF-shoulder.{s}': f'clavicle_{t}', f'DEF-upper_arm.{s}': f'upperarm_{t}',
                f'DEF-forearm.{s}': f'lowerarm_{t}', f'DEF-hand.{s}': f'hand_{t}', f'DEF-thigh.{s}': f'thigh_{t}',
                f'DEF-shin.{s}': f'calf_{t}', f'DEF-foot.{s}': f'foot_{t}', f'DEF-toe.{s}': f'ball_{t}'})
    for f in ('index', 'middle', 'ring', 'pinky'):
        for n in (1, 2, 3): MAP[f'DEF-f_{f}.0{n}.{s}'] = f'{f}_0{n}_{t}'
    for n in (1, 2, 3): MAP[f'DEF-thumb.0{n}.{s}'] = f'thumb_0{n}_{t}'
TGT2SRC = {t: s for s, t in MAP.items()}
assert all(t in bones for t in TGT2SRC), [t for t in TGT2SRC if t not in bones]
assert all(s in src_arm.data.bones for s in MAP)

# Direction of a bone: from its joint to a chosen child joint (same child on both rigs).
CHILD = {'pelvis': 'spine_01', 'spine_01': 'spine_02', 'spine_02': 'spine_03', 'spine_03': 'neck_01', 'neck_01': 'head'}
for t in 'lr':
    CHILD.update({f'clavicle_{t}': f'upperarm_{t}', f'upperarm_{t}': f'lowerarm_{t}', f'lowerarm_{t}': f'hand_{t}',
                  f'hand_{t}': f'middle_01_{t}', f'thigh_{t}': f'calf_{t}', f'calf_{t}': f'foot_{t}', f'foot_{t}': f'ball_{t}'})
    for f in ('index', 'middle', 'ring', 'pinky', 'thumb'):
        CHILD[f'{f}_01_{t}'] = f'{f}_02_{t}'; CHILD[f'{f}_02_{t}'] = f'{f}_03_{t}'

src_rest = {s: (src_arm.matrix_world @ src_arm.data.bones[s].matrix_local) for s in MAP}
tgt_rest = {b: arm_data.bones[b].matrix_local.copy() for b in bones}  # armature at the origin


def tgt_head(b): return tgt_rest[b].translation
def src_head(s): return src_rest[s].translation


align = {}


def alignment(b):
    if b in align: return align[b]
    if b in CHILD:
        d_t = (tgt_head(CHILD[b]) - tgt_head(b)).normalized()
        d_s = (src_head(TGT2SRC[CHILD[b]]) - src_head(TGT2SRC[b])).normalized()
        q = d_t.rotation_difference(d_s)
    else:
        par = rig[b]['parent']
        q = alignment(par) if par and par in TGT2SRC else Quaternion()
    align[b] = q
    return q


tgt_ref_rot = {b: alignment(b).to_matrix() @ tgt_rest[b].to_3x3() for b in TGT2SRC}
src_ref_rot_inv = {s: src_rest[s].to_3x3().normalized().inverted() for s in MAP}
ratio = tgt_head('pelvis').z / src_head('DEF-hips').z
print('RETARGET hip height ratio %.4f (target %.3f m, source %.3f m)' % (ratio, tgt_head('pelvis').z, src_head('DEF-hips').z))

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


def set_source(name):
    act = bpy.data.actions[name]
    src_ad.action = act
    if hasattr(src_ad, 'action_slot') and len(act.slots):
        src_ad.action_slot = act.slots[0]
    return act


report = {}
made = []
target_actions = {}  # clip -> action (the UAL actions own the clip names until export)
GROUND_FIX_EXEMPT = {'Roll'}  # the body, not the toes, is the lowest point of a roll


def solve(lift):
    """Target pose (armature space) for the source's current frame."""
    P = {}
    for b in order:
        par = rig[b]['parent']
        parentP = P[par] if par else Matrix.Identity(4)
        if b in TGT2SRC:
            s = TGT2SRC[b]
            sw = src_arm.matrix_world @ src_arm.pose.bones[s].matrix
            rot = sw.to_3x3().normalized() @ src_ref_rot_inv[s] @ tgt_ref_rot[b]
            if b == 'pelvis':
                pos = tgt_head('pelvis') + (sw.translation - src_head('DEF-hips')) * ratio + Vector((0, 0, lift))
            else:
                pos = (parentP @ local_rest[b]).translation
            P[b] = Matrix.Translation(pos) @ rot.to_4x4()
        else:
            P[b] = parentP @ local_rest[b]
    return P


rest_toe = tgt_head('ball_l').z
for clip in CLIPS:
    if clip not in bpy.data.actions:
        print('MISSING clip', clip); continue
    act = set_source(clip)
    f0, f1 = act.frame_range
    if abs(f0 - round(f0)) > 1e-3 or abs(f1 - round(f1)) > 1e-3:
        raise RuntimeError(f'{clip}: frame range {f0}..{f1} is not on whole frames at {FPS} fps')
    f0, f1 = int(round(f0)), int(round(f1))
    # Pass 1: where the toes land. Different leg proportions leave the planted
    # foot a few centimetres above or below the floor; the pelvis is lifted
    # by one constant per clip so the lowest toe joint is at its rest height.
    lowest = 1e9
    for f in range(f0, f1 + 1):
        scene.frame_set(f)
        P = solve(0.0)
        lowest = min(lowest, P['ball_l'].translation.z, P['ball_r'].translation.z)
    lift = 0.0 if clip in GROUND_FIX_EXEMPT else rest_toe - lowest
    # Pass 2: keys.
    tgt_act = bpy.data.actions.new('AGI_' + clip)
    target_actions[clip] = tgt_act
    arm.animation_data.action = tgt_act
    prev_q = {}
    hips_first = None
    for f in range(f0, f1 + 1):
        scene.frame_set(f)
        if hips_first is None:
            hips_first = (src_arm.matrix_world @ src_arm.pose.bones['DEF-hips'].matrix).translation.copy()
        P = solve(lift)
        for b in order:
            par = rig[b]['parent']
            basis = local_rest[b].inverted() @ P[par].inverted() @ P[b] if par else tgt_rest[b].inverted() @ P[b]
            pb = arm.pose.bones[b]
            q = basis.to_quaternion().normalized()
            if b in prev_q and prev_q[b].dot(q) < 0: q = -q
            prev_q[b] = q
            pb.rotation_quaternion = q
            pb.keyframe_insert('rotation_quaternion', frame=f)
            if b == 'pelvis':
                pb.location = basis.translation
                pb.keyframe_insert('location', frame=f)
    # In place: the UAL hips must not drift between the first and last frame.
    scene.frame_set(f1)
    hips_last = (src_arm.matrix_world @ src_arm.pose.bones['DEF-hips'].matrix).translation
    drift = (hips_last - hips_first).length
    arm.animation_data.action = None
    report[clip] = {'frames': f1 - f0, 'duration_s': (f1 - f0) / FPS, 'hips_drift_m': drift,
                    'hips_horizontal_drift_m': math.hypot(hips_last.x - hips_first.x, hips_last.y - hips_first.y),
                    'pelvis_lift_m': lift, 'toe_before_lift_m': lowest}
    made.append(clip)
    print('CLIP', clip, f1 - f0, 'frames', 'drift %.5f m' % drift, 'lift %.4f m' % lift)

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
    # Loop seam: every bone's armature-space matrix at the first and the last frame.
    scene.frame_set(f0); first = {b: arm.pose.bones[b].matrix.copy() for b in bones}
    scene.frame_set(f1); seam = max(max(abs(x) for row in (arm.pose.bones[b].matrix - first[b]) for x in row) for b in bones)
    report[clip]['loop_seam'] = seam
    if clip in LOCOMOTION:
        # Ground speed: during each stance (the toe joint within 1.5 cm of its
        # lowest height for at least three frames) the planted foot slides
        # backwards at exactly the speed the body must travel for it not to
        # skate. Distance of each stance over its duration, median over stances.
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
        report[clip]['lowest_toe_m'] = lowest
    ad = arm.animation_data; ad.action = None
report['_rest'] = {'toe_joint_z_m': tgt_head('ball_l').z, 'hip_height_ratio': ratio}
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
bpy.data.objects.remove(src_arm, do_unlink=True)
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
