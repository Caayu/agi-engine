// The Northern Valley: generates the ground, the water, the vegetation and the .scene of the game's world.
//   node tools/valley/valley_world.js            (from the repository root)
// Reads assets/valley/tex/trees.json, plants.json (valley_textures.py) and assets/valley/buildings.json
// (valley_buildings.py, when present). Writes assets/valley/gen/*.gltf|.bin, assets/valley/terrain.f32 and
// assets/valley/northern_valley.scene. Deterministic: the same inputs give the same files.
'use strict';
const fs = require('fs'), path = require('path');
const L = require('./valley_lib');
const { fbm, ridged, clamp, sstep, lerp, catmull, distToPolyline, writeGltf, Prim, rng, value2, modelBounds } = L;
const PROPS = require('./valley_props');

const ROOT = path.resolve(__dirname, '..', '..');
const OUT = path.join(ROOT, 'assets', 'valley');
const GEN = path.join(OUT, 'gen');
fs.mkdirSync(GEN, { recursive: true });
const readJson = (f, d) => (fs.existsSync(f) ? JSON.parse(fs.readFileSync(f, 'utf8')) : d);
const TREES = readJson(path.join(OUT, 'tex', 'trees.json'), {});
const PLANTS = readJson(path.join(OUT, 'tex', 'plants.json'), []);
const BUILDINGS = readJson(path.join(OUT, 'buildings.json'), { archetypes: {} });

// ============================================================================ the place
// x east, z north, y up (metres). The player arrives from the south through the forest, comes
// out on a rocky shoulder above the valley and walks down into the village by the lake.
const WATER = -1.0;
const NEAR = { x0: -200, z0: -260, cell: 2.5, nx: 160, nz: 192 }; // the walkable ground (heightfield)
NEAR.x1 = NEAR.x0 + NEAR.cell * NEAR.nx; NEAR.z1 = NEAR.z0 + NEAR.cell * NEAR.nz;

// Paths people have worn for generations (control points, smoothed).
const PATHS = {
  trail: catmull([[-46, -246], [-40, -222], [-26, -200], [-31, -176], [-20, -152], [-6, -130], [6, -110], [14, -92], [17, -80],
                  [12, -70], [3, -62], [9, -52], [4, -42], [1, -30], [2, -16]]),
  street: catmull([[2, -16], [2, -4], [1, 6], [-2, 15], [-5.5, 23.5]]),
  lake: catmull([[1, 8], [14, 11], [28, 14], [42, 18], [52, 21]]),
  farm: catmull([[-1, 13], [-12, 17], [-24, 21], [-28, 23]]),
  smithy: catmull([[2, -5], [-6, -4], [-10.5, -3]]),
  houses: catmull([[2, -3], [10.5, -2.5]]),
  solveig: catmull([[1, 10], [9, 15], [14.5, 18]]),
  store: catmull([[-2, 15], [3, 26], [5.5, 38.5]]),
  ridge: catmull([[-11, 29], [-17, 37], [-22, 50], [-14, 64], [-24, 78], [-18, 94], [-30, 108], [-22, 122], [-26, 136], [-24, 146]]),
};
const PATH_WIDTH = { trail: 1.4, street: 2.2, lake: 1.3, farm: 1.4, smithy: 1.6, houses: 1.1, solveig: 1.0, store: 1.0, ridge: 1.1 };

// Where the land was levelled for a building: centre, half size (along its own axes), yaw.
// Filled from buildings.json when it exists; these are the fallbacks for the first slice.
const PLACES = [
  { id: 'tavern', x: -3, z: 31, yaw: 0, hw: 8.6, hd: 5.6 },
  { id: 'smithy', x: -14.5, z: -3, yaw: -90, hw: 4, hd: 3.2 },
  { id: 'house_family_a', x: 15, z: -2, yaw: 90, hw: 4.8, hd: 3.6 },
  { id: 'house_family_b', x: -20, z: 15, yaw: -90, hw: 4.3, hd: 3.4 },
  { id: 'house_solveig', x: 18, z: 21, yaw: 37, hw: 4.5, hd: 3.5 },
  { id: 'storehouse', x: 6, z: 42, yaw: 10, hw: 2.4, hd: 3.6 },
  { id: 'house_halvard', x: -21, z: 43, yaw: 20, hw: 4, hd: 3.2 },
  { id: 'barn', x: -35, z: 26, yaw: -80, hw: 7, hd: 3.8 },
  { id: 'boathouse', x: 55.5, z: 23, yaw: 90, hw: 3.2, hd: 4.4, fixedY: -0.55 },
];

// ============================================================================ height
function baseHeight(x, z) {
  // Valley floor: a gentle terrace that falls towards the lake in the east.
  let h = 2.0 - 0.035 * (x - 0) + 1.2 * fbm(x / 60, z / 60, 3, 11);
  // South: the forested hill the trail comes down from, with the shoulder at z = -80.
  h += 14 * sstep(-40, -82, z) + 24 * sstep(-95, -240, z);
  // West: the mountain wall, too steep to climb.
  h += 140 * Math.pow(sstep(-95, -215, x), 1.35);
  // ... broken into ledges and buttresses of rock.
  h += 7 * ridged(x / 26, z / 26, 4, 25) * sstep(-95, -140, x);
  // North: the ridge where the old shrine stands.
  // (it falls away east of the village: the lake runs on north into the fjord)
  h += (30 * sstep(72, 175, z) + 30 * sstep(175, 260, z)) * (1 - sstep(40, 95, x));
  // East of the lake: the far shore rises.
  h += 36 * sstep(170, 330, x) * (0.65 + 0.7 * value2(x / 70, z / 70, 31));
  // Ground detail: rolling, then lumps and hollows.
  const hill = sstep(-50, -120, z) + sstep(80, 140, z) + sstep(-80, -150, x);
  h += 2.2 * fbm(x / 34, z / 34, 4, 3) * (0.5 + hill) + 0.45 * fbm(x / 9, z / 9, 3, 7);
  // Rocky knobs on the hills.
  h += 3.5 * Math.max(0, ridged(x / 45, z / 45, 3, 21) - 0.55) * hill;
  // The lake basin.
  const d = 1 - ((x - 122) / 68) ** 2 - ((z - 40) / 175) ** 2;
  if (d > -0.25) h = lerp(h, Math.min(h, WATER - 7.5 * sstep(0, 0.4, d) + 0.4), sstep(-0.25, 0.05, d));
  return h;
}

// Mountains beyond the walkable ground: nothing inside it, rising with the distance from it.
function outside(x, z) {
  const dx = Math.max(NEAR.x0 - x, 0, x - NEAR.x1), dz = Math.max(NEAR.z0 - z, 0, z - NEAR.z1);
  return Math.hypot(dx, dz);
}
function farHeight(x, z) {
  let h = baseHeight(x, z);
  const r = outside(x, z);
  if (r <= 0) return h;
  // The fjord goes on to the north-east: the mountains stand back from it.
  const fjord = Math.abs((x - 132) * 0.55 - (z - 300) * 0.83) ; // distance from a NE line
  const open = sstep(40, 260, fjord);
  const amp = Math.pow(sstep(0, 520, r), 1.1) * 520 * (0.35 + 0.65 * open);
  h += amp * (0.55 * ridged(x / 260, z / 260, 5, 41) + 0.45 * (fbm(x / 180, z / 180, 4, 43) * 0.5 + 0.5));
  if (open < 0.5 && r > 0) h = lerp(Math.min(h, WATER - 6), h, sstep(0.15, 0.5, open)); // the fjord's water
  return h;
}

// Pads and paths shape the near ground.
const pathLines = Object.entries(PATHS);
function pathInfo(x, z) {
  let best = 1e9, which = null;
  for (const [name, pl] of pathLines) {
    const [d] = distToPolyline(x, z, pl);
    const e = d - PATH_WIDTH[name];
    if (e < best) { best = e; which = name; }
  }
  return [best, which];
}
function padWeight(x, z, p, margin = 4) {
  const a = -p.yaw * Math.PI / 180, c = Math.cos(a), s = Math.sin(a);
  const lx = (x - p.x) * c + (z - p.z) * s, lz = -(x - p.x) * s + (z - p.z) * c;
  const ex = Math.max(Math.abs(lx) - p.hw, 0), ez = Math.max(Math.abs(lz) - p.hd, 0);
  return 1 - sstep(0, margin, Math.hypot(ex, ez));
}
for (const p of PLACES) p.y = p.fixedY !== undefined ? p.fixedY : baseHeight(p.x, p.z);
// A point of a building's model space in the world (engine yaw: +z turns towards +x).
function placeToWorld(p, v) {
  const a = p.yaw * Math.PI / 180, c = Math.cos(a), s = Math.sin(a);
  return [p.x + v[0] * c + v[2] * s, p.y + v[1], p.z - v[0] * s + v[2] * c];
}
function nearHeight(x, z) {
  let h = baseHeight(x, z);
  for (const p of PLACES) { const w = padWeight(x, z, p); if (w > 0) h = lerp(h, p.y, w); }
  const [e] = pathInfo(x, z);
  if (e < 2.5) h -= 0.12 * (1 - sstep(-1.5, 2.5, e)); // worn into the ground
  return h;
}

// ============================================================================ grid
const NX = NEAR.nx, NZ = NEAR.nz, CELL = NEAR.cell;
const H = new Float32Array((NX + 1) * (NZ + 1));
for (let iz = 0; iz <= NZ; ++iz) for (let ix = 0; ix <= NX; ++ix) H[iz * (NX + 1) + ix] = nearHeight(NEAR.x0 + ix * CELL, NEAR.z0 + iz * CELL);
// Smooth the paths' cross section a little (feet flatten it).
fs.writeFileSync(path.join(OUT, 'terrain.f32'), Buffer.from(H.buffer));
const hAt = (ix, iz) => H[clamp(iz, 0, NZ) * (NX + 1) + clamp(ix, 0, NX)];
// The solid surface (upper hull of each cell): the larger of the two splits, as SceneHeightfieldDesc::heightAt.
function groundAt(x, z) {
  const gx = clamp((x - NEAR.x0) / CELL, 0, NX - 1e-4), gz = clamp((z - NEAR.z0) / CELL, 0, NZ - 1e-4);
  const ix = Math.floor(gx), iz = Math.floor(gz), fx = gx - ix, fz = gz - iz;
  const h00 = hAt(ix, iz), h10 = hAt(ix + 1, iz), h01 = hAt(ix, iz + 1), h11 = hAt(ix + 1, iz + 1);
  const a = fx + fz <= 1 ? h00 + (h10 - h00) * fx + (h01 - h00) * fz : h11 + (h01 - h11) * (1 - fx) + (h10 - h11) * (1 - fz);
  const b = fx >= fz ? h00 + (h10 - h00) * fx + (h11 - h10) * fz : h00 + (h01 - h00) * fz + (h11 - h01) * fx;
  return Math.max(a, b);
}
function slopeAt(x, z) {
  const e = 1.25;
  const dx = (groundAt(x + e, z) - groundAt(x - e, z)) / (2 * e), dz = (groundAt(x, z + e) - groundAt(x, z - e)) / (2 * e);
  return Math.atan(Math.hypot(dx, dz)) * 180 / Math.PI;
}
const insideNear = (x, z, m = 0) => x > NEAR.x0 + m && x < NEAR.x1 - m && z > NEAR.z0 + m && z < NEAR.z1 - m;

// ============================================================================ masks
function lakeShore(x, z) { return groundAt(x, z) < WATER + 0.6; }
function clearing(x, z) {
  // The overlook: the view from the shoulder to the village stays open.
  const ox = 17, oz = -80;
  const dx = x - ox, dz = z - oz, d = Math.hypot(dx, dz);
  const ang = Math.atan2(dx, dz) * 180 / Math.PI; // 0 = north
  if (d > 6 && d < 75 && ang > -25 && ang < 70 && z > -84) return true;
  if (Math.hypot(x - 17, z + 82) < 9) return true; // the rock of the shoulder itself
  if (Math.hypot(x + 24, z - 146) < 14) return true; // the shrine
  return false;
}
function villageArea(x, z) {
  return x > -60 && x < 70 && z > -38 && z < 72;
}
function forestDensity(x, z) {
  if (!insideNear(x, z, 4)) return 0;
  if (lakeShore(x, z) || clearing(x, z)) return 0;
  for (const p of PLACES) if (padWeight(x, z, p, 7) > 0) return 0;
  const [e, which] = pathInfo(x, z);
  if (e < 1.6) return 0;
  const s = slopeAt(x, z);
  // Light comes down where the trail runs and where the walk begins: the canopy opens a little.
  const open = (which === 'trail' ? 1 - 0.45 * (1 - sstep(1.6, 7, e)) : 1) * (1 - 0.5 * (1 - sstep(10, 45, Math.hypot(x + 45, z + 243))));
  if (s > 36) return 0;
  const n = value2(x / 38, z / 38, 5) * 0.6 + value2(x / 11, z / 11, 6) * 0.4;
  let d = 0;
  if (z < -52) d = 0.85;                                     // the south hill
  else if (z > 70) d = 0.8;                                  // the ridge
  else if (x < -62) d = 0.75;                                // the foot of the west wall
  else if (villageArea(x, z)) d = n > 0.72 ? 0.25 : 0;       // a few trees among the houses
  else d = n > 0.5 ? 0.55 : 0.12;                            // groves in the meadows
  return d * open * (0.55 + 0.6 * n) * (1 - sstep(26, 36, s));
}

// ============================================================================ near terrain mesh
const near = { chunk: 40, prims: [] };
const nearMat = { name: 'ground_near', image: '../tex/ground_near.jpg', mode: 'OPAQUE' };
function splatNear(x, z, h, nrm) {
  const slope = Math.acos(clamp(nrm[1], -1, 1)) * 180 / Math.PI;
  let rock = sstep(30, 40, slope) + 0.6 * sstep(0.62, 0.78, value2(x / 7, z / 7, 9)) * sstep(14, 26, slope);
  const fd = forestDensity(x, z);
  let forest = sstep(0.05, 0.45, fd) * (0.75 + 0.25 * value2(x / 5, z / 5, 12));
  const [e] = pathInfo(x, z);
  let dirt = 1 - sstep(-0.9, 0.9, e + 0.6 * (value2(x / 2.3, z / 2.3, 13) - 0.5));
  if (lakeShore(x, z)) dirt = Math.max(dirt, 0.55);
  let grass = 1;
  rock = clamp(rock, 0, 1); dirt = clamp(dirt, 0, 1) * (1 - rock * 0.7);
  forest = forest * (1 - dirt) * (1 - rock);
  grass = Math.max(0, 1 - rock - dirt - forest);
  return [grass, forest, dirt, rock];
}
function normalAt(x, z) {
  const e = CELL;
  const dx = (groundAt(x + e, z) - groundAt(x - e, z)) / (2 * e), dz = (groundAt(x, z + e) - groundAt(x, z - e)) / (2 * e);
  const l = Math.hypot(dx, 1, dz); return [-dx / l, 1 / l, -dz / l];
}
const nearChunks = [];
{
  const per = Math.round(near.chunk / CELL);
  for (let cz = 0; cz < NZ; cz += per) for (let cx = 0; cx < NX; cx += per) {
    const prim = new Prim(nearMat);
    const ox = NEAR.x0 + cx * CELL, oz = NEAR.z0 + cz * CELL;
    const ix1 = Math.min(cx + per, NX), iz1 = Math.min(cz + per, NZ);
    const vid = new Map();
    const vert = (ix, iz, drop = 0) => {
      const key = ix * 100000 + iz * 2 + (drop ? 1 : 0);
      if (vid.has(key)) return vid.get(key);
      const x = NEAR.x0 + ix * CELL, z = NEAR.z0 + iz * CELL, h = hAt(ix, iz) - drop;
      const n = normalAt(x, z);
      const w = splatNear(x, z, h, n);
      const v = prim.vertex([x - ox, h, z - oz], n, [x / 4, z / 4], w);
      vid.set(key, v); return v;
    };
    for (let iz = cz; iz < iz1; ++iz) for (let ix = cx; ix < ix1; ++ix) {
      const a = vert(ix, iz), b = vert(ix + 1, iz), c = vert(ix + 1, iz + 1), d = vert(ix, iz + 1);
      const h00 = hAt(ix, iz), h10 = hAt(ix + 1, iz), h11 = hAt(ix + 1, iz + 1), h01 = hAt(ix, iz + 1);
      // Split along the diagonal that makes the cell convex (the upper hull: what the physics sees).
      if (h00 + h11 >= h10 + h01) { prim.indices.push(a, d, c, a, c, b); } else { prim.indices.push(a, d, b, b, d, c); }
    }
    // Skirts on the outer border of the walkable ground (they meet the far terrain under them).
    const skirt = (i0, j0, i1, j1) => { const a = vert(i0, j0), b = vert(i1, j1), c = vert(i1, j1, 6), d = vert(i0, j0, 6); prim.indices.push(a, b, c, a, c, d, a, c, b, a, d, c); };
    if (cz === 0) for (let ix = cx; ix < ix1; ++ix) skirt(ix, 0, ix + 1, 0);
    if (iz1 === NZ) for (let ix = cx; ix < ix1; ++ix) skirt(ix, NZ, ix + 1, NZ);
    if (cx === 0) for (let iz = cz; iz < iz1; ++iz) skirt(0, iz, 0, iz + 1);
    if (ix1 === NX) for (let iz = cz; iz < iz1; ++iz) skirt(NX, iz, NX, iz + 1);
    const name = `ground_${cx}_${cz}`;
    writeGltf(path.join(GEN, name + '.gltf'), [{ name, primitives: [prim] }]);
    nearChunks.push({ name, x: ox, z: oz });
  }
}

// ============================================================================ far terrain (mountains, the fjord)
const farChunks = [];
{
  const FAR = 2400, FC = 16, CH = 480;
  const farMat = { name: 'ground_far', image: '../tex/ground_far.jpg', mode: 'OPAQUE' };
  const fh = (x, z) => (insideNear(x, z, -1) ? Math.min(farHeight(x, z), insideNear(x, z, 2) ? groundAtSafe(x, z) - 4 : 1e9) : farHeight(x, z));
  function groundAtSafe(x, z) { return insideNear(x, z) ? groundAt(x, z) : farHeight(x, z); }
  const fnormal = (x, z) => { const e = FC; const dx = (fh(x + e, z) - fh(x - e, z)) / (2 * e), dz = (fh(x, z + e) - fh(x, z - e)) / (2 * e); const l = Math.hypot(dx, 1, dz); return [-dx / l, 1 / l, -dz / l]; };
  for (let cz = -FAR / 2; cz < FAR / 2; cz += CH) for (let cx = -FAR / 2; cx < FAR / 2; cx += CH) {
    const prim = new Prim(farMat);
    const n = CH / FC;
    for (let j = 0; j <= n; ++j) for (let i = 0; i <= n; ++i) {
      const x = cx + i * FC, z = cz + j * FC, h = fh(x, z), nr = fnormal(x, z);
      const slope = Math.acos(nr[1]) * 180 / Math.PI;
      const snow = sstep(175, 245, h + 40 * (value2(x / 90, z / 90, 51) - 0.5)) * (1 - sstep(40, 55, slope));
      const rock = Math.max(sstep(24, 36, slope), sstep(170, 240, h)) * (1 - snow);
      const forest = (1 - rock - snow) * sstep(0, 25, h) * (1 - sstep(120, 170, h)) * (0.6 + 0.4 * value2(x / 60, z / 60, 52));
      const grass = Math.max(0, 1 - rock - snow - forest);
      prim.vertex([x - cx, h, z - cz], nr, [x / 40, z / 40], [grass, forest, rock, snow]);
    }
    for (let j = 0; j < n; ++j) for (let i = 0; i < n; ++i) {
      const a = j * (n + 1) + i, b = a + 1, c = a + n + 2, d = a + n + 1;
      prim.indices.push(a, d, c, a, c, b);
    }
    const name = `far_${(cx + FAR / 2) / CH}_${(cz + FAR / 2) / CH}`;
    writeGltf(path.join(GEN, name + '.gltf'), [{ name, primitives: [prim] }]);
    farChunks.push({ name, x: cx, z: cz });
  }
}

// ============================================================================ water and sky
{
  const water = new Prim({ name: 'lake', mode: 'OPAQUE', color: [0.16, 0.21, 0.22, 1] });
  const S = 2400, n = 24;
  for (let j = 0; j <= n; ++j) for (let i = 0; i <= n; ++i) {
    const x = -S / 2 + i * S / n, z = -S / 2 + j * S / n;
    water.vertex([x, 0, z], [0, 1, 0], [x / 30, z / 30], [1, 1, 1, 1]);
  }
  for (let j = 0; j < n; ++j) for (let i = 0; i < n; ++i) { const a = j * (n + 1) + i; water.indices.push(a, a + n + 1, a + n + 2, a, a + n + 2, a + 1); }
  writeGltf(path.join(GEN, 'water.gltf'), [{ name: 'water', primitives: [water] }]);

  // The sky dome: u = 0.5 + (atan2(x, z) - rotation) / 2 pi, v = elevation mapped onto the panorama (v_max at -5 deg).
  const sky = new Prim({ name: 'sky', image: '../tex/sky.jpg', mode: 'OPAQUE' });
  const R = 1500, seg = 96, rings = 24, vMax = 0.527587890625, rot = SKY_ROTATION_DEG() * Math.PI / 180;
  for (let r = 0; r <= rings; ++r) {
    const el = (90 - r * (95 / rings)) * Math.PI / 180;      // 90 .. -5 degrees
    const vPano = 0.5 - el / Math.PI;                         // panorama v (0 zenith, 0.5 horizon)
    for (let s = 0; s <= seg; ++s) {
      const az = (s / seg) * 2 * Math.PI - Math.PI;           // -pi .. pi, the panorama's own azimuth
      const world = az + rot;
      const d = [Math.sin(world) * Math.cos(el), Math.sin(el), Math.cos(world) * Math.cos(el)];
      sky.vertex([d[0] * R, d[1] * R, d[2] * R], [-d[0], -d[1], -d[2]], [s / seg, vPano / vMax], [1, 1, 1, 1]);
    }
  }
  for (let r = 0; r < rings; ++r) for (let s = 0; s < seg; ++s) {
    const a = r * (seg + 1) + s, b = a + 1, c = a + seg + 2, d = a + seg + 1;
    sky.indices.push(a, b, c, a, c, d); // seen from inside
  }
  writeGltf(path.join(GEN, 'sky.gltf'), [{ name: 'sky', primitives: [sky] }]);
}
function SKY_ROTATION_DEG() { return -150; } // the panorama's sun (azimuth 38) goes to the west-south-west

// ============================================================================ trees
const treeNames = Object.keys(TREES).sort(); // tree_fir_0..2, tree_pine_0..2
const trees = []; // {x, z, y, s, yaw, kind}
{
  const r = rng(1234);
  const STEP = 3.1;
  for (let z = NEAR.z0 + 4; z < NEAR.z1 - 4; z += STEP) for (let x = NEAR.x0 + 4; x < NEAR.x1 - 4; x += STEP) {
    const jx = x + (r() - 0.5) * STEP * 0.9, jz = z + (r() - 0.5) * STEP * 0.9;
    const d = forestDensity(jx, jz);
    if (r() > d * 0.52) continue;
    // keep 2.4 m between trunks
    if (trees.some(t => Math.abs(t.x - jx) < 2.4 && Math.abs(t.z - jz) < 2.4 && Math.hypot(t.x - jx, t.z - jz) < 2.4)) continue;
    const pine = value2(jx / 50, jz / 50, 77) > 0.62 || (jz > 70 && r() < 0.35);
    const kinds = treeNames.filter(n => n.includes(pine ? 'pine' : 'fir'));
    if (!kinds.length) continue;
    const kind = kinds[Math.floor(r() * kinds.length)];
    const s = 0.62 + 0.55 * r() * r() + (d > 0.6 ? 0.15 : 0);
    trees.push({ x: jx, z: jz, y: groundAt(jx, jz), s, yaw: r() * 360, kind });
  }
  // Young spruce under and between the old ones (branches down to the ground).
  for (let z = NEAR.z0 + 4; z < NEAR.z1 - 4; z += 3.7) for (let x = NEAR.x0 + 4; x < NEAR.x1 - 4; x += 3.7) {
    const jx = x + (r() - 0.5) * 3.3, jz = z + (r() - 0.5) * 3.3;
    const d = forestDensity(jx, jz);
    if (r() > d * 0.38) continue;
    if (trees.some(t => Math.abs(t.x - jx) < 1.8 && Math.abs(t.z - jz) < 1.8)) continue;
    const kind = treeNames.filter(n => n.includes('fir'))[Math.floor(r() * 3)];
    trees.push({ x: jx, z: jz, y: groundAt(jx, jz), s: 0.22 + 0.3 * r(), yaw: r() * 360, kind, young: true });
  }
  // The framing trees of the overlook and the old lone pine of the village yard.
  trees.push({ x: 9.5, z: -76, y: groundAt(9.5, -76), s: 1.05, yaw: 40, kind: treeNames.find(n => n.includes('fir')) });
  trees.push({ x: 27, z: -74, y: groundAt(27, -74), s: 0.95, yaw: 200, kind: treeNames.find(n => n.includes('fir')) });
  trees.push({ x: 7, z: 19, y: groundAt(7, 19), s: 1.0, yaw: 10, kind: treeNames.find(n => n.includes('pine')) }); // the yard's old pine
}

function treeCards(prim, t, info, cards, local) {
  // `cards` views (0, 45, 90, 135 deg; 2 cards = 0 and 90): each a plane through the trunk.
  const w = info.view_w_m * t.s, h = info.view_h_m * t.s, base = info.base_offset_m * t.s;
  const views = cards === 4 ? [0, 1, 2, 3] : [0, 2];
  const yaw = t.yaw * Math.PI / 180;
  for (const k of views) {
    const a = k * Math.PI / 4 + yaw;
    const ax = [Math.cos(a), 0, -Math.sin(a)]; // the view's right, in the world
    const u0 = k / 4, u1 = (k + 1) / 4;
    const y0 = t.y + base, y1 = y0 + h;
    const px = t.x - local[0], pz = t.z - local[1];
    const nL = [-ax[0] * 0.85, 0.32, -ax[2] * 0.85], nR = [ax[0] * 0.85, 0.32, ax[2] * 0.85];
    const reachTop = (h * 0.55) / 20;
    const v0 = prim.vertex([px - ax[0] * w / 2, y0, pz - ax[2] * w / 2], nL, [u0, 1], [1, 1, 1, (w * 0.25) / 20]);
    const v1 = prim.vertex([px + ax[0] * w / 2, y0, pz + ax[2] * w / 2], nR, [u1, 1], [1, 1, 1, (w * 0.25) / 20]);
    const v2 = prim.vertex([px + ax[0] * w / 2, y1, pz + ax[2] * w / 2], nR, [u1, 0], [1, 1, 1, reachTop]);
    const v3 = prim.vertex([px - ax[0] * w / 2, y1, pz - ax[2] * w / 2], nL, [u0, 0], [1, 1, 1, reachTop]);
    prim.indices.push(v0, v1, v2, v0, v2, v3);
  }
}

const treeChunks = [];
{
  const CH = 48;
  const byChunk = new Map();
  for (const t of trees) {
    const key = `${Math.floor(t.x / CH)}_${Math.floor(t.z / CH)}`;
    if (!byChunk.has(key)) byChunk.set(key, []);
    byChunk.get(key).push(t);
  }
  for (const [key, list] of byChunk) {
    const [ix, iz] = key.split('_').map(Number);
    const ox = ix * CH, oz = iz * CH;
    const prims = new Map();
    for (const t of list) {
      if (!prims.has(t.kind)) prims.set(t.kind, new Prim({ name: t.kind, image: `../tex/${t.kind}`, mode: 'MASK', doubleSided: true }));
      treeCards(prims.get(t.kind), t, TREES[t.kind], 4, [ox, oz]);
    }
    const name = `trees_${key.replace('-', 'm').replace('-', 'm')}`;
    writeGltf(path.join(GEN, name + '.gltf'), [{ name, primitives: [...prims.values()] }]);
    treeChunks.push({ name, x: ox, z: oz, trees: list });
  }
}

// Distant forest on the far slopes: two cards per tree.
const farTreeChunks = [];
{
  const r = rng(99);
  const CH = 400, list = new Map();
  for (let i = 0; i < 26000; ++i) {
    const x = -1150 + r() * 2300, z = -1150 + r() * 2300;
    if (insideNear(x, z, -6)) continue;
    const h = farHeight(x, z);
    if (h < WATER + 1 || h > 150 + 40 * value2(x / 80, z / 80, 61)) continue;
    const e = 6, s = Math.atan(Math.hypot(farHeight(x + e, z) - farHeight(x - e, z), farHeight(x, z + e) - farHeight(x, z - e)) / (2 * e)) * 180 / Math.PI;
    if (s > 27) continue;
    if (value2(x / 120, z / 120, 62) < 0.32) continue;
    const kinds = treeNames.filter(n => n.includes(value2(x / 150, z / 150, 63) > 0.6 ? 'pine' : 'fir'));
    const t = { x, z, y: h - 0.5, s: 0.7 + 0.5 * r(), yaw: r() * 360, kind: kinds[Math.floor(r() * kinds.length)] };
    const key = `${Math.floor(x / CH)}_${Math.floor(z / CH)}`;
    if (!list.has(key)) list.set(key, []);
    list.get(key).push(t);
  }
  for (const [key, ts] of list) {
    const [ix, iz] = key.split('_').map(Number);
    const ox = ix * CH, oz = iz * CH;
    const prims = new Map();
    for (const t of ts) {
      if (!prims.has(t.kind)) prims.set(t.kind, new Prim({ name: t.kind, image: `../tex/${t.kind}`, mode: 'MASK', doubleSided: true }));
      treeCards(prims.get(t.kind), t, TREES[t.kind], 2, [ox, oz]);
    }
    const name = `fartrees_${key.replace(/-/g, 'm')}`;
    writeGltf(path.join(GEN, name + '.gltf'), [{ name, primitives: [...prims.values()] }]);
    farTreeChunks.push({ name, x: ox, z: oz });
  }
}

// ============================================================================ ground plants (grass, ferns)
const plantChunks = [];
{
  const grassCells = PLANTS.filter(p => p.row === 0), lowCells = PLANTS.filter(p => p.row === 1);
  const r = rng(555);
  const CH = 32;
  const chunks = new Map();
  const add = (x, z, cellList, scale) => {
    const key = `${Math.floor(x / CH)}_${Math.floor(z / CH)}`;
    if (!chunks.has(key)) chunks.set(key, []);
    chunks.get(key).push({ x, z, y: groundAt(x, z), cell: cellList[Math.floor(r() * cellList.length)], s: scale, yaw: r() * Math.PI });
  };
  if (PLANTS.length) {
    // Random positions (no grid), as many as the densest ground needs, kept by a density map.
    const area = (NEAR.x1 - NEAR.x0 - 6) * (NEAR.z1 - NEAR.z0 - 6);
    const tries = Math.round(area * 0.9);
    for (let i = 0; i < tries; ++i) {
      const jx = NEAR.x0 + 3 + r() * (NEAR.x1 - NEAR.x0 - 6), jz = NEAR.z0 + 3 + r() * (NEAR.z1 - NEAR.z0 - 6);
      const gy = groundAt(jx, jz);
      if (gy < WATER + 0.25) continue;
      let blocked = false;
      for (const p of PLACES) if (padWeight(jx, jz, p, 0.4) > 0.5) { blocked = true; break; }
      if (blocked) continue;
      const n = normalAt(jx, jz), w = splatNear(jx, jz, 0, n);
      const [e] = pathInfo(jx, jz);
      // lush along the edges of paths and walls and around the village, thin in open meadow far away
      const edge = e > -0.2 && e < 2.2 ? 0.55 : 0;
      const village = villageArea(jx, jz) ? 0.35 : 0;
      const patch = value2(jx / 7, jz / 7, 71);
      const clump = value2(jx / 2.2, jz / 2.2, 73);
      const g = w[0] * (0.04 + 0.7 * patch * patch * patch + edge + village) * (0.35 + 1.3 * clump * clump);
      if (r() < g) add(jx, jz, grassCells, 1.0 + 0.7 * r());
      if (w[1] > 0.3 && r() < w[1] * 0.06 * value2(jx / 9, jz / 9, 72) * 2) add(jx, jz, lowCells, 0.8 + 0.6 * r());
    }
  }
  // Turf roofs: grass hangs over their eaves and stands on their ridges.
  for (const p of PLACES) {
    const b = BUILDINGS[p.id];
    if (!b || !b.turf) continue;
    for (const [a0, a1] of b.turf) {
      const len = Math.hypot(a1[0] - a0[0], a1[2] - a0[2]);
      for (let d = 0.2; d < len - 0.1; d += 0.32) {
        const t = d / len, v = [a0[0] + (a1[0] - a0[0]) * t, a0[1] - 0.06, a0[2] + (a1[2] - a0[2]) * t];
        const w = placeToWorld(p, v);
        const key = `${Math.floor(w[0] / CH)}_${Math.floor(w[2] / CH)}`;
        if (!chunks.has(key)) chunks.set(key, []);
        chunks.get(key).push({ x: w[0], z: w[2], y: w[1], cell: grassCells[Math.floor(r() * grassCells.length)], s: 0.55 + 0.35 * r(), yaw: r() * Math.PI });
      }
    }
  }
  for (const [key, list] of chunks) {
    const [ix, iz] = key.split('_').map(Number);
    const ox = ix * CH, oz = iz * CH;
    const prim = new Prim({ name: 'plants', image: '../tex/plants.png', mode: 'MASK', doubleSided: true });
    for (const p of list) {
      const c = p.cell, w = c.span_w_m * p.s, h = c.span_h_m * p.s;
      for (const turn of [0, Math.PI / 2]) {
        const a = p.yaw + turn, ax = [Math.cos(a), 0, Math.sin(a)];
        const px = p.x - ox, pz = p.z - oz, y0 = p.y - 0.04, y1 = y0 + h;
        const vTop = c.row === 0 ? 0 : 0.5, vBot = c.row === 0 ? 0.5 : 1;
        const up = [0, 1, 0];
        const sway = h / 20;
        const a0 = prim.vertex([px - ax[0] * w / 2, y0, pz - ax[2] * w / 2], up, [c.u0, vBot], [1, 1, 1, 0]);
        const a1 = prim.vertex([px + ax[0] * w / 2, y0, pz + ax[2] * w / 2], up, [c.u1, vBot], [1, 1, 1, 0]);
        const a2 = prim.vertex([px + ax[0] * w / 2, y1, pz + ax[2] * w / 2], up, [c.u1, vTop], [1, 1, 1, sway]);
        const a3 = prim.vertex([px - ax[0] * w / 2, y1, pz - ax[2] * w / 2], up, [c.u0, vTop], [1, 1, 1, sway]);
        prim.indices.push(a0, a1, a2, a0, a2, a3);
      }
    }
    const name = `plants_${key.replace(/-/g, 'm')}`;
    writeGltf(path.join(GEN, name + '.gltf'), [{ name, primitives: [prim] }]);
    plantChunks.push({ name, x: ox, z: oz });
  }
}

// ============================================================================ the scene file
const f2 = v => (Math.abs(v) < 1e-6 ? '0' : v.toFixed(3).replace(/\.?0+$/, ''));
const lines = [];
const L_ = s => lines.push(s);
L_('# ============================================================================');
L_('# AGI Engine - The Northern Valley (game world). GENERATED by tools/valley/valley_world.js:');
L_('# edit the generator (or the hand-placed parts it includes), not this file.');
L_('# ============================================================================');
L_('');
const sunAz = (38 + SKY_ROTATION_DEG()) * Math.PI / 180, sunEl = 24 * Math.PI / 180;
const toSun = [Math.sin(sunAz) * Math.cos(sunEl), Math.sin(sunEl), Math.cos(sunAz) * Math.cos(sunEl)];
L_('spawn -45.2 ' + f2(groundAt(-45.2, -243) + 0.05) + ' -243 12 2');
L_(`sun ${f2(-toSun[0])} ${f2(-toSun[1])} ${f2(-toSun[2])} 1.00 0.82 0.62 2.1 90.0 140.0`);
L_('ambient 0.56 0.64 0.78 0.38 0.35 0.26 0.86');
L_('fog 0.64 0.69 0.75 260.0 1900.0');
L_('fog_height 0.0020 0.035 -1.0 0.5');
L_('wind 1.0 0.85 0.5');
L_('');
L_(`heightfield terrain_valley terrain.f32 ${NEAR.x0} ${NEAR.z0} ${NEAR.cell} ${NEAR.nx} ${NEAR.nz} stone`);
// The edge of what can be walked: beyond it the land is only drawn. Deep in the forest and up the
// slopes, where nothing invites the walker, an invisible wall stops whoever gets there.
{
  const m = 4, H = 260, cx = (NEAR.x0 + NEAR.x1) / 2, cz = (NEAR.z0 + NEAR.z1) / 2;
  const hx = (NEAR.x1 - NEAR.x0) / 2, hz = (NEAR.z1 - NEAR.z0) / 2;
  L_(`collider_box world_edge static ${f2(cx)} ${H / 2 - 20} ${f2(NEAR.z0 + m)} ${f2(hx)} ${H / 2} 0.5`);
  L_(`collider_box world_edge static ${f2(cx)} ${H / 2 - 20} ${f2(NEAR.z1 - m)} ${f2(hx)} ${H / 2} 0.5`);
  L_(`collider_box world_edge static ${f2(NEAR.x0 + m)} ${H / 2 - 20} ${f2(cz)} 0.5 ${H / 2} ${f2(hz)}`);
  L_(`collider_box world_edge static ${f2(NEAR.x1 - m)} ${H / 2 - 20} ${f2(cz)} 0.5 ${H / 2} ${f2(hz)}`);
}
// Nobody swims here: past waist-deep water the lake stops the walker (an invisible edge, under the
// surface and a little above it; the landing stays open).
{
  const S = 5;
  for (let z = NEAR.z0 + S / 2; z < NEAR.z1; z += S) for (let x = NEAR.x0 + S / 2; x < NEAR.x1; x += S) {
    const deep = [[0, 0], [-S / 2, -S / 2], [S / 2, -S / 2], [-S / 2, S / 2], [S / 2, S / 2]].every(([dx, dz]) => groundAt(x + dx, z + dz) < WATER - 0.85);
    if (!deep) continue;
    if (x > 53 && x < 69 && Math.abs(z - 18.2) < 3.5) continue; // the landing
    const bottom = groundAt(x, z) - 0.5, top = WATER + 1.4;
    L_(`collider_box lake_edge static ${f2(x)} ${f2((bottom + top) / 2)} ${f2(z)} ${S / 2} ${f2((top - bottom) / 2)} ${S / 2}`);
  }
}
L_('');
L_('# Sky, water, far land');
L_('archetype sky gen/sky.gltf');
L_('archetype_shadow sky 0');
L_('archetype_shading sky sky 1.0');
L_('object sky_dome sky decor 0 0 0 0 0 0 1 1 1');
L_('archetype water gen/water.gltf');
L_('archetype_shadow water 0');
L_(`object lake_surface water decor 0 ${WATER} 0 0 0 0 1 1 1`);
for (const c of farChunks) {
  L_(`archetype ${c.name} gen/${c.name}.gltf`); L_(`archetype_shadow ${c.name} 0`); L_(`archetype_shading ${c.name} splat 1.0 0.13`);
  L_(`object ${c.name} ${c.name} decor ${f2(c.x)} 0 ${f2(c.z)} 0 0 0 1 1 1`);
}
L_('');
L_('# The walkable ground (drawn; solid as the heightfield above)');
for (const c of nearChunks) {
  L_(`archetype ${c.name} gen/${c.name}.gltf`); L_(`archetype_shadow ${c.name} 0`); L_(`archetype_shading ${c.name} splat 1.0 0.21`);
  L_(`object ${c.name} ${c.name} decor ${f2(c.x)} 0 ${f2(c.z)} 0 0 0 1 1 1`);
}
L_('');
L_('# Forest: radial cards of real conifer models; trunks are solid');
for (const c of treeChunks) {
  L_(`archetype ${c.name} gen/${c.name}.gltf`); L_(`archetype_shading ${c.name} foliage`); L_(`archetype_wind ${c.name} 0.012`); L_(`archetype_tint ${c.name} 1.0 1.03 1.0 1`);
  // The trunk: a square post inside the round trunk drawn (its half side is 0.8 of the radius).
  for (const t of c.trees) {
    const info = TREES[t.kind]; const r0 = Math.max(0.14, 0.024 * info.height * t.s * 0.5);
    L_(`collider_box tree_trunk static ${f2(t.x)} ${f2(t.y + 1.1)} ${f2(t.z)} ${f2(r0 * 0.8)} 1.5 ${f2(r0 * 0.8)} ${f2(t.yaw % 90)} 0 0 wood`);
  }
  L_(`object ${c.name} ${c.name} decor ${f2(c.x)} 0 ${f2(c.z)} 0 0 0 1 1 1`);
}
for (const c of farTreeChunks) {
  L_(`archetype ${c.name} gen/${c.name}.gltf`); L_(`archetype_shadow ${c.name} 0`); L_(`archetype_shading ${c.name} foliage`); L_(`archetype_tint ${c.name} 0.98 1.02 1.0 1`);
  L_(`object ${c.name} ${c.name} decor ${f2(c.x)} 0 ${f2(c.z)} 0 0 0 1 1 1`);
}
L_('');
L_('# Grass, ferns and nettles');
for (const c of plantChunks) {
  L_(`archetype ${c.name} gen/${c.name}.gltf`); L_(`archetype_shadow ${c.name} 0`); L_(`archetype_shading ${c.name} foliage`); L_(`archetype_wind ${c.name} 0.09`);
  L_(`object ${c.name} ${c.name} decor ${f2(c.x)} 0 ${f2(c.z)} 0 0 0 1 1 1`);
}
L_('');
L_('# Buildings (tools/valley/valley_buildings.py): what is drawn of them is what is solid');
for (const p of PLACES) {
  const b = BUILDINGS[p.id];
  if (!b) continue;
  const id = 'bld_' + p.id;
  L_(`archetype ${id} ${b.model}`);
  for (const bx of b.boxes) L_(`archetype_box ${id} ${bx.c.map(f2).join(' ')} ${bx.h.map(f2).join(' ')} ${bx.r.map(f2).join(' ')}`);
  for (const h of b.hulls) L_(`archetype_hull ${id} ${h.map(q => q.map(f2).join(' ')).join('  ')}`);
  L_(`object ${p.id} ${id} static ${f2(p.x)} ${f2(p.y)} ${f2(p.z)} ${f2(p.yaw)} 0 0 1 1 1 wood`);
  if (b.anchors && b.anchors.hearth) {
    const h = placeToWorld(p, b.anchors.hearth);
    L_(`point_light ${f2(h[0])} ${f2(h[1] + 0.6)} ${f2(h[2])} 1.0 0.58 0.26 7.5 16.0`);
  }
  if (b.anchors && b.anchors.embers) {
    const h = placeToWorld(p, b.anchors.embers);
    L_(`point_light ${f2(h[0])} ${f2(h[1] + 0.35)} ${f2(h[2])} 1.0 0.45 0.18 3.2 6.5`);
  }
}
L_('');
// ---------------------------------------------------------------------------- what people keep
{
  // Euler as the engine's Quat::fromEuler (yaw about y, pitch about x, roll about z; R = Ry Rx Rz).
  const rotM = (yaw, pitch, roll) => {
    const [a, b, c] = [yaw, pitch, roll].map(d => d * Math.PI / 180);
    const Ry = [[Math.cos(a), 0, Math.sin(a)], [0, 1, 0], [-Math.sin(a), 0, Math.cos(a)]];
    const Rx = [[1, 0, 0], [0, Math.cos(b), -Math.sin(b)], [0, Math.sin(b), Math.cos(b)]];
    const Rz = [[Math.cos(c), -Math.sin(c), 0], [Math.sin(c), Math.cos(c), 0], [0, 0, 1]];
    const mm = (A, B) => A.map((r, i) => [0, 1, 2].map(j => r[0] * B[0][j] + r[1] * B[1][j] + r[2] * B[2][j]));
    return mm(mm(Ry, Rx), Rz);
  };
  const T = { counterTop: 1.35, shelf1: 1.46, shelf2: 2.01, beamBottom: 3.40, hearthTop: 0.48 };
  // the flames and the runes: crossed cards (flames) and a card on a stone's face (runes)
  {
    const fl = new Prim({ name: 'flame', image: '../tex/flame.png', mode: 'MASK', doubleSided: true });
    for (let k = 0; k < 3; ++k) {
      const a = k * Math.PI / 3, ax = [Math.cos(a), 0, Math.sin(a)], w = 0.9, h = 0.9, u0 = (k % 2) * 0.5;
      const v0 = fl.vertex([-ax[0] * w / 2, 0, -ax[2] * w / 2], [0, 1, 0], [u0, 1], [1, 1, 1, 0]);
      const v1 = fl.vertex([ax[0] * w / 2, 0, ax[2] * w / 2], [0, 1, 0], [u0 + 0.5, 1], [1, 1, 1, 0]);
      const v2 = fl.vertex([ax[0] * w / 2, h, ax[2] * w / 2], [0, 1, 0], [u0 + 0.5, 0], [1, 1, 1, 0.06]);
      const v3 = fl.vertex([-ax[0] * w / 2, h, -ax[2] * w / 2], [0, 1, 0], [u0, 0], [1, 1, 1, 0.06]);
      fl.indices.push(v0, v1, v2, v0, v2, v3);
    }
    writeGltf(path.join(GEN, 'flames.gltf'), [{ name: 'flames', primitives: [fl] }]);
    for (const [name, col] of [['runes_lit', [1, 1, 1, 1]], ['runes_dark', [0.16, 0.15, 0.14, 1]]]) {
      const q = new Prim({ name, image: '../tex/runes.png', mode: 'MASK', doubleSided: false, color: col });
      const w = 0.30, h = 1.6;
      const a = q.vertex([-w / 2, 0, 0], [0, 0, -1], [0, 1], null), b2 = q.vertex([w / 2, 0, 0], [0, 0, -1], [1, 1], null);
      const c = q.vertex([w / 2, h, 0], [0, 0, -1], [1, 0], null), d = q.vertex([-w / 2, h, 0], [0, 0, -1], [0, 0], null);
      q.indices.push(a, d, c, a, c, b2);
      writeGltf(path.join(GEN, name + '.gltf'), [{ name, primitives: [q] }]);
    }
  }
  const list = PROPS.dressing({ tavern: T }).concat(PROPS.nature({ rng, forestDensity, pathInfo, groundAt, slopeAt, insideNear }));
  const used = new Set();
  const tinted = new Map();
  const tops = new Map();
  const objects = [];
  let prevTop = 0, n = 0;
  for (const e of list) {
    if (!PROPS.ART[e.art]) { console.warn('unknown art', e.art); continue; }
    const file = path.join(OUT, PROPS.ART[e.art]);
    if (!fs.existsSync(file)) { console.warn('missing art', e.art); continue; }
    const b = modelBounds(file), s = e.s || 1;
    if (e.faceOf) {
      // a card on the -z face of the stone it belongs to
      const fb = modelBounds(path.join(OUT, PROPS.ART[e.faceOf]));
      e.localZ = fb.min[2] * 0.9 - 0.03;
    }
    const place = e.place === 'world' ? { x: 0, z: 0, y: 0, yaw: 0 } : PLACES.find(p => p.id === e.place);
    if (!place) { console.warn('no place', e.place); continue; }
    let w = e.place === 'world' ? [e.x, 0, e.z] : placeToWorld(place, [e.x, 0, e.z]);
    const yaw = (place.yaw || 0) + e.yaw;
    if (e.localZ) { const a = yaw * Math.PI / 180; w = [w[0] + Math.sin(a) * e.localZ, 0, w[2] + Math.cos(a) * e.localZ]; }
    const R = rotM(yaw, e.pitch || 0, e.roll || 0);
    let minY = Infinity, maxY = -Infinity; const foot = [];
    for (let c = 0; c < 8; ++c) {
      const v = [(c & 1 ? b.max[0] : b.min[0]) * s, (c & 2 ? b.max[1] : b.min[1]) * s, (c & 4 ? b.max[2] : b.min[2]) * s];
      const r = [0, 1, 2].map(i => R[i][0] * v[0] + R[i][1] * v[1] + R[i][2] * v[2]);
      minY = Math.min(minY, r[1]); maxY = Math.max(maxY, r[1]); foot.push([w[0] + r[0], w[2] + r[2]]);
    }
    let surface;
    if (typeof e.on === 'number') surface = (e.place === 'world' ? 0 : place.y) + e.on;
    else if (e.on === 'surface') surface = prevTop;
    else if (typeof e.on === 'string' && e.on.startsWith('top:')) surface = tops.get(e.on.slice(4));
    else if (typeof e.on === 'string' && e.on.startsWith('ground+')) surface = groundAt(w[0], w[2]) + parseFloat(e.on.slice(7));
    else surface = Math.min(groundAt(w[0], w[2]), ...foot.map(([x, z]) => groundAt(x, z))) - (e.dyn ? 0 : (e.sink !== undefined ? e.sink : 0.015));
    const y = surface - minY + (e.dyn ? 0.004 : 0);
    prevTop = y + maxY;
    if (e.id) tops.set(e.id, y + b.max[1] * s); // the model's own top (a table's board), not its rotated box
    const arch = e.art.startsWith('item_') ? e.art : 'v_' + e.art + (e.tint ? '_t' + e.tint.map(v => Math.round(v * 100)).join('_') : '');
    if (e.tint) tinted.set(arch, [e.art, e.tint]);
    used.add(e.art);
    const role = e.dyn ? 'dynamic' : PROPS.DECOR.has(e.art) ? 'decor' : 'static';
    const name = e.name || `${e.place}_${e.art}_${++n}`;
    const mat = e.material || (e.dyn ? 'stone' : 'wood');
    const sx = e.sScaleX ? +s.toFixed(3) : s, sy = e.sScaleX ? 1 : s, sz = e.sScaleX ? 1 : s;
    objects.push(`object ${name} ${arch} ${role} ${f2(w[0])} ${f2(y)} ${f2(w[2])} ${f2(yaw)} ${f2(e.pitch || 0)} ${f2(e.roll || 0)} ${sx} ${sy} ${sz} ${mat}`);
    if (e.wind) objects.push(`# wind ${arch} ${e.wind}`);
    if (e.light) objects.push(`point_light ${f2(w[0])} ${f2(y + (e.lightY || 0.3))} ${f2(w[2])} ${e.light.join(' ')}`);
    if (e.shading) objects.push(`# shading ${arch} ${e.shading} ${e.emissive || 1}`);
  }
  L_('# Things people keep (tools/valley/valley_props.js): each rests on what is under it');
  // every item archetype the inventory may drop, whether or not one lies in the world
  for (const k of ['item_sword', 'item_sword_old', 'item_axe', 'item_mace', 'item_dagger', 'item_helm', 'item_cap', 'item_cuirass', 'item_jerkin',
                   'item_cloak', 'item_gauntlets', 'item_boots', 'item_potion_red', 'item_potion_blue', 'item_potion_green', 'item_potion_amber',
                   'item_bread', 'item_ingot', 'item_pouch', 'item_anvil']) L_(`archetype ${k} ../village/art/${k}.gltf`);
  const declare = (id, k) => {
    L_(`archetype ${id} ${PROPS.ART[k]}`);
    if (PROPS.ROCKS.has(k)) L_(`archetype_model_hull ${id} 8`);
    if (PROPS.HULLS.has(k)) L_(`archetype_model_hull ${id}`);
    if (PROPS.BUILT.has(k) && BUILDINGS[k]) for (const bx of BUILDINGS[k].boxes) L_(`archetype_box ${id} ${bx.c.map(f2).join(' ')} ${bx.h.map(f2).join(' ')} ${bx.r.map(f2).join(' ')}`);
  };
  const plain = new Set([...used].filter(k => !k.startsWith('item_') && [...tinted.values()].every(([kk]) => kk !== k || objects.some(o => o.includes(' v_' + k + ' ')))));
  for (const k of plain) declare('v_' + k, k);
  for (const [id, [k, tint]] of tinted) { declare(id, k); L_(`archetype_tint ${id} ${tint.join(' ')} 1`); }
  for (const line of objects) {
    const m = /^# shading (S+) (S+) (S+)/.exec(line);
    if (m) { L_(`archetype_shading ${m[1]} ${m[2]} ${m[3]}`); L_(`archetype_shadow ${m[1]} 0`); continue; }
    const wnd = /^# wind (\S+) (\S+)/.exec(line);
    if (wnd) L_(`archetype_wind ${wnd[1]} ${wnd[2]}`);
  }
  for (const line of objects) if (!line.startsWith('#')) L_(line);
  // the tavern's interior: the sky is not seen under its roof
  const tav = PLACES.find(p => p.id === 'tavern'), ti = BUILDINGS.tavern && BUILDINGS.tavern.interior;
  if (tav && ti) L_(`ambient_zone ${f2(tav.x + ti.min[0] + 0.15)} ${f2(tav.y + ti.min[1])} ${f2(tav.z + ti.min[2] + 0.15)} ${f2(tav.x + ti.max[0] - 0.15)} ${f2(tav.y + ti.max[1])} ${f2(tav.z + ti.max[2] - 0.15)} 0.26 0.12`);
  const sm = PLACES.find(p => p.id === 'smithy');
  if (sm) L_(`ambient_zone ${f2(sm.x - 2.3)} ${f2(sm.y)} ${f2(sm.z - 3.4)} ${f2(sm.x + 2.3)} ${f2(sm.y + 3.0)} ${f2(sm.z + 3.4)} 0.55 0.6`);
  L_('');
}
// ---------------------------------------------------------------------------- what it sounds like
{
  L_('# Sounds (assets/valley/sound, tools/valley/valley_sounds.py): loops heard within a radius');
  const tav = PLACES.find(p => p.id === 'tavern'), sm = PLACES.find(p => p.id === 'smithy');
  if (tav && BUILDINGS.tavern) { const h = placeToWorld(tav, BUILDINGS.tavern.anchors.hearth); L_(`sound hearth ${f2(h[0])} ${f2(h[1] + 0.5)} ${f2(h[2])} 15 0.9`); }
  if (sm && BUILDINGS.smithy) { const h = placeToWorld(sm, BUILDINGS.smithy.anchors.embers); L_(`sound forge ${f2(h[0])} ${f2(h[1])} ${f2(h[2])} 11 0.55`); }
  const keep = (list, x, z, d) => list.every(([a, b]) => Math.hypot(a - x, b - z) >= d);
  const shore = [], forest = [], meadow = [];
  for (let z = NEAR.z0 + 6; z < NEAR.z1 - 6; z += 6) for (let x = NEAR.x0 + 6; x < NEAR.x1 - 6; x += 6) {
    const g = groundAt(x, z);
    if (g > WATER - 0.35 && g < WATER + 0.5 && keep(shore, x, z, 26)) shore.push([x, z]);
    if (forestDensity(x, z) > 0.45 && keep(forest, x, z, 38)) forest.push([x, z]);
    if (g > WATER + 0.5 && forestDensity(x, z) < 0.15 && slopeAt(x, z) < 20 && keep(meadow, x, z, 42)) meadow.push([x, z]);
  }
  for (const [x, z] of shore) L_(`sound lake ${f2(x)} ${f2(WATER + 0.3)} ${f2(z)} 24 0.42`);
  for (const [x, z] of forest) L_(`sound forest ${f2(x)} ${f2(groundAt(x, z) + 2)} ${f2(z)} 46 0.5`);
  for (const [x, z] of meadow) L_(`sound meadow ${f2(x)} ${f2(groundAt(x, z) + 2)} ${f2(z)} 48 0.32`);
  L_('');
}
// Hand-placed parts (buildings, props, people, lights), with their y given relative to the ground.
const handFile = path.join(__dirname, 'valley_places.txt');
if (fs.existsSync(handFile)) {
  L_('# ---------------------------------------------------------------------------- placed by hand');
  for (const raw of fs.readFileSync(handFile, 'utf8').split(/\r?\n/)) {
    // "@ground" in a y field: the solid ground under (x, z) plus the number after it.
    lines.push(raw.replace(/(-?[\d.]+)\s+@ground([+-][\d.]+)?\s+(-?[\d.]+)/g, (m, x, off, z) =>
      `${x} ${f2(groundAt(+x, +z) + (off ? +off : 0))} ${z}`).replace(/@ground_at\((-?[\d.]+),(-?[\d.]+)\)([+-][\d.]+)?/g, (m, x, z, off) => f2(groundAt(+x, +z) + (off ? +off : 0))));
  }
}
fs.writeFileSync(path.join(OUT, 'northern_valley.scene'), lines.join('\n') + '\n');
const report = { nearChunks: nearChunks.length, farChunks: farChunks.length, trees: trees.length, treeChunks: treeChunks.length,
  farTreeChunks: farTreeChunks.length, plantChunks: plantChunks.length, overlookGround: groundAt(17, -80), village: groundAt(0, 10),
  places: PLACES.map(p => ({ id: p.id, y: +p.y.toFixed(2) })) };
fs.writeFileSync(path.join(OUT, 'world.json'), JSON.stringify({ near: NEAR, water: WATER, paths: PATHS, places: PLACES }, null, 0));
console.log(JSON.stringify(report));
