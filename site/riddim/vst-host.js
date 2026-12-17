// Riddim Machine · os VSTs de verdade dentro das abas. Nada é copiado: cada aba carrega a página do próprio VST
// (site/web/..., site/keys, site/battery...) e toca com o motor, os timbres e os grooves dela. Atualizou o VST, a aba atualiza.
// Cada VST roda num escopo próprio (shadow DOM + globais trocados) e recebe um AudioContext "de fachada": o som sai no
// canal dele do mixer. O relógio é o da Riddim Machine: a cada semicolcheia, step() toca um passo do sequenciador do VST.
window.VSTHost = (() => {
  const norm = (s) => String(s).normalize('NFD').replace(/[\u0300-\u036f]/g, '').toLowerCase();
  // ponto de captura na função de nota de cada VST: grava o MIDI (rec) ou conta a nota para a luz da aba (n)
  const cap = (args, rec, ret = '') => `if(__H.rec){${rec};return ${ret}}__H.n++;`;
  const bySlots = 'const DI=(L,b)=>{let k=0,d=1e9;L.forEach((x,i)=>{const v=Math.abs(x-b);if(v<d){d=v;k=i}});return k};';
  const pickName = `const NM=${norm};const FIND=(L,n)=>{const q=NM(n).replace(/["(].*?[")]/g,' ').split(/[^a-z0-9]+/).filter(w=>w.length>2).reverse();for(const w of q){const i=L.findIndex(x=>NM(x).includes(w));if(i>=0)return i}return -1};`;

  const DEF = {
    drums: { url: 'battery/', hide: '.play,.sound-on,.foot', transport: '#play',
      patch: [['function trigger(pad, vel, t, depth = 0) {', cap('', '__H.rec(FIRST+pad,vel,t,t+.06)')]],
      code: `return {
        async start(){ensureAudio();if(!buffers.some(Boolean))await 0},
        gb:()=>D.bpm,ready:()=>buffers.filter(Boolean).length>=SAMPLES.length,
        bpm(v){D.bpm=v},harm(){},
        step(i,vb,rb,t,sd){const L=pattern.lengthInBeats;if(!L)return;const p=(vb*4+i/4)%L;
          for(const e of pattern.events)if(e.beat>=p-1e-9&&e.beat<p+.25-1e-9){const k=e.note-FIRST;if(k>=0&&k<16)trigger(k,e.velocity,t+(e.beat-p)*4*sd)}},
        musician(n){const i=NM(n).includes('digikal')?4:FIND(DRUMMERS,n);if(i<0)return;if(i===4){D.style=G.Style.Digital??5}D.drummer=i;regenerate();refresh()},
        style(s){const m={'One Drop':G.Style.OneDrop,'Rockers':G.Style.Rockers,'Steppers':G.Style.Rockers,'Rub a Dub':G.Style.Rockers,'Dembow':G.Style.Dembow};if(m[s]===undefined)return;
          D.style=m[s];D.kickMask=s==='Steppers'?0xFF:G.defaultKickMask(D.style);D.snareMask=G.defaultSnareMask(D.style);D.fill=false;D.intro=false;regenerate();refresh()},
        bank(e){if(e.groove>=0)loadGroove(e.groove);if(e.drummer>=0&&e.drummer<5)D.drummer=e.drummer;D.intro=false;regenerate();refresh()},
        get:()=>JSON.parse(JSON.stringify(st)),set(o){Object.assign(st,o,{drums:Object.assign(D,o.drums)});st.pads=o.pads;regenerate();refresh();updateMaster()},
        tab(){if(st.tab!==1)setTab(1)}}` },

    bass: { url: 'bassmachine/', hide: '.dock,#drumsOn', transport: '',
      patch: [['const slots = () => ', null, 'const slots = () => __H.h ? __H.h.slots.map((s) => ({ root: s.root, quality: s.minor ? 1 : 0, beats: s.beats })) : '],
        ['  function bassNote(t, note, vel, dur) {', cap('', '__H.rec(note,vel*127,t,t+dur)')],
        ['    start() { ensure();', null, '    _ensure: ensure, _note: bassNote,\n    start() { ensure();']],
      code: `return {
        async start(){engine._ensure();st.drumsOn=false},gb:()=>st.bpm,ready:()=>true,
        bpm(v){st.bpm=v},
        harm(h){const D=M.DURATIONS;h.slots.slice(0,4).forEach((s,i)=>Object.assign(st.chords[i],{root:s.root,quality:s.minor?1:0,dur:DI(D,s.beats),on:true}));for(let i=h.slots.length;i<4;i++)st.chords[i].on=false;regenerate();refresh()},
        step(i,vb,rb,t,sd){const L=line.loopBeats;if(!L)return;const p=(rb*4+i/4)%L;for(const e of line.events)if(e.start>=p-1e-9&&e.start<p+.25-1e-9)engine._note(t+(e.start-p)*4*sd,e.note,e.velocity/127,e.length*4*sd)},
        line(rb){const L=line.loopBeats;if(!L)return[];const b=(rb*4)%L;return line.events.filter(e=>e.start>=b-1e-9&&e.start<b+4-1e-9).map(e=>[Math.round((e.start-b)*4),e.note,Math.max(1,Math.round(e.length*4))])},
        musician(n,s){const L=M.styleNames,w=NM(n),i=/jammys|programa/.test(w)?L.findIndex(x=>/JAMMY|DIGITAL/i.test(x)):FIND(L,n);if(i>=0){st.style=i;st.seed=1+Math.floor(Math.random()*999);setFlap(L[i],true);regenerate();refresh()}},
        timbre(n){const i=/SUPER/i.test(n)?1:/808/.test(n)?2:0;st.timbre=i;refresh()},
        bank(e,k){const h=__H.h;loadBank(k);st.drumsOn=false;if(h)this.harm(h)},
        get:()=>({st:JSON.parse(JSON.stringify(st)),line:edited?line:null}),set(o){Object.assign(st,o.st);regenerate();if(o.line){line=o.line;storeEdits()}engine.setEq();engine.setVolume();refresh()}}` },

    piano: { url: 'keys/', hide: '.dock,.unlock', transport: '#preview,#preview2,#preview3',
      patch: [['function slotsForEngine() {', 'if(__H.h)return __H.h.slots.map((s)=>({root:s.root,quality:s.minor?1:0,beats:s.beats,inversion:-1}));'],
        ['  const play = (t, note, vel, len) => (', null, '  const play = (t, note, vel, len) => __H.rec ? __H.rec(note, vel, t, t + len) : (__H.n++, __H.ext) ? __H.ext(t, note, vel / 127, len) : ('],
        ['    start, stop, isPlaying', null, '    _ensure: ensure, _play: play, _gtr: gtrStrum, _groups: skankGroups, start, stop, isPlaying']],
      code: `const inst=M.DURATIONS.map(d=>d.beats);return {
        async start(){audio._ensure()},gb:()=>st.bpm,ready:()=>true,
        bpm(v){st.bpm=v},
        harm(h){h.slots.slice(0,4).forEach((s,i)=>Object.assign(st.slots[i],{root:s.root,quality:s.minor?1:0,dur:DI(inst,s.beats),inv:-1,on:true}));for(let i=h.slots.length;i<4;i++)st.slots[i].on=false;changed()},
        step(i,vb,rb,t,sd){const L=loop.loopBeats;if(!L)return;const p=(rb*4+i/4)%L,spb=4*sd;for(const e of loop.events)if(e.start>=p-1e-9&&e.start<p+.25-1e-9)audio._play(t+(e.start-p)*spb,e.note,e.velocity,e.length*spb);
          if(st.gtr&&!__H.rec)for(const g of audio._groups(loop))if(g.start>=p-1e-9&&g.start<p+.25-1e-9)audio._gtr(t+(g.start-p)*spb,g.notes,g.vel)},
        musician(n,s){st.pattern=/BANG/i.test(s||'')?1:0;st.bubble=/grave/i.test(s||'');document.querySelectorAll('[data-p]').forEach(b=>b.classList.toggle('on',+b.dataset.p===st.pattern));changed()},
        timbre(n){const i=['PIANO M1','RHODES STAGE','RHODES SUITCASE','WURLITZER 200A'].indexOf(n);__H.extra=i<0;if(i>=0){st.timbre=i;refreshTimbre()}},
        get:()=>JSON.parse(JSON.stringify(st)),set(o){Object.assign(st,o);refreshTimbre();refreshGtr();audio.setLevels();changed()}}` },

    organ: { url: 'web/reggaeorgan/', hide: '#overlay', transport: '#playBtn',
      patch: [['const chords=()=>', null, 'const chords=()=>__H.h?__H.h.slots.map(s=>({root:s.root,minor:s.minor,beats:s.beats})):'],
        ['function playNote(bus, note, t0, t1){', cap('', "__H.rec(note,bus==='ghost'?70:100,t0,t1)")]],
      code: `return {
        async start(){if(!ctx)initAudio();S.chordSrc=0},gb:()=>S.bpm,ready:()=>true,
        bpm(v){S.bpm=v;applySound();const o=$('bpm');if(o&&'value' in o)o.value=v},
        harm(h){const B=DURS.map(d=>d[0]);h.slots.slice(0,4).forEach((s,i)=>Object.assign(S.slots[i],{root:s.root,minor:s.minor,dur:DI(B,s.beats),on:true}));for(let i=h.slots.length;i<4;i++)S.slots[i].on=false;S.edits=null;refresh()},
        step(i,vb,rb,t){S.chordSrc=0;S.bpm=__H.bpm;nextBeat=vb*4+i/4;startTime=t-nextBeat*60/S.bpm;__H.at(t-LOOK+1e-4,tick)},
        musician(n){const i=FIND(MUS.map(m=>m.name+' '+m.who),n);if(i>=0){const b=S.bpm;applyMusician(i);S.bpm=b;refresh();applySound()}},
        get:()=>({S:JSON.parse(JSON.stringify(S)),bars:S.edits&&S.edits.bars}),set(o){Object.assign(S,o.S);if(S.edits)S.edits.bars=o.bars;buildWaves();renderDrawbars();refresh();applySound()}}` },

    skank: { url: 'web/reggaeguitar/', hide: '#overlay', transport: '#play', block: true,
      patch: [['function strumAt(chord,vel,when,opt){', cap('', 'const _h=opt&&opt.hold!=null?opt.hold:holdFor((opt&&opt.mute)||S.mute,vel);chord.forEach(n=>__H.rec(n,vel*120,when,when+Math.max(.03,_h)))')],
        ['function leadNote(n,vel,when,hold){', cap('', '__H.rec(n,vel*120,when,when+hold)')]],
      code: `const L0={...LICK},P0=[...PENT];return {
        async start(){S.band=false;ensureAudio();applyAll()},gb:()=>S.bpm,ready:()=>true,
        bpm(v){S.bpm=v;applyAll();render()},
        harm(h){const k=((h.key.root+(h.key.minor?0:9))%12+12)%12;let d=k-9;if(d<-6)d+=12;for(const i in L0)LICK[i]=L0[i]+d;P0.forEach((n,i)=>PENT[i]=n+d)},
        step(i,vb,rb,t){const c=__H.h.at(rb*4+i/4),pcs=[c.root,(c.root+(c.minor?3:4))%12,(c.root+(c.dim?6:7))%12],v=[];for(let n=55;v.length<4;n++)if(pcs.includes(n%12))v.push(n);
          S.bpm=__H.bpm;CH.__=v;PROG.fill('__');S.band=false;if(uiQ.length>64)uiQ.length=0;nextT=t;stepI=vb*16+i;__H.at(t-.12+1e-4,schedule)},
        musician(n,s){const K=Object.keys(PLAYERS),q=/mclean|ranchie/i.test(n)?'Mikey Chung':/browne/i.test(n)?'Dwight Pinkney':/marley/i.test(n)?'Bob Marley':null,i=q?K.indexOf(q):FIND(K,n);if(i>=0){const b=S.bpm;pickPlayer(K[i]);S.bpm=b;S.band=false;applyAll();render()}},
        get:()=>JSON.parse(JSON.stringify(S)),set(o){Object.assign(S,o,{band:false,playing:false});applyAll();render()}}` },

    pick: { url: 'web/pickguitar/', hide: '#overlay', transport: '#play', block: true,
      patch: [['function pickNote(t,m,vel,open,gate){', cap('', '__H.rec(m,vel*115,t,t+gate*(open?1.6:1))')],
        ['function deg2m(d,base){', 'if(d>=5000){const q=d-1e4,m=Math.floor(q/100),k=q-m*100;return k?deg2m(m2deg(m)+k,bassRoot()):m}']],
      code: `const RID={n:'Baixo do riddim',ev:[]};LINES.push(RID);const own=()=>{S.input='demo';S.line=LINES.length-1;Object.assign(S.guide,{pick:true,bass:false,drums:false,skank:false})};return {
        async start(){if(!ctx)initAudio();own()},gb:()=>S.bpm,ready:()=>true,
        bpm(v){S.bpm=v;applyAll();renderAll()},
        harm(h){S.key=h.key.root;S.scale=h.key.minor?'Menor natural':'Maior';renderAll()},
        step(i,vb,rb,t){own();S.bpm=__H.bpm;const o=(vb%2)*16;RID.ev=__H.bass(rb).map(([s,m,d])=>[s+o,1e4+m*100,d]);if(RID.ev.length&&RID.ev[0][0]>o&&i===0){const l=__H.bass((rb+__H.h.bars-1)%__H.h.bars).pop();if(l)RID.ev.unshift([o-1,1e4+l[1]*100,1])}
          if(!RID.ev.length)return;if(uiQ.length>64)uiQ.length=0;hits.length>64&&hits.splice(0,32);playing=true;nextT=t;step=vb*16+i;try{__H.at(t-.12+1e-4,schedule)}finally{playing=false}},
        musician(n){const i=FIND(PRESETS.map(p=>p.n),/anderson/i.test(n)?'Eric Frater':n);if(i>=0)loadPreset(i);own()},
        get:()=>({S:JSON.parse(JSON.stringify(S)),a:[...ppAdd],d:[...ppDel]}),set(o){Object.assign(S,o.S);ppAdd.clear();ppDel.clear();o.a.forEach(x=>ppAdd.add(x));o.d.forEach(x=>ppDel.add(x));own();applyAll();renderAll()}}` },

    clav: { url: 'web/reggaeclavinet/', hide: '#overlay', transport: '#playBtn',
      patch: [['function chordList() {', 'if(__H.h)return __H.h.slots.map((s,i)=>({slot:i,root:s.root,minor:s.minor,beats:s.beats}));'],
        ['function clavNote(t, midi, velocity, len) {', cap('', '__H.rec(midi,velocity*127,t,t+len)', '{stop(){}}')]],
      code: `return {
        async start(){if(!ac)setupAudio();S.base=false},gb:()=>S.bpm,ready:()=>true,
        bpm(v){S.bpm=v;applySound();refresh()},
        harm(h){const B=DURS.map(d=>d[1]);h.slots.slice(0,4).forEach((s,i)=>Object.assign(S.slots[i],{root:s.root,minor:s.minor,dur:DI(B,s.beats),on:true}));for(let i=h.slots.length;i<4;i++)S.slots[i].on=false;changed()},
        step(i,vb,rb,t){S.base=false;S.bpm=__H.bpm;nextT=t;const n=current().bars,b=__H.h.bars;let v=vb;if(n%b===0)for(v=vb;v%b!==rb;v++);step=v*16+i;__H.at(t-.12+1e-4,schedule)},
        musician(n,s){const q=/steely/i.test(n)?'DOWNIE':/sterling/i.test(n)?'TOUTER':n,i=FIND(MUS.map(m=>m.name+' '+m.who),q);if(i>=0){S.mus=i;S.swing=MUS[i].swing;setTimbre(MUS[i].timbre)}S.use=/riff/i.test(s||'')?2:0;changed()},
        timbre(n){const i=TIMBRES.findIndex(t=>NM(t.lcd)===NM(n));if(i>=0)setTimbre(i)},
        get:()=>JSON.parse(JSON.stringify(S)),set(o){Object.assign(S,o);S.base=false;const e=S.edits;regen();S.edits=e;applySound();refresh()}}` },

    perc: { url: 'web/reggaepercussion/', hide: '.foot', transport: '#play', block: true,
      patch: [['function hit(t,ti,vel,stepDur,o={}){', cap('', 'const _s=ti>=0?TR[ti].snd:o.snd,_p=padOf(_s,vel>.8);__H.rec(_p>=0?PN[_p]:SND[_s].n,vel*120,t,t+.06)')]],
      code: `return {
        async start(){initAudio();S.guia=false},gb:()=>S.bpm,ready:()=>true,
        bpm(v){S.bpm=v;applyFX();showName()},harm(){},
        step(i,vb,rb,t){S.guia=false;S.bpm=__H.bpm;S.step=(vb%S.bars)*16+i;nextT=t;__H.at(t-.12+1e-4,sched)},
        preset(n){if(PRE[n]){const b=S.bpm;loadPreset(n);S.bpm=b}},musician(){},
        get:()=>({S:JSON.parse(JSON.stringify(S)),T:TR.map(({buf,...t})=>JSON.parse(JSON.stringify(t))),FX:{...FX},EQ:{...EQ}}),
        set(o){Object.assign(S,o.S,{play:false});o.T.forEach((t,i)=>Object.assign(TR[i],t));Object.assign(FX,o.FX);Object.assign(EQ,o.EQ);kSw.set(S.sw);buildGrid();buildStrips();applyFX();applyEQ();showName()}}` },

    mif: { url: 'web/introfills/', hide: '.overlay', transport: '#play',
      patch: [['function hit(p, when, vel, human) {', cap('', '__H.rec(P[p].note,vel,when,when+.06)')]],
      code: `const from=()=>{const rs=regionStart();let m=16;for(const x of currentFill())if(x.s<16&&x.s>=rs&&x.p!=='hhp'&&x.s<m)m=x.s;return m};return {
        async start(){if(!ctx)await initAudio()},gb:()=>S.bpm,ready:()=>Object.keys(buffers).length>=Object.keys(P).length,
        bpm(v){S.bpm=v;applyFx();renderControls()},harm(){},
        step(i,vb,rb,t,sd){if(i)return;S.bpm=__H.bpm;const q=buildSequence(),off=q.g0-16,f=from();rngSeed=Math.floor(Math.random()*2147483000)+1;
          q.evs=q.evs.filter(x=>!x.groove&&x.p!=='hhp'&&x.s-off>=f);const t0=t-stepToSec(off);
          for(const n of perform(q)){for(const [d,g] of n.graces)hit(n.p,Math.max(t,t0+n.t+d),g);hit(n.p,Math.max(t,t0+n.t),n.v)}},
        from:()=>Math.floor(from()),
        musician(n,s){const i=FIND(DRUMMERS.map(d=>d.name),n);if(i>=0){S.d=i;S.f=Math.floor(Math.random()*DRUMMERS[i].fills.length)}S.size=/ana/i.test(s||'')?0:/meio/i.test(s||'')?1:2;renderDrummer(false);renderControls();renderGrid()},
        get:()=>JSON.parse(JSON.stringify(S)),set(o){Object.assign(S,o);applyFx();renderDrummer(false);renderControls();renderGrid()}}` },

    horns: { url: 'web/dubhorns/', hide: '.overlay,#overlay', transport: '#playSeq',
      patch: [['function sectionOn(midi, vel, t, artic){', cap('', '', 'sectionNotes(midi).map(([k,m])=>({stop(te){__H.rec&&__H.rec(m,vel,t,te)}}))')]],
      code: `const rekey=()=>{S.seq.events.forEach(e=>{if(e.g!=null)e.m=degToMidi(e.g)})};let mine=0;return {
        async start(){initAudio();S.seq.click=false;S.seq.loop=true},gb:()=>S.seq.bpm,ready:()=>true,
        bpm(v){S.seq.bpm=v;document.getElementById('bpm').value=v;applyEcho()},
        harm(h){S.key.root=h.key.root;S.key.scale=h.key.minor?'minor':(SCALES.major?'major':Object.keys(SCALES)[0]);if(!S.seq.events.length)loadPattern(FRASE_ESTILOS[3].p[0]);rekey();keyChanged()},
        step(i,vb,rb,t){if(!S.seq.events.length)return;S.seq.bpm=__H.bpm;S.seq.click=false;S.seq.loop=true;if(visQ.length>64)visQ.length=0;seqPos=vb*16+i;nextT=t;__H.at(t-.12+1e-4,schedule)},
        musician(n,s){const i=FIND(MUSICOS.map(m=>m.n),n);if(i>=0){const c=ctx;ctx=null;try{applyMusico(i)}catch(e){console.warn(e)}finally{ctx=c}applyAll()}},
        estilo(st){const m={ROCKSTEADY:1,'EARLY REGGAE':2,ROOTS:3,ROCKERS:4,'LOVERS ROCK':1,'RUB A DUB':4,DIGITAL:7,RAGGA:7,DANCEHALL:6,'NEW ROOTS':3}[st]??3,L=FRASE_ESTILOS[m];libStyle=m;loadPattern(L.p[Math.floor(Math.random()*L.p.length)]);rekey()},
        timbre(n){const p=TIMBRES.find(t=>NM(t.n)===NM(n));if(p){Object.assign(S.t,p.t);tk.forEach(k=>k.refresh());applyTimbre()}},
        get:()=>JSON.parse(JSON.stringify({S,musico})),set(o){Object.assign(S,o.S);musico=o.musico;S.seq.click=false;renderInsts();knobsAll.forEach(k=>k.refresh());tk.forEach(k=>k.refresh());applyAll();keyChanged();renderMusicos()}}` },

    orch: { url: 'web/orchhit/', hide: '.overlay', transport: '#play', block: true,
      patch: [['function noteOn(midi, when){', cap('', '', '{rec:midi,t:when}')],
        ['function noteOff(v, when){', 'if(v&&v.rec!=null){__H.rec&&__H.rec(v.rec,110,v.t,when);return}']],
      code: `const wait=()=>new Promise(r=>{const f=()=>cur._data?r():setTimeout(f,60);f()});return {
        async start(){initAudio();await wait()},gb:()=>bpm,ready:()=>!!cur._data,
        bpm(v){bpm=v;if(nodes)nodes.dl.delayTime.setTargetAtTime(.75*60/v,ctx.currentTime,.05)},harm(){},
        step(i,vb,rb,t,sd){const c=__H.h.at(rb*4+i/4),one=notes.every(n=>(n.p-ROOTP)%12===0),r=one?c.root:__H.h.key.root;let d=((r-2)%12+12)%12;if(d>6)d-=12;const b=(vb%4)*64+i*4;
          notes.forEach(n=>{if(n.t>=b&&n.t<b+4){const tt=t+(n.t-b)*sd/4,v=noteOn(n.p+d,tt);noteOff(v,tt+n.len*sd/4)}})},
        musician(n,s){const g=/oitava/i.test(s||'')?0:/danc/i.test(s||'')?2:1;loadGroove(g,false)},
        timbre(n){const p=PRESETS.find(x=>NM(x.name)===NM(n));if(p)select(p)},
        get:()=>JSON.parse(JSON.stringify({id:cur.id,env,notes,twoHands,handGain,selG})),
        async set(o){Object.assign(env,o.env);notes=o.notes;twoHands=o.twoHands;handGain=o.handGain;selG=o.selG;drawRoll();drawEnv();markGroove();await select(PRESETS.find(p=>p.id===o.id)||PRESETS[0])}}` },
  };

  const PAGES = {};
  async function page(id) {
    if (PAGES[id]) return PAGES[id];
    return (PAGES[id] = (async () => {
      const d = DEF[id], base = new URL((window.VST_BASE || '../') + d.url, document.baseURI).href;
      const get = async (u) => { const r = await fetch(u); if (!r.ok) throw new Error(u + ' ' + r.status); return r.text(); };
      const doc = new DOMParser().parseFromString(await get(base + 'index.html'), 'text/html');
      let src = '', ext = '';
      for (const s of doc.querySelectorAll('script')) {
        const u = s.getAttribute('src');
        if (u) { if (!/som-celular/.test(u)) ext += '\n' + await get(new URL(u, base).href); } else src += '\n' + s.textContent;
        s.remove();
      }
      for (const [a, ins, full] of d.patch) {                   // pontos de ligação: se o VST mudar e um sumir, avisa
        if (src.split(a).length !== 2) throw new Error(`VST ${id}: ponto de ligação mudou: ${a}`);
        src = src.replace(a, () => (full !== undefined ? full : a + ins));
      }
      // os bancos e geradores externos penduram nomes em window: viram nomes diretos no escopo do VST
      const glob = [...new Set([...ext.matchAll(/(?:root|window)\.([A-Za-z_]\w*)\s*=(?!=)/g)].map((m) => m[1]))].filter((g) => !new RegExp('(?:const|let|class|^\\s*function)\\s+' + g + '\\b','m').test(src));
      src = ext + glob.map((g) => `\nvar ${g}=window.${g};`).join('') + '\n' + src;
      const code = bySlots + pickName + d.code;
      if (d.block) { const k = src.lastIndexOf('}'); src = src.slice(0, k) + '\n__out((()=>{' + code + '})());\n' + src.slice(k); } else src += '\n' + code;
      const css = [...doc.querySelectorAll('style')].map((s) => s.textContent).join('\n');
      const fonts = [...doc.querySelectorAll('link[rel=stylesheet]')].map((l) => l.href);
      doc.querySelectorAll('style,link').forEach((x) => x.remove());
      const key = 'f' + id; (window.__vstF = window.__vstF || {});
      const names = 'window,self,document,localStorage,requestAnimationFrame,cancelAnimationFrame,setTimeout,setInterval,addEventListener,removeEventListener,fetch,AudioContext,webkitAudioContext,navigator,__H,__out';
      const sc = document.createElement('script');
      sc.textContent = `window.__vstF[${JSON.stringify(key)}]=function(${names}){${src}\n}\n//# sourceURL=vst-${id}.js`;
      document.head.append(sc); sc.remove();
      if (!window.__vstF[key]) throw new Error('VST ' + id + ' não abriu');
      for (const f of fonts) if (!document.querySelector(`link[href="${f}"]`)) { const l = document.createElement('link'); l.rel = 'stylesheet'; l.href = f; document.head.append(l); }
      return { d, base, css, body: doc.body, fn: window.__vstF[key] };
    })().catch((e) => { delete PAGES[id]; throw e; }));
  }

  function facade(ac, dest, H) {
    const f = {};
    for (let p = Object.getPrototypeOf(ac); p && p !== EventTarget.prototype && p !== Object.prototype; p = Object.getPrototypeOf(p))
      for (const k of Object.getOwnPropertyNames(p)) {
        if (k === 'constructor' || k in f || /^on/.test(k)) continue;
        const ds = Object.getOwnPropertyDescriptor(p, k);
        if (ds.get) Object.defineProperty(f, k, { get: () => ac[k], configurable: true, enumerable: true }); else if (typeof ds.value === 'function') f[k] = (...a) => ac[k](...a);
      }
    const def = (k, g) => Object.defineProperty(f, k, { get: g, configurable: true });
    const off = !!ac.startRendering;
    def('destination', () => dest); def('currentTime', () => (H.now == null ? ac.currentTime : H.now)); def('state', () => (off ? 'running' : ac.state));
    f.close = f.suspend = async () => {}; f.resume = async () => { if (!off && ac.state !== 'running') return ac.resume(); };
    f.addEventListener = f.removeEventListener = () => {};
    f.createConvolver = () => {                                 // o reverb de um VST gerado noutra taxa é convertido
      const n = ac.createConvolver(), bd = Object.getOwnPropertyDescriptor(ConvolverNode.prototype, 'buffer');
      Object.defineProperty(n, 'buffer', { get: () => bd.get.call(n), set: (b) => {
        if (b && b.sampleRate !== ac.sampleRate) { const r = b.sampleRate / ac.sampleRate, L = Math.floor(b.length / r), o = ac.createBuffer(b.numberOfChannels, L, ac.sampleRate);
          for (let c = 0; c < b.numberOfChannels; c++) { const s = b.getChannelData(c), d = o.getChannelData(c); for (let i = 0; i < L; i++) { const x = i * r, k = Math.floor(x), m = x - k; d[i] = s[k] * (1 - m) + (s[k + 1] || 0) * m; } } b = o; }
        bd.set.call(n, b); } });
      return n;
    };
    return f;
  }

  /** Abre um VST. opt: { ac, dest, mount?, bass(rb), play(), key? } → { api, H, show(on) } */
  async function open(id, opt) {
    const pg = await page(id), { d } = pg, store = {}, resize = [], keys = [], offline = !opt.mount;
    const host = document.createElement('div'); host.className = 'vsthost'; (opt.mount || document.createElement('div')).append(host);
    if (offline) { host.style.cssText = 'position:absolute;left:-9999px;width:900px;height:0;overflow:hidden;visibility:hidden'; document.body.append(host); }
    const root = host.attachShadow({ mode: 'open' }), st = document.createElement('style'), body = document.createElement('div');
    body.className = ('vst-body ' + pg.body.className).trim(); if (pg.body.getAttribute('style')) body.setAttribute('style', pg.body.getAttribute('style')); st.textContent = pg.css; root.append(st, body);
    for (const n of [...pg.body.childNodes]) body.append(document.importNode(n, true));
    const sel = (s) => s.replace(/:root/g, ':host').replace(/(^|[\s,>+~(])(html|body)(?![\w-])/g, '$1.vst-body');
    const walk = (rs) => { for (const r of rs) { if (r.selectorText !== undefined) { const n = sel(r.selectorText); if (n !== r.selectorText) r.selectorText = n;
      if (r.style && r.style.position === 'fixed') r.style.position = /dock/.test(r.selectorText) ? 'static' : 'absolute'; } if (r.cssRules) walk(r.cssRules); } };
    walk(st.sheet.cssRules);
    const s2 = document.createElement('style');
    s2.textContent = `:host{display:block;position:relative;contain:layout;isolation:isolate}.vst-body{min-height:0!important;padding-left:0!important;padding-right:0!important;padding-top:4px!important;padding-bottom:8px!important;position:relative}${[d.hide, d.transport].filter(Boolean).join(',')}{display:none!important}a[href$="../"],a[href^="https://dubmastor.github.io"],a[href*="machines.html"],a[href*="instrumentos.html"]{display:none!important}`;
    root.append(s2);

    const H = { n: 0, bpm: 75, rec: null, h: null, now: null, ext: null, extra: false, busy: false, on: false, bass: opt.bass || (() => []),
      at(now, fn) { this.now = now; this.busy = true; try { fn(); } finally { this.now = null; this.busy = false; } } };
    const wrapKey = (fn) => (e) => { if (!H.on) return; const t = e.composedPath()[0]; if (t && /INPUT|SELECT|TEXTAREA/.test(t.tagName || '')) return; fn(e); };
    const listen = (target) => (type, fn, o) => {
      if (type === 'resize') { resize.push(fn); window.addEventListener(type, () => H.on && fn()); } else if (/^key/.test(type)) { const w = wrapKey(fn); keys.push(w); window.addEventListener(type, w, o); }
      else if (/^(click|pointer|touch|mouse|input|change|drag|drop)/.test(type)) root.addEventListener(type, fn, o); else target.addEventListener(type, fn, o); };
    const waiting = []; let rid = 0;
    const raf = (fn) => { if (offline) return 0; if (!H.on) { waiting.push(fn); return 0; } return window.requestAnimationFrame(fn); };
    const pre = 'mrm3:' + id + ':', LS = opt.mount ? { getItem: (k) => localStorage.getItem(pre + k), setItem: (k, v) => localStorage.setItem(pre + k, v), removeItem: (k) => localStorage.removeItem(pre + k) } : { getItem: () => null, setItem() {}, removeItem() {} };
    const fac = facade(opt.ac, opt.dest, H), AC = function () { return fac; };
    const dfn = (k) => (...a) => document[k](...a);
    const DOC = new Proxy({}, { get: (_, k) => {
      if (k === 'body' || k === 'documentElement') return body; if (k === 'head') return root; if (k === 'getElementById') return (i) => root.getElementById(i);
      if (k === 'querySelector') return (s) => root.querySelector(sel(s)); if (k === 'querySelectorAll') return (s) => root.querySelectorAll(sel(s));
      if (k === 'elementFromPoint') return (x, y) => root.elementFromPoint(x, y); if (k === 'activeElement') return root.activeElement;
      if (k === 'addEventListener') return listen(document); if (k === 'removeEventListener') return () => {}; if (k === 'title') return '';
      const v = document[k]; return typeof v === 'function' ? dfn(k) : v; }, set: () => true });
    const NAV = new Proxy({}, { get: (_, k) => { if (k === 'requestMIDIAccess') return undefined; const v = navigator[k]; return typeof v === 'function' ? v.bind(navigator) : v; } });
    const fetchB = (u, o) => fetch(typeof u === 'string' ? new URL(u, pg.base).href : u, o);
    const sto = (fn, ms, ...a) => (H.busy && (offline || !H.on) ? 0 : window.setTimeout(fn, ms, ...a));
    const siv = (fn, ms) => (offline ? 0 : window.setInterval(() => { if (H.on) fn(); }, ms));
    let out = null; const bound = new Map();
    const own = { document: DOC, localStorage: LS, requestAnimationFrame: raf, cancelAnimationFrame: (i) => window.cancelAnimationFrame(i), setTimeout: sto, setInterval: siv, addEventListener: listen(window), removeEventListener() {}, fetch: fetchB, AudioContext: AC, webkitAudioContext: AC, navigator: NAV };
    const WIN = new Proxy(store, { get: (_, k) => { if (k === 'window' || k === 'self' || k === 'globalThis') return WIN; if (k in store) return store[k]; if (k in own) return own[k];
      const v = window[k]; if (typeof v !== 'function') return v; if (!bound.has(k)) bound.set(k, v.bind(window)); return bound.get(k); },
      set: (_, k, v) => { store[k] = v; return true; }, has: (_, k) => k in store || k in window });
    const r = pg.fn.call(WIN, WIN, WIN, DOC, LS, raf, own.cancelAnimationFrame, sto, siv, own.addEventListener, own.removeEventListener, fetchB, AC, AC, NAV, H, (x) => { out = x; });
    const api = r || out;
    if (d.transport && opt.play) root.querySelectorAll(d.transport).forEach((b) => b.remove && 0);
    const bpm0 = api.bpm; api.bpm = (v) => { bpm0.call(api, v); const e = root.getElementById('bpm'); if (e) { if ('value' in e) e.value = v; else e.textContent = v; }
      for (const k of ['o_bpm', 'o-bpm', 'bpmO']) { const o = root.getElementById(k); if (o) o.textContent = v; } };
    await api.start();
    // mexeu no BPM dentro do VST: muda o da Riddim Machine; se um preset do VST trouxe outro BPM, volta para o do riddim
    const tempo = (e) => { const bt = e.composedPath().some((x) => x.id && /bpm/i.test(x.id)); window.setTimeout(() => { const v = +api.gb(); if (!v || v === H.bpm) return; if (bt && opt.onBpm) opt.onBpm(v); else api.bpm(H.bpm); }, 0); };
    if (!offline) for (const t of ['click', 'change']) root.addEventListener(t, tempo);
    return { api, H, host, root,
      show(on) { H.on = on; if (on) { const w = waiting.splice(0); w.forEach((f) => window.requestAnimationFrame(f)); resize.forEach((f) => { try { f(); } catch (e) {} }); } },
      close() { H.on = false; host.remove(); } };
  }
  return { open, DEF, page };
})();
