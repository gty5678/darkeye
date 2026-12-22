import assert from 'node:assert/strict'

export const modes=['legacy','spine','predict','budget','resident']
export const phases='startup position drag60 drag180 dragReverse stop jump6 jump750 jump30 wheel shift keyboard focus open return revisit hide restore'.split(' ')

export function intervals(frames) {
  const active=new Map(), result={}
  function leave(id) {
    const v=active.get(id)
    if(!v.ready) ++v.segment.lost
    if(!v.final) ++v.segment.targetLost
    active.delete(id)
  }
  let prior
  for(const f of frames) {
    const s=result[f.phase]??={entered:0,lost:0,first:[],target:[],targetLost:0,missing:0,firstFrame:f.submittedMs,rebuilds:0}
    if(f.phase==='restore' && prior?.phase!=='restore')
      for(const id of active.keys()) leave(id)
    else if(prior && prior.generation!==f.generation) {
      ++s.rebuilds
      s.recoveryStart=f.submittedMs
    }
    s.missing+=f.missing.length
    if(!f.missing.length) {
      s.allReadyMs??=f.submittedMs-s.firstFrame
      s.stableMs??=f.submittedMs-s.firstFrame
      if(s.recoveryStart!=null) {
        s.recoveryMs=f.submittedMs-s.recoveryStart
        delete s.recoveryStart
      }
    } else delete s.stableMs
    for(const id of active.keys()) if(!f.front.includes(id)) leave(id)
    for(const id of f.front) {
      if(!active.has(id)) {
        ++s.entered
        active.set(id,{segment:s,start:f.submittedMs})
      }
      const v=active.get(id)
      if(f.missing.includes(id)) continue
      if(!v.ready) {
        v.ready=true
        v.segment.first.push(f.submittedMs-v.start)
      }
      if(!v.final && f.bindingsUsed?.some(b=>b.id===id&&b.final)) {
        v.final=true
        v.segment.target.push(f.submittedMs-v.start)
      }
    }
    prior=f
  }
  for(const id of active.keys()) leave(id)
  return result
}

export function validateFrame(f,mode) {
  assert.equal(f.wrong,0)
  assert.equal(f.failed,0)
  assert.equal(f.visible,new Set(f.front).size)
  assert.equal(f.visible,f.missing.length+f.bindingsUsed.length)
  assert(f.coldCount<=64 && f.coldBytes<=8388608)
  assert(f.submittedMs>=f.ms)
  assert.equal(f.failedDraws,0)
  assert.equal(f.staleApplied,0)
  for(const b of f.bindingsUsed) {
    assert(b.version && b.version===b.expected,'version mismatch')
    assert(f.front.includes(b.id)&&!f.missing.includes(b.id))
    assert(!(b.final&&b.packed&&!b.targetPacked),'invalid layout')
    assert(b.request && b.key)
  }
  if(mode!=='budget'&&mode!=='resident') return
  assert(f.count<=8)
  const base=f.cover+f.spine
  if(base<=4194304) return assert.equal(f.oversizeCount,0)
  assert.equal(f.count,1)
  assert.equal(f.oversizeCount,1)
  const p=f.proof
  assert(p && p.purpose==='original' && p.key && p.id && p.version && p.interaction>0)
  assert(['focus','hover','return'].includes(p.reason))
  assert.equal(p.base,base)
  assert.equal(p.excess,base-4194304)
  assert.equal(f.excess,p.excess)
  assert.equal(p.window,f.window)
  assert(f.uploadDraw>0 && f.uploadDraw<=f.drawId)
  assert(f.uploadDemands.some(o=>['id','key','reason','version','interaction'].every(k=>o[k]===p[k])))
}

export function validateRun(j) {
  assert.equal(j.version,2)
  assert.equal(j.error,'')
  assert(!j.captures && modes.includes(j.mode))
  assert.deepEqual(j.segments.map(s=>s.phase),phases)
  let last=-Infinity,draw=0,window=0
  for(const f of j.frames) {
    assert(f.submittedMs>=last&&f.drawId>draw&&f.window>window)
    last=f.submittedMs
    draw=f.drawId
    window=f.window
    validateFrame(f,j.mode)
  }
  let end=-Infinity
  for(const s of j.segments) {
    assert(s.start>=end&&s.end>=s.start)
    end=s.end
    const rows=j.frames.filter(f=>f.phase===s.phase)
    assert.equal(rows.length,s.frames,s.phase)
    assert.equal(rows.reduce((n,f)=>n+f.visible,0),s.visible)
    assert.equal(rows.reduce((n,f)=>n+f.missing.length,0),s.missing)
    if(s.phase!=='hide') assert(s.frames>0&&s.visible>0,s.phase)
    else assert(s.end-s.start>1000)
  }
  for(const phase of ['drag60','drag180','dragReverse','wheel','shift','keyboard'])
    assert(j.inputs.some(e=>e.phase===phase),phase)
  assert.deepEqual(j.clicks.map(c=>c.request),[1,2,3])
  assert(j.frames.at(-1).generation>j.frames[0].generation)
  assert.equal(j.frames.at(-1).deferred,0)
  assert.equal(j.order.length,1000)
  assert.equal(new Set(j.environment.covers.map(c=>c.sha256)).size,1000)
  assert.equal(j.environment.build.dirty,false)
  assert(j.environment.build.commit)
  assert.equal(j.environment.cpuBudget,33554432)
  assert.deepEqual([j.environment.pixelWidth,j.environment.pixelHeight,j.environment.samples],[1280,720,4])
  assert(j.environment.lighting.ao&&j.environment.lighting.ibl&&j.environment.lighting.shadows)
}

export function identity(j) {
  const e=j.environment
  return [e.build.commit,e.qtVersion,e.backend,e.deviceName,e.deviceId,e.vendorId,e.deviceType,e.dpr,
    j.refresh,e.lighting,e.motionLevel,e.pixelWidth,e.pixelHeight,e.samples,e.frameLimit,e.cpuBudget,e.host,
    j.order,e.covers]
}

export function validateGroup(runs,selected) {
  assert.equal(runs.length,selected.length*6)
  for(const mode of selected) assert.equal(runs.filter(j=>j.mode===mode).length,6)
  for(const j of runs) {
    validateRun(j)
    assert.deepEqual(identity(j),identity(runs[0]),'mixed builds, inputs or devices')
  }
}
