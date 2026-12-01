// node tools/valley/ground.js x z [x z ...]: the solid ground of the valley at each point (for poses and checks).
'use strict';
const fs = require('fs'), path = require('path');
const OUT = path.resolve(__dirname, '..', '..', 'assets', 'valley');
const world = JSON.parse(fs.readFileSync(path.join(OUT, 'world.json'), 'utf8'));
const { x0, z0, cell, nx, nz } = world.near;
const buf = fs.readFileSync(path.join(OUT, 'terrain.f32'));
const H = new Float32Array(buf.buffer, buf.byteOffset, buf.length / 4);
const clamp = (v, a, b) => Math.max(a, Math.min(b, v));
const at = (ix, iz) => H[clamp(iz, 0, nz) * (nx + 1) + clamp(ix, 0, nx)];
function groundAt(x, z) {
  const gx = clamp((x - x0) / cell, 0, nx - 1e-4), gz = clamp((z - z0) / cell, 0, nz - 1e-4);
  const ix = Math.floor(gx), iz = Math.floor(gz), fx = gx - ix, fz = gz - iz;
  const h00 = at(ix, iz), h10 = at(ix + 1, iz), h01 = at(ix, iz + 1), h11 = at(ix + 1, iz + 1);
  const a = fx + fz <= 1 ? h00 + (h10 - h00) * fx + (h01 - h00) * fz : h11 + (h01 - h11) * (1 - fx) + (h10 - h11) * (1 - fz);
  const b = fx >= fz ? h00 + (h10 - h00) * fx + (h11 - h10) * fz : h00 + (h01 - h00) * fz + (h11 - h01) * fx;
  return Math.max(a, b);
}
module.exports = { groundAt };
if (require.main === module) {
  const a = process.argv.slice(2).map(Number);
  for (let i = 0; i + 1 < a.length; i += 2) console.log(a[i], a[i + 1], groundAt(a[i], a[i + 1]).toFixed(3));
}
