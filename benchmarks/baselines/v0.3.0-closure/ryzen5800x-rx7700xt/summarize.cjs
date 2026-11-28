// Reproducible summary of the v0.3.0 closure campaign in this directory.
//   node benchmarks/baselines/v0.3.0-closure/ryzen5800x-rx7700xt/summarize.cjs [--pack]
// --pack gzips every raw <variant>/*.json (lossless; mtime 0) and removes the
// plain file, then rewrites SHA256SUMS.txt for the data files.
//
// Protocols (from the file name written by run_campaign.ps1):
//   default     suite_*            harness defaults (warm-up and samples of each workload)
//   tail1000    tailrender_*, tailcpu-*   --samples 1000 per process
//   stationary  dense*_            --warmup/--samples override on the dense iteration IDs
// Statistics are descriptive: median of per-process medians, observed range of
// per-process medians, percentiles over the pooled raw samples of all
// processes, and the median of per-process P99 where a process has >= 200
// samples. They are not confidence intervals.
// Flags (triage thresholds of docs/QUALITY_GATES.md, read against the A/A control):
//   MEDIAN>5%          final median more than 5% above s0
//   MEDIAN>CONTROL     ... and also more than 5% above the control (same code as s0)
//   SEPARATED          every final per-process median is above every s0 per-process median
//   TAIL>10%           final pooled P95 or P99 more than 10% above s0
//   TAIL>CONTROL       ... and also more than 10% above the control
//   RUNTAIL>10%        tail1000/stationary only: median of the per-process P95 or P99 of final
//                      more than 10% above both s0 and the control (robust to one disturbed process)
// Output CSV uses CRLF (core.autocrlf=true), like the harness.
const fs = require('fs');
const path = require('path');
const zlib = require('zlib');
const crypto = require('crypto');
const root = __dirname;
const variants = ['v022', 's0', 'control', 'final'];
const profiles = ['release', 'profiling', 'distribution'];

const med = (xs) => { const s = [...xs].sort((a, b) => a - b); const n = s.length; return n ? (n % 2 ? s[(n - 1) / 2] : (s[n / 2 - 1] + s[n / 2]) / 2) : NaN; };
const pct = (xs, p) => { const s = [...xs].sort((a, b) => a - b); if (!s.length) return NaN; const pos = p * (s.length - 1); const lo = Math.floor(pos), hi = Math.ceil(pos); return s[lo] + (s[hi] - s[lo]) * (pos - lo); };
const fx = (v, d = 3) => (Number.isFinite(v) ? v.toFixed(d) : '');
const protocolOf = (kind) => (kind === 'suite' ? 'default' : kind.startsWith('dense') ? 'stationary' : 'tail1000');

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

function readRun(file) {
  const raw = fs.readFileSync(file);
  return JSON.parse(file.endsWith('.gz') ? zlib.gunzipSync(raw).toString('utf8') : raw.toString('utf8'));
}

// data[variant] : Map(key -> {protocol, profile, name, runs[]})
const data = {};
let environment = null;
for (const v of variants) {
  const dir = path.join(root, v);
  if (!fs.existsSync(dir)) continue;
  const byKey = new Map();
  for (const f of fs.readdirSync(dir).sort()) {
    const m = /^(.+)_(release|profiling|distribution)_r(\d+)\.json(\.gz)?$/.exec(f);
    if (!m) continue;
    const j = readRun(path.join(dir, f));
    if (v === 'final' && m[1] === 'suite' && !environment) environment = j;
    for (const b of j.benchmarks) {
      const k = `${protocolOf(m[1])}|${m[2]}|${b.name}`;
      if (!byKey.has(k)) byKey.set(k, { protocol: protocolOf(m[1]), profile: m[2], name: b.name, runs: [] });
      byKey.get(k).runs.push(b);
    }
  }
  data[v] = byKey;
}

function summarize(e) {
  const meds = e.runs.map((b) => b.medianUs);
  const pooled = e.runs.flatMap((b) => (b.cpuSamples || []).map((s) => s.us));
  const long = e.runs.filter((b) => (b.cpuSamples || []).length >= 200);
  const perRunP99 = long.map((b) => pct(b.cpuSamples.map((s) => s.us), 0.99));
  const perRunP95 = long.map((b) => pct(b.cpuSamples.map((s) => s.us), 0.95));
  const gpu = e.runs.map((b) => b.gpuFrameMedianUs).filter((x) => x > 0);
  const gpuP99 = e.runs.map((b) => b.gpuFrameP99Us).filter((x) => x > 0);
  const sum = (f) => e.runs.reduce((a, b) => a + (b[f] || 0), 0);
  return {
    runs: e.runs.length, ok: e.runs.every((b) => b.status === 'ok'), samples: e.runs[0].sampleCount, warmup: e.runs[0].warmupIterations,
    work: e.runs[0].workUnitsPerSample, meds, mm: med(meds), min: Math.min(...meds), max: Math.max(...meds),
    spread: 100 * (Math.max(...meds) - Math.min(...meds)) / med(meds),
    p50: pct(pooled, 0.5), p95: pct(pooled, 0.95), p99: pct(pooled, 0.99), runP99: perRunP99.length ? med(perRunP99) : NaN, runP95: perRunP95.length ? med(perRunP95) : NaN, runP95s: perRunP95,
    iqr: pct(pooled, 0.75) - pct(pooled, 0.25), maxCv: Math.max(...e.runs.map((b) => b.cvPercent)),
    allocs: Math.max(...e.runs.map((b) => b.avgHeapAllocs)), storage: med(e.runs.map((b) => b.storageBytes || 0)),
    upload: med(e.runs.map((b) => b.uploadArenaUsedBytes || 0)), draws: e.runs[0].drawCallsPerFrame || 0,
    geometryBinds: e.runs[0].geometryBindsPerFrame, textureBinds: e.runs[0].textureBindsPerFrame,
    gpu: gpu.length ? med(gpu) : NaN, gpuP99: gpuP99.length ? med(gpuP99) : NaN,
    gpuExpected: sum('expectedGpuSamples'), gpuCollected: sum('collectedGpuSamples'), gpuMissing: sum('missingGpuSamples'),
  };
}

// ---- summary.csv: one row per variant / protocol / profile / workload
const sumRows = ['variant,protocol,profile,workload,runs,all_ok,warmup,samples_per_run,work_units,median_of_medians_us,min_median_us,max_median_us,spread_percent,pooled_p95_us,pooled_p99_us,median_of_run_p95_us,median_of_run_p99_us,pooled_iqr_us,max_cv_percent,max_avg_heap_allocs,storage_bytes,upload_used_bytes,draw_calls,geometry_binds,texture_binds,gpu_median_of_medians_us,gpu_median_of_run_p99_us,gpu_expected,gpu_collected,gpu_missing,per_run_medians_us'];
const S = {};
for (const v of Object.keys(data)) {
  S[v] = new Map();
  for (const [k, e] of data[v]) {
    const s = summarize(e);
    S[v].set(k, s);
    sumRows.push([v, e.protocol, e.profile, e.name, s.runs, s.ok, s.warmup, s.samples, s.work, fx(s.mm), fx(s.min), fx(s.max), fx(s.spread), fx(s.p95), fx(s.p99),
      fx(s.runP95), fx(s.runP99), fx(s.iqr), fx(s.maxCv), fx(s.allocs), s.storage, s.upload, s.draws, s.geometryBinds ?? '', s.textureBinds ?? '', fx(s.gpu), fx(s.gpuP99),
      s.gpuExpected, s.gpuCollected, s.gpuMissing, s.meds.map((x) => fx(x, 2)).join(' ')].join(','));
  }
}
fs.writeFileSync(path.join(root, 'summary.csv'), sumRows.join('\r\n') + '\r\n');

// ---- comparison.csv: final against s0, the A/A control and the v0.2.2 implementation
const cmpRows = ['protocol,profile,workload,v022_median_us,s0_median_us,control_median_us,final_median_us,speedup_vs_v022,speedup_vs_s0,final_vs_s0_percent,control_vs_s0_percent,s0_p95_us,control_p95_us,final_p95_us,s0_p99_us,control_p99_us,final_p99_us,final_vs_s0_p95_percent,final_vs_s0_p99_percent,control_vs_s0_p99_percent,s0_run_p95_us,control_run_p95_us,final_run_p95_us,s0_run_p99_us,control_run_p99_us,final_run_p99_us,v022_allocs,s0_allocs,final_allocs,s0_gpu_us,final_gpu_us,flags'];
const flagged = [];
const keys = new Set([...(S.final ? S.final.keys() : [])]);
for (const k of keys) {
  const [protocol, profile, name] = k.split('|');
  const f = S.final.get(k), s0 = S.s0 && S.s0.get(k), c = S.control && S.control.get(k), o = S.v022 && S.v022.get(k);
  const d = (a, b) => (a && b ? 100 * (a - b) / b : NaN);
  const flags = [];
  if (s0) {
    if (f.mm > s0.mm * 1.05) {
      flags.push('MEDIAN>5%');
      if (c && f.mm > c.mm * 1.05) flags.push('MEDIAN>CONTROL');
      if (f.min > s0.max) flags.push('SEPARATED');
    }
    if (f.p95 > s0.p95 * 1.10 || f.p99 > s0.p99 * 1.10) {
      flags.push('TAIL>10%');
      if (c && (f.p95 > c.p95 * 1.10 || f.p99 > c.p99 * 1.10) && (f.p95 > s0.p95 * 1.10 ? f.p95 > c.p95 * 1.10 : true) && (f.p99 > s0.p99 * 1.10 ? f.p99 > c.p99 * 1.10 : true)) flags.push('TAIL>CONTROL');
    }
  }
  if (s0 && c && Number.isFinite(f.runP99) && Number.isFinite(s0.runP99) && Number.isFinite(c.runP99)) {
    const worse = (x, a, b) => x > a * 1.10 && x > b * 1.10;
    if (worse(f.runP95, s0.runP95, c.runP95) || worse(f.runP99, s0.runP99, c.runP99)) flags.push('RUNTAIL>10%');
  }
  if (flags.length) flagged.push({ protocol, profile, name, flags, f, s0, c });
  cmpRows.push([protocol, profile, name, fx(o && o.mm), fx(s0 && s0.mm), fx(c && c.mm), fx(f.mm), fx(o ? o.mm / f.mm : NaN, 2), fx(s0 ? s0.mm / f.mm : NaN, 2),
    fx(d(f.mm, s0 && s0.mm), 1), fx(d(c && c.mm, s0 && s0.mm), 1), fx(s0 && s0.p95), fx(c && c.p95), fx(f.p95), fx(s0 && s0.p99), fx(c && c.p99), fx(f.p99),
    fx(d(f.p95, s0 && s0.p95), 1), fx(d(f.p99, s0 && s0.p99), 1), fx(d(c && c.p99, s0 && s0.p99), 1), fx(s0 && s0.runP95), fx(c && c.runP95), fx(f.runP95), fx(s0 && s0.runP99), fx(c && c.runP99), fx(f.runP99),
    fx(o && o.allocs, 1), fx(s0 && s0.allocs, 1), fx(f.allocs, 1), fx(s0 && s0.gpu), fx(f.gpu), flags.join(' ')].join(','));
}
fs.writeFileSync(path.join(root, 'comparison.csv'), cmpRows.join('\r\n') + '\r\n');

// ---- control_noise.csv: how far two samples of the SAME binary differ (s0 vs control)
const noiseRows = ['protocol,profile,workload,s0_median_us,control_median_us,median_delta_percent,s0_p95_us,control_p95_us,p95_delta_percent,s0_p99_us,control_p99_us,p99_delta_percent'];
let aaMedian5 = 0, aaTail10 = 0, aaCount = 0;
if (S.control) {
  for (const [k, c] of S.control) {
    const s0 = S.s0.get(k);
    if (!s0) continue;
    const [protocol, profile, name] = k.split('|');
    const dm = 100 * (c.mm - s0.mm) / s0.mm, d95 = 100 * (c.p95 - s0.p95) / s0.p95, d99 = 100 * (c.p99 - s0.p99) / s0.p99;
    ++aaCount;
    if (Math.abs(dm) > 5) ++aaMedian5;
    if (Math.abs(d95) > 10 || Math.abs(d99) > 10) ++aaTail10;
    noiseRows.push([protocol, profile, name, fx(s0.mm), fx(c.mm), fx(dm, 1), fx(s0.p95), fx(c.p95), fx(d95, 1), fx(s0.p99), fx(c.p99), fx(d99, 1)].join(','));
  }
}
fs.writeFileSync(path.join(root, 'control_noise.csv'), noiseRows.join('\r\n') + '\r\n');

// ---- hashes of the data files (CRLF text and gzip binaries; scripts and README excluded)
const hashFiles = ['summary.csv', 'comparison.csv', 'control_noise.csv', 'run-order.txt', 'binaries.sha256'];
for (const v of variants) {
  const dir = path.join(root, v);
  if (fs.existsSync(dir)) for (const f of fs.readdirSync(dir).sort()) hashFiles.push(`${v}/${f}`);
}
const sums = hashFiles.filter((f) => fs.existsSync(path.join(root, f)))
  .map((f) => `${crypto.createHash('sha256').update(fs.readFileSync(path.join(root, f))).digest('hex')}  ${f}`);
fs.writeFileSync(path.join(root, 'SHA256SUMS.txt'), sums.join('\r\n') + '\r\n');

// ---- console report
console.log(`rows: summary ${sumRows.length - 1}, comparison ${cmpRows.length - 1}; A/A pairs ${aaCount}: |median delta| > 5% in ${aaMedian5}, |P95 or P99 delta| > 10% in ${aaTail10}`);
const show = (x) => `${x.protocol.padEnd(10)} ${x.profile.padEnd(12)} ${x.name.padEnd(46)} s0 ${fx(x.s0.mm, 1).padStart(9)} ctl ${fx(x.c && x.c.mm, 1).padStart(9)} fin ${fx(x.f.mm, 1).padStart(9)} | p95 ${fx(x.s0.p95, 1)}/${fx(x.c && x.c.p95, 1)}/${fx(x.f.p95, 1)} p99 ${fx(x.s0.p99, 1)}/${fx(x.c && x.c.p99, 1)}/${fx(x.f.p99, 1)} runP95 ${fx(x.s0.runP95, 1)}/${fx(x.c && x.c.runP95, 1)}/${fx(x.f.runP95, 1)} runP99 ${fx(x.s0.runP99, 1)}/${fx(x.c && x.c.runP99, 1)}/${fx(x.f.runP99, 1)} | ${x.flags.join(' ')}`;
console.log('--- flagged (final vs s0):');
for (const x of flagged.sort((a, b) => (a.protocol + a.name + a.profile).localeCompare(b.protocol + b.name + b.profile))) console.log(show(x));
