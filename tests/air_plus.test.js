const fs=require('fs'),vm=require('vm'),assert=require('assert');
const xml=fs.readFileSync('controllers/Hercules DJControl AIR Plus.midi.xml','utf8');
const map={};for(const m of xml.matchAll(/<key>AirPlus\.(\w+)<\/key>[\s\S]*?<status>(\w+)<\/status>\s*<midino>(\w+)</g)){const k=(+m[2])+':'+(+m[3]);assert(!map[k],'dup '+k);map[k]=m[1]}
let V,led,log,scr,conns;
function boot(){V={'[App]num_decks':4,'[Djing]vinyl':1};led={};log=[];scr={};conns=[];
const set=(g,k,v)=>{V[g+k]=v;log.push([g,k,v]);conns.filter(c=>c.on&&c.g===g&&c.k===k).forEach(c=>c.f(v,g,k))};
const c={console,midi:{sendShortMsg:(s,n,v)=>{assert(v>=0&&v<128);if(s===0x90)led[n]=v}},engine:{getValue:(g,k)=>V[g+k]??0,setValue:set,setParameter:set,softTakeover(){},softTakeoverIgnoreNextValue(){},isScratching:d=>!!scr[d],scratchEnable:d=>{scr[d]=1},scratchDisable:d=>{scr[d]=0},scratchTick:(d,v)=>log.push(['scratch',d,v]),makeConnection:(g,k,f)=>{const o={g,k,f,on:true,disconnect(){this.on=false},trigger(){f(V[g+k]??0,g,k)}};conns.push(o);return o}}};
vm.createContext(c);vm.runInContext(fs.readFileSync('controllers/Hercules-DJControl-AIR-Plus-scripts.js','utf8'),c);c.set=set;return c}
let c=boot();c.AirPlus.init();
const tx=(s,n,v)=>{const f=map[s+':'+n];assert(f,'non mappato '+s.toString(16)+' '+n.toString(16));assert(c.AirPlus[f],f);c.AirPlus[f](s&15,n,v,s,'[Master]')};
const on=n=>tx(0x90,n,127),off=n=>tx(0x90,n,0),tap=n=>{on(n);off(n)};
const eq=(g,k,v)=>assert.strictEqual(V[g+k],v,g+k+'='+V[g+k]);
const A='[Channel1]',B='[Channel2]';
tap(0x11);eq(A,'play',1);tap(0x2C);eq(B,'play',1);eq(A,'play',1);tap(0x11);eq(A,'play',0);
on(0x2D);eq(B,'cue_default',1);off(0x2D);eq(B,'cue_default',0);
tap(0x2E);assert(log.some(l=>l[0]===B&&l[1]==='beatsync_tempo'&&l[2]===1));eq(B,'beatsync_tempo',0);c.set(B,'bpm_matched',1);assert.equal(led[0x2E],127);
tap(0x19);eq(A,'pfl',1);assert.equal(led[0x19],127);
tx(0xB0,9,64);assert(Math.abs(V[B+'volume']-64/127)<1e-9);tx(0xB0,0x29,0);assert(Math.abs(V[B+'volume']-8192/16383)<1e-9);
tx(0xB0,0x0B,127);eq('[EqualizerRack1_[Channel2]_Effect1]','parameter3',1);tx(0xB0,5,0);eq('[EqualizerRack1_[Channel1]_Effect1]','parameter3',0);
c.set(B,'stem_eq',1);tx(0xB0,0x0B,0);eq(B,'stem_vocal',0);eq('[EqualizerRack1_[Channel2]_Effect1]','parameter3',1);c.set(B,'stem_eq',0);tx(0xB0,0x0E,127);eq(B,'pregain',1);tap(0x32);tx(0xB0,0x0E,0);eq('[QuickEffectRack1_[Channel2]]','super1',0);eq(B,'pregain',1);
on(0x1B);tx(0xB0,0x68,0x7F);assert.deepEqual(log.at(-1),['scratch',1,-1]);off(0x1B);assert(!scr[1]);tx(0xB0,0x66,3);assert(V[A+'jog']>0);
tap(0x39);on(0x36);assert(!scr[2]);off(0x36);tap(0x39);
tx(0x90,0x4D,40);eq(B,'hotcue_2_activate',1);tx(0x80,0x4D,0);eq(B,'hotcue_2_activate',0);
tap(0x48);eq(A,'hotcue_5_activate',0);assert(log.some(l=>l[1]==='hotcue_5_activate'&&l[2]===1));
on(0x14);on(0x44);eq(A,'hotcue_1_clear',1);off(0x44);off(0x14);
tap(0x1C);eq('[EffectRack1_EffectUnit2]','group_[Channel2]_enable',1);assert.equal(led[0x1C],127);
tap(0x07);eq(A,'beatloop_4_toggle',1);tap(0x0D);assert(log.some(l=>l[1]==='loop_halve'));tap(0x10);assert(log.some(l=>l[1]==='beatjump_4_forward'));
tap(0x02);eq('[EffectRack1_EffectUnit1_Effect1]','prev_effect',1);tap(0x1E);eq('[EffectRack1_EffectUnit2_Effect1]','next_effect',1);
const Q=n=>`[QuickEffectRack1_[Channel${n}]]`;c.set(Q(1),'super1',.3);c.set(Q(2),'super1',.6);tap(0x42);eq(Q(1),'super1',.5);tx(0xB0,0x0F,127);eq(Q(1),'super1',1);eq(Q(2),'super1',1);tap(0x42);eq(Q(1),'super1',.3);eq(Q(2),'super1',.6);
const E='[EffectRack1_EffectUnit1_Effect1]',U='[EffectRack1_EffectUnit1]';V['[Djing]fx_full1']=1;V[E+'meta']=.2;on(0x14);tap(0x0A);off(0x14);tap(0x42);tx(0xB0,0x0F,127);eq(E,'meta',1);eq(Q(1),'super1',.3);tap(0x42);eq(E,'meta',.2);
V['[Djing]fx_full1']=0;V[U+'mix']=.4;tap(0x42);tx(0xB0,0x0F,127);eq(U,'mix',1);tap(0x42);eq(U,'mix',.4);on(0x14);tap(0x0B);off(0x14);eq('[Djing]','fx_params1',1);
on(0x2F);tap(0x34);off(0x2F);tap(0x2C);eq('[Channel4]','play',1);eq(B,'play',1);tx(0xB0,9,127);
tx(0xB0,0x6A,0x7E);eq('[Library]','MoveVertical',-2);tap(0x43);eq('[Library]','GoToItem',1);
c.set(A,'play',1);for(let i=0;i<5;i++){c.set(A,'beat_active',1);c.set(A,'beat_active',0)}assert.deepEqual([led[0x54],led[0x55],led[0x56],led[0x57]],[127,0,0,0]);
for(const k in map){const[s,n]=k.split(':').map(Number);tx(s,n,127);tx(s,n,0)}
c.AirPlus.shutdown();assert(Object.values(led).every(v=>v===0));
c=boot();c.AirPlus.init();assert.equal(led[0x39],127);tap(0x39);eq('[Djing]','vinyl',0);assert.equal(led[0x39],0);on(0x1B);assert(!scr[1]);off(0x1B);c.set('[Djing]','vinyl',1);assert.equal(led[0x39],127);on(0x36);assert(scr[2]);off(0x36);
console.log('ok',Object.keys(map).length,'collegamenti');
