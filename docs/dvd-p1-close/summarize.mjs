import fs from 'node:fs';
import assert from 'node:assert/strict';
import path from 'node:path';
const root=process.argv[2];
const read=(run,file)=>JSON.parse(fs.readFileSync(path.join(root,run,file+'.json')));
const metrics=['round,mode,phase,frames,peak,longestMs,boxMs,stopFillMs,coldN,coldCpu50,coldCpu95,coldFrame50,coldFrame95,diskN,diskCpu50,diskCpu95,diskFrame50,diskFrame95,memoryN,memoryCpu50,memoryCpu95,memoryFrame50,memoryFrame95'];
const summary=['round,mode,phase,frame,dragEvents,plans,candidates,overlap,issued,completed,promoted,prefetchHits,previews,obsoleteBytes,wastedBytes'];
const chart=['<svg xmlns="http://www.w3.org/2000/svg" width="980" height="650" viewBox="0 0 980 650"><rect width="100%" height="100%" fill="white"/><g font-family="sans-serif" font-size="14" fill="#203246"><text x="25" y="27" font-size="18">Visible placeholders per submitted frame</text><text x="650" y="27" fill="#2563eb">Spine</text><text x="750" y="27" fill="#c2410c">Predict</text>'];
const runs=[];
for(const round of [1,2,3]) for(const mode of ['spine','predict']) {
    const run=round+'-'+mode;
    const {frames,inputs,width,height,dpr,backend}=read(run,'trace');
    const snapshots=read(run,'samples');
    assert.deepEqual([width,height,dpr,backend],[1280,720,1,'D3D11']);
    assert.equal(snapshots.at(-1).sample,'drained');
    assert.equal(snapshots.at(-1).pending,0);
    assert.ok(frames.length && snapshots.every(s=>!s.failures));
    for(const stage of ['cold','warm']) {
        for(const [suffix,motion] of [['Drag',0],['ReverseDrag',0],['Wheel',1],['Inertia',1],['Focus',2]])
            assert.ok(frames.some(f=>f.phase===stage+suffix && f.motion===motion),run+stage+suffix);
        assert.equal(inputs.filter(i=>i.type===5 && i.phase.startsWith(stage)).length,36);
    }
    for(const s of snapshots)
        summary.push([round,mode,s.sample,s.frame,s.events,s.plans,s.candidates,s.overlap,s.issued,s.completed,s.promoted,s.prefetchHits,s.previews,s.obsoleteBytes,s.wastedBytes].join(','));
    for(const phase of new Set(frames.map(f=>f.phase))) {
        const group=frames.filter(f=>f.phase===phase);
        const samples=group.flatMap(f=>f.samples).filter(s=>s.first);
        let longest=0,area=0,peak=0,fill='';
        const durations=new Map();
        for(const f of group) {
            const dt=(frames[frames.indexOf(f)+1]?.elapsed ?? f.elapsed)-f.elapsed;
            peak=Math.max(peak,f.missing.length);
            area+=dt*f.missing.length;
            for(const id of durations.keys()) if(!f.missing.includes(id)) durations.delete(id);
            for(const id of f.missing) {
                const ms=(durations.get(id)??0)+dt;
                longest=Math.max(longest,ms);
                durations.set(id,ms);
            }
        }
        if(phase.endsWith('Stop')) {
            const start=inputs.find(i=>i.phase===phase).elapsed;
            const prior=frames.filter(f=>f.elapsed<=start).at(-1);
            const end=group.find(f=>!f.missing.length);
            fill=!prior?.missing.length ? 0 : end ? (end.elapsed-start).toFixed(2) : 'unresolved';
        }
        const values=[round,mode,phase,group.length,peak,longest.toFixed(2),area.toFixed(2),fill];
        for(const origin of [0,1,2]) {
            const a=samples.filter(s=>s.origin===origin);
            values.push(a.length);
            for(const name of ['cpuMs','submitMs']) {
                const sorted=a.map(s=>s[name]).sort((a,b)=>a-b);
                for(const q of [0.5,0.95]) values.push(sorted[Math.ceil(sorted.length*q)-1]?.toFixed(3)??'');
            }
        }
        metrics.push(values.join(','));
        if(phase.endsWith('Drag')) runs.push({round,mode,phase,group});
    }
}
const max=Math.max(1,...runs.flatMap(r=>r.group.map(f=>f.missing.length)));
for(const [i,phase] of ['coldDrag','coldReverseDrag','warmDrag','warmReverseDrag'].entries()) {
    for(const round of [1,2,3]) {
        const x=42+(round-1)*320,y=166+i*149;
        const pair=runs.filter(r=>r.round===round && r.phase===phase);
        const duration=Math.max(...pair.map(r=>r.group.at(-1).elapsed-r.group[0].elapsed),1);
        chart.push('<text x="'+x+'" y="'+(y-105)+'">'+phase+' / '+round+' · '+Math.round(duration)+' ms</text><path d="M'+x+' '+(y-90)+'v90h280" fill="none" stroke="#99a7b8"/><text x="'+(x-24)+'" y="'+(y-80)+'">'+max+'</text><text x="'+(x-18)+'" y="'+y+'">0</text>');
        for(const {group,mode} of pair) {
            const points=group.map(f=>[(x+280*(f.elapsed-group[0].elapsed)/duration).toFixed(1),(y-90*f.missing.length/max).toFixed(1)].join(','));
            chart.push('<polyline fill="none" stroke="'+(mode==='spine'?'#2563eb':'#c2410c')+'" stroke-width="2" points="'+points.join(' ')+'"/>');
        }
    }
}
chart.push('</g></svg>');
for(const [name,rows] of [['phases.csv',metrics],['flow.csv',summary],['visible.svg',chart]])
    fs.writeFileSync(path.join(import.meta.dirname,name),rows.join('\n')+'\n');
