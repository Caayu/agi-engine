// node fetch.js tex|model res id...   downloads Poly Haven CC0 assets into ./dl/<id>/
// tex:   the diffuse map only (jpg).   model: the glTF, its .bin and every texture it references.
// Writes ./dl/<id>/info.json with name, authors, license and the URLs fetched (provenance).
const fs = require('fs'), path = require('path');
const [kind, res, ...ids] = process.argv.slice(2);
const UA = { headers: { 'User-Agent': 'agi-asset-fetch/1.0' } };
async function get(url, file) {
  const r = await fetch(url, UA); if (!r.ok) throw new Error(url + ' ' + r.status);
  fs.mkdirSync(path.dirname(file), { recursive: true });
  fs.writeFileSync(file, Buffer.from(await r.arrayBuffer()));
}
(async () => {
  for (const id of ids) {
    try {
      const dir = path.join('dl', id);
      if (fs.existsSync(path.join(dir, 'info.json'))) { console.log('have', id); continue; }
      const info = await (await fetch('https://api.polyhaven.com/info/' + id, UA)).json();
      const files = await (await fetch('https://api.polyhaven.com/files/' + id, UA)).json();
      const got = [];
      if (kind === 'tex') {
        const d = (files.Diffuse || files.diff || files.Color)[res] || (files.Diffuse || files.diff)['1k'];
        const f = d.jpg || d.png; await get(f.url, path.join(dir, path.basename(f.url))); got.push(f.url);
      } else {
        const g = files.gltf[res] || files.gltf['1k']; const gl = g.gltf;
        await get(gl.url, path.join(dir, path.basename(gl.url))); got.push(gl.url);
        for (const [rel, f] of Object.entries(gl.include || {})) {
          if (/(_nor_|_rough|_arm|_disp|_ao_|_spec|_metal|_bump|_mask_)/i.test(rel) && !/diff/i.test(rel)) continue; // the engine reads base colour only
          await get(f.url, path.join(dir, rel)); got.push(f.url);
        }
      }
      fs.writeFileSync(path.join(dir, 'info.json'), JSON.stringify({ id, name: info.name, authors: info.authors, license: 'CC0 1.0 (https://polyhaven.com/license)', page: 'https://polyhaven.com/a/' + id, polycount: info.polycount, dimensions: info.dimensions, fetched: new Date().toISOString(), files: got }, null, 1));
      console.log('ok', id, Object.keys(info.authors || {}).join('+'), info.polycount || '');
    } catch (e) { console.log('FAIL', id, e.message); }
  }
})();
