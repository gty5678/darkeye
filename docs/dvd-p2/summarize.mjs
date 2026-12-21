// node summarize.mjs DIRECTORY > segments.csv
import {readFileSync} from 'node:fs'
import assert from 'node:assert/strict'
const dir=process.argv[2]
const median=x=>[...x].sort((a,b)=>a-b)[1]
const percent=(n,d)=>d ? (100*n/d).toFixed(3) : ''
const percentile=(x,p)=>x.sort((a,b)=>a-b)[Math.ceil(x.length*p)-1]??''
console.log('mode,round,cache,phase,frames,p50,p95,p99,above33pct,above50pct,visible,missing,missingPct,entered,lost,firstP95ms,baseBytes,allBytes,coldHits,diskHitPct,stopMs,oversize,peakColdBytes,peakColdCount,repeatBytes,spineBytes,fullOrEdgeBytes,deliveryP95ms,readyP95ms,cpuP95ms,peakImageBytes,peakActiveBytes,clicks,fullMisses,clickToFullP95ms,workerReadMs,queueMs,cancelled,late')
for(const mode of ['legacy','spine','predict','budget','resident']) {
  for(const cache of ['cold','warm']) {
    const runs=[]
    for(const round of [1,2,3]) {
      const run=JSON.parse(readFileSync(dir+'/'+[mode,round,cache].join('-')+'.json'))
      assert.equal(run.error,'')
      assert.equal(run.mode,mode)
      assert.equal(run.version,1)
      assert(!run.captures)
      const env=run.environment
      assert.deepEqual([env.pixelWidth,env.pixelHeight,env.samples],[1280,720,4])
      assert(env.lighting.ao)
      assert.equal(new Set(env.covers.map(c=>c.sha256)).size,1000)
      assert.equal(run.frames.at(-1).deferred,0)
      assert(run.frames.at(-1).generation>run.frames[0].generation)
      assert.equal(run.clicks.length,3)
      const segments=Object.fromEntries(run.segments.map(s=>[s.phase,{...s,entered:0,lost:0,first:[],rows:[]}]))
      const active=new Map()
      // Attribute a departure to the segment where the item entered.
      for(const f of run.frames) {
        const s=segments[f.phase]
        s.rows.push(f)
        assert.equal(f.wrong,0)
        assert.equal(f.visible,f.front.length)
        assert(f.coldBytes<=8388608 && f.coldCount<=64)
        if(mode==='budget'||mode==='resident')
          assert(f.count<=8 && (f.spine+f.cover<=4194304 || f.count===1))
        for(const [id,v] of active) if(!f.front.includes(id)) {
          if(!v.ready) v.s.lost++
          active.delete(id)
        }
        for(const id of f.front) {
          if(!active.has(id)) {
            s.entered++
            active.set(id,{s,start:f.submittedMs,ready:false})
          }
          const v=active.get(id)
          if(!v.ready && !f.missing.includes(id)) {
            v.ready=true
            v.s.first.push(f.submittedMs-v.start)
          }
        }
      }
      for(const v of active.values()) if(!v.ready) v.s.lost++
      const ratio=percent(run.diskHits,run.diskHits+run.diskMisses)
      let previous={}
      for(const s of Object.values(segments)) {
        const clicks=run.clicks.filter(c=>c.elapsed>=s.start && c.elapsed<s.end)
        const restored=clicks.map(c=>run.frames.find(f=>f.elapsed>=c.elapsed && f.selection===c.id && f.full)?.elapsed-c.elapsed)
          .filter(Number.isFinite)
        const sum=key=>s.rows.reduce((n,f)=>n+f[key],0)
        const p95=key=>percentile(s.rows.map(f=>f[key]),.95)
        const peak=key=>Math.max(0,...s.rows.map(f=>f[key]))
        const last=s.rows.at(-1)??previous
        const delta=key=>(last[key]??0)-(previous[key]??0)
        const clean=s.rows.find(f=>!f.missing.length)
        const stop=s.phase==='stop'&&clean ? clean.elapsed-s.start : ''
        assert.equal(s.rows.length,s.frames)
        console.log([mode,round,cache,s.phase,s.frames,s.p50,s.p95,s.p99,
          percent(s.over33,Math.max(0,s.frames-1)),percent(s.over50,Math.max(0,s.frames-1)),s.visible,s.missing,
          percent(s.missing,s.visible),s.entered,s.lost,percentile(s.first,.95),s.business,s.all,s.hits,ratio,stop,
          s.rows.filter(f=>f.oversizeCount).length,Math.max(0,...s.rows.map(f=>f.coldBytes)),
          peak('coldCount'),sum('repeatedBytes'),sum('spine'),sum('cover'),p95('deliveryMs'),p95('readyMaxMs'),
          p95('cpu'),peak('cpuImageBytes'),peak('activeBytes'),clicks.length,clicks.length-restored.length,
          percentile(restored,.95),delta('decodeMs'),delta('queueMs'),delta('cancelled'),delta('late')].join(','))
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
