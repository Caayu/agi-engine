// Node standard library only. Retains warmup/raw outliers; reports start-to-start
// cadence, never reciprocal GPU pass time as FPS. Percentiles use linear n-1 interpolation.
import fs from 'node:fs';
import path from 'node:path';
const dir=path.resolve(process.argv[2]??'build/perf01/campaign');
const manifest=JSON.parse(fs.readFileSync(path.join(dir,'manifest.json'),'utf8').replace(/^\uFEFF/,''));
const csv=file=>{
  const lines=fs.readFileSync(file,'utf8').trim().split(/\r?\n/);
  const keys=lines.shift().split(',');
  return lines.map(line=>Object.fromEntries(line.split(',').map((v,i)=>[keys[i],Number(v)])));
};
const median=a=>quantile(a,.5);
function quantile(a,p){const b=[...a].sort((x,y)=>x-y),t=(b.length-1)*p,l=Math.floor(t);return b.length?b[l]+(b[Math.min(l+1,b.length-1)]-b[l])*(t-l):null;}
const mean=a=>a.reduce((s,v)=>s+v,0)/a.length;
const stats=a=>{
  const b=[...a].sort((x,y)=>x-y);
  const q=p=>{const t=(b.length-1)*p,l=Math.floor(t);return b[l]+(b[Math.min(l+1,b.length-1)]-b[l])*(t-l);};
  return {mean:mean(a),p50:q(.5),p95:q(.95),p99:q(.99),p999:q(.999),max:b.at(-1)};
};
const results=[];
for(const file of fs.readdirSync(dir).filter(n=>n.endsWith('.frames.csv'))){
  const name=file.replace('.frames.csv',''),[scenario,width,variant,round]=name.split('-');
  const all=csv(path.join(dir,file)), rows=all.filter(r=>r.seconds-r.wall_us/1e6>=2);
  const gpu=csv(path.join(dir,name+'.gpu.csv')), memory=csv(path.join(dir,name+'.memory.csv'));
  const byId=new Map(gpu.map(r=>[r.submission,r]));
  const errors=[];
  const processes=JSON.parse(fs.readFileSync(path.join(dir,name+'.processes.json'),'utf8').replace(/^\uFEFF/,''));
  if(processes.after.some(p=>/^(cl|link|ninja|MSBuild|agi_.*)$/.test(p.ProcessName)))errors.push('concurrent build/test at end');
  if(all.at(-1)?.seconds<manifest.seconds-.1)errors.push('capture ended early');
  if(!rows.length)throw Error('No post-warmup samples: '+name);
  for(let i=0;i<all.length;i++){
    const r=all[i];
    if(!r.cpu_complete||r.cpu_drops||!Number.isFinite(r.wall_us)||r.wall_us<=0)errors.push('invalid CPU frame '+r.submission);
    if(r.width!==Number(width)||r.height!==Number(width)*9/16)errors.push('resolution mismatch');
    if(i&&r.submission!==all[i-1].submission+1)errors.push('CPU submission gap');
    if(r.paused&&r.ticks)errors.push('menu simulated ticks');
    if(r.dropped_draws||r.upload_overflows)errors.push('draw/upload overflow');
    if(!byId.get(r.submission)?.valid)errors.push('missing/invalid GPU '+r.submission);
  }
  if(byId.size!==gpu.length)errors.push('duplicate GPU ID');
  if(!memory.every(m=>m.ram_valid&&m.vram_budget>0))errors.push('memory query unavailable');
  if(scenario==='magic'&&Math.max(...all.map(r=>r.casts))<5)errors.push('insufficient magic casts');
  if(scenario==='physics'&&Math.max(...rows.map(r=>r.field_bodies))<5)errors.push('insufficient bodies under gravity');
  if(scenario==='walk'&&Math.hypot(all.at(-1).x-all[0].x,all.at(-1).z-all[0].z)<5)errors.push('walk did not traverse village');
  if(scenario==='menus'&&mean(rows.map(r=>r.paused))<.9)errors.push('menu replay did not stay open');
  const series={};
  for(const k of Object.keys(rows[0]))series[k]=stats(rows.map(r=>r[k]));
  const gpuSeries={};
  for(const k of Object.keys(gpu[0]))gpuSeries[k]=stats(rows.map(r=>byId.get(r.submission)?.[k]??NaN));
  const memorySeries={};
  for(const k of Object.keys(memory[0]))memorySeries[k]=stats(memory.filter(r=>r.seconds>=2).map(r=>r[k]));
  const bins=[];
  for(let start=2;start<8;start++){
    const b=rows.filter(r=>r.seconds>=start&&r.seconds<start+1);
    if(b.length)bins.push({second:start,n:b.length,wall:stats(b.map(r=>r.wall_us)),gpu:stats(b.map(r=>byId.get(r.submission).GpuFrame_us)),draws:mean(b.map(r=>r.forward_draws)),ticks:b.reduce((s,r)=>s+r.ticks,0),magic:mean(b.map(r=>r.active_magic))});
  }
  results.push({name,scenario,width:Number(width),variant,round:Number(round),samples:rows.length,
    seconds:rows.reduce((s,r)=>s+r.wall_us,0)/1e6,fps:1e6/series.wall_us.mean,
    over16ms:rows.filter(r=>r.wall_us>1000000/60).length,over33ms:rows.filter(r=>r.wall_us>1000000/30).length,
    cold:stats(all.filter(r=>r.seconds<2).map(r=>r.wall_us)),series,gpu:gpuSeries,memory:memorySeries,bins,
    routeEnd:{x:all.at(-1).x,y:all.at(-1).y,z:all.at(-1).z,sim:all.at(-1).sim_seconds,casts:all.at(-1).casts},
    slowest:[...rows].sort((a,b)=>b.wall_us-a.wall_us).slice(0,10).map(r=>({frame:r,gpu:byId.get(r.submission),
      precedingGpu:[byId.get(r.submission-2),byId.get(r.submission-1)]})),
    errors:[...new Set(errors)]});
}
const cells=[];
for(const scenario of ['walk','magic','physics','menus'])for(const width of [1920,2560,3840]){
  const cell=results.filter(r=>r.scenario===scenario&&r.width===width);if(!cell.length)continue;
  const a=cell.filter(r=>r.variant!=='AA'),aa=cell.filter(r=>r.variant==='AA');
  const summary={scenario,width,processes:cell.length,minSamples:Math.min(...cell.map(r=>r.samples)),fps:median(a.map(r=>r.fps)),fpsRange:[Math.min(...a.map(r=>r.fps)),Math.max(...a.map(r=>r.fps))],metrics:{},control:{}};
  for(const k of ['mean','p50','p95','p99','p999','max']) {
    summary.metrics[k]=median(a.map(r=>r.series.wall_us[k]));
    if(aa.length)summary.control[k]=100*(median(aa.map(r=>r.series.wall_us[k]))/summary.metrics[k]-1);
  }
  summary.observedMax=Math.max(...cell.map(r=>r.series.wall_us.max));
  summary.over16ms=cell.reduce((s,r)=>s+r.over16ms,0);
  summary.errors=cell.flatMap(r=>r.errors.map(e=>r.name+': '+e));
  cells.push(summary);
}
fs.writeFileSync(path.join(dir,'analysis.json'),JSON.stringify({percentile:'linear (n-1)*p',warmupSeconds:2,results,cells},null,2));
console.log('scenario res processes minN FPS P50/P95/P99/P99.9/max(ms) A/A P95/P99(%)');
for(const c of cells)console.log(`${c.scenario} ${c.width} ${c.processes} ${c.minSamples} ${c.fps.toFixed(1)} ${['p50','p95','p99','p999'].map(k=>(c.metrics[k]/1000).toFixed(3)).join('/')} / ${(c.observedMax/1000).toFixed(3)} ${['p95','p99'].map(k=>(c.control[k]??NaN).toFixed(1)).join('/')} errors=${c.errors.length}`);
if(cells.some(c=>c.errors.length))process.exitCode=1;
