import assert from 'node:assert/strict'
import {intervals,validateFrame,validateRun,validateGroup} from './verify.mjs'

const front=Array.from({length:34},(_,i)=>String(i))
const frames=[{front,missing:[],phase:'revisit',submittedMs:0,generation:1}]
for(const [i,t] of [0,4.4506,11.7576,28.4369,45.1514,61.7401,78.4103,95.0891,111.7137].entries())
  frames.push({front,phase:'restore',submittedMs:100+t,missing:front.slice(0,[34,26,18,10,5,1,0,0,0][i]),generation:2})
const restore=intervals(frames).restore
assert.equal(restore.entered,34)
assert.equal(restore.lost,0)
assert.equal(restore.missing,94)
assert(Math.abs(restore.first.sort((a,b)=>a-b)[32]-61.74)<.1)
assert(Math.abs(restore.allReadyMs-78.41)<.1)
frames[0].missing=['1']
assert.equal(intervals(frames).revisit.lost,1)
frames[1].phase='drag60'
assert.equal(intervals(frames).drag60.entered,0)
if(process.argv[2]) {
  const fs=await import('node:fs')
  const runs=fs.readdirSync(process.argv[2]).filter(n=>n.endsWith('.json')).map(n=>JSON.parse(fs.readFileSync(process.argv[2]+'/'+n)))
  const run=runs.find(j=>j.mode==='budget')
  validateRun(run)
  const selected=[...new Set(runs.map(j=>j.mode))]
  validateGroup(runs,selected)
  assert.throws(()=>validateGroup(Array(6).fill(run),['budget']))
  const f=run.frames.find(f=>f.bindingsUsed.length>=2&&f.missing.length>=2)
  const duplicate=xs=>[xs[1],...xs.slice(1)]
  for(const key of ['front','missing','bindingsUsed'])
    assert.throws(()=>validateFrame({...f,[key]:duplicate(f[key])},run.mode))
  assert.throws(()=>validateFrame({...f,missing:[f.bindingsUsed[0].id,...f.missing.slice(1)]},run.mode))
  for(const key of ['p50','p95','p99','business','all','over33','over50'])
    assert.throws(()=>validateRun({...run,segments:run.segments.map(s=>
      s.phase==='drag180'?{...s,[key]:s[key]+1}:s)}))
  assert.throws(()=>validateRun({...run,environment:{...run.environment,state:{pendingCovers:123}}}))
  assert.throws(()=>validateRun({...run,frames:[...run.frames.slice(0,-1),{...run.frames.at(-1),pending:123}]}))
  if(run.version===3) {
    assert.throws(()=>validateRun({...run,pendingAfterFeedback:123}))
    assert.throws(()=>validateRun({...run,pendingAtRecord:123}))
    assert.throws(()=>validateRun({...run,inputDigest:'bad'}))
    const pairs=runs.filter(j=>j.mode==='budget')
    for(const fields of [{runId:pairs[1].runId},{round:pairs[1].round,cache:pairs[1].cache}])
      assert.throws(()=>validateGroup([{...pairs[0],...fields},...pairs.slice(1)],['budget']))
  }
  const clone=structuredClone(run)
  const big=clone.frames.find(f=>f.oversizeCount)
  // A later draw may have replaced the selection in this same upload window.
  const refocused={...big,drawId:big.drawId+1,selection:'other',originals:[]}
  validateFrame(refocused,'budget')
  assert.throws(()=>validateFrame({...refocused,uploadDemands:[]},'budget'))
  assert.throws(()=>validateFrame({...refocused,uploadDraw:big.drawId+2},'budget'))
  big.proof.reason='shelf'
  assert.throws(()=>validateFrame(big,'budget'))
  delete big.proof
  assert.throws(()=>validateFrame(big,'budget'))
  const changed=structuredClone(run)
  changed.frames.find(f=>f.bindingsUsed.length).bindingsUsed[0].version='stale'
  assert.throws(()=>validateRun(changed))
  const empty=structuredClone(run)
  empty.frames=empty.frames.filter(f=>f.phase!=='wheel')
  assert.throws(()=>validateRun(empty))
  assert.throws(()=>validateGroup(runs.slice(1),selected))
  runs[0].environment.deviceName='other'
  assert.throws(()=>validateGroup(runs,selected))
}
