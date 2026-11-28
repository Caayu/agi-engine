// Reproducible summary of the v0.3.0 runs under this directory.
// Usage (repo root): node benchmarks/baselines/v0.3.0/ryzen5800x-rx7700xt/summarize.cjs
// For each subdirectory with <profile>_r<N>.json (default protocol) and
// tail_<profile>_r<N>.json (--filter render. --samples 1000), writes
// <subdir>/summary.csv. When both before/ and after/ exist, also writes
// before_after.csv (same workload IDs, default protocol and tail).
// Statistics across runs are descriptive (median of per-run medians, observed
// min/max, pooled P95/P99 from raw samples); they are not confidence intervals.
// Output uses CRLF (core.autocrlf=true), like the harness.
const fs = require('fs');
const path = require('path');
const root = __dirname;
const profiles = ['release', 'profiling', 'distribution'];
const med = (xs) => { const s = [...xs].sort((a, b) => a - b); const n = s.length; return n ? (n % 2 ? s[(n - 1) / 2] : (s[n / 2 - 1] + s[n / 2]) / 2) : NaN; };
const pct = (xs, p) => { const s = [...xs].sort((a, b) => a - b); if (!s.length) return NaN; const pos = p * (s.length - 1); const lo = Math.floor(pos), hi = Math.ceil(pos); return s[lo] + (s[hi] - s[lo]) * (pos - lo); };
const fx = (v) => Number.isFinite(v) ? v.toFixed(3) : '';

function load(dir) {
  const byKey = new Map();
  for (const protocol of ['default', 'tail']) {
    for (const p of profiles) {
      for (let r = 1; r <= 5; ++r) {
        const f = path.join(dir, `${protocol === 'tail' ? 'tail_' : ''}${p}_r${r}.json`);
        if (!fs.existsSync(f)) continue;
        const j = JSON.parse(fs.readFileSync(f, 'utf8'));
        for (const b of j.benchmarks) {
          const k = `${protocol}|${p}|${b.name}`;
          if (!byKey.has(k)) byKey.set(k, { protocol, p, name: b.name, runs: [] });
          byKey.get(k).runs.push(b);
        }
      }
    }
  }
  return byKey;
}

function summarize(e) {
  const m = e.runs.map((b) => b.medianUs);
  const pooled = e.runs.flatMap((b) => (b.cpuSamples || []).map((s) => s.us));
  const g = e.runs.map((b) => b.gpuFrameMedianUs).filter((v) => v > 0);
  const sum = (f) => e.runs.reduce((a, b) => a + (b[f] || 0), 0);
  return {
    runs: e.runs.length, ok: e.runs.every((b) => b.status === 'ok'), samples: e.runs[0].sampleCount,
    mm: med(m), min: Math.min(...m), max: Math.max(...m),
    spreadPct: 100 * (Math.max(...m) - Math.min(...m)) / med(m),
    p95: pct(pooled, 0.95), p99: pct(pooled, 0.99), maxCv: Math.max(...e.runs.map((b) => b.cvPercent)),
    allocs: med(e.runs.map((b) => b.avgHeapAllocs)), storage: med(e.runs.map((b) => b.storageBytes || 0)),
    work: e.runs[0].workUnitsPerSample, upload: med(e.runs.map((b) => b.uploadArenaUsedBytes || 0)),
    gpu: g.length ? med(g) : NaN, gpuExpected: sum('expectedGpuSamples'), gpuCollected: sum('collectedGpuSamples'), gpuMissing: sum('missingGpuSamples'),
  };
}

const header = 'protocol,profile,workload,runs,all_ok,samples,work_units,median_of_medians_us,min_median_us,max_median_us,spread_percent,pooled_p95_us,pooled_p99_us,max_cv_percent,avg_heap_allocs,storage_bytes,upload_used_bytes,gpu_median_of_medians_us,gpu_expected,gpu_collected,gpu_missing';
const loaded = {};
for (const sub of fs.readdirSync(root, { withFileTypes: true }).filter((d) => d.isDirectory()).map((d) => d.name)) {
  const byKey = load(path.join(root, sub));
  if (!byKey.size) continue;
  loaded[sub] = byKey;
  const rows = [];
  for (const e of byKey.values()) {
    const s = summarize(e);
    rows.push([e.protocol, e.p, e.name, s.runs, s.ok, s.samples, s.work, fx(s.mm), fx(s.min), fx(s.max), fx(s.spreadPct),
      fx(s.p95), fx(s.p99), fx(s.maxCv), fx(s.allocs), s.storage, s.upload, fx(s.gpu), s.gpuExpected, s.gpuCollected, s.gpuMissing].join(','));
  }
  fs.writeFileSync(path.join(root, sub, 'summary.csv'), [header, ...rows].join('\r\n') + '\r\n');
  console.log(`${sub}: ${rows.length} rows`);
}

// Same-ID comparison. Sessions are sequential unless the directory name says ab-*.
for (const [a, b] of [['before', 'after'], ['ab-before', 'ab-after']]) {
  if (!loaded[a] || !loaded[b]) continue;
  const out = ['protocol,profile,workload,before_median_us,after_median_us,delta_percent,speedup,before_pooled_p99_us,after_pooled_p99_us,before_allocs,after_allocs,before_storage_bytes,after_storage_bytes,before_upload_bytes,after_upload_bytes,before_gpu_us,after_gpu_us'];
  for (const [k, e] of loaded[a]) {
    const f = loaded[b].get(k);
    if (!f) continue;
    const x = summarize(e), y = summarize(f);
    out.push([e.protocol, e.p, e.name, fx(x.mm), fx(y.mm), fx(100 * (y.mm - x.mm) / x.mm), fx(x.mm / y.mm),
      fx(x.p99), fx(y.p99), fx(x.allocs), fx(y.allocs), x.storage, y.storage, x.upload, y.upload, fx(x.gpu), fx(y.gpu)].join(','));
  }
  const name = a === 'before' ? 'before_after.csv' : 'ab_comparison.csv';
  fs.writeFileSync(path.join(root, name), out.join('\r\n') + '\r\n');
  console.log(`${name}: ${out.length - 1} rows`);
}
