// node run.mjs DEMO FIXTURE_DIRECTORY NEW_OUTPUT_DIRECTORY
import {spawnSync} from 'node:child_process'
import {existsSync, mkdirSync, readFileSync, appendFileSync} from 'node:fs'
import {resolve,join} from 'node:path'
import assert from 'node:assert/strict'
assert.equal(process.argv.length,5)
const [demo,fixture,root]=process.argv.slice(2).map(p=>resolve(p))
mkdirSync(root)
function run(name,args,timeout) {
  const p=spawnSync(demo,args,{timeout,stdio:'inherit'})
  appendFileSync(join(root,'results.txt'),name+' '+p.status+'\n')
  if(p.error) throw p.error
  assert.equal(p.status,0,name)
}
if(!existsSync(fixture)) run('fixture',['--stream-generate',fixture],300000)
for(let round=1;round<=3;round++) {
  for(const mode of ['budget','resident','predict','spine','legacy']) {
    const cache=join(root,'cache-'+mode+'-'+round)
    for(const phase of ['cold','warm']) {
      const name=[mode,round,phase].join('-')
      const output=join(root,name+'.json')
      run(name,['--items',join(fixture,'items.json'),'--resolution','1280x720','--stream-cache',cache,
        '--dvd-stream-mode',mode,'--stream-benchmark',output],110000)
      const j=JSON.parse(readFileSync(output))
      assert(j.version===1 && j.mode===mode && j.frames.length && !j.error)
    }
  }
}
