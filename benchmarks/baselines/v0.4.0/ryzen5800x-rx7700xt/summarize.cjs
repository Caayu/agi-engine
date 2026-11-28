// Reproducible summary of the v0.4.0 comparison in this directory.
//   node benchmarks/baselines/v0.4.0/ryzen5800x-rx7700xt/summarize.cjs [--pack]
// --pack gzips every raw <variant>/*.json (lossless) and removes the plain file.
//
// Statistics are descriptive: median of per-process medians, the observed
// range of per-process medians, and P95/P99 over the pooled raw samples of
// all processes of a variant. Not confidence intervals.
// Outputs (CRLF, like the harness):
//   summary.csv     every workload x variant
//   comparison.csv  workloads present in before and after (v0.3 code vs v0.4 code),
//                   with the A/A control (after binary, other processes)
//   reference.csv   v0.4 workloads against their same-binary quadratic/linear reference
// Flags: MEDIAN>5% (after median > 5% above before), MEDIAN>CONTROL (and > 5%
// above the control), SEPARATED (every after process median above every
// before process median), TAIL>10% (pooled P95 or P99 > 10% above before).
const fs = require('fs');
const path = require('path');
const zlib = require('zlib');
const root = __dirname;
const variants = ['before', 'after', 'control'];

const med = (xs) => { const s = [...xs].sort((a, b) => a - b); const n = s.length; return n ? (n % 2 ? s[(n - 1) / 2] : (s[n / 2 - 1] + s[n / 2]) / 2) : NaN; };
const pct = (xs, p) => { const s = [...xs].sort((a, b) => a - b); if (!s.length) return NaN; const pos = p * (s.length - 1); const lo = Math.floor(pos), hi = Math.ceil(pos); return s[lo] + (s[hi] - s[lo]) * (pos - lo); };
const fx = (v, d = 3) => (Number.isFinite(v) ? v.toFixed(d) : '');
const pctDiff = (a, b) => (Number.isFinite(a) && Number.isFinite(b) && b > 0 ? (100 * (a - b)) / b : NaN);

if (process.argv.includes('--pack')) {
  for (const v of variants) {
    const dir = path.join(root, v);
    if (!fs.existsSync(dir)) continue;
    for (const f of fs.readdirSync(dir).filter((x) => x.endsWith('.json'))) {
      const full = path.join(dir, f);
      fs.writeFileSync(full + '.gz', zlib.gzipSync(fs.readFileSync(full), { level: 9 }));
      fs.unlinkSync(full);
    }
  }
}

const readRun = (file) => {
  const raw = fs.readFileSync(file);
  return JSON.parse(file.endsWith('.gz') ? zlib.gunzipSync(raw).toString('utf8') : raw.toString('utf8'));
};

// data[variant][workload] = { medians: [], samples: [], allocs: [], broad: [], narrow: [], solver: [], units, label }
const data = {};
for (const v of variants) {
  data[v] = {};
  const dir = path.join(root, v);
  if (!fs.existsSync(dir)) continue;
  for (const f of fs.readdirSync(dir).filter((x) => /\.json(\.gz)?$/.test(x)).sort()) {
    const run = readRun(path.join(dir, f));
    for (const b of run.benchmarks) {
      if (b.status !== 'ok') continue;
      const w = (data[v][b.name] ??= { medians: [], samples: [], allocs: [], broad: [], narrow: [], solver: [], units: b.workUnitsPerSample, label: b.workUnitLabel });
      w.medians.push(b.medianUs);
      if (Array.isArray(b.cpuSamples)) for (const s of b.cpuSamples) w.samples.push(typeof s === "number" ? s : s.us);
      w.allocs.push(b.avgHeapAllocs ?? 0);
      if (b.cpuBroadphaseMeanUs > 0 || b.cpuSolverMeanUs > 0) { w.broad.push(b.cpuBroadphaseMeanUs); w.narrow.push(b.cpuNarrowphaseMeanUs); w.solver.push(b.cpuSolverMeanUs); }
    }
  }
}

const stat = (v, name) => {
  const w = data[v]?.[name];
  if (!w || !w.medians.length) return null;
  return {
    n: w.medians.length, median: med(w.medians), min: Math.min(...w.medians), max: Math.max(...w.medians),
    p95: pct(w.samples, 0.95), p99: pct(w.samples, 0.99), allocs: med(w.allocs),
    broad: w.broad.length ? med(w.broad) : NaN, narrow: w.narrow.length ? med(w.narrow) : NaN, solver: w.solver.length ? med(w.solver) : NaN,
    units: w.units, label: w.label,
  };
};

const names = [...new Set(variants.flatMap((v) => Object.keys(data[v])))].sort();
const eol = '\r\n';

let summary = 'workload,variant,processes,median_us,min_process_median_us,max_process_median_us,pooled_p95_us,pooled_p99_us,avg_heap_allocs,work_units,work_unit,broadphase_us,narrowphase_us,solver_us' + eol;
for (const n of names) for (const v of variants) {
  const s = stat(v, n);
  if (!s) continue;
  summary += [n, v, s.n, fx(s.median), fx(s.min), fx(s.max), fx(s.p95), fx(s.p99), fx(s.allocs, 1), s.units, s.label, fx(s.broad), fx(s.narrow), fx(s.solver)].join(',') + eol;
}
fs.writeFileSync(path.join(root, 'summary.csv'), summary);

let cmp = 'workload,before_median_us,after_median_us,control_median_us,speedup_vs_before,after_vs_before_percent,control_vs_after_percent,before_p95_us,after_p95_us,before_p99_us,after_p99_us,after_vs_before_p99_percent,flags' + eol;
for (const n of names) {
  const b = stat('before', n), a = stat('after', n), c = stat('control', n);
  if (!b || !a) continue;
  const flags = [];
  const d = pctDiff(a.median, b.median);
  if (d > 5) flags.push('MEDIAN>5%');
  if (d > 5 && c && pctDiff(a.median, c.median) > 5) flags.push('MEDIAN>CONTROL');
  if (a.min > b.max) flags.push('SEPARATED');
  if (pctDiff(a.p95, b.p95) > 10 || pctDiff(a.p99, b.p99) > 10) flags.push('TAIL>10%');
  cmp += [n, fx(b.median), fx(a.median), c ? fx(c.median) : '', fx(b.median / a.median, 2), fx(d, 1), c ? fx(pctDiff(c.median, a.median), 1) : '',
          fx(b.p95), fx(a.p95), fx(b.p99), fx(a.p99), fx(pctDiff(a.p99, b.p99), 1), flags.join(' ')].join(',') + eol;
}
fs.writeFileSync(path.join(root, 'comparison.csv'), cmp);

const refPairs = [
  ['physics.broadphase_128', 'physics.broadphase_reference_128'],
  ['physics.broadphase_512', 'physics.broadphase_reference_512'],
  ['physics.broadphase_1024', 'physics.broadphase_reference_1024'],
  ['physics.broadphase_open_world_2048_v1', 'physics.broadphase_open_world_reference_2048_v1'],
  ['physics.broadphase_open_world_8192_v1', 'physics.broadphase_open_world_reference_8192_v1'],
  ['physics.broadphase_open_world_32768_v1', 'physics.broadphase_open_world_reference_32768_v1'],
  ['physics.broadphase_dense_cluster_4096_v1', 'physics.broadphase_dense_cluster_reference_4096_v1'],
  ['physics.world_open_world_8192_v1', 'physics.world_open_world_bruteforce_8192_v1'],
  ['physics.world_open_world_32768_v1', 'physics.world_open_world_bruteforce_32768_v1'],
  ['physics.query_raycast_8192_x1000_v1', 'physics.query_raycast_reference_8192_x1000_v1'],
];
let ref = 'workload,reference,v04_median_us,reference_median_us,speedup,v04_p99_us,reference_p99_us,v04_broadphase_us,reference_broadphase_us' + eol;
for (const [n, r] of refPairs) {
  const a = stat('after', n), b = stat('after', r);
  if (!a || !b) continue;
  ref += [n, r, fx(a.median), fx(b.median), fx(b.median / a.median, 2), fx(a.p99), fx(b.p99), fx(a.broad), fx(b.broad)].join(',') + eol;
}
fs.writeFileSync(path.join(root, 'reference.csv'), ref);
console.log(`summary: ${names.length} workloads; comparison.csv, reference.csv written`);
