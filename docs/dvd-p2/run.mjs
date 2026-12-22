// node run.mjs DEMO FIXTURE_DIRECTORY NEW_OUTPUT_DIRECTORY [predict,budget] [--shelf]
import {spawnSync} from 'node:child_process'
import {existsSync,mkdirSync,readFileSync,appendFileSync,writeFileSync} from 'node:fs'
import {resolve,join} from 'node:path'
import {createHash} from 'node:crypto'
import assert from 'node:assert/strict'
import {identity,validateRun,modes} from './verify.mjs'

const [demo,fixture,root]=process.argv.slice(2,5).map(p=>resolve(p))
const selected=process.argv[5]?.split(',')??['predict','budget','resident','spine','legacy']
const shelf=process.argv.includes('--shelf')
assert(selected.every(m=>modes.includes(m)) && new Set(selected).size===selected.length)
mkdirSync(root)
function run(name,args,timeout) {
  const p=spawnSync(demo,args,{timeout,stdio:'inherit'})
  appendFileSync(join(root,'results.txt'),name+' '+p.status+'\n')
  if(p.error) throw p.error
  assert.equal(p.status,0,name)
}
function digest(data) {return createHash('sha256').update(data).digest('hex')}
function valid(cache,key) {
  assert(/^[a-f0-9]{64}$/.test(key))
  const path=join(cache,'dvd3d-v1-'+key+'.rgba')
  if(!existsSync(path)) return false
  const bytes=readFileSync(path)
  if(bytes.length<120 || bytes.readInt32BE()!==1 || bytes.toString('ascii',24,88)!==key) return false
  const w=bytes.readInt32BE(4),h=bytes.readInt32BE(8),p=bytes.readInt32BE(20)
  const l=Math.floor(.46*w),r=Math.ceil(.54*w)
  return h>0&&h<=32768&&w<=32768&&l>=16&&w-r>=16&&bytes.readInt32BE(12)===l&&bytes.readInt32BE(16)===r
    &&p===r-l+32&&bytes.length===120+4*p*h&&digest(bytes.subarray(120))===bytes.toString('hex',88,120)
}
if(!existsSync(fixture)) run('fixture',['--stream-generate',fixture],300000)
const input=join(fixture,'items.json')
const manifest=readFileSync(input)
const list=JSON.parse(manifest).items.sort((a,b)=>a.displayOrder-b.displayOrder)
assert.equal(list.length,1000)
writeFileSync(join(root,'manifest.txt'),digest(manifest)+'\n'+list.map(i=>i.stableId).join(' ')+'\n')
let baseline
for(const round of [1,2,3]) {
  const prior=new Map()
  for(const phase of ['cold','warm']) for(const mode of selected) {
    const cache=join(root,'cache-'+mode+'-'+round)
    const name=[mode,round,phase].join('-')
    const output=join(root,name+'.json')
    const keys=prior.get(mode)??[]
    const covered=keys.filter(k=>valid(cache,k))
    run(name,['--items',input,'--resolution','1280x720','--stream-cache',cache,
      '--dvd-stream-mode',mode,'--stream-benchmark',output,...shelf?['--stream-shelf']:[]],110000)
    const j=JSON.parse(readFileSync(output))
    validateRun(j)
    assert.equal(j.mode,mode)
    assert.deepEqual(j.order,list.map(i=>i.stableId))
    prior.set(mode,j.diskKeys)
    const fingerprint=digest(JSON.stringify(identity(j)))
    baseline??=fingerprint
    assert.equal(fingerprint,baseline)
    const confirmed=new Set(covered)
    appendFileSync(join(root,'coverage.ndjson'),JSON.stringify({name,fingerprint,needed:keys.length,
      valid:covered.length,unconfirmed:j.diskKeys.filter(k=>!confirmed.has(k)).length,
      mixed:phase==='warm'&&(j.diskMisses>0||j.diskKeys.some(k=>!confirmed.has(k)))})+'\n')
  }
}
