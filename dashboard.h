// Live dashboard served by the ESP32 at http://192.168.4.1
// Self-contained (no internet on the ESP32's WiFi), polls /data ~10x per second.
#pragma once

const char DASHBOARD_HTML[] PROGMEM = R"rawliteral(<!doctype html>
<html lang="en"><head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Car Telemetry</title>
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
main{max-width:1100px;margin:0 auto;padding:12px 16px 32px;display:grid;gap:12px}
#alerts{display:grid;gap:6px}
#alerts:empty{display:none}
.alert{padding:8px 12px;border-radius:8px;border:1px solid var(--line);border-left:4px solid var(--warn);background:var(--card);font-size:13px}
.alert.bad{border-left-color:var(--bad)} .alert.info{border-left-color:var(--accent)}
.tiles{display:grid;grid-template-columns:repeat(4,1fr);gap:12px}
.card{background:var(--card);border:1px solid var(--line);border-radius:10px;padding:12px 14px;min-width:0}
.lbl{font-size:12px;color:var(--muted)}
.big{font-size:26px;font-weight:650;font-variant-numeric:tabular-nums;line-height:1.2;margin-top:2px}
.big small{font-size:13px;font-weight:500;color:var(--muted);margin-left:3px}
.sub{font-size:12px;color:var(--muted);margin-top:2px;font-variant-numeric:tabular-nums}
.row2{display:grid;grid-template-columns:1fr 1fr;gap:12px}
.ch-head{display:flex;align-items:baseline;gap:10px;margin-bottom:6px}
.ch-head b{font-size:13px;font-weight:600}
.legend{display:flex;gap:10px;font-size:12px;color:var(--muted);margin-left:auto;font-variant-numeric:tabular-nums}
.legend i{display:inline-block;width:10px;height:3px;border-radius:2px;margin-right:4px;vertical-align:middle}
canvas{display:block;width:100%;height:170px}
[hidden]{display:none!important}
#track{height:220px}
#map{height:320px;border-radius:8px;margin-bottom:8px}
.locate{display:flex;gap:12px;align-items:center;flex-wrap:wrap;margin-bottom:8px;font-size:13px}
.locate a{color:var(--accent)}
dl{display:grid;grid-template-columns:auto 1fr;gap:3px 12px;margin:8px 0 0;font-size:13px}
dt{color:var(--muted)} dd{margin:0;font-variant-numeric:tabular-nums;overflow-wrap:anywhere}
.rec{display:flex;flex-wrap:wrap;gap:8px;align-items:center;margin-top:8px}
input{font:inherit;padding:7px 10px;border:1px solid var(--line);border-radius:8px;background:var(--bg);color:var(--ink);min-width:0;flex:1 1 160px}
button{font:inherit;font-weight:600;padding:7px 14px;border-radius:8px;border:1px solid var(--line);background:var(--bg);color:var(--ink);cursor:pointer}
button.primary{background:var(--accent);border-color:var(--accent);color:#fff}
button.stop{background:var(--bad);border-color:var(--bad);color:#fff}
button:disabled{opacity:.45;cursor:default}
.ok{color:var(--ok)} .warn{color:var(--warn)} .badc{color:var(--bad)}
@media (max-width:760px){.tiles{grid-template-columns:1fr 1fr}.row2{grid-template-columns:1fr}.big{font-size:22px}}
</style></head>
<body>
<header>
  <h1>Car Telemetry</h1>
  <span id="conn" class="pill"><span class="dot"></span><span id="connTxt">Connecting…</span></span>
  <span class="meta" id="meta"></span>
  <button id="clearEv" class="stop" hidden onclick="events.length=0">Clear alerts</button>
</header>
<main>
  <div id="alerts"></div>

  <section class="tiles">
    <div class="card"><div class="lbl">Vibration (last 1 s)</div><div class="big" id="vib">–</div><div class="sub" id="vibSub">RMS of acceleration change</div></div>
    <div class="card"><div class="lbl">Peak jolt (last 10 s)</div><div class="big" id="jolt">–</div><div class="sub" id="joltSub">largest deviation from 1 g</div></div>
    <div class="card"><div class="lbl">Tilt</div><div class="big" id="tilt">–</div><div class="sub" id="tiltSub">pitch / roll</div></div>
    <div class="card"><div class="lbl">GPS speed</div><div class="big" id="spd">–</div><div class="sub" id="spdSub">waiting for GPS</div></div>
  </section>

  <section class="card">
    <div class="ch-head"><b>Acceleration (m/s²), last 10 s</b>
      <span class="legend"><span><i style="background:var(--x)"></i>X <span id="lax">–</span></span><span><i style="background:var(--y)"></i>Y <span id="lay">–</span></span><span><i style="background:var(--z)"></i>Z <span id="laz">–</span></span></span></div>
    <canvas id="cA"></canvas>
  </section>

  <section class="row2">
    <div class="card">
      <div class="ch-head"><b>Rotation (°/s)</b>
        <span class="legend"><span><i style="background:var(--x)"></i>X</span><span><i style="background:var(--y)"></i>Y</span><span><i style="background:var(--z)"></i>Z</span></span></div>
      <canvas id="cG"></canvas>
    </div>
    <div class="card">
      <div class="ch-head"><b>Vibration (m/s² RMS), last 2 min</b></div>
      <canvas id="cV"></canvas>
    </div>
  </section>

  <section class="row2">
    <div class="card">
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
    </div>
    <div class="card">
      <div class="ch-head"><b>Record a run</b></div>
      <div class="sub">Saves every sample (100 per second) with GPS to a CSV file on this device. Keep this screen on while recording.</div>
      <div class="rec">
        <input id="label" placeholder="Run label, e.g. normal or wheel_weight" maxlength="40">
        <button id="recBtn" class="primary">Start recording</button>
        <button id="dlBtn" disabled>Download CSV</button>
      </div>
      <div class="sub" id="recInfo" style="margin-top:8px">Not recording.</div>
      <div class="ch-head" style="margin-top:14px"><b>Device</b></div>
      <dl>
        <dt>Last restart</dt><dd id="rst">–</dd>
        <dt>MPU6050</dt><dd id="mpu">–</dd>
        <dt>GPS data</dt><dd id="gpsd">–</dd>
        <dt>SD card</dt><dd id="sd">–</dd>
        <dt>Link</dt><dd id="link">–</dd>
      </dl>
    </div>
  </section>
</main>
<script>
const $=id=>document.getElementById(id);
const G0=9.80665, WIN=10000, VWIN=120000;
let since=-1, boot=null, as=0, gs=0, dropped=0, restarts=[], lastData=null, dirty=false, pollMs=0;
const A={t:[],x:[],y:[],z:[],m:[]}, R={t:[],x:[],y:[],z:[]}, V={t:[],v:[]};
let track=[], lastGps={lat:null,lon:null,kmph:null,sats:0,fix:false};
// Last known car position, kept in the browser so it survives a reload or the ESP32 going offline.
let carPos=null, carSaved=0;
try{carPos=JSON.parse(localStorage.carPos||'null');}catch(e){}
let rec=null;

// Event alerts. Tune for the vehicle; lower them to demo with a toy car.
const ACCIDENT_VIB=3;                       // m/s² on the Vibration chart
const ROLLOVER_DEG=60;                      // pitch or roll beyond this
const OVERSPEED_KMPH=60, OVERSPEED_SECS=5;  // over the limit this long, continuously
const SURGE_KMPH=15, SURGE_SECS=2;          // speed gain within this time = sudden speed-up
let events=[], eventOn={}, overSince=null, speeds=[];
// GPS track: ignore drift while standing still (NEO-6M error is ~2.5 m per HDOP unit)
const TRACK_MIN_KMPH=2, TRACK_MIN_STEP_M=3;

let C={};
function readColors(){const s=getComputedStyle(document.documentElement);
  for(const k of ['x','y','z','v','grid','muted','ink','accent','line'])C[k]=s.getPropertyValue('--'+k).trim();dirty=true;}
readColors(); matchMedia('(prefers-color-scheme: dark)').addEventListener('change',readColors);

function fmt(v,d){return v==null||!isFinite(v)?'–':v.toFixed(d)}
function trim(o,tmin){let i=0;while(i<o.t.length&&o.t[i]<tmin)i++;if(i)for(const k in o)o[k].splice(0,i);}

async function poll(){
  const ctl=new AbortController(), to=setTimeout(()=>ctl.abort(),2500), t0=performance.now();
  try{
    const r=await fetch('/data?since='+since,{signal:ctl.signal,cache:'no-store'});
    if(!r.ok)throw new Error('HTTP '+r.status);  // USB bridge says 503 while the ESP32 is unplugged
    const d=await r.json(); clearTimeout(to); pollMs=performance.now()-t0;
    onData(d); setConn(true); setTimeout(poll,100);
  }catch(e){clearTimeout(to); setConn(false); setTimeout(poll,800);}
}
function setConn(ok){
  $('conn').className='pill '+(ok?'ok':'bad');
  $('connTxt').textContent=ok?'Live':'Disconnected – reconnecting…';
}

function onData(d){
  if(boot!==null&&d.boot!==boot){
    restarts.push({at:new Date().toLocaleTimeString(),why:d.rst});
    for(const o of [A,R,V])for(const k in o)o[k].length=0;
    if(rec&&!rec.stopped)rec.reboot=true;
    speeds.length=0; overSince=null;  // the ESP32's clock restarted
  }
  boot=d.boot; as=d.as; gs=d.gs;
  if(d.gap&&since>=0)dropped+=Math.max(0,d.s0-(since+1));
  const g=d.gps;
  lastGps={lat:g.lat,lon:g.lon,kmph:g.kmph,sats:g.sats,fix:g.fix};
  if(g.fix&&g.lat!=null){
    carPos={lat:g.lat,lon:g.lon,hdop:g.hdop,t:Date.now()};
    if(carPos.t-carSaved>5000){carSaved=carPos.t;try{localStorage.carPos=JSON.stringify(carPos);}catch(e){}}
  }
  for(let i=0;i<d.s.length;i++){
    const s=d.s[i], t=s[0];
    const ax=s[1]*as, ay=s[2]*as, az=s[3]*as, gx=s[4]*gs, gy=s[5]*gs, gz=s[6]*gs;
    A.t.push(t);A.x.push(ax);A.y.push(ay);A.z.push(az);A.m.push(Math.hypot(ax,ay,az));
    R.t.push(t);R.x.push(gx);R.y.push(gy);R.z.push(gz);
    if(rec&&!rec.stopped)addRow(t,ax,ay,az,gx,gy,gz);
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
  lastData=d; checkEvents(updateStats(tEnd),d); updateText(d); dirty=true;
}

// Logs an event once each time its condition turns on, so one long episode is one alert.
function raise(key,on,msg){
  if(on&&!eventOn[key]){events.unshift(new Date().toLocaleTimeString()+' · '+msg);events.length=Math.min(events.length,10);}
  eventOn[key]=on;
}
function checkEvents(m,d){
  if(m){
    raise('accident',m.vib>ACCIDENT_VIB,'Possible accident: vibration '+fmt(m.vib,1)+' m/s² (limit '+ACCIDENT_VIB+')');
    raise('rollover',Math.abs(m.pitch)>ROLLOVER_DEG||Math.abs(m.roll)>ROLLOVER_DEG,
      'Vehicle rolled over: pitch '+fmt(m.pitch,0)+'°, roll '+fmt(m.roll,0)+'°');
  }
  const g=d.gps, v=g.fix?g.kmph:null, t=d.up;
  if(v==null){speeds.length=0;overSince=null;eventOn.surge=eventOn.overspeed=false;return;}
  speeds.push([t,v]); while(speeds[0][0]<t-SURGE_SECS*1000)speeds.shift();
  const gain=v-Math.min(...speeds.map(p=>p[1]));
  raise('surge',gain>SURGE_KMPH,'Sudden speed-up: +'+fmt(gain,0)+' km/h in '+SURGE_SECS+' s, now '+fmt(v,0)+' km/h');
  if(v>OVERSPEED_KMPH)overSince??=t; else overSince=null;
  raise('overspeed',overSince!=null&&t-overSince>=OVERSPEED_SECS*1000,
    'Overspeeding: '+fmt(v,0)+' km/h for over '+OVERSPEED_SECS+' s (limit '+OVERSPEED_KMPH+' km/h)');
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
  return {vib,pitch,roll};
}

function updateText(d){
  const g=d.gps, up=Math.floor(d.up/1000);
  const gpsData=g.good>0||g.chars>=200;  // a few stray bytes on an unplugged wire don't count
  $('meta').textContent='up '+Math.floor(up/60)+'m '+(up%60)+'s · '+d.hz+' Hz · '+(d.link==='usb'?'USB cable':d.clients+' connected');
  $('spd').innerHTML=g.kmph!=null&&g.fix?fmt(g.kmph,1)+'<small>km/h</small>':'–';
  $('spdSub').textContent=g.fix?'GPS fix · '+g.sats+' satellites':(gpsData?'no fix yet':'no GPS data');
  $('fixTxt').innerHTML=g.fix?'<span class="ok">● Fix</span>':(gpsData?'<span class="warn">● No fix</span>':'<span class="badc">● No data</span>');
  $('pos').textContent=g.fix?g.lat.toFixed(6)+', '+g.lon.toFixed(6):carPos?carPos.lat.toFixed(6)+', '+carPos.lon.toFixed(6)+' (last known)':'–';
  $('sats').textContent=g.sats+' used · '+g.inView+' in view';
  $('alt').textContent=g.alt!=null?g.alt.toFixed(1)+' m':'–';
  $('hdop').textContent=g.hdop!=null?g.hdop.toFixed(2)+(g.hdop<2?' (good)':g.hdop<5?' (ok)':' (poor)'):'–';
  $('utc').textContent=g.utc&&g.utc!=='00:00:00'?g.utc:'–';
  $('rst').innerHTML=(d.rst==='brownout'?'<span class="badc">brownout (power dip)</span>':d.rst)+(d.resets?' · '+d.resets+' resets since power-on':'');
  $('mpu').textContent=d.mpu?'OK at 0x'+d.mpuAddr.toString(16)+' (id 0x'+d.whoami.toString(16)+')'+(d.mpuErr?' · '+d.mpuErr+' read errors':''):'not responding';
  $('gpsd').textContent=g.chars+' chars · '+g.good+' good / '+g.bad+' bad sentences';
  $('sd').textContent=!d.sd?'–':d.sd.ok?'OK · '+d.sd.mb+' MB card, write/read test passed':'FAILED: '+d.sd.msg;
  $('link').textContent=(d.link==='usb'?'USB · ':'WiFi · ')+Math.round(pollMs)+' ms per update · '+(dropped+(d.usbDropped||0))+' samples dropped · '+Math.round(d.heap/1024)+' KB free';

  const al=events.map(e=>['bad','⚠ '+e]);
  $('clearEv').hidden=!events.length;
  document.title=(events.length?'⚠ ':'')+'Car Telemetry';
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

// ---- recording ----
function addRow(t,ax,ay,az,gx,gy,gz){
  if(rec.t0==null||rec.reboot){rec.shift=rec.rows.length?rec.lastT+0.01:0;rec.t0=t;rec.reboot=false;}
  const ts=(t-rec.t0)/1000+rec.shift; rec.lastT=ts;
  const p=lastGps;
  rec.rows.push([ts.toFixed(3),ax.toFixed(3),ay.toFixed(3),az.toFixed(3),gx.toFixed(2),gy.toFixed(2),gz.toFixed(2),
    p.fix&&p.lat!=null?p.lat.toFixed(6):'',p.fix&&p.lon!=null?p.lon.toFixed(6):'',p.kmph!=null&&p.fix?p.kmph.toFixed(2):'',p.sats,p.fix?1:0,rec.label].join(','));
}
function recUi(){
  const b=$('recBtn');
  if(rec&&!rec.stopped){b.textContent='Stop recording';b.className='stop';}else{b.textContent='Start recording';b.className='primary';}
  $('dlBtn').disabled=!(rec&&rec.rows.length);
  if(!rec){$('recInfo').textContent='Not recording.';return;}
  const s=rec.lastT||0;
  $('recInfo').textContent=(rec.stopped?'Stopped. ':'● Recording "'+rec.label+'" · ')+Math.floor(s/60)+':'+String(Math.floor(s%60)).padStart(2,'0')+
    ' · '+rec.rows.length.toLocaleString()+' rows'+(rec.stopped&&!rec.saved?' · not downloaded yet':rec.saved?' · downloaded':'');
}
$('recBtn').onclick=()=>{
  if(rec&&!rec.stopped){rec.stopped=true;recUi();return;}
  if(rec&&rec.rows.length&&!rec.saved&&!confirm('The last recording was not downloaded. Discard it?'))return;
  const label=($('label').value.trim()||'run').replace(/[^\w-]+/g,'_');
  rec={label,rows:[],t0:null,shift:0,lastT:0,start:new Date(),stopped:false,saved:false};
  recUi();
};
$('dlBtn').onclick=()=>{
  if(!rec||!rec.rows.length)return;
  const head='time_s,ax_ms2,ay_ms2,az_ms2,gx_dps,gy_dps,gz_dps,lat,lon,speed_kmph,sats,gps_fix,label\n';
  const blob=new Blob([head+rec.rows.join('\n')+'\n'],{type:'text/csv'});
  const d=rec.start, p=n=>String(n).padStart(2,'0');
  const a=document.createElement('a'); a.href=URL.createObjectURL(blob);
  a.download='run_'+rec.label+'_'+d.getFullYear()+p(d.getMonth()+1)+p(d.getDate())+'-'+p(d.getHours())+p(d.getMinutes())+p(d.getSeconds())+'.csv';
  document.body.appendChild(a); a.click(); a.remove(); setTimeout(()=>URL.revokeObjectURL(a.href),5000);
  rec.saved=true; recUi();
};
setInterval(()=>{if(rec)recUi();},500);

poll(); requestAnimationFrame(draw); loadMap();
</script>
</body></html>
)rawliteral";
