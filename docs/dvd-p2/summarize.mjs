// node summarize.mjs DIRECTORY > segments.csv
import {readFileSync} from 'node:fs'
import assert from 'node:assert/strict'
import {identity,intervals,modes,groupValidator} from './verify.mjs'
const dir=process.argv[2]
const selected=process.argv[3]?.split(',')??modes
assert(selected.length&&selected.every(m=>modes.includes(m)))
const group=groupValidator(selected)
let baseline,version
const median=x=>[...x].sort((a,b)=>a-b)[1]
const percent=(n,d)=>d ? (100*n/d).toFixed(3) : ''
const percentile=(x,p)=>x.sort((a,b)=>a-b)[Math.ceil(x.length*p)-1]??''
console.log('mode,round,cache,phase,frames,p50,p95,p99,above33pct,above50pct,visible,missing,missingPct,entered,lost,firstP95ms,baseBytes,allBytes,coldHits,diskHitPct,stopMs,oversize,peakColdBytes,peakColdCount,repeatBytes,spineBytes,fullOrEdgeBytes,deliveryP95ms,readyP95ms,cpuP95ms,peakImageBytes,peakActiveBytes,clicks,fullMisses,clickToFullP95ms,workerReadMs,queueMs,cancelled,late,above25pct,allReadyMs,stableStopMs,targetP95ms,targetLost,requestHoles,decodeHoles,readyHoles,drawHoles,proofStatus,rebuildMs')
for(const mode of selected) {
  for(const cache of ['cold','warm']) {
    const runs=[]
    for(const round of [1,2,3]) {
      const run=JSON.parse(readFileSync(dir+'/'+[mode,round,cache].join('-')+'.json'))
      assert.equal(run.error,'')
      assert.equal(run.mode,mode)
      version??=run.version
      assert.equal(run.version,version)
      assert([1,2,3].includes(version))
      if(version>=2) group.add(run,round,cache)
      baseline??=identity(run)
      assert.deepEqual(identity(run),baseline,'mixed builds, inputs or devices')
      assert(!run.captures)
      const env=run.environment
      assert.deepEqual([env.pixelWidth,env.pixelHeight,env.samples],[1280,720,4])
      assert(env.lighting.ao)
      assert.equal(new Set(env.covers.map(c=>c.sha256)).size,1000)
      assert.equal(run.frames.at(-1).deferred,0)
      assert(run.frames.at(-1).generation>run.frames[0].generation)
      assert.equal(run.clicks.length,3)
      const stats=intervals(run.frames)
      const segments=Object.fromEntries(run.segments.map(s=>[s.phase,
        {...s,entered:0,lost:0,first:[],target:[],...stats[s.phase],rows:run.frames.filter(f=>f.phase===s.phase)}]))
      const ratio=percent(run.diskHits,run.diskHits+run.diskMisses)
      let previous={}
      for(const s of Object.values(segments)) {
        const clicks=run.clicks.filter(c=>c.elapsed>=s.start && c.elapsed<s.end)
        const restored=clicks.map(c=>run.frames.find(f=>f.elapsed>=c.elapsed && f.selection===c.id && f.full && (version===1 ? f.elapsed<(run.clicks.find(x=>x.elapsed>c.elapsed)?.elapsed??Infinity) : f.selectionRequest===c.request))?.elapsed-c.elapsed)
          .filter(Number.isFinite)
        const sum=key=>s.rows.reduce((n,f)=>n+f[key],0)
        const p95=key=>percentile(s.rows.map(f=>f[key]),.95)
        const peak=key=>Math.max(0,...s.rows.map(f=>f[key]))
        const last=s.rows.at(-1)??previous
        const delta=key=>(last[key]??0)-(previous[key]??0)
        const clean=s.rows.find(f=>!f.missing.length)
        const stop=s.phase==='stop'&&clean ? clean.elapsed-s.start : ''
        const stable=s.phase==='stop'&&s.stableMs!=null ? s.rows[0].elapsed+s.stableMs-s.start : ''
        const slow=s.rows.slice(1).filter(f=>f.interval>25).length
        const holes=s.rows.flatMap(f=>f.holes??[])
        assert.equal(s.rows.length,s.frames)
        console.log([mode,round,cache,s.phase,s.frames,s.p50,s.p95,s.p99,
          percent(s.over33,Math.max(0,s.frames-1)),percent(s.over50,Math.max(0,s.frames-1)),s.visible,s.missing,
          percent(s.missing,s.visible),s.entered,s.lost,percentile(s.first,.95),s.business,s.all,s.hits,ratio,stop,
          s.rows.filter(f=>f.oversizeCount).length,Math.max(0,...s.rows.map(f=>f.coldBytes)),
          peak('coldCount'),sum('repeatedBytes'),sum('spine'),sum('cover'),p95('deliveryMs'),p95('readyMaxMs'),
          p95('cpu'),peak('cpuImageBytes'),peak('activeBytes'),clicks.length,clicks.length-restored.length,
          percentile(restored,.95),delta('decodeMs'),delta('queueMs'),delta('cancelled'),delta('late'),
          percent(slow,Math.max(0,s.frames-1)),s.allReadyMs,stable,percentile(s.target,.95),
          version>=2?s.targetLost:'',...['request','decoding','ready','draw'].map(stage=>
            version>=2?holes.filter(h=>h.stage===stage).length:''),
          version===1?'unverifiable':mode==='budget'||mode==='resident'?'checked':'unbudgeted',s.recoveryMs].join(','))
        previous=last
      }
      const {drag60:a,drag180:b,dragReverse:c}=segments
      assert(a.frames&&b.frames&&c.frames)
      assert(Math.abs(a.to-380)<1 && Math.abs(b.to-740)<1 && Math.abs(c.to-380)<1)
      runs.push([a.p95,100*a.missing/a.visible,a.business/1048576,100*b.missing/b.visible,
        100*c.missing/c.visible,c.business/1048576,c.hits,Number(ratio),segments.stop.rows.find(f=>!f.missing.length)?.elapsed-segments.stop.start,
        run.segments.reduce((n,s)=>n+s.all,0)/1048576,c.rows.reduce((n,f)=>n+f.repeatedBytes,0)/1048576,
        a.rows.reduce((n,f)=>n+f.spine,0)/1048576])
    }
    console.error(mode,cache,runs[0].map((_,i)=>median(runs.map(row=>row[i])).toFixed(3)).join(' '))
  }
}
if(version>=2) group.finish()
