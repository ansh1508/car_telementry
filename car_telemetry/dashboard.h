// Live dashboard served by the ESP32 at http://192.168.4.1
// Self-contained (no internet on the ESP32's WiFi), polls /data ~10x per second.
#pragma once

const char DASHBOARD_HTML[] PROGMEM = R"rawliteral(<!doctype html>
<html lang="en"><head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>WrenchWise (Vehicle Health Decision Engine)</title>
<style>
:root{--bg:#f4f5f7;--card:#fff;--ink:#14171c;--muted:#5d6673;--line:#e1e4e9;--grid:#eceef2;
--ok:#16794a;--warn:#9a5800;--bad:#c02b2b;--x:#d6453d;--y:#2b8f4d;--z:#2f6fd6;--v:#7a4fd0;--accent:#2f6fd6}
@media (prefers-color-scheme:dark){:root{--bg:#0e1115;--card:#171b21;--ink:#e7eaee;--muted:#9aa3b0;--line:#272d36;
--grid:#20262e;--ok:#3cc47c;--warn:#e3a33c;--bad:#f06060;--x:#f2685f;--y:#4fc777;--z:#5d95f2;--v:#a585f0;--accent:#5d95f2}}
*{box-sizing:border-box}
body{margin:0;background:var(--bg);color:var(--ink);font:14px/1.4 system-ui,-apple-system,Segoe UI,Roboto,sans-serif}
header{display:flex;flex-wrap:wrap;align-items:center;gap:8px 12px;padding:12px 16px;border-bottom:1px solid var(--line);background:var(--card)}
h1{font-size:17px;margin:0;font-weight:650}
.meta{color:var(--muted);font-size:12px;margin-left:auto}
.pill{display:inline-flex;align-items:center;gap:6px;font-size:12px;font-weight:600;padding:3px 9px;border-radius:99px;border:1px solid var(--line)}
.dot{width:8px;height:8px;border-radius:50%;background:var(--muted)}
.pill.ok .dot{background:var(--ok)} .pill.bad .dot{background:var(--bad)} .pill.bad{color:var(--bad)}
.shell{display:grid;grid-template-columns:220px minmax(0,1fr);max-width:1620px;margin:0 auto}
aside{padding:12px 0 12px 16px}
#cars{display:grid;gap:8px;margin:8px 0}
.car{display:flex;align-items:center;gap:8px;background:var(--card);border:1px solid var(--line);border-radius:10px;padding:0 6px 0 0}
.car.sel{border-color:var(--accent);box-shadow:inset 3px 0 var(--accent)}
.car .go{flex:1;min-width:0;text-align:left;background:none;border:0;padding:9px 4px 9px 12px;font-weight:400}
.car .go b{display:block;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
.car .sc{font-size:18px;font-weight:650;font-variant-numeric:tabular-nums}
.car .rm{background:none;border:0;padding:4px 6px;color:var(--muted);font-weight:400}
#addForm{display:grid;gap:6px;margin-top:8px}
#addForm input{font:inherit;width:100%;padding:7px;background:var(--bg);color:var(--ink);border:1px solid var(--line);border-radius:8px}
main{min-width:0;padding:12px 16px 32px;display:grid;gap:12px}
#alerts{display:grid;gap:6px}
#alerts:empty{display:none}
.alert{padding:8px 12px;border-radius:8px;border:1px solid var(--line);border-left:4px solid var(--warn);background:var(--card);font-size:13px}
.alert.bad{border-left-color:var(--bad)} .alert.info{border-left-color:var(--accent)}
.tiles{display:grid;grid-template-columns:repeat(auto-fit,minmax(165px,1fr));gap:12px}
.card{background:var(--card);border:1px solid var(--line);border-radius:10px;padding:12px 14px;min-width:0}
.lbl{font-size:12px;color:var(--muted)}
.big{font-size:26px;font-weight:650;font-variant-numeric:tabular-nums;line-height:1.2;margin-top:2px}
.big small{font-size:13px;font-weight:500;color:var(--muted);margin-left:3px}
.sub{font-size:12px;color:var(--muted);margin-top:2px;font-variant-numeric:tabular-nums}
.row3{display:grid;grid-template-columns:repeat(3,minmax(0,1fr));gap:12px}
.ch-head{display:flex;align-items:baseline;gap:10px;margin-bottom:6px}
.ch-head b{font-size:13px;font-weight:600;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
.legend{display:flex;white-space:nowrap;gap:10px;font-size:12px;color:var(--muted);margin-left:auto;font-variant-numeric:tabular-nums}
.legend i{display:inline-block;width:10px;height:3px;border-radius:2px;margin-right:4px;vertical-align:middle}
canvas{display:block;width:100%;height:170px}
[hidden]{display:none!important}
#track{height:220px}
#map{height:320px;border-radius:8px;margin-bottom:8px}
.locate{display:flex;gap:12px;align-items:center;flex-wrap:wrap;margin-bottom:8px;font-size:13px}
.locate a{color:var(--accent)}
dl{display:grid;grid-template-columns:auto 1fr;gap:3px 12px;margin:8px 0 0;font-size:13px}
dt{color:var(--muted)} dd{margin:0;font-variant-numeric:tabular-nums;overflow-wrap:anywhere}
button{font:inherit;font-weight:600;padding:7px 14px;border-radius:8px;border:1px solid var(--line);background:var(--bg);color:var(--ink);cursor:pointer}
.ok{color:var(--ok)} .warn{color:var(--warn)} .badc{color:var(--bad)}
@media (max-width:900px){.row3{grid-template-columns:1fr}}
@media (max-width:760px){.shell{grid-template-columns:minmax(0,1fr)}aside{padding:12px 16px 0}#cars{display:flex;overflow-x:auto}.car{flex:0 0 170px}
.tiles{grid-template-columns:1fr 1fr}.big{font-size:22px}}
</style></head>
<body>
<header>
  <h1>WrenchWise (Vehicle Health Decision Engine)</h1>
  <span id="conn" class="pill"><span class="dot"></span><span id="connTxt">Connecting…</span></span>
  <span class="meta" id="meta"></span>
  <button id="clearEv" class="stop" hidden onclick="events.length=0">Clear alerts</button>
</header>
<div class="shell">
<aside>
  <b>My cars</b><div class="sub" id="fleet"></div>
  <div id="cars"></div>
  <button id="addBtn" onclick="$('addForm').hidden=!$('addForm').hidden">+ Add car</button>
  <form id="addForm" class="card" hidden onsubmit="addCar(event)">
    <label class="lbl">Name <input id="cn" required maxlength="24" placeholder="Car 5"></label>
    <label class="lbl">Address <input id="ca" placeholder="192.168.43.20" pattern="[A-Za-z0-9.\-]+(:[0-9]{1,5})?" title="An address such as 192.168.43.20, without http://"></label>
    <div class="sub">Leave the address empty for a demo car.</div>
    <button>Add</button>
  </form>
</aside>
<main>
  <div id="alerts"></div>

  <section class="tiles">
    <div class="card"><div class="lbl">Vehicle health</div><div class="big" id="hp">–</div><div class="sub" id="hpSub">–</div></div>
    <div class="card"><div class="lbl">Vibration (last 1 s)</div><div class="big" id="vib">–</div><div class="sub" id="vibSub">RMS of acceleration change</div></div>
    <div class="card"><div class="lbl">Peak jolt (last 10 s)</div><div class="big" id="jolt">–</div><div class="sub" id="joltSub">largest deviation from 1 g</div></div>
    <div class="card"><div class="lbl">Tilt</div><div class="big" id="tilt">–</div><div class="sub" id="tiltSub">pitch / roll</div></div>
    <div class="card"><div class="lbl">GPS speed</div><div class="big" id="spd">–</div><div class="sub" id="spdSub">waiting for GPS</div></div>
    <div class="card"><div class="lbl">Temperature</div><div class="big" id="temp">–</div><div class="sub" id="tempSub">DS18B20 probe</div></div>
    <div class="card"><div class="lbl">Phone hotspot</div><div class="big" id="hot">–</div><div class="sub" id="hotSub">–</div></div>
  </section>

  <section class="row3">
    <div class="card">
      <div class="ch-head"><b>Vibration (m/s² RMS), last 2 min</b></div>
      <canvas id="cV"></canvas>
    </div>
    <div class="card">
      <div class="ch-head"><b>Rotation (°/s)</b>
        <span class="legend"><span><i style="background:var(--x)"></i>X</span><span><i style="background:var(--y)"></i>Y</span><span><i style="background:var(--z)"></i>Z</span></span></div>
      <canvas id="cG"></canvas>
    </div>
    <div class="card">
      <div class="ch-head"><b>Acceleration (m/s²), last 10 s</b>
        <span class="legend"><span><i style="background:var(--x)"></i>X <span id="lax">–</span></span><span><i style="background:var(--y)"></i>Y <span id="lay">–</span></span><span><i style="background:var(--z)"></i>Z <span id="laz">–</span></span></span></div>
      <canvas id="cA"></canvas>
    </div>
  </section>

  <section class="card locate">
    <b>Car</b>
    <button id="pw" onclick="if(!lastData||!lastData.cfg.carOn||confirm('Turn the car off? The motor stops; steering still works.'))cfg(lastData&&lastData.cfg.carOn?'p0':'p1')">Car</button>
    <span id="pwSub" class="sub"></span>
  </section>

  <section class="card locate">
    <b>Alarms</b>
    <label>Temperature limit <input id="tl" type="number" min="20" max="120" style="width:64px;font:inherit;padding:6px;background:var(--bg);color:var(--ink);border:1px solid var(--line);border-radius:8px"> °C</label>
    <button onclick="if($('tl').checkValidity()&&$('tl').value)cfg('t'+Math.round($('tl').value))">Set</button>
    <button id="bz" onclick="cfg(lastData&&lastData.cfg.buzzer?'b0':'b1')">Buzzer</button>
    <button onclick="cfg('x')">Test beep</button>
    <button onclick="cfg('i'+((lastData?lastData.cfg.buzzerType:0)+1)%3)" title="Press if the buzzer only clicks, or never stops. Beeps three times when right.">Change buzzer type</button>
  </section>

  <section class="card">
    <div class="ch-head"><b>GPS</b><span class="legend" id="fixTxt">–</span></div>
    <div id="map" hidden></div>
    <div class="locate">
      <button id="locBtn" hidden>Locate car</button>
      <a id="gmaps" target="_blank" rel="noopener" hidden>Open in Google Maps</a>
      <span id="seen" class="sub">Car location unknown: waiting for the first GPS fix</span>
    </div>
    <canvas id="track"></canvas>
    <dl>
      <dt>Position</dt><dd id="pos">–</dd>
      <dt>Satellites</dt><dd id="sats">–</dd>
      <dt>Altitude</dt><dd id="alt">–</dd>
      <dt>HDOP</dt><dd id="hdop">–</dd>
      <dt>UTC time</dt><dd id="utc">–</dd>
    </dl>
  </section>
</main>
</div>
<script>
const $=id=>document.getElementById(id);
const G0=9.80665, WIN=10000, VWIN=120000;
let since=-1, boot=null, as=0, gs=0, restarts=[], lastData=null, dirty=false;
const A={t:[],x:[],y:[],z:[],m:[]}, R={t:[],x:[],y:[],z:[]}, V={t:[],v:[]};
let track=[], lastGps={lat:null,lon:null,kmph:null,sats:0,fix:false};
// Last known car position, kept in the browser so it survives a reload or the ESP32 going offline.
let carPos=null, carSaved=0;

// Car 1 is the car this page came from. A car with an address is another real car on the same network; the rest are demo cars.
let cars=[{id:1,name:'Car 1'},{id:2,name:'Car 2',demo:0},{id:3,name:'Car 3',demo:1},{id:4,name:'Car 4',demo:2}];
try{const c=JSON.parse(localStorage.cars||'null');if(Array.isArray(c)&&c.length)cars=c;}catch(e){}
let car=cars[0], gen=0;       // gen changes with the chosen car, so a late answer from the old one is dropped
const sums={};                // id -> latest {score,cause,kmph,active,ok,n} for the list
const base=c=>c.addr?'http://'+c.addr:'';
const posKey=()=>car.id===1?'carPos':'carPos'+car.id;
function loadPos(){carPos=null;try{carPos=JSON.parse(localStorage[posKey()]||'null');}catch(e){}}
loadPos();

// Alarms come from the ESP32, which also sounds the buzzer. Its limits are at the top of car_telemetry.ino.
let events=[], eventSeen=null;
// GPS track: ignore drift while standing still (NEO-6M error is ~2.5 m per HDOP unit)
const TRACK_MIN_KMPH=2, TRACK_MIN_STEP_M=3;

let C={};
function readColors(){const s=getComputedStyle(document.documentElement);
  for(const k of ['x','y','z','v','grid','muted','ink','accent','line'])C[k]=s.getPropertyValue('--'+k).trim();dirty=true;}
readColors(); matchMedia('(prefers-color-scheme: dark)').addEventListener('change',readColors);

function fmt(v,d){return v==null||!isFinite(v)?'–':v.toFixed(d)}
function trim(o,tmin){let i=0;while(i<o.t.length&&o.t[i]<tmin)i++;if(i)for(const k in o)o[k].splice(0,i);}

async function poll(){
  const g=gen;
  try{
    const d=await getData(car,since);
    if(g===gen){onData(d); setConn(true);}
    setTimeout(poll,100);
  }catch(e){if(g===gen){setConn(false);note(car,null);} setTimeout(poll,g===gen?800:0);}
}
async function getData(c,from){
  if(c.demo!=null)return demoData(c,from);
  const ctl=new AbortController(), to=setTimeout(()=>ctl.abort(),2500);
  try{
    const r=await fetch(base(c)+'/data?since='+from,{signal:ctl.signal,cache:'no-store'});
    if(!r.ok)throw new Error('HTTP '+r.status);  // the laptop bridge says 503 while it can't reach the ESP32
    return await r.json();
  }finally{clearTimeout(to);}
}
function setConn(ok){
  const demo=car.demo!=null;
  $('conn').className='pill '+(demo?'':ok?'ok':'bad');
  $('connTxt').textContent=demo?'Demo data':ok?'Live':'Disconnected – reconnecting…';
}

// ---- Cars column ----
function note(c,d){
  const old=sums[c.id], ev=d&&d.events||[], n=ev.length?ev[ev.length-1].n:0;
  // The chosen car beeps in checkEvents; the others beep here.
  if(d&&c!==car&&c.demo==null&&old&&old.boot===d.boot&&n>old.n)alarm();
  sums[c.id]=d?{ok:true,boot:d.boot,n,score:d.health?d.health.score:null,active:d.active||[],kmph:d.gps.fix?d.gps.kmph:null}:{...old,n:old?old.n:0,ok:false};
}
async function sweep(){
  await Promise.all(cars.filter(c=>c!==car).map(async c=>{try{note(c,await getData(c,2e9));}catch(e){note(c,null);}}));
  showCars(); setTimeout(sweep,2000);
}
const ALARMS={accident:'Accident',rollover:'Rolled over',overspeed:'Too fast',surge:'Harsh speed-up',brake:'Harsh braking',temp:'Too hot',temprise:'Heating fast',health:'Health low'};
const needsCare=s=>s&&s.ok&&(s.active.length>0||(s.score!=null&&s.score<80));
function showCars(){
  const box=$('cars');
  if(box.children.length!==cars.length||[...box.children].some((e,i)=>+e.dataset.id!==cars[i].id)){
    box.replaceChildren(...cars.map(c=>{
      const e=document.createElement('div'); e.dataset.id=c.id;
      e.innerHTML='<button class="go"><b></b><span class="sub"></span></button><span class="sc"></span>'+(c.id===1?'':'<button class="rm">×</button>');
      e.querySelector('b').textContent=c.name;
      e.querySelector('.go').onclick=()=>selectCar(c);
      const rm=e.querySelector('.rm'); if(rm){rm.title='Remove '+c.name;rm.setAttribute('aria-label',rm.title);rm.onclick=()=>removeCar(c);}
      return e;
    }));
  }
  cars.forEach((c,i)=>{
    const e=box.children[i], s=sums[c.id], sub=e.querySelector('.sub'), sc=e.querySelector('.sc');
    e.className='car'+(c===car?' sel':''); e.querySelector('.go').setAttribute('aria-current',c===car);
    const state=!s?'Connecting…':!s.ok?'Offline':s.active.length?'⚠ '+(ALARMS[s.active[0]]||s.active[0]):s.kmph!=null?fmt(s.kmph,0)+' km/h':'Online';
    sub.textContent=(c.demo!=null?'Demo · ':'')+state;
    sub.style.color=s&&s.ok&&s.active.length?'var(--bad)':'';
    sc.textContent=s&&s.ok&&s.score!=null?s.score:'–'; sc.title='Health score out of 100';
    sc.style.color=!s||!s.ok||s.score==null?'var(--muted)':s.score>=80?'var(--ok)':s.score>=50?'var(--warn)':'var(--bad)';
  });
  const bad=cars.filter(c=>needsCare(sums[c.id])).length;
  $('fleet').textContent=cars.length+(cars.length===1?' car':' cars')+' · '+(bad?bad+' need'+(bad===1?'s':'')+' attention':'none need attention');
}
function saveCars(){try{localStorage.cars=JSON.stringify(cars);}catch(e){}}
function selectCar(c){
  if(c===car)return;
  car=c; gen++; since=-1; boot=null; lastData=null; eventSeen=null; events=[]; restarts=[]; track=[]; trackVer++;
  lastGps={lat:null,lon:null,kmph:null,sats:0,fix:false}; carSaved=0; loadPos();
  for(const o of [A,R,V])for(const k in o)o[k].length=0;
  if(map){mapDot.remove();mapAcc.remove();mapFollow=true;}
  $('tl').value=''; $('gmaps').hidden=true; $('seen').textContent='Car location unknown: waiting for the first GPS fix';
  for(const id of ['hp','vib','jolt','tilt','spd','temp','hot','hpSub','meta','pos','sats','alt','hdop','utc'])$(id).textContent='–';
  $('hp').style.color=$('temp').style.color=''; $('alerts').innerHTML='';
  $('conn').className='pill'; $('connTxt').textContent='Connecting…'; dirty=true; showCars();
}
function addCar(e){
  e.preventDefault();
  const c={id:Date.now(),name:$('cn').value.trim(),addr:$('ca').value.trim()};
  if(!c.name)return;
  if(!c.addr){delete c.addr;c.demo=cars.length%3;}
  cars.push(c); saveCars(); $('addForm').reset(); $('addForm').hidden=true; selectCar(c);
}
function removeCar(c){
  if(!confirm('Remove '+c.name+' from the list?'))return;
  cars=cars.filter(x=>x!==c); saveCars(); if(car===c)selectCar(cars[0]); showCars();
}

// Made-up car in the ESP32's own format. Type 0 = healthy, 1 = motor too hot, 2 = wheel out of balance.
const demoCfg={};
function demoData(c,from){
  const start=Date.now()-Date.now()%1e8, up=Date.now()-start, count=Math.floor(up/10);
  const cf=demoCfg[c.id]||(demoCfg[c.id]={tempLimit:50,buzzer:true,buzzerType:0,carOn:true,rx:true});
  const as=0.0011971, gs=0.01526718, t=up/1000, a=t/20+c.id%7, on=cf.carOn, n=v=>(Math.random()-.5)*v;
  const shake=on?[0.5,0.7,2.4][c.demo]:0.03, temp=on?[33,56,38][c.demo]+Math.sin(t/9):27;
  const first=from<0||from+1>count?count-100:Math.max(from+1,count-250), s=[];
  for(let i=first;i<count;i++){const w=shake*Math.sin(i*0.5);
    s.push([i*10,(n(shake)+w*.3)/as,(n(shake)+w*.5)/as,(9.81+n(shake)+w)/as,n(on?8:.4)/gs,n(on?8:.4)/gs,(on?18*Math.cos(a):0)/gs+n(on?8:.4)/gs]);}
  const hot=temp>=cf.tempLimit, score=[96,58,43][c.demo], at=c.id%5*.004;
  const active=[...(hot?['temp']:[]),...(score<50?['health']:[])];
  const events=active.map((k,i)=>({n:i+1,t:up,k,m:k==='temp'?'Too hot: '+temp.toFixed(1)+' C (limit '+cf.tempLimit+' C)':'Vehicle health low: '+score+'/100, wheel out of balance'}));
  return {link:'demo',sta:null,tempC:temp,boot:c.id,up,rst:'power-on',resets:0,hz:100,mpu:true,as,gs,cfg:cf,active,events,s0:first,s,
    gps:{chars:9999,good:99,bad:0,fix:true,lat:28.6129+at+.0006*Math.sin(a),lon:77.2295+at+.0009*Math.cos(a),kmph:on?7+Math.sin(a*2):0,alt:216,sats:9,inView:12,hdop:.9,utc:new Date().toISOString().slice(11,19)},
    health:{score,cause:['','Motor overheating','Wheel out of balance'][c.demo]}};
}

function onData(d){
  if(boot!==null&&d.boot!==boot){
    restarts.push({at:new Date().toLocaleTimeString(),why:d.rst});
    for(const o of [A,R,V])for(const k in o)o[k].length=0;
    eventSeen=0;
  }
  boot=d.boot; as=d.as; gs=d.gs;
  const g=d.gps;
  lastGps={lat:g.lat,lon:g.lon,kmph:g.kmph,sats:g.sats,fix:g.fix};
  if(g.fix&&g.lat!=null){
    carPos={lat:g.lat,lon:g.lon,hdop:g.hdop,t:Date.now()};
    if(carPos.t-carSaved>5000){carSaved=carPos.t;if(car.demo==null)try{localStorage[posKey()]=JSON.stringify(carPos);}catch(e){}}
  }
  for(let i=0;i<d.s.length;i++){
    const s=d.s[i], t=s[0];
    const ax=s[1]*as, ay=s[2]*as, az=s[3]*as, gx=s[4]*gs, gy=s[5]*gs, gz=s[6]*gs;
    A.t.push(t);A.x.push(ax);A.y.push(ay);A.z.push(az);A.m.push(Math.hypot(ax,ay,az));
    R.t.push(t);R.x.push(gx);R.y.push(gy);R.z.push(gz);
  }
  if(d.s.length)since=d.s0+d.s.length-1;
  const tEnd=A.t.length?A.t[A.t.length-1]:0;
  trim(A,tEnd-WIN); trim(R,tEnd-WIN);
  if(g.fix&&g.lat!=null){
    // A still GPS wanders by metres; only extend the track when really moving and past the position error.
    const p=track[track.length-1];
    const step=p?Math.hypot((g.lon-p[1])*Math.cos(g.lat*Math.PI/180)*111320,(g.lat-p[0])*110540):0;
    const moving=g.kmph!=null&&g.kmph>=TRACK_MIN_KMPH;
    if(!p||(moving&&step>=Math.max(TRACK_MIN_STEP_M,2.5*(g.hdop||1)))){track.push([g.lat,g.lon]);trackVer++;if(track.length>3000)track.shift();}
  }
  lastData=d; note(car,d); showCars(); updateStats(tEnd); checkEvents(d); updateText(d); dirty=true;
}

// Beep + vibrate on each new alert. Phones only allow sound/vibration after the page has been tapped once.
let actx=null;
addEventListener('pointerdown',()=>{if(!actx)try{actx=new AudioContext();}catch(e){} else actx.resume();});
function alarm(){
  try{navigator.vibrate&&navigator.vibrate([400,150,400]);}catch(e){}
  if(!actx)return;
  for(let i=0;i<3;i++){const o=actx.createOscillator(),g=actx.createGain(),t=actx.currentTime+i*0.25;
    o.frequency.value=880;g.gain.setValueAtTime(0.3,t);g.gain.setValueAtTime(0,t+0.15);
    o.connect(g).connect(actx.destination);o.start(t);o.stop(t+0.16);}
}
function checkEvents(d){
  if(!d.events)return;
  const fresh=d.events.filter(e=>e.n>(eventSeen||0));
  for(const e of fresh)events.unshift(new Date(Date.now()-(d.up-e.t)).toLocaleTimeString()+' · '+e.m);
  events.length=Math.min(events.length,10);
  if(fresh.length&&eventSeen!==null)alarm();  // no noise for old alarms when the page has just opened
  eventSeen=d.events.length?d.events[d.events.length-1].n:0;
}
async function cfg(c){
  if(car.demo!=null){const f=demoCfg[car.id];
    if(c[0]==='t')f.tempLimit=+c.slice(1); else if(c[0]==='b')f.buzzer=c==='b1'; else if(c[0]==='i')f.buzzerType=+c[1]; else if(c[0]==='p')f.carOn=c==='p1';
    return;}
  try{await fetch(base(car)+'/config?c='+c,{method:'POST'});}catch(e){}
}

function updateStats(tEnd){
  const n=A.t.length; if(!n){['vib','jolt','tilt'].forEach(id=>$(id).textContent='–');return;}
  let i0=n-1; while(i0>0&&A.t[i0-1]>=tEnd-1000)i0--;
  let mean=0; for(let i=i0;i<n;i++)mean+=A.m[i]; mean/=(n-i0);
  let ss=0; for(let i=i0;i<n;i++)ss+=(A.m[i]-mean)**2;
  const vib=Math.sqrt(ss/(n-i0));
  if(!V.t.length||tEnd-V.t[V.t.length-1]>=250){V.t.push(tEnd);V.v.push(vib);trim(V,tEnd-VWIN);}
  $('vib').innerHTML=fmt(vib,2)+'<small>m/s²</small>';
  let jolt=0; for(let i=0;i<n;i++)jolt=Math.max(jolt,Math.abs(A.m[i]-G0));
  $('jolt').innerHTML=fmt(jolt/G0,2)+'<small>g</small>';
  let j0=n-1; while(j0>0&&A.t[j0-1]>=tEnd-500)j0--;
  let sx=0,sy=0,sz=0; for(let i=j0;i<n;i++){sx+=A.x[i];sy+=A.y[i];sz+=A.z[i];}
  const k=n-j0; sx/=k; sy/=k; sz/=k;
  const pitch=Math.atan2(-sx,Math.hypot(sy,sz))*180/Math.PI, roll=Math.atan2(sy,sz)*180/Math.PI;
  $('tilt').innerHTML=fmt(pitch,0)+'° / '+fmt(roll,0)+'°';
  $('lax').textContent=fmt(A.x[n-1],2); $('lay').textContent=fmt(A.y[n-1],2); $('laz').textContent=fmt(A.z[n-1],2);
}

function updateText(d){
  const g=d.gps, up=Math.floor(d.up/1000);
  const gpsData=g.good>0||g.chars>=200;  // a few stray bytes on an unplugged wire don't count
  $('meta').textContent='up '+Math.floor(up/60)+'m '+(up%60)+'s · '+d.hz+' Hz · '+(d.link==='usb'?'USB cable':d.link==='demo'?'made-up data':'WiFi');
  $('spd').innerHTML=g.kmph!=null&&g.fix?fmt(g.kmph,1)+'<small>km/h</small>':'–';
  $('temp').innerHTML=d.tempC!=null?fmt(d.tempC,1)+'<small>°C</small>':'–';
  $('tempSub').textContent=d.tempC!=null?'DS18B20 probe':'probe not found (D4, 4.7 kΩ)';
  const h=d.health;
  if(h){
    const p=h.score;
    $('hp').innerHTML=p!=null?p+'<small>/100</small>':'–';
    $('hp').style.color=p==null?'':p>=80?'var(--ok)':p>=50?'var(--warn)':'var(--bad)';
    $('hpSub').textContent=p==null?'drive for 10 s to get a score':p>=80?'Good':(p>=50?'Check soon: ':'Needs repair: ')+h.cause;
    $('temp').style.color=d.active.includes('temp')||d.active.includes('temprise')?'var(--bad)':'';
    if(d.tempC!=null)$('tempSub').textContent='alarm at '+d.cfg.tempLimit+' °C';
    $('bz').textContent='Buzzer: '+(d.cfg.buzzer?'on':'off');
    $('pw').textContent=d.cfg.carOn?'Car is ON: turn off':'Car is OFF: turn on';
    $('pwSub').textContent=d.cfg.rx?'':'No signal from the RC receiver: the motor stays stopped';
    if(document.activeElement!==$('tl')&&!$('tl').value)$('tl').value=d.cfg.tempLimit;
  }
  $('hot').textContent=d.sta?'Connected':'Not connected';
  $('hot').style.color=d.sta?'#22c55e':'';
  if(d.link==='demo')$('hot').textContent='–';
  $('hotSub').textContent=d.link==='demo'?'demo car':d.sta?'at http://'+d.sta:'backup: CarTelemetry, 192.168.4.1';
  $('spdSub').textContent=g.fix?'GPS fix · '+g.sats+' satellites':(gpsData?'no fix yet':'no GPS data');
  $('fixTxt').innerHTML=g.fix?'<span class="ok">● Fix</span>':(gpsData?'<span class="warn">● No fix</span>':'<span class="badc">● No data</span>');
  $('pos').textContent=g.fix?g.lat.toFixed(6)+', '+g.lon.toFixed(6):carPos?carPos.lat.toFixed(6)+', '+carPos.lon.toFixed(6)+' (last known)':'–';
  $('sats').textContent=g.sats+' used · '+g.inView+' in view';
  $('alt').textContent=g.alt!=null?g.alt.toFixed(1)+' m':'–';
  $('hdop').textContent=g.hdop!=null?g.hdop.toFixed(2)+(g.hdop<2?' (good)':g.hdop<5?' (ok)':' (poor)'):'–';
  $('utc').textContent=g.utc&&g.utc!=='00:00:00'?g.utc:'–';

  const al=events.map(e=>['bad','⚠ '+e]);
  if(d.link==='demo')al.unshift(['info','Demo car: this data is made up, to show how several cars look together.']);
  $('clearEv').hidden=!events.length;
  document.title=(events.length?'⚠ ':'')+'WrenchWise (Vehicle Health Decision Engine)';
  if(d.rst==='brownout'||d.resets>0)al.push(['bad','The ESP32 restarted '+(d.resets||1)+'× since power-on (last reason: '+d.rst+'). '+
    (d.rst==='brownout'?'Its power supply is dipping: use a short, thick USB cable or a power bank, and power the GPS from 5V/VIN instead of 3V3.':'Check the USB serial output for details.')]);
  if(!d.mpu)al.push(['bad','MPU6050 is not responding. Check SDA → GPIO21, SCL → GPIO22, VCC → 3V3, GND → GND.']);
  if(!gpsData&&d.up>4000)al.push(['bad','No data from the GPS. Check GPS TX → GPIO16, GPS RX → GPIO17, VCC and GND.']);
  else if(g.chars>1500&&g.good===0)al.push(['bad','GPS data is unreadable. The GPS baud rate is probably not 9600.']);
  else if(gpsData&&!g.fix)al.push(['warn','GPS has no position fix yet ('+g.inView+' satellites in view). Take it outdoors with a clear view of the sky; the first fix can take a few minutes.']);
  for(const r of restarts.slice(-3))al.push(['info','Connection resumed after the ESP32 restarted at '+r.at+' (reason: '+r.why+').']);
  $('alerts').innerHTML=al.map(a=>'<div class="alert '+a[0]+'">'+a[1]+'</div>').join('');
}

function niceStep(raw){const p=Math.pow(10,Math.floor(Math.log10(raw))),f=raw/p;return (f<1.5?1:f<3?2:f<7?5:10)*p;}
function setup(cv){const dpr=devicePixelRatio||1,w=cv.clientWidth,h=cv.clientHeight;
  if(cv.width!==Math.round(w*dpr)||cv.height!==Math.round(h*dpr)){cv.width=Math.round(w*dpr);cv.height=Math.round(h*dpr);}
  const g=cv.getContext('2d');g.setTransform(dpr,0,0,dpr,0,0);g.clearRect(0,0,w,h);return [g,w,h];}

function chart(cv,t,series,tMax,span,minSpan,unitDigits){
  const [g,w,h]=setup(cv), L=42,Rm=8,T=6,B=18, pw=w-L-Rm, ph=h-T-B, tMin=tMax-span;
  let lo=Infinity,hi=-Infinity;
  for(const s of series)for(const v of s.v){if(v<lo)lo=v;if(v>hi)hi=v;}
  if(!isFinite(lo)){lo=-1;hi=1;}
  const mid=(lo+hi)/2, sp=Math.max(hi-lo,minSpan)*1.15; lo=mid-sp/2; hi=mid+sp/2;
  const step=niceStep(sp/4), Y=v=>T+ph*(1-(v-lo)/(hi-lo)), X=tt=>L+pw*(tt-tMin)/span;
  g.font='11px system-ui,sans-serif'; g.textBaseline='middle'; g.lineWidth=1;
  for(let v=Math.ceil(lo/step)*step;v<=hi;v+=step){
    const y=Math.round(Y(v))+.5; g.strokeStyle=C.grid; g.beginPath(); g.moveTo(L,y); g.lineTo(w-Rm,y); g.stroke();
    g.fillStyle=C.muted; g.textAlign='right'; g.fillText(v.toFixed(step<1?(step<0.1?2:1):0),L-6,y);
  }
  g.textAlign='center'; g.textBaseline='top';
  const sec=span/1000, xs=sec>60?30:sec>20?5:2;
  for(let s=0;s<=sec;s+=xs){const x=X(tMax-s*1000);g.fillText(s?'-'+s+'s':'now',Math.min(Math.max(x,L+12),w-Rm-14),h-B+4);}
  g.lineWidth=1.5; g.lineJoin='round';
  for(const s of series){
    g.strokeStyle=s.c; g.beginPath(); let first=true;
    for(let i=0;i<t.length;i++){if(t[i]<tMin)continue;const x=X(t[i]),y=Y(s.v[i]);first?g.moveTo(x,y):g.lineTo(x,y);first=false;}
    g.stroke();
  }
}

// Satellite map. Needs internet (USB mode on a laptop); without it the plain track below stays.
let map=null, mapLine, mapDot, mapAcc, mapVer=-1, mapFollow=true, followTimer, trackVer=0;
function loadMap(){
  const css=Object.assign(document.createElement('link'),{rel:'stylesheet',crossOrigin:'',
    href:'https://unpkg.com/leaflet@1.9.4/dist/leaflet.css',integrity:'sha256-p4NxAoJBhIIN+hmNHrzRCf9tD/miZyoHS5obTRR9BMY='});
  const js=Object.assign(document.createElement('script'),{crossOrigin:'',
    src:'https://unpkg.com/leaflet@1.9.4/dist/leaflet.js',integrity:'sha256-20nQCchB9co0qIjJZRGuk2/Z9VM+kNiyxNV1lvTlZBo='});
  js.onload=()=>{
    $('map').hidden=false; $('track').hidden=true;
    map=L.map('map').setView([22,79],4);
    L.tileLayer('https://server.arcgisonline.com/ArcGIS/rest/services/World_Imagery/MapServer/tile/{z}/{y}/{x}',
      {maxNativeZoom:19,maxZoom:21,attribution:'Imagery © Esri, Maxar, Earthstar Geographics'}).addTo(map);
    L.control.scale({imperial:false}).addTo(map);
    mapLine=L.polyline([],{color:'#ffd400',weight:4}).addTo(map);
    mapAcc=L.circle([0,0],{radius:5,weight:1,color:'#2f81f7',fillOpacity:.15,interactive:false});
    mapDot=L.circleMarker([0,0],{radius:8,color:'#fff',weight:2,fillColor:'#2f81f7',fillOpacity:1})
      .bindTooltip('Car',{permanent:true,direction:'top',offset:[0,-8]});
    // stop following while the user looks around, resume after 15 s
    map.on('dragstart',()=>{mapFollow=false;clearTimeout(followTimer);followTimer=setTimeout(()=>mapFollow=true,15000);});
    $('locBtn').hidden=false; $('locBtn').onclick=locateCar;
    dirty=true;
  };
  document.head.append(css,js);
}
function drawMap(){
  if(!carPos)return;
  const ll=[carPos.lat,carPos.lon], live=lastGps.fix;
  if(!map.hasLayer(mapDot)){mapAcc.addTo(map);mapDot.setLatLng(ll).addTo(map);map.setView(ll,18);}
  mapDot.setLatLng(ll).setStyle({fillColor:live?'#2f81f7':'#8b949e',dashArray:live?null:'3'});
  mapDot.setTooltipContent(live?'Car':'Car (last seen)');
  mapAcc.setLatLng(ll).setRadius(2.5*(carPos.hdop||2));   // NEO-6M error ≈ 2.5 m per HDOP unit
  if(mapVer!==trackVer){mapVer=trackVer;mapLine.setLatLngs(track);}
  if(mapFollow&&live&&!map.getBounds().pad(-0.2).contains(ll))map.panTo(ll);
}
function locateCar(){
  if(!carPos||!map)return;
  clearTimeout(followTimer); mapFollow=true; map.setView([carPos.lat,carPos.lon],18);
}
// "Live" or "last seen …" under the map, refreshed every second even while the ESP32 is offline.
function showSeen(){
  if(!carPos)return;
  const live=lastGps.fix&&Date.now()-carPos.t<5000, ago=Math.round((Date.now()-carPos.t)/1000);
  const a=$('gmaps'); a.hidden=false; a.href='https://www.google.com/maps?q='+carPos.lat+','+carPos.lon;
  $('seen').textContent=live?'Live position (±'+Math.round(2.5*(carPos.hdop||2))+' m)':
    'Last seen '+new Date(carPos.t).toLocaleString()+' ('+(ago<120?ago+' s':Math.round(ago/60)+' min')+' ago)';
  dirty=true;
}
setInterval(showSeen,1000);

function drawTrack(){
  if(map)return drawMap();
  const [g,w,h]=setup($('track'));
  g.font='12px system-ui,sans-serif'; g.fillStyle=C.muted; g.textAlign='center'; g.textBaseline='middle';
  if(!track.length){g.fillText(lastGps.fix?'Waiting for movement…':'Track appears here once the GPS has a fix',w/2,h/2);return;}
  const lat0=track[0][0], k=Math.cos(lat0*Math.PI/180)*111320;
  const pts=track.map(p=>[(p[1]-track[0][1])*k,(p[0]-lat0)*110540]);
  let x0=Infinity,x1=-Infinity,y0=Infinity,y1=-Infinity;
  for(const [x,y] of pts){x0=Math.min(x0,x);x1=Math.max(x1,x);y0=Math.min(y0,y);y1=Math.max(y1,y);}
  const span=Math.max(x1-x0,y1-y0,10), pad=16, sc=Math.min(w-2*pad,h-2*pad)/span, cx=(x0+x1)/2, cy=(y0+y1)/2;
  const P=([x,y])=>[w/2+(x-cx)*sc,h/2-(y-cy)*sc];
  g.strokeStyle=C.accent; g.lineWidth=2; g.lineJoin='round'; g.beginPath();
  pts.forEach((p,i)=>{const [x,y]=P(p);i?g.lineTo(x,y):g.moveTo(x,y);}); g.stroke();
  const [ex,ey]=P(pts[pts.length-1]); g.fillStyle=C.accent; g.beginPath(); g.arc(ex,ey,5,0,7); g.fill();
  g.fillStyle=C.muted; g.textAlign='left'; g.textBaseline='bottom'; g.fillText('box ≈ '+Math.round(span)+' m across',6,h-4);
}

function draw(){
  if(dirty){
    dirty=false;
    const tMax=A.t.length?A.t[A.t.length-1]:WIN;
    chart($('cA'),A.t,[{v:A.x,c:C.x},{v:A.y,c:C.y},{v:A.z,c:C.z}],tMax,WIN,2);
    chart($('cG'),R.t,[{v:R.x,c:C.x},{v:R.y,c:C.y},{v:R.z,c:C.z}],tMax,WIN,20);
    chart($('cV'),V.t,[{v:V.v,c:C.v}],V.t.length?V.t[V.t.length-1]:VWIN,VWIN,0.2);
    drawTrack();
  }
  requestAnimationFrame(draw);
}
addEventListener('resize',()=>dirty=true);

showCars(); poll(); sweep(); requestAnimationFrame(draw); loadMap();
</script>
</body></html>
)rawliteral";
