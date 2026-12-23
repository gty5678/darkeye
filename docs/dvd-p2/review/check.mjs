// node check.mjs ROOT [shelf3 main3 combine preview defer async] > rounds.csv
import assert from 'node:assert/strict'
import {readFileSync} from 'node:fs'
import {join} from 'node:path'
import {groupValidator,identity,intervals} from '../verify.mjs'

const [root,...groups]=process.argv.slice(2)
const arms={shelf3:['legacy','predict','budget'],main3:['legacy','predict','budget'],
  combine:['predict'],preview:['budget'],defer:['budget'],async:['budget']}
const percent=s=>100*s.missing/s.visible
const p95=values=>values.sort((a,b)=>a-b)[Math.ceil(values.length*.95)-1]
const load=(dir,mode,round,cache)=>JSON.parse(readFileSync(join(root,dir,[mode,round,cache].join('-')+'.json')))
const seen=new Set()
const rows=[]
for(const dir of groups.length?groups:Object.keys(arms)) {
  const group=groupValidator(arms[dir])
  for(const cache of ['cold','warm']) for(const round of [1,2,3]) {
    const ref=load(dir==='main3'?dir:'shelf3','legacy',round,cache)
    const base=Object.fromEntries(ref.segments.map(s=>[s.phase,s]))
    const threshold=percent(base.drag180)
    const limit=threshold>=2?threshold/2:threshold+.5
    for(const mode of arms[dir]) {
      const j=load(dir,mode,round,cache)
      group.add(j,round,cache)
      assert.equal(j.mode,mode)
      assert.equal(j.experiment,arms[dir].length===1?dir:'default')
      assert.equal(j.environment.host,dir==='main3'?'demo':'shelf-init')
      assert.deepEqual(identity(j),identity(ref))
      assert(!seen.has(j.runId))
      seen.add(j.runId)
      const s=Object.fromEntries(j.segments.map(s=>[s.phase,s]))
      const frames=phase=>j.frames.filter(f=>f.phase===phase)
      const fast=frames('drag180'),regular=frames('drag60')
      const stats=intervals(j.frames)
      const stop=stats.stop.stableMs==null?null:stats.stop.firstFrame+stats.stop.stableMs-s.stop.start
      // Preview arms may change the request itself. Require each visible ID
      // to use its settled request, even if a short-lived preview was "final".
      const stopped=frames('stop')
      const settled=new Map(stopped.at(-1).bindingsUsed.map(b=>[b.id,b.request]))
      const lastLow=stopped.findLastIndex(f=>f.missing.length || f.bindingsUsed.some(b=>
        !b.final || b.request!==settled.get(b.id)))
      const targetStop=stopped[lastLow+1]?.submittedMs-s.stop.start
      const saving=100*(1-s.drag60.business/base.drag60.business)
      const holes=fast.flatMap(f=>f.holes)
      const keys=new Set(holes.map(h=>h.key))
      // A return trip can reuse the same key. Use the first drag result,
      // never a later reload from the reverse, jump or restore segments.
      const events=j.decodeTrace.filter(e=>keys.has(e.key))
      const demand=events.filter(e=>e.event==='demand')
      const results=new Map()
      for(const e of events) if(e.event==='result' && e.delivered>=s.drag180.start &&
        e.queued<=s.drag180.end && !results.has(e.key)) results.set(e.key,e)
      const completed=[...results.values()]
      const writes=events.filter(e=>e.event==='write')
      const generated=completed.filter(e=>e.readMs>0)
      const batches=fast.flatMap(f=>f.deliveryBatches)
      rows.push({dir,mode,round,cache,frames180:fast.length,missing180:percent(s.drag180),
        limit,pass180:mode==='legacy'||cache!=='cold'?'':percent(s.drag180)<=limit,
        any180:fast.filter(f=>f.missing.length).length,
        center180:fast.filter(f=>f.missing.some(id=>Math.abs(Number(id)-f.slot)<=4)).length,
        edge180:fast.reduce((n,f)=>n+f.holes.filter(h=>Math.abs(Number(h.id)-f.slot)>=12).length,0),
        holes:holes.length,lost180:stats.drag180.lost,p95180:s.drag180.p95,
        missing60:percent(s.drag60),p9560:s.drag60.p95,limitP95:base.drag60.p95*1.1,
        slow60:regular.slice(1).filter(f=>f.interval>25).length,intervals60:regular.length-1,
        saving,stop,targetStop:Number.isFinite(targetStop)?targetStop:null,passWarm:cache==='cold'||mode==='legacy'?'':percent(s.drag60)<=1&&
          s.drag60.p95<=base.drag60.p95*1.1&&saving>=70&&stop!=null&&stop<=250&&targetStop<=250,
        reverse:percent(s.dragReverse),jump30:percent(s.jump30),restore:stats.restore.allReadyMs,
        ready:holes.filter(h=>h.stage==='ready').length,decoding:holes.filter(h=>h.stage==='decoding').length,
        depth95:p95(batches.map(b=>b.depth)),oldest95:p95(batches.map(b=>b.oldestVisibleMs)),
        applied:fast.reduce((n,f)=>n+f.appliedCovers,0),
        demandKeys:demand.length,predicted:demand.filter(e=>e.predicted).length,
        predictedHit:demand.filter(e=>e.predicted&&e.hit).length,results:completed.length,
        queue95:p95(completed.map(e=>e.worker-e.queued)),read95:p95(generated.map(e=>e.readMs)),
        pack95:p95(generated.map(e=>e.packMs)),write95:p95(generated.map(e=>e.writeMs<0?
          writes.find(w=>w.key===e.key)?.writeMs:e.writeMs).filter(Number.isFinite)),
        delivery95:p95(completed.map(e=>e.delivered-e.posted)),
        feedback95:p95(fast.map(f=>f.submittedMs-f.ms)),
        nextRender95:p95(fast.slice(1).map((f,i)=>f.renderStartMs-fast[i].submittedMs)),runId:j.runId})
    }
  }
  group.finish()
}
console.log(Object.keys(rows[0]).join(','))
for(const row of rows) console.log(Object.values(row).map(v=>typeof v==='number'&&!Number.isInteger(v)?v.toFixed(3):v).join(','))
