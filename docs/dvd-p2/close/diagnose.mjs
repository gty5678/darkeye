import {readFileSync,readdirSync} from 'node:fs'
import assert from 'node:assert/strict'
import {validateFrame} from '../verify.mjs'
const root=process.argv[2]
const median=values=>values.sort((a,b)=>a-b)[Math.floor(values.length/2)]?.toFixed(3)??''
const delta=(rows,fn)=>median(rows.map(fn))
console.log('run,frames,oversize,unmatched,superseded,lostFeedback,staleDiscarded,pendingAfterSettle,prefetchHits,diskHits,diskMisses,reverseCancelled,slow60,intervals60,slowWithDeferred,slowInputToUpdateMs,slowUpdateToDrawMs,slowCpuMs,slowRecordedToFeedbackMs,fastRecordedToFeedbackMs,missing180,request,decoding,ready,draw,generated180,generateMs,workerToDiskMs,workerQueueMs,readHitMs,stopReflares,frames180,anyMissing180,centerMissing180,edgeHoles180,visibleWaitP95,applied180,feedbackP95,nextRenderP95')
for(const name of readdirSync(root).filter(n=>n.endsWith('.json')).sort()) {
  const j=JSON.parse(readFileSync(root+'/'+name))
  const rows=phase=>j.frames.filter(f=>f.phase===phase)
  const last=j.frames.at(-1)
  const regular=rows('drag60').slice(1)
  const slow=regular.filter(f=>f.interval>25)
  const fast=regular.filter(f=>f.interval<=25)
  const holes=rows('drag180').flatMap(f=>f.holes)
  const bindings=new Map()
  for(const f of rows('drag180')) for(const b of f.bindingsUsed)
    if(b.queued>=j.segments.find(s=>s.phase==='drag180').start) bindings.set(b.key,b)
  const generated=[...bindings.values()].filter(b=>!b.diskHit&&b.decoded>=b.disk)
  const hits=[...bindings.values()].filter(b=>b.diskHit)
  const drag=rows('drag180')
  const p95=values=>values.sort((a,b)=>a-b)[Math.ceil(values.length*.95)-1]?.toFixed(3)??''
  const stopped=rows('stop')
  const first=stopped.findIndex(f=>!f.missing.length)
  const oversize=j.frames.filter(f=>f.oversizeCount)
  assert.equal(holes.length,rows('drag180').reduce((n,f)=>n+f.missing.length,0))
  assert.equal(j.environment.state.pendingCovers,0)
  for(const f of oversize) validateFrame(f,j.mode)
  console.log([name,j.frames.length,oversize.length,last.unmatched,last.superseded,last.lostFeedback,last.staleDiscarded,
    j.environment.state.pendingCovers,j.prefetchHits,j.diskHits,j.diskMisses,rows('dragReverse').at(-1).cancelled-rows('drag180').at(-1).cancelled,
    slow.length,regular.length,slow.filter(f=>f.deferred).length,
    delta(slow,f=>f.updateMs-f.inputMs),delta(slow,f=>f.renderStartMs-f.updateMs),delta(slow,f=>f.cpu),
    delta(slow,f=>f.submittedMs-f.ms),delta(fast,f=>f.submittedMs-f.ms),holes.length,
    ...['request','decoding','ready','draw'].map(stage=>holes.filter(h=>h.stage===stage).length),
    generated.length,delta(generated,b=>b.decoded-b.disk),delta(generated,b=>b.disk-b.worker),
    delta(generated,b=>b.worker-b.queued),delta(hits,b=>b.disk-b.worker),
    first<0?'never':stopped.slice(first).filter(f=>f.missing.length).length,
    drag.length,drag.filter(f=>f.missing.length).length,
    drag.filter(f=>f.missing.some(id=>Math.abs(Number(id)-f.slot)<=4)).length,
    drag.reduce((n,f)=>n+f.missing.filter(id=>Math.abs(Number(id)-f.slot)>=12).length,0),
    p95(drag.flatMap(f=>f.deliveryBatches?.map(b=>b.oldestVisibleMs)??[])),
    j.version===3?drag.reduce((n,f)=>n+f.appliedCovers,0):'',
    p95(drag.map(f=>f.submittedMs-f.ms)),p95(drag.slice(1).map((f,i)=>f.renderStartMs-drag[i].submittedMs))].join(','))
}
