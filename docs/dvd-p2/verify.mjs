import assert from 'node:assert/strict'

import {createHash} from 'node:crypto'
const digest=value=>createHash('sha256').update(JSON.stringify(value)).digest('hex')
export const inputDigest=j=>digest([j.order,j.environment.covers])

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
  assert.equal(f.front.length,f.visible)
  const ids=[...f.missing,...f.bindingsUsed.map(b=>b.id)]
  assert.equal(new Set(ids).size,ids.length)
  assert.deepEqual(new Set(ids),new Set(f.front))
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
  assert([2,3].includes(j.version))
  if(j.version===3) {
    assert.match(j.runId,/^[a-f0-9-]{36}$/)
    assert([1,2,3].includes(j.round)&&['cold','warm'].includes(j.cache))
    assert.equal(j.inputDigest,inputDigest(j))
    assert.equal(j.pendingAfterFeedback,0)
  }
  assert.equal(j.environment.state.pendingCovers,0)
  const pending=j.frames.at(-1).pending
  assert(Number.isInteger(pending)&&pending>=0&&pending<=j.frames.at(-1).resident+1)
  if(j.version===3) assert.equal(pending,j.pendingAtRecord)
  assert.equal(j.error,'')
  assert(!j.captures && modes.includes(j.mode))
  assert.deepEqual(j.segments.map(s=>s.phase),phases)
  let last=-Infinity,draw=0,window=0
  for(const f of j.frames) {
    assert(f.submittedMs>=last&&f.drawId>draw&&f.window>window)
    assert.equal(f.interval,draw?f.submittedMs-last:0)
    last=f.submittedMs
    draw=f.drawId
    window=f.window
    validateFrame(f,j.mode)
  }
  assert.equal(j.segments.reduce((n,s)=>n+s.frames,0),j.frames.length)
  let end=-Infinity
  for(const s of j.segments) {
    assert(s.start>=end&&s.end>=s.start)
    end=s.end
    const rows=j.frames.filter(f=>f.phase===s.phase)
    assert.equal(rows.length,s.frames,s.phase)
    assert.equal(rows.reduce((n,f)=>n+f.visible,0),s.visible)
    assert.equal(rows.reduce((n,f)=>n+f.missing.length,0),s.missing)
    const times=rows.slice(1).map((f,i)=>f.submittedMs-rows[i].submittedMs).sort((a,b)=>a-b)
    for(const p of [50,95,99]) assert.equal(s['p'+p],times[Math.ceil(times.length*(p/100))-1]??null)
    assert.equal(s.over33,times.filter(t=>t>33.3).length)
    assert.equal(s.over50,times.filter(t=>t>50).length)
    const sum=key=>rows.reduce((n,f)=>n+f[key],0)
    assert.equal(s.business,sum('cover')+sum('spine'))
    assert.equal(s.all,sum('uploads'))
    assert.equal(s.hits,sum('hits'))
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

// Keep only fingerprints while streaming the large archives. V2 lacks run metadata.
export function groupValidator(selected) {
  assert(selected.length&&new Set(selected).size===selected.length)
  const ids=new Set(), traces=new Set(), slots=new Set(), counts=new Map()
  let baseline
  return {
    add(j,round,cache) {
      validateRun(j)
      assert(selected.includes(j.mode))
      const fingerprint=digest([j.version,identity(j),j.experiment])
      baseline??=fingerprint
      assert.equal(fingerprint,baseline,'mixed builds, inputs or devices')
      const trace=digest(j.frames.map(f=>[f.ms,f.submittedMs]))
      assert(!traces.has(trace),'duplicate trace')
      traces.add(trace)
      if(j.version===3) {
        if(round!=null) assert(j.round===round&&j.cache===cache)
        const slot=[j.mode,j.round,j.cache].join('-')
        assert(!ids.has(j.runId)&&!slots.has(slot),'duplicate run or slot')
        ids.add(j.runId)
        slots.add(slot)
      }
      counts.set(j.mode,(counts.get(j.mode)??0)+1)
    },
    finish() { for(const mode of selected) assert.equal(counts.get(mode),6) }
  }
}

export function validateGroup(runs,selected) {
  const group=groupValidator(selected)
  for(const j of runs) group.add(j)
  group.finish()
}
