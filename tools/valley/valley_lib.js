// Small helpers of the valley generator: deterministic random numbers, value noise and a glTF writer.
'use strict';
const fs = require('fs'), path = require('path');

// ---------------------------------------------------------------- random
function rng(seed) {
  let s = seed >>> 0 || 1;
  return () => { s ^= s << 13; s >>>= 0; s ^= s >>> 17; s ^= s << 5; s >>>= 0; return s / 4294967296; };
}
function hash2(ix, iz, seed) {
  let h = (ix * 374761393 + iz * 668265263 + seed * 1442695041) >>> 0;
  h = Math.imul(h ^ (h >>> 13), 1274126177) >>> 0;
  return ((h ^ (h >>> 16)) >>> 0) / 4294967296;
}

// ---------------------------------------------------------------- noise
const smooth = t => t * t * (3 - 2 * t);
function value2(x, z, seed) {
  const ix = Math.floor(x), iz = Math.floor(z), fx = x - ix, fz = z - iz;
  const a = hash2(ix, iz, seed), b = hash2(ix + 1, iz, seed), c = hash2(ix, iz + 1, seed), d = hash2(ix + 1, iz + 1, seed);
  const u = smooth(fx), v = smooth(fz);
  return (a + (b - a) * u) * (1 - v) + (c + (d - c) * u) * v; // 0..1
}
function fbm(x, z, octaves, seed, lac = 2.03, gain = 0.5) {
  let sum = 0, amp = 1, norm = 0, f = 1;
  for (let o = 0; o < octaves; ++o) { sum += amp * (value2(x * f, z * f, seed + o * 17) * 2 - 1); norm += amp; amp *= gain; f *= lac; }
  return sum / norm; // -1..1
}
function ridged(x, z, octaves, seed) {
  let sum = 0, amp = 1, norm = 0, f = 1, w = 1;
  for (let o = 0; o < octaves; ++o) {
    let n = 1 - Math.abs(value2(x * f, z * f, seed + o * 31) * 2 - 1);
    n = n * n * w; w = Math.min(1, n * 1.6);
    sum += amp * n; norm += amp; amp *= 0.5; f *= 2.07;
  }
  return sum / norm; // 0..1
}
const clamp = (v, a, b) => Math.max(a, Math.min(b, v));
const sstep = (e0, e1, x) => { const t = clamp((x - e0) / (e1 - e0), 0, 1); return t * t * (3 - 2 * t); };
const lerp = (a, b, t) => a + (b - a) * t;

// ---------------------------------------------------------------- polylines
function catmull(points, step = 2) {
  const out = [];
  for (let i = 0; i < points.length - 1; ++i) {
    const p0 = points[Math.max(0, i - 1)], p1 = points[i], p2 = points[i + 1], p3 = points[Math.min(points.length - 1, i + 2)];
    const len = Math.hypot(p2[0] - p1[0], p2[1] - p1[1]);
    const n = Math.max(1, Math.ceil(len / step));
    for (let k = 0; k < n; ++k) {
      const t = k / n, t2 = t * t, t3 = t2 * t;
      const f = (a, b, c, d) => 0.5 * ((2 * b) + (-a + c) * t + (2 * a - 5 * b + 4 * c - d) * t2 + (-a + 3 * b - 3 * c + d) * t3);
      out.push([f(p0[0], p1[0], p2[0], p3[0]), f(p0[1], p1[1], p2[1], p3[1])]);
    }
  }
  out.push(points[points.length - 1]);
  return out;
}
function distToPolyline(x, z, pl) {
  let best = 1e9, along = 0, acc = 0, bestAlong = 0;
  for (let i = 0; i < pl.length - 1; ++i) {
    const [ax, az] = pl[i], [bx, bz] = pl[i + 1];
    const dx = bx - ax, dz = bz - az, l2 = dx * dx + dz * dz, l = Math.sqrt(l2);
    let t = l2 > 0 ? ((x - ax) * dx + (z - az) * dz) / l2 : 0; t = clamp(t, 0, 1);
    const d = Math.hypot(x - (ax + dx * t), z - (az + dz * t));
    if (d < best) { best = d; bestAlong = acc + t * l; }
    acc += l;
  }
  return [best, bestAlong];
}

// ---------------------------------------------------------------- glTF writer
// meshes: [{ name, primitives: [{ positions, normals, uvs, colors (vec4 or null), indices, material }] }]
// material: { name, image (uri relative to the .gltf), mode: 'OPAQUE'|'MASK', doubleSided, color: [r,g,b,a] }
function writeGltf(file, meshes) {
  const bufs = []; let offset = 0;
  const gltf = { asset: { version: '2.0', generator: 'agi tools/valley' }, scene: 0, scenes: [{ nodes: [] }], nodes: [], meshes: [],
    accessors: [], bufferViews: [], buffers: [], materials: [], textures: [], images: [], samplers: [{ magFilter: 9729, minFilter: 9987, wrapS: 10497, wrapT: 10497 }] };
  const matIndex = new Map(), imgIndex = new Map();
  const view = (typed, target) => {
    const b = Buffer.from(typed.buffer, typed.byteOffset, typed.byteLength);
    const pad = (4 - (offset % 4)) % 4; if (pad) { bufs.push(Buffer.alloc(pad)); offset += pad; }
    bufs.push(b); gltf.bufferViews.push({ buffer: 0, byteOffset: offset, byteLength: b.length, target }); offset += b.length;
    return gltf.bufferViews.length - 1;
  };
  const acc = (typed, type, comp, count, minmax, target) => {
    const a = { bufferView: view(typed, target), componentType: comp, count, type };
    if (minmax) { a.min = minmax[0]; a.max = minmax[1]; }
    gltf.accessors.push(a); return gltf.accessors.length - 1;
  };
  const material = m => {
    if (matIndex.has(m.name)) return matIndex.get(m.name);
    const pbr = { baseColorFactor: m.color || [1, 1, 1, 1], metallicFactor: 0, roughnessFactor: 0.9 };
    if (m.image) {
      if (!imgIndex.has(m.image)) { gltf.images.push({ uri: m.image }); gltf.textures.push({ source: gltf.images.length - 1, sampler: 0 }); imgIndex.set(m.image, gltf.textures.length - 1); }
      pbr.baseColorTexture = { index: imgIndex.get(m.image) };
    }
    const mat = { name: m.name, pbrMetallicRoughness: pbr };
    if (m.mode === 'MASK') { mat.alphaMode = 'MASK'; mat.alphaCutoff = 0.5; }
    if (m.doubleSided) mat.doubleSided = true;
    gltf.materials.push(mat); matIndex.set(m.name, gltf.materials.length - 1); return gltf.materials.length - 1;
  };
  for (const mesh of meshes) {
    const prims = [];
    for (const p of mesh.primitives) {
      if (!p.indices.length) continue;
      const n = p.positions.length / 3;
      const mn = [Infinity, Infinity, Infinity], mx = [-Infinity, -Infinity, -Infinity];
      for (let i = 0; i < n; ++i) for (let k = 0; k < 3; ++k) { const v = p.positions[i * 3 + k]; if (v < mn[k]) mn[k] = v; if (v > mx[k]) mx[k] = v; }
      const attributes = {
        POSITION: acc(new Float32Array(p.positions), 'VEC3', 5126, n, [mn, mx], 34962),
        NORMAL: acc(new Float32Array(p.normals), 'VEC3', 5126, n, null, 34962),
        TEXCOORD_0: acc(new Float32Array(p.uvs), 'VEC2', 5126, n, null, 34962),
      };
      if (p.colors) attributes.COLOR_0 = acc(new Float32Array(p.colors), 'VEC4', 5126, n, null, 34962);
      const idx = acc(new Uint32Array(p.indices), 'SCALAR', 5125, p.indices.length, null, 34963);
      prims.push({ attributes, indices: idx, material: material(p.material), mode: 4 });
    }
    if (!prims.length) continue;
    gltf.meshes.push({ name: mesh.name, primitives: prims });
    gltf.nodes.push({ name: mesh.name, mesh: gltf.meshes.length - 1 });
    gltf.scenes[0].nodes.push(gltf.nodes.length - 1);
  }
  const bin = Buffer.concat(bufs);
  const binName = path.basename(file).replace(/\.gltf$/, '.bin');
  gltf.buffers.push({ uri: binName, byteLength: bin.length });
  if (!gltf.textures.length) { delete gltf.textures; delete gltf.images; delete gltf.samplers; }
  fs.writeFileSync(file, JSON.stringify(gltf));
  fs.writeFileSync(path.join(path.dirname(file), binName), bin);
  return bin.length;
}

// A growing primitive.
class Prim {
  constructor(material, withColors = true) { this.material = material; this.positions = []; this.normals = []; this.uvs = []; this.colors = withColors ? [] : null; this.indices = []; }
  vertex(p, n, uv, c) {
    this.positions.push(p[0], p[1], p[2]); this.normals.push(n[0], n[1], n[2]); this.uvs.push(uv[0], uv[1]);
    if (this.colors) this.colors.push(c ? c[0] : 1, c ? c[1] : 1, c ? c[2] : 1, c ? c[3] : 1);
    return this.positions.length / 3 - 1;
  }
  quad(a, b, c, d) { this.indices.push(a, b, c, a, c, d); }
  get vertexCount() { return this.positions.length / 3; }
}

module.exports = { rng, hash2, value2, fbm, ridged, clamp, sstep, lerp, catmull, distToPolyline, writeGltf, Prim };

// ---------------------------------------------------------------- model bounds (glTF / GLB)
// Bounds of every POSITION accessor through the node hierarchy (min/max of the accessor's corners).
function mat4mul(a, b) { const o = new Array(16).fill(0); for (let c = 0; c < 4; ++c) for (let r = 0; r < 4; ++r) for (let k = 0; k < 4; ++k) o[c * 4 + r] += a[k * 4 + r] * b[c * 4 + k]; return o; }
function nodeMatrix(n) {
  if (n.matrix) return n.matrix;
  const t = n.translation || [0, 0, 0], q = n.rotation || [0, 0, 0, 1], s = n.scale || [1, 1, 1];
  const [x, y, z, w] = q;
  const r = [1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w), 0, 2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w), 0,
             2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y), 0, 0, 0, 0, 1];
  for (let i = 0; i < 3; ++i) for (let k = 0; k < 3; ++k) r[i * 4 + k] *= s[i];
  r[12] = t[0]; r[13] = t[1]; r[14] = t[2];
  return r;
}
function readGltfJson(file) {
  const buf = fs.readFileSync(file);
  if (buf.readUInt32LE(0) === 0x46546c67) { const len = buf.readUInt32LE(12); return JSON.parse(buf.slice(20, 20 + len).toString('utf8')); }
  return JSON.parse(buf.toString('utf8'));
}
const boundsCache = new Map();
function modelBounds(file) {
  if (boundsCache.has(file)) return boundsCache.get(file);
  const g = readGltfJson(file);
  const mn = [Infinity, Infinity, Infinity], mx = [-Infinity, -Infinity, -Infinity];
  const visit = (ni, parent) => {
    const n = g.nodes[ni]; const m = mat4mul(parent, nodeMatrix(n));
    if (n.mesh !== undefined) for (const p of g.meshes[n.mesh].primitives) {
      const a = g.accessors[p.attributes.POSITION]; if (!a.min) continue;
      for (let c = 0; c < 8; ++c) {
        const v = [(c & 1) ? a.max[0] : a.min[0], (c & 2) ? a.max[1] : a.min[1], (c & 4) ? a.max[2] : a.min[2]];
        const w = [0, 1, 2].map(i => m[i] * v[0] + m[4 + i] * v[1] + m[8 + i] * v[2] + m[12 + i]);
        for (let i = 0; i < 3; ++i) { mn[i] = Math.min(mn[i], w[i]); mx[i] = Math.max(mx[i], w[i]); }
      }
    }
    for (const c of n.children || []) visit(c, m);
  };
  const I = [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1];
  for (const r of g.scenes[g.scene || 0].nodes) visit(r, I);
  const b = { min: mn, max: mx };
  boundsCache.set(file, b);
  return b;
}
module.exports.modelBounds = modelBounds;
