import {readFileSync} from 'node:fs'
const [header,...lines]=readFileSync(process.argv[2],'utf8').trim().split(/\r?\n/)
const columns=header.split(',')
const data=lines.map(line=>Object.fromEntries(line.split(',').map((v,i)=>[columns[i],v])))
console.log('cache,phase,legacyPct,predictPct,budgetPct,residentPct,budgetMinusPredictPP,limitPct,budgetWithinLimit')
for(const cache of ['cold','warm']) for(const phase of new Set(data.map(d=>d.phase))){
  if(phase==='hide') continue
  const rates=['legacy','predict','budget','resident'].map(mode=>data.filter(d=>d.mode===mode&&d.cache===cache&&d.phase===phase)
    .map(d=>100*d.missing/d.visible).sort((a,b)=>a-b)[1])
  const [base,predict,budget]=rates
  const limit=phase==='drag60'&&cache==='warm'?1:base>=2?base/2:base?base+.5:null
  console.log([cache,phase,...rates.map(v=>v.toFixed(3)),(budget-predict).toFixed(3),limit?.toFixed(3),limit==null?'absolute':budget<=limit].join(','))
}
