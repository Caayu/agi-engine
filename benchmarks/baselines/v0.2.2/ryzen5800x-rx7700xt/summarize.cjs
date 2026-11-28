// Reproducible summary of the v0.2.2 runs in this directory.
// Usage (repo root): node benchmarks/baselines/v0.2.2/ryzen5800x-rx7700xt/summarize.cjs
// Reads <profile>_r<N>.json (default protocol) and tail_<profile>_r<N>.json
// (render.* with --samples 1000). Writes summary.csv and comparison_audit.csv.
// Output uses CRLF to match the harness and SHA256SUMS.txt (core.autocrlf=true).
// Statistics across runs are descriptive (median of per-run medians, observed
// min/max); they are not confidence intervals.
const fs = require('fs');
const path = require('path');
const dir = __dirname;
const audit = path.join(dir, '../../../audits/2026-11-27/summary.csv');
const profiles = ['release', 'profiling', 'distribution'];
const med = (xs) => { const s = [...xs].sort((a, b) => a - b); const n = s.length; return n ? (n % 2 ? s[(n - 1) / 2] : (s[n / 2 - 1] + s[n / 2]) / 2) : NaN; };
const fx = (v) => Number.isFinite(v) ? v.toFixed(3) : '';
const rows = [];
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
const header = 'protocol,profile,workload,runs,all_ok,samples,median_of_medians_us,min_median_us,max_median_us,median_p95_us,median_p99_us,max_p99_us,max_cv_percent,avg_heap_allocs,gpu_median_of_medians_us,gpu_max_p99_us,gpu_expected,gpu_collected,gpu_missing';
for (const e of byKey.values()) {
  const m = e.runs.map((b) => b.medianUs);
  const g = e.runs.map((b) => b.gpuFrameMedianUs).filter((v) => v > 0);
  const sum = (f) => e.runs.reduce((a, b) => a + (b[f] || 0), 0);
  rows.push([e.protocol, e.p, e.name, e.runs.length, e.runs.every((b) => b.status === 'ok'),
    e.runs[0].sampleCount, fx(med(m)), fx(Math.min(...m)), fx(Math.max(...m)),
    fx(med(e.runs.map((b) => b.p95Us))), fx(med(e.runs.map((b) => b.p99Us))), fx(Math.max(...e.runs.map((b) => b.p99Us))),
    fx(Math.max(...e.runs.map((b) => b.cvPercent))), fx(med(e.runs.map((b) => b.avgHeapAllocs))),
    g.length ? fx(med(g)) : '', g.length ? fx(Math.max(...e.runs.map((b) => b.gpuFrameP99Us || 0))) : '',
    sum('expectedGpuSamples'), sum('collectedGpuSamples'), sum('missingGpuSamples')].join(','));
}
fs.writeFileSync(path.join(dir, 'summary.csv'), [header, ...rows].join('\r\n') + '\r\n');
// Same workload IDs only (default protocol). Not an interleaved A/B: different
// sessions, and the harness now wraps samples in profiler epochs outside timing.
const out = ['profile,workload,audit_median_of_medians_us,v022_median_of_medians_us,delta_percent'];
if (fs.existsSync(audit)) {
  for (const line of fs.readFileSync(audit, 'utf8').trim().split(/\r?\n/).slice(1)) {
    const [p, w, mm] = line.split(',');
    const e = byKey.get(`default|${p}|${w}`);
    if (!e) continue;
    const v = med(e.runs.map((b) => b.medianUs));
    out.push([p, w, mm, fx(v), fx(100 * (v - Number(mm)) / Number(mm))].join(','));
  }
}
fs.writeFileSync(path.join(dir, 'comparison_audit.csv'), out.join('\r\n') + '\r\n');
console.log(`summary rows=${rows.length} comparison rows=${out.length - 1}`);
