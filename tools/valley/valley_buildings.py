# The Northern Valley: buildings made offline in Blender from CC0 Poly Haven textures.
#   blender -b --factory-startup --python valley_buildings.py -- <dl> <assets/valley>
# Writes <assets/valley>/gen/bld_<id>.gltf (+ .bin, textures in gen/bldtex) and
# <assets/valley>/buildings.json: for each building its colliders, in the same transforms as
# the pieces drawn (a box drawn is the box that is solid), and the lines where turf meets air
# (eaves and ridges, for the grass the world generator plants there).
#
# Everything is authored in ENGINE coordinates (x east, y up, z north; the door side of a
# building faces -z at yaw 0) and converted to Blender's (x, -z, y) when the mesh is made, so the
# glTF exporter's +Y-up conversion gives back the engine's numbers.
#
# Rotations are (yaw, pitch, roll) in degrees about y, x and z, applied as the engine's
# Quat::fromEuler (qYaw * qPitch * qRoll), so a collider line of the .scene reads the same.
import bpy, bmesh, json, math, os, sys
import numpy as np
from mathutils import Vector, Matrix, Quaternion

argv = sys.argv[sys.argv.index('--') + 1:]
DL, OUT = argv[0], argv[1]
GEN = os.path.join(OUT, 'gen'); TEX = os.path.join(GEN, 'bldtex')
os.makedirs(TEX, exist_ok=True)
ONLY = set(argv[2:])


# ------------------------------------------------------------------ textures (graded copies)
def find(tid):
    d = os.path.join(DL, tid)
    for root, _, files in os.walk(d):
        for f in files:
            if f.endswith('.jpg') and 'diff' in f:
                return os.path.join(root, f)
    raise FileNotFoundError(tid)


def graded(name, tid, sat=1.0, gain=1.0, tint=(1, 1, 1), rotate=False, size=1024):
    out = os.path.join(TEX, name + '.jpg')
    if not os.path.exists(out):
        img = bpy.data.images.load(find(tid), check_existing=False)
        img.scale(size, size)
        px = np.array(img.pixels[:], dtype=np.float32).reshape(size, size, 4)
        rgb = px[:, :, :3]
        lum = rgb @ np.array([0.2126, 0.7152, 0.0722], dtype=np.float32)
        rgb = lum[..., None] + (rgb - lum[..., None]) * sat
        rgb = np.clip(rgb * gain * np.array(tint, dtype=np.float32), 0, 1)
        if rotate:
            rgb = np.rot90(rgb).copy()
        px[:, :, :3] = rgb
        bpy.data.images.remove(img)
        im2 = bpy.data.images.new(name, size, size)
        im2.pixels = px.ravel()
        im2.filepath_raw = out; im2.file_format = 'JPEG'
        try:
            im2.save(quality=90)
        except TypeError:
            im2.save()
        bpy.data.images.remove(im2)
    return out


# Materials: texture, metres per repeat of the texture.
MATS = {}


def material(name, path, metres):
    MATS[name] = (path, metres)
    return name


def setup_materials():
    material('log', graded('log', 'rough_wood', sat=0.75, gain=0.72, tint=(1.0, 0.90, 0.78), rotate=True), 1.6)
    material('logend', graded('logend', 'rough_wood', sat=0.6, gain=0.95, tint=(1.0, 0.92, 0.80)), 0.6)
    material('plank', graded('plank', 'weathered_planks', sat=0.85, gain=0.85), 2.0)
    material('plank_h', graded('plank_h', 'weathered_planks', sat=0.85, gain=0.80, rotate=True), 2.0)
    material('floor', graded('floor', 'weathered_brown_planks', sat=0.85, gain=0.78), 2.2)
    material('stone', graded('stone', 'mossy_stone_wall', sat=0.75, gain=0.95), 2.2)
    material('stone_dry', graded('stone_dry', 'old_stone_wall', sat=0.55, gain=0.80, tint=(0.92, 0.94, 1.0)), 2.0)
    material('turf', graded('turf', 'leafy_grass', sat=0.95, gain=0.72, tint=(0.82, 1.0, 0.72)), 3.0)
    material('dark', graded('dark', 'dark_planks', sat=0.3, gain=0.22), 1.5)
    material('soot', graded('soot', 'old_stone_wall', sat=0.2, gain=0.28), 1.5)
    material('granite', graded('granite', 'lichen_rock', sat=0.35, gain=1.1, tint=(0.95, 0.97, 1.0)), 1.4)
    material('pole', graded('pole', 'rough_wood', sat=0.5, gain=0.85, tint=(0.95, 0.95, 0.95), rotate=True), 1.2)
    material('bark', graded('bark', 'pine_bark', sat=0.8, gain=0.8), 0.9)
    material('char', graded('char', 'pine_bark', sat=0.2, gain=0.22), 0.6)


# ------------------------------------------------------------------ geometry in engine coordinates
def rot(yaw=0.0, pitch=0.0, roll=0.0):
    qy = Quaternion((0, 1, 0), math.radians(yaw))
    qx = Quaternion((1, 0, 0), math.radians(pitch))
    qz = Quaternion((0, 0, 1), math.radians(roll))
    return (qy @ qx @ qz).to_matrix()


class Model:
    def __init__(self, name):
        self.name = name
        self.faces = {}      # material -> list of (verts[engine], uvs)
        self.boxes = []      # colliders: centre, half, (yaw, pitch, roll)
        self.hulls = []      # colliders: points
        self.turf_lines = [] # [[x,y,z],[x,y,z]] edges where grass grows
        self.lights = []     # [x,y,z, r,g,b, intensity, range]
        self.anchors = {}    # named points (door, hearth, counter...)

    def face(self, mat, verts, uvs, out=None):
        # out: a direction the face must look along (its front, for back-face culling).
        if out is not None and len(verts) >= 3:
            n = (verts[1] - verts[0]).cross(verts[2] - verts[0])
            if n.length < 1e-9 and len(verts) > 3:
                n = (verts[2] - verts[0]).cross(verts[3] - verts[0])
            if n.dot(Vector(out)) < 0:
                verts = list(reversed(verts)); uvs = list(reversed(uvs))
        self.faces.setdefault(mat, []).append((verts, uvs))

    def box(self, mat, c, h, r=(0, 0, 0), solid=True, mats=None):
        """A box drawn and (solid) a collider with the same transform. mats: per face override
        {'top': m, 'bottom': m, 'side': m}."""
        R = rot(*r)
        C = Vector(c)
        corners = {}
        for sx in (-1, 1):
            for sy in (-1, 1):
                for sz in (-1, 1):
                    corners[(sx, sy, sz)] = C + R @ Vector((sx * h[0], sy * h[1], sz * h[2]))
        metres = lambda m: MATS[m][1]
        # faces: (normal axis, sign) -> corner order counter-clockwise seen from outside
        quads = {
            ('x', 1): [(1, -1, -1), (1, -1, 1), (1, 1, 1), (1, 1, -1)],
            ('x', -1): [(-1, -1, 1), (-1, -1, -1), (-1, 1, -1), (-1, 1, 1)],
            ('y', 1): [(-1, 1, -1), (1, 1, -1), (1, 1, 1), (-1, 1, 1)],
            ('y', -1): [(-1, -1, 1), (1, -1, 1), (1, -1, -1), (-1, -1, -1)],
            ('z', 1): [(1, -1, 1), (-1, -1, 1), (-1, 1, 1), (1, 1, 1)],
            ('z', -1): [(-1, -1, -1), (1, -1, -1), (1, 1, -1), (-1, 1, -1)],
        }
        for (axis, sign), order in quads.items():
            m = mat
            if mats:
                m = mats.get('top' if (axis, sign) == ('y', 1) else 'bottom' if (axis, sign) == ('y', -1) else 'side', mat)
                m = mats.get(f'{axis}{"+" if sign > 0 else "-"}', m)
            if m is None:
                continue
            vs = [corners[k] for k in order]
            # planar UV in metres along the face's two local axes
            e1 = (vs[1] - vs[0]); e2 = (vs[3] - vs[0])
            l1, l2 = e1.length, e2.length
            s = metres(m)
            uvs = [(0, 0), (l1 / s, 0), (l1 / s, l2 / s), (0, l2 / s)]
            # keep the grain of side faces vertical: v along the world's up when possible
            normal = R @ Vector(((1 if axis == 'x' else 0) * sign, (1 if axis == 'y' else 0) * sign, (1 if axis == 'z' else 0) * sign))
            self.face(m, vs, uvs, out=normal)
        if solid:
            self.boxes.append({'c': list(c), 'h': list(h), 'r': list(r)})

    def cylinder(self, mat, p0, p1, radius, sides=10, caps='logend', taper=1.0):
        a, b = Vector(p0), Vector(p1)
        axis = (b - a); L = axis.length; axis.normalize()
        up = Vector((0, 1, 0)) if abs(axis.y) < 0.9 else Vector((1, 0, 0))
        u = axis.cross(up).normalized(); v = u.cross(axis).normalized()
        s = MATS[mat][1]
        circ = 2 * math.pi * radius
        ring = lambda c, r: [c + (u * math.cos(2 * math.pi * k / sides) + v * math.sin(2 * math.pi * k / sides)) * r for k in range(sides + 1)]
        ra, rb = ring(a, radius), ring(b, radius * taper)
        for k in range(sides):
            vs = [ra[k], rb[k], rb[k + 1], ra[k + 1]]
            uvs = [(0, k / sides * circ / s), (L / s, k / sides * circ / s), (L / s, (k + 1) / sides * circ / s), (0, (k + 1) / sides * circ / s)]
            mid = (ra[k] + ra[k + 1]) * 0.5
            self.face(mat, vs, uvs, out=mid - a)
        if caps:
            sc = MATS[caps][1]
            for c, r, flip in ((a, ra, True), (b, rb, False)):
                for k in range(sides):
                    vs = [c, r[k], r[k + 1]] if not flip else [c, r[k + 1], r[k]]
                    uv = lambda p: (((p - c).dot(u)) / sc + 0.5, ((p - c).dot(v)) / sc + 0.5)
                    self.face(caps, vs, [uv(p) for p in vs], out=(-axis if flip else axis))

    def prism(self, mat, pts_front, depth_dir, depth, solid=True):
        """A flat polygon (engine points, convex, counter-clockwise seen from -depth_dir) extruded."""
        d = Vector(depth_dir).normalized() * depth
        front = [Vector(p) for p in pts_front]; back = [p + d for p in front]
        s = MATS[mat][1]
        # planar uv for the caps: x and y of the polygon plane
        ax1 = (front[1] - front[0]).normalized(); ax2 = d.normalized().cross(ax1).normalized()
        uv = lambda p: ((p - front[0]).dot(ax1) / s, (p - front[0]).dot(ax2) / s)
        n = len(front)
        for i in range(1, n - 1):
            self.face(mat, [front[0], front[i + 1], front[i]], [uv(front[0]), uv(front[i + 1]), uv(front[i])], out=-d)
            self.face(mat, [back[0], back[i], back[i + 1]], [uv(back[0]), uv(back[i]), uv(back[i + 1])], out=d)
        for i in range(n):
            j = (i + 1) % n
            e = (front[j] - front[i]).length
            centre = sum(front, Vector((0, 0, 0))) / n
            self.face(mat, [front[i], front[j], back[j], back[i]], [(0, 0), (e / s, 0), (e / s, depth / s), (0, depth / s)],
                      out=(front[i] + front[j]) * 0.5 - centre)
        if solid:
            self.hulls.append([list(p) for p in front + back])

    def build(self):
        mesh = bpy.data.meshes.new(self.name)
        obj = bpy.data.objects.new(self.name, mesh)
        bpy.context.scene.collection.objects.link(obj)
        bm = bmesh.new()
        uvl = bm.loops.layers.uv.new('UVMap')
        mat_index = {}
        for mname in self.faces:
            mat_index[mname] = len(mat_index)
            obj.data.materials.append(make_bmat(mname))
        for mname, faces in self.faces.items():
            for verts, uvs in faces:
                bv = [bm.verts.new((p.x, -p.z, p.y)) for p in verts]
                try:
                    f = bm.faces.new(bv)
                except ValueError:
                    continue
                f.material_index = mat_index[mname]
                for loop, uv in zip(f.loops, uvs):
                    loop[uvl].uv = uv
        bm.normal_update()
        bm.to_mesh(mesh); bm.free()
        for p in mesh.polygons:
            p.use_smooth = False
        return obj


def make_bmat(name):
    if name in bpy.data.materials:
        return bpy.data.materials[name]
    path, _ = MATS[name]
    mat = bpy.data.materials.new(name); mat.use_nodes = True
    bsdf = mat.node_tree.nodes.get('Principled BSDF')
    bsdf.inputs['Roughness'].default_value = 0.9
    tn = mat.node_tree.nodes.new('ShaderNodeTexImage'); tn.image = bpy.data.images.load(path, check_existing=True)
    mat.node_tree.links.new(tn.outputs['Color'], bsdf.inputs['Base Color'])
    return mat


# ------------------------------------------------------------------ pieces
LOG_D = 0.24          # log diameter
COURSE = LOG_D * 0.88 # height of one course (logs sit in their groove)
EXT = 0.22            # how far the log ends stand out at the corners


def log_walls(m, L, D, y0, H, openings, gable=True):
    """Four walls of horizontal logs about a rectangle (L along x, D along z), notched at the
    corners. openings: [(wall, centre_along, width, bottom, top)] wall in 'front','back','left','right'.
    Returns the height of the top of the walls."""
    hx, hz = L / 2, D / 2
    n = int(round(H / COURSE))
    top = y0 + n * COURSE
    for i in range(n):
        y = y0 + COURSE * (i + 0.5)
        along_x = (i % 2 == 0)
        for wall in ('front', 'back') if along_x else ('left', 'right'):
            pass
        # both directions every course, offset by half a course, as notched logs sit
        for wall, off in (('front', 0.0), ('back', 0.0), ('left', 0.5), ('right', 0.5)):
            yy = y + (COURSE * 0.5 if off else 0.0)
            if yy > top:
                continue
            if wall in ('front', 'back'):
                z = -hz if wall == 'front' else hz
                a, b = -hx - EXT, hx + EXT
                segs = [(a, b)]
                for (w, c, width, bot, tp) in openings:
                    if w == wall and bot < yy < tp:
                        segs = cut(segs, c - width / 2, c + width / 2)
                for s0, s1 in segs:
                    if s1 - s0 > 0.05:
                        m.cylinder('log', (s0, yy, z), (s1, yy, z), LOG_D / 2)
            else:
                x = -hx if wall == 'left' else hx
                a, b = -hz - EXT, hz + EXT
                segs = [(a, b)]
                for (w, c, width, bot, tp) in openings:
                    if w == wall and bot < yy < tp:
                        segs = cut(segs, c - width / 2, c + width / 2)
                for s0, s1 in segs:
                    if s1 - s0 > 0.05:
                        m.cylinder('log', (x, yy, s0), (x, yy, s1), LOG_D / 2)
    # colliders: one box per wall piece between openings (the logs' own thickness)
    t = LOG_D / 2
    def wall_boxes(wall, length, fixed, along):
        pieces = [(-length / 2 - EXT, length / 2 + EXT, y0, top)]
        for (w, c, width, bot, tp) in openings:
            if w != wall:
                continue
            nxt = []
            for (p0, p1, b0, b1) in pieces:
                if p1 <= c - width / 2 or p0 >= c + width / 2:
                    nxt.append((p0, p1, b0, b1)); continue
                if p0 < c - width / 2: nxt.append((p0, c - width / 2, b0, b1))
                if p1 > c + width / 2: nxt.append((c + width / 2, p1, b0, b1))
                if bot > b0 + 0.02: nxt.append((c - width / 2, c + width / 2, b0, bot))
                if tp < b1 - 0.02: nxt.append((c - width / 2, c + width / 2, tp, b1))
            pieces = nxt
        for (p0, p1, b0, b1) in pieces:
            cc = (p0 + p1) / 2; hl = (p1 - p0) / 2; hy = (b1 - b0) / 2; cy = (b0 + b1) / 2
            if along == 'x':
                m.boxes.append({'c': [cc, cy, fixed], 'h': [hl, hy, t], 'r': [0, 0, 0]})
            else:
                m.boxes.append({'c': [fixed, cy, cc], 'h': [t, hy, hl], 'r': [0, 0, 0]})
    wall_boxes('front', L, -hz, 'x'); wall_boxes('back', L, hz, 'x')
    wall_boxes('left', D, -hx, 'z'); wall_boxes('right', D, hx, 'z')
    return top


def cut(segs, c0, c1):
    out = []
    for s0, s1 in segs:
        if s1 <= c0 or s0 >= c1:
            out.append((s0, s1)); continue
        if s0 < c0: out.append((s0, c0))
        if s1 > c1: out.append((c1, s1))
    return out


def foundation(m, L, D, y_top, depth=1.0):
    m.box('stone', (0, (y_top - depth) / 2, 0), (L / 2 + 0.15, (y_top + depth) / 2, D / 2 + 0.15), mats={'top': 'stone', 'side': 'stone', 'bottom': None})


def turf_roof(m, L, D, wall_top, pitch_deg, over=0.55, over_end=0.5, gable_mat='plank'):
    """Two slabs of turf on boards, ridge along x; gables of vertical boards at the x ends."""
    hz = D / 2 + over
    rise = math.tan(math.radians(pitch_deg)) * (D / 2 + LOG_D / 2)
    ridge = wall_top + rise
    slope_len = (D / 2 + over) / math.cos(math.radians(pitch_deg))
    hl = L / 2 + EXT + over_end
    t_turf, t_board = 0.10, 0.05
    for side in (-1, 1):  # -1 front (-z), +1 back
        ang = pitch_deg if side > 0 else -pitch_deg  # engine pitch: + lowers +z
        # centre of the slab: halfway down the slope from the ridge, lifted by half its thickness
        mid_run = (D / 2 + over) / 2
        cz = side * mid_run
        cy = ridge - math.tan(math.radians(pitch_deg)) * mid_run
        R = rot(0, ang, 0)
        n = R @ Vector((0, 1, 0))
        c_board = Vector((0, cy, cz)) + n * (t_board / 2)
        c_turf = Vector((0, cy, cz)) + n * (t_board + t_turf / 2)
        m.box('plank_h', tuple(c_board), (hl, t_board / 2, slope_len / 2), (0, ang, 0), solid=False,
              mats={'top': 'plank_h', 'bottom': 'plank_h', 'side': 'logend'})
        m.box('turf', tuple(c_turf), (hl, t_turf / 2, slope_len / 2), (0, ang, 0), solid=False,
              mats={'top': 'turf', 'bottom': 'plank_h', 'side': 'turf'})
        cc = Vector((0, cy, cz)) + n * ((t_board + t_turf) / 2)
        m.boxes.append({'c': list(cc), 'h': [hl, (t_board + t_turf) / 2, slope_len / 2], 'r': [0, ang, 0]})
        # the eave line, where the turf ends and the grass hangs over
        eave = Vector((0, cy, cz)) + R @ Vector((0, 0, side * slope_len / 2)) + n * (t_board + t_turf)
        m.turf_lines.append([[-hl, eave.y, eave.z], [hl, eave.y, eave.z]])
    m.turf_lines.append([[-hl, ridge + t_board + t_turf, 0], [hl, ridge + t_board + t_turf, 0]])
    # gable triangles (vertical boards) at both x ends, inside the roof
    for sx in (-1, 1):
        x = sx * (L / 2)
        pts = [(x, wall_top - 0.02, -D / 2 - LOG_D / 2), (x, wall_top - 0.02, D / 2 + LOG_D / 2), (x, ridge - 0.02, 0)]
        if sx < 0:
            pts = [pts[1], pts[0], pts[2]]
        m.prism(gable_mat, pts, (sx, 0, 0), 0.08)
    # wind boards along the gable ends (a darker frame)
    for sx in (-1, 1):
        for side in (-1, 1):
            ang = pitch_deg if side > 0 else -pitch_deg
            mid_run = (D / 2 + over) / 2
            c = (sx * (hl + 0.03), ridge - math.tan(math.radians(pitch_deg)) * mid_run + 0.09, side * mid_run)
            m.box('dark', c, (0.03, 0.12, slope_len / 2), (0, ang, 0), solid=False)
    return ridge


def door_closed(m, wall_z, cx, width, y0, height, sign=-1):
    z = wall_z + sign * (LOG_D / 2 - 0.04)
    m.box('plank', (cx, y0 + height / 2, z), (width / 2, height / 2, 0.04), solid=False)
    m.box('dark', (cx, y0 + height + 0.06, z + sign * 0.03), (width / 2 + 0.12, 0.07, 0.06), solid=False)
    for s in (-1, 1):
        m.box('dark', (cx + s * (width / 2 + 0.06), y0 + height / 2, z + sign * 0.03), (0.06, height / 2 + 0.05, 0.06), solid=False)


def window(m, wall_z, cx, cy, w, h, sign=-1, axis='x'):
    # a small window: dark pane, a frame, two shutters open against the wall
    off = sign * (LOG_D / 2 + 0.02)
    if axis == 'x':
        m.box('soot', (cx, cy, wall_z + off * 0.6), (w / 2, h / 2, 0.03), solid=False)
        m.box('plank', (cx, cy + h / 2 + 0.05, wall_z + off), (w / 2 + 0.1, 0.05, 0.05), solid=False)
        m.box('plank', (cx, cy - h / 2 - 0.05, wall_z + off), (w / 2 + 0.12, 0.05, 0.07), solid=False)
        for s in (-1, 1):
            m.box('plank', (cx + s * (w / 2 + 0.05), cy, wall_z + off), (0.05, h / 2 + 0.1, 0.05), solid=False)
            m.box('plank_h', (cx + s * (w / 2 + 0.1 + w / 4), cy, wall_z + off * 1.2), (w / 4, h / 2, 0.025), solid=False)
    else:
        x = wall_z
        m.box('soot', (x + off * 0.6, cy, cx), (0.03, h / 2, w / 2), solid=False)
        m.box('plank', (x + off, cy + h / 2 + 0.05, cx), (0.05, 0.05, w / 2 + 0.1), solid=False)
        m.box('plank', (x + off, cy - h / 2 - 0.05, cx), (0.07, 0.05, w / 2 + 0.12), solid=False)
        for s in (-1, 1):
            m.box('plank', (x + off, cy, cx + s * (w / 2 + 0.05)), (0.05, h / 2 + 0.1, 0.05), solid=False)


def chimney(m, x, z, base_y, top_y):
    m.box('stone_dry', (x, (base_y + top_y) / 2, z), (0.42, (top_y - base_y) / 2, 0.42))
    m.box('soot', (x, top_y + 0.02, z), (0.30, 0.03, 0.30), solid=False)
    m.box('stone_dry', (x, top_y + 0.12, z), (0.48, 0.08, 0.48))


# ------------------------------------------------------------------ the buildings
def house(name, L, D, H, pitch, door_x=0.0, windows=(), back_windows=(), side_windows=(), chim=None, y0=0.2):
    m = Model(name)
    foundation(m, L, D, y0)
    dw, dh = 1.0, 1.95
    openings = [('front', door_x, dw + 0.1, y0, y0 + dh + 0.05)]
    for wx in windows:
        openings.append(('front', wx, 0.7, y0 + 0.95, y0 + 1.65))
    for wx in back_windows:
        openings.append(('back', wx, 0.7, y0 + 0.95, y0 + 1.65))
    top = log_walls(m, L, D, y0, H, openings)
    door_closed(m, -D / 2, door_x, dw, y0, dh)
    for wx in windows:
        window(m, -D / 2, wx, y0 + 1.3, 0.62, 0.6)
    for wx in back_windows:
        window(m, D / 2, wx, y0 + 1.3, 0.62, 0.6, sign=1)
    ridge = turf_roof(m, L, D, top, pitch)
    # a flat stone before the door
    m.box('stone', (door_x, y0 * 0.5 - 0.05, -D / 2 - LOG_D / 2 - 0.45), (0.75, y0 * 0.5 + 0.05, 0.35))
    if chim is not None:
        chimney(m, chim[0], chim[1], top - 0.6, ridge + 0.9)
    m.anchors['door'] = [door_x, 0, -D / 2 - LOG_D / 2 - 0.9]
    return m


def tavern():
    L, D, H, y0 = 16.0, 10.0, 3.3, 0.18
    m = Model('tavern')
    foundation(m, L, D, y0)
    dw, dh = 1.5, 2.25
    openings = [('front', -2.5, dw, y0, y0 + dh)]
    for wx in (-6.0, 2.5, 5.5):
        openings.append(('front', wx, 0.7, y0 + 1.0, y0 + 1.7))
    top = log_walls(m, L, D, y0, H, openings)
    # floor inside (planks), the walls stand on the foundation
    m.box('floor', (0, y0 + 0.04, 0), (L / 2 - LOG_D / 2, 0.04, D / 2 - LOG_D / 2), mats={'top': 'floor', 'side': 'floor', 'bottom': None})
    # door frame (open doorway) and the leaf swung inward against the wall
    z = -D / 2
    m.box('dark', (-2.5, y0 + dh + 0.07, z), (dw / 2 + 0.14, 0.08, LOG_D / 2 + 0.04), solid=False)
    for s in (-1, 1):
        m.box('dark', (-2.5 + s * (dw / 2 + 0.07), y0 + dh / 2, z), (0.07, dh / 2, LOG_D / 2 + 0.04), solid=False)
    m.box('plank', (-2.5 - dw / 2 - 0.02, y0 + dh / 2 + 0.02, z + LOG_D / 2 + dw / 2 + 0.02), (0.04, dh / 2 - 0.03, dw / 2 - 0.02))
    for wx in (-6.0, 2.5, 5.5):
        window(m, -D / 2, wx, y0 + 1.35, 0.62, 0.6)
    ridge = turf_roof(m, L, D, top, 24, over=0.6, over_end=0.55)
    # inner posts holding the ridge beam and two tie beams
    for px in (-4.0, 4.0):
        m.box('log', (px, (y0 + ridge) / 2, 0), (0.13, (ridge - y0) / 2, 0.13))
    m.box('log', (0, ridge - 0.25, 0), (L / 2, 0.12, 0.12), solid=False)
    for px in (-4.0, 4.0):
        m.box('log', (px, top - 0.05, 0), (0.12, 0.11, D / 2), solid=False)
    # the long hearth (langeld) in the middle: a curb of stones, ash and embers inside
    m.box('stone_dry', (1.0, y0 + 0.17, 0.6), (1.6, 0.13, 0.55), mats={'top': 'soot', 'side': 'stone_dry', 'bottom': None})
    m.anchors['hearth'] = [1.0, y0 + 0.35, 0.6]
    # the counter at the back right, of planks, and shelves behind it
    m.box('plank_h', (5.6, y0 + 0.55, 2.3), (1.6, 0.55, 0.32))
    m.box('floor', (5.6, y0 + 1.13, 2.3), (1.7, 0.04, 0.42), solid=False)
    for sy in (1.25, 1.8):
        m.box('plank_h', (5.6, y0 + sy, D / 2 - LOG_D / 2 - 0.2), (1.6, 0.03, 0.2))
    m.anchors['counter'] = [5.6, y0 + 1.17, 2.3]
    # fixed benches along the walls (the old way: the walls' own benches)
    # (the front one stops either side of the door)
    for sz, spans in ((-1, ((-7.3, -3.55), (-1.45, 0.3))), (1, ((-7.3, 0.3),))):
        for x0, x1 in spans:
            z = sz * (D / 2 - LOG_D / 2 - 0.3)
            m.box('plank_h', ((x0 + x1) / 2, y0 + 0.42, z), ((x1 - x0) / 2, 0.04, 0.28))
            for bx in (x0 + 0.3, (x0 + x1) / 2, x1 - 0.3):
                m.box('plank', (bx, y0 + 0.2, z), (0.05, 0.2, 0.22), solid=False)
    m.box('stone', (-2.5, y0 * 0.5 - 0.05, -D / 2 - LOG_D / 2 - 0.5), (1.1, y0 * 0.5 + 0.05, 0.4))
    chimney(m, 1.0, 0.6, ridge - 0.5, ridge + 1.1)
    m.anchors['door'] = [-2.5, 0, -D / 2 - LOG_D / 2 - 1.0]
    m.anchors['inside'] = [-2.5, y0 + 0.08, -D / 2 + 1.2]
    m.interior = {'min': [-L / 2, y0 - 0.2, -D / 2], 'max': [L / 2, ridge, D / 2]}
    return m


def smithy():
    # An open timber shed against a wall of logs: posts, a turf roof, the stone forge with its
    # hood and chimney at the back.
    L, D, y0 = 7.0, 5.0, 0.12
    m = Model('smithy')
    m.box('stone', (0, y0 / 2 - 0.4, 0), (L / 2 + 0.1, 0.4 + y0 / 2, D / 2 + 0.1), mats={'top': 'stone_dry', 'side': 'stone', 'bottom': None})
    # back wall of logs
    H = 2.6
    n = int(H / COURSE)
    for i in range(n):
        y = y0 + COURSE * (i + 0.5)
        m.cylinder('log', (-L / 2 - EXT, y, D / 2), (L / 2 + EXT, y, D / 2), LOG_D / 2)
    top = y0 + n * COURSE
    m.boxes.append({'c': [0, (y0 + top) / 2, D / 2], 'h': [L / 2 + EXT, (top - y0) / 2, LOG_D / 2], 'r': [0, 0, 0]})
    # side walls: half-height logs at the left, open at the right
    for i in range(int(1.2 / COURSE)):
        y = y0 + COURSE * (i + 0.5)
        m.cylinder('log', (-L / 2, y, -D / 2 + 0.6), (-L / 2, y, D / 2), LOG_D / 2)
    m.boxes.append({'c': [-L / 2, y0 + 0.6, 0.3], 'h': [LOG_D / 2, 0.6, D / 2 - 0.3], 'r': [0, 0, 0]})
    # posts at the front
    for px in (-L / 2, 0.0, L / 2):
        m.box('log', (px, (y0 + top) / 2, -D / 2 + 0.3), (0.12, (top - y0) / 2, 0.12))
    m.box('log', (0, top + 0.08, -D / 2 + 0.3), (L / 2 + 0.3, 0.1, 0.12), solid=False)
    # a lean-to turf roof, high at the back
    pitch = 16
    rise = math.tan(math.radians(pitch)) * (D - 0.3)
    slope_len = (D + 1.0) / math.cos(math.radians(pitch))
    cy = top + 0.1 + rise / 2 + 0.15
    for mat, t, off in (('plank_h', 0.05, 0.0), ('turf', 0.1, 0.075)):
        R = rot(0, -pitch, 0); n_ = R @ Vector((0, 1, 0))
        c = Vector((0, cy, 0.05)) + n_ * (off + t / 2)
        m.box(mat, tuple(c), (L / 2 + 0.6, t / 2, slope_len / 2), (0, -pitch, 0), solid=False,
              mats={'top': mat, 'bottom': 'plank_h', 'side': 'logend' if mat == 'plank_h' else 'turf'})
    c = Vector((0, cy, 0.05)) + (rot(0, -pitch, 0) @ Vector((0, 1, 0))) * 0.075
    m.boxes.append({'c': list(c), 'h': [L / 2 + 0.6, 0.075, slope_len / 2], 'r': [0, -pitch, 0]})
    R = rot(0, -pitch, 0)
    for side in (-1, 1):
        e = Vector((0, cy, 0.05)) + R @ Vector((0, 0.15, side * slope_len / 2))
        m.turf_lines.append([[-L / 2 - 0.6, e.y, e.z], [L / 2 + 0.6, e.y, e.z]])
    # the forge: a stone block at the back left, a hearth pan of embers, a hood and chimney
    fx, fz = -1.6, D / 2 - 0.9
    m.box('stone_dry', (fx, y0 + 0.45, fz), (0.85, 0.45, 0.65))
    m.box('soot', (fx, y0 + 0.92, fz - 0.05), (0.55, 0.03, 0.4), solid=False)
    m.box('stone_dry', (fx, y0 + 1.95, fz + 0.15), (0.75, 0.35, 0.55))
    m.box('stone_dry', (fx, (y0 + 2.3 + cy + 1.6) / 2, fz + 0.35), (0.38, (cy + 1.6 - y0 - 2.3) / 2, 0.36))
    m.anchors['embers'] = [fx, y0 + 0.97, fz - 0.05]
    m.anchors['anvil'] = [0.6, y0, 0.2]
    m.anchors['bench'] = [2.2, y0, D / 2 - 0.7]
    return m


def storehouse():
    # stabbur: a small log store on stilts of wood on flat stones, with a gap so mice cannot climb
    m = Model('storehouse')
    L, D, lift = 3.6, 3.4, 0.9
    for sx in (-1, 1):
        for sz in (-1, 1):
            m.box('stone', (sx * (L / 2 - 0.2), 0.05, sz * (D / 2 - 0.2)), (0.32, 0.25, 0.32))
            m.box('log', (sx * (L / 2 - 0.2), 0.3 + lift / 2, sz * (D / 2 - 0.2)), (0.15, lift / 2, 0.15))
    m.box('plank_h', (0, 0.3 + lift + 0.08, 0), (L / 2 + 0.1, 0.08, D / 2 + 0.1))
    top = log_walls(m, L, D, 0.3 + lift + 0.16, 2.0, [('front', 0, 0.8, 0.3 + lift + 0.16, 0.3 + lift + 0.16 + 1.6)])
    door_closed(m, -D / 2, 0, 0.75, 0.3 + lift + 0.16, 1.55)
    turf_roof(m, L, D, top, 27, over=0.5, over_end=0.4)
    # steps of plank (not touching the house: the gap is the point)
    for i in range(4):
        y = 0.12 + i * 0.27
        m.box('plank_h', (0, y, -D / 2 - 1.55 + i * 0.3), (0.45, 0.05, 0.16))
    m.box('log', (0, 0.5, -D / 2 - 1.1), (0.5, 0.06, 0.55), (0, -42, 0), solid=False)
    return m


def boathouse():
    # naust: plank walls on a stone base, open to the water at one end
    m = Model('boathouse')
    L, D, H = 5.6, 8.0, 2.2  # here the length runs along z (towards the water at +z... turned by yaw)
    m.box('stone', (0, -0.25, 0), (L / 2 + 0.1, 0.35, D / 2), mats={'top': 'stone', 'side': 'stone', 'bottom': None})
    for sx in (-1, 1):
        m.box('plank', (sx * L / 2, 0.1 + H / 2, 0), (0.06, H / 2, D / 2))
    m.box('plank', (0, 0.1 + H / 2, -D / 2), (L / 2, H / 2, 0.06))
    # roof of planks along z
    pitch = 32
    rise = math.tan(math.radians(pitch)) * (L / 2)
    ridge = 0.1 + H + rise
    slope = (L / 2 + 0.4) / math.cos(math.radians(pitch))
    for side in (-1, 1):
        mid = (L / 2 + 0.4) / 2
        c = (side * mid, ridge - math.tan(math.radians(pitch)) * mid + 0.05, 0)
        m.box('plank', c, (slope / 2, 0.05, D / 2 + 0.4), (0, 0, -side * pitch))
    for sz in (-1, 1):
        pts = [(-L / 2, 0.1 + H, sz * D / 2), (L / 2, 0.1 + H, sz * D / 2), (0, ridge, sz * D / 2)]
        if sz > 0:
            pts = [pts[1], pts[0], pts[2]]
        m.prism('plank', pts, (0, 0, sz), 0.06)
    return m


def barn():
    m = house('barn', 13.0, 6.5, 2.4, 28, door_x=-1.0)
    return m


def standing_stone(name, w, h, t, seed):
    # A raised slab of granite: a box subdivided and roughened by noise, narrower at the top,
    # sunk 0.4 m into the ground. Its collider is its own hull (archetype_model_hull).
    import random
    rnd = random.Random(seed)
    m = Model(name)
    nx, ny, nz = 4, 12, 3
    def P(i, j, k):
        u, v, s = i / nx, j / ny, k / nz
        taper = 1.0 - 0.35 * v ** 1.6
        x = (u - 0.5) * w * taper
        z = (s - 0.5) * t * (1.0 - 0.2 * v)
        y = -0.4 + v * (h + 0.4)
        if j == ny:
            y += (0.5 - abs(u - 0.5)) * 0.18 * w  # a rounded crown
        n = math.sin(x * 7.1 + y * 3.3 + seed) * 0.025 + math.sin(z * 9.7 + y * 5.1 + seed * 2) * 0.02 + math.sin(y * 1.7 + seed) * 0.03
        return Vector((x + n * (1 if u > 0.5 else -1) * (0 < i < nx), y, z + n * 0.8 * (1 if s > 0.5 else -1)))
    faces = []
    for j in range(ny):
        for i in range(nx):
            for k, zk in ((0, -1), (nz, 1)):
                vs = [P(i, j, k), P(i + 1, j, k), P(i + 1, j + 1, k), P(i, j + 1, k)]
                m.face('granite', vs, [(i / nx * w / 1.4, j / ny * h / 1.4), ((i + 1) / nx * w / 1.4, j / ny * h / 1.4),
                                      ((i + 1) / nx * w / 1.4, (j + 1) / ny * h / 1.4), (i / nx * w / 1.4, (j + 1) / ny * h / 1.4)], out=(0, 0, zk))
        for k in range(nz):
            for i, xi in ((0, -1), (nx, 1)):
                vs = [P(i, j, k), P(i, j, k + 1), P(i, j + 1, k + 1), P(i, j + 1, k)]
                m.face('granite', vs, [(k / nz, j / ny * h / 1.4), ((k + 1) / nz, j / ny * h / 1.4), ((k + 1) / nz, (j + 1) / ny * h / 1.4), (k / nz, (j + 1) / ny * h / 1.4)], out=(xi, 0, 0))
    for i in range(nx):
        for k in range(nz):
            vs = [P(i, ny, k), P(i + 1, ny, k), P(i + 1, ny, k + 1), P(i, ny, k + 1)]
            m.face('granite', vs, [(i / nx, k / nz), ((i + 1) / nx, k / nz), ((i + 1) / nx, (k + 1) / nz), (i / nx, (k + 1) / nz)], out=(0, 1, 0))
    m.anchors['face'] = [0, h * 0.5, -t / 2]
    m.model_hull = True
    return m


def skigard():
    # One length (2.4 m) of the old split-rail fence: pairs of upright stakes bound together,
    # split rails laid slanting between them, each resting on the one below.
    m = Model('skigard')
    for x in (-1.2, 1.2):
        for dz in (-0.07, 0.07):
            m.cylinder('pole', (x, -0.25, dz), (x + 0.02, 1.45, dz), 0.035, sides=6, caps='logend')
    for i in range(7):
        y0 = 0.05 + i * 0.16
        m.cylinder('pole', (-1.35, y0, (i % 2) * 0.02 - 0.01), (1.0, y0 + 0.62, (i % 2) * 0.02 - 0.01), 0.04, sides=5, caps='logend')
    m.boxes.append({'c': [0, 0.6, 0], 'h': [1.25, 0.6, 0.09], 'r': [0, 0, 0]})
    return m


def pier():
    # A landing of planks on posts driven into the lake bed (long axis along +z, out over the water).
    m = Model('pier')
    L, W = 12.0, 1.8
    for z in [i * 2.0 for i in range(7)]:
        for x in (-W / 2 + 0.1, W / 2 - 0.1):
            m.cylinder('pole', (x, -2.5, z), (x, 0.55, z), 0.1, sides=8, caps='logend')
    m.box('plank_h', (0, 0.45, L / 2), (W / 2, 0.05, L / 2 + 0.1))
    for z in (0.0, L / 2, L):
        m.box('pole', (0, 0.34, z), (W / 2 + 0.05, 0.06, 0.06), solid=False)
    return m


def fish_rack():
    # hjell: a frame of poles where the catch is hung to dry in the wind
    m = Model('fish_rack')
    L = 4.0
    for x in (-L / 2, 0.0, L / 2):
        m.cylinder('pole', (x, -0.3, -0.6), (x, 2.1, 0.0), 0.05, sides=6)
        m.cylinder('pole', (x, -0.3, 0.6), (x, 2.1, 0.0), 0.05, sides=6)
    for y in (1.2, 1.75):
        z = 0.6 * (2.1 - y) / 2.4
        for s in (-1, 1):
            m.cylinder('pole', (-L / 2 - 0.2, y, s * z), (L / 2 + 0.2, y, s * z), 0.035, sides=6)
    m.cylinder('pole', (-L / 2 - 0.2, 2.05, 0), (L / 2 + 0.2, 2.05, 0), 0.04, sides=6)
    m.boxes.append({'c': [0, 0.9, 0], 'h': [L / 2, 0.9, 0.3], 'r': [0, 0, 0]})
    return m


def fire_logs():
    # The hearth's fire: split logs laid in a ring towards the middle, charred where they burn.
    m = Model('fire_logs')
    for i in range(6):
        a = i * math.pi / 3 + 0.2
        p0 = (math.cos(a) * 0.48, 0.06, math.sin(a) * 0.48)
        p1 = (math.cos(a) * 0.06, 0.2, math.sin(a) * 0.06)
        m.cylinder('bark', p0, (p0[0] + (p1[0] - p0[0]) * 0.6, p0[1] + (p1[1] - p0[1]) * 0.6, p0[2] + (p1[2] - p0[2]) * 0.6), 0.055, sides=7)
        q = (p0[0] + (p1[0] - p0[0]) * 0.6, p0[1] + (p1[1] - p0[1]) * 0.6, p0[2] + (p1[2] - p0[2]) * 0.6)
        m.cylinder('char', q, p1, 0.05, sides=7, caps='char')
    m.box('soot', (0, 0.015, 0), (0.55, 0.015, 0.55), solid=False)
    return m


def build_all():
    out = {}
    specs = {
        'tavern': tavern,
        'smithy': smithy,
        'house_solveig': lambda: house('house_solveig', 8.0, 6.0, 2.5, 26, door_x=-1.4, windows=(1.6,), back_windows=(0.0,), chim=(1.8, 0.6)),
        'house_family_a': lambda: house('house_family_a', 8.6, 6.2, 2.6, 25, door_x=1.2, windows=(-1.8,), chim=(-1.9, 0.5)),
        'house_family_b': lambda: house('house_family_b', 7.6, 5.8, 2.45, 27, door_x=0.0, windows=(-2.1, 2.1), chim=(2.0, 0.4)),
        'house_halvard': lambda: house('house_halvard', 7.0, 5.4, 2.4, 26, door_x=1.4, windows=(-1.2,), back_windows=(1.0,), chim=(-1.5, 0.3)),
        'storehouse': storehouse,
        'barn': barn,
        'boathouse': boathouse,
        'stone_a': lambda: standing_stone('stone_a', 0.8, 2.3, 0.38, 1),
        'stone_b': lambda: standing_stone('stone_b', 0.65, 1.8, 0.34, 2),
        'stone_c': lambda: standing_stone('stone_c', 0.95, 2.9, 0.42, 3),
        'skigard': skigard,
        'pier': pier,
        'fish_rack': fish_rack,
        'fire_logs': fire_logs,
    }
    setup_materials()
    for key, fn in specs.items():
        if ONLY and key not in ONLY:
            continue
        bpy.ops.wm.read_factory_settings(use_empty=True)
        for mname in list(MATS):
            pass
        m = fn()
        m.build()
        path = os.path.join(GEN, f'bld_{key}.gltf')
        bpy.ops.export_scene.gltf(filepath=path, export_format='GLTF_SEPARATE', export_texture_dir='bldtex',
                                  export_yup=True, export_apply=True, export_materials='EXPORT', use_selection=False,
                                  export_normals=True, export_texcoords=True)
        out[key] = {'model': f'gen/bld_{key}.gltf', 'boxes': m.boxes, 'hulls': m.hulls, 'turf': m.turf_lines,
                    'anchors': m.anchors, 'interior': getattr(m, 'interior', None), 'model_hull': getattr(m, 'model_hull', False)}
        print('BUILT', key, len(m.boxes), 'boxes', len(m.hulls), 'hulls')
    prev = {}
    jpath = os.path.join(OUT, 'buildings.json')
    if os.path.exists(jpath):
        prev = json.load(open(jpath))
    prev.update(out)
    with open(jpath, 'w') as f:
        json.dump(prev, f, indent=0)


build_all()
