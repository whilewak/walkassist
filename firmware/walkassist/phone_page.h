// WALKASSIST - the phone page, served by phone.ino at http://192.168.4.1
// Self-contained (no internet on the cane's WiFi). Polls /s twice a second for
// the status as JSON and sends button presses to /c?k=<key>.
// Edit and preview it on a laptop: tools/phone_preview.py serves it with fake data.

#pragma once

static const char PHONE_HTML[] = R"HTML(<!doctype html>
<html lang="en"><head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover">
<meta name="apple-mobile-web-app-capable" content="yes">
<link rel="icon" href="data:,">
<title>WALKASSIST</title>
<style>
:root{--bg:#f4f5f7;--card:#fff;--ink:#1b1d21;--mute:#6b7079;--line:#e3e5e9;
--green:#1f9d55;--amber:#e08a00;--red:#d6303a;--yellow:#c9a400;--grey:#7a808a}
@media (prefers-color-scheme:dark){:root{--bg:#111316;--card:#1c1f24;--ink:#eef0f3;--mute:#9aa1ab;--line:#2c3037}}
*{box-sizing:border-box}
body{margin:0;background:var(--bg);color:var(--ink);font:16px/1.35 -apple-system,system-ui,sans-serif;
padding:12px 16px calc(16px + env(safe-area-inset-bottom))}
h2{font-size:13px;text-transform:uppercase;letter-spacing:.06em;color:var(--mute);margin:18px 2px 8px}
.card{background:var(--card);border-radius:14px;padding:14px;border:1px solid var(--line)}
#hero{color:#fff;background:var(--grey);border:0;text-align:center;padding:22px 14px;transition:background .3s}
#hero .big{font-size:30px;font-weight:700}
#hero .sub{opacity:.92;margin-top:4px}
#score{font-size:15px;margin-top:10px;opacity:.95}
#conn{font-size:13px;color:var(--mute);text-align:center;margin:8px 0 0}
#conn.bad{color:var(--red);font-weight:600}
.grid{display:grid;grid-template-columns:1fr 1fr;gap:8px}
.stat .k{font-size:12px;color:var(--mute)}
.stat .v{font-size:20px;font-weight:600;font-variant-numeric:tabular-nums}
.stat .b{font-size:12px;color:var(--mute)}
canvas{width:100%;height:150px;display:block}
#events{list-style:none;margin:0;padding:0;max-height:260px;overflow:auto}
#events li{padding:7px 0;border-top:1px solid var(--line);font-size:14px}
#events li:first-child{border-top:0}
#events .t{color:var(--mute);font-variant-numeric:tabular-nums;margin-right:6px}
button{font:inherit;border:0;border-radius:12px;padding:13px 10px;background:var(--line);color:var(--ink);font-weight:600}
button:active{opacity:.7}
.btns{display:grid;grid-template-columns:1fr 1fr;gap:8px}
.btns .wide{grid-column:1/-1}
#ok{background:var(--green);color:#fff}
.tune{display:grid;grid-template-columns:auto 1fr auto auto;gap:8px;align-items:center;margin-top:8px}
.tune button{padding:9px 14px}
.tune .v{text-align:center;font-variant-numeric:tabular-nums}
#alert{position:fixed;inset:0;display:none;flex-direction:column;justify-content:center;align-items:center;
gap:18px;color:#fff;background:var(--red);text-align:center;padding:24px;z-index:9}
#alert.on{display:flex}
#alert.flash{animation:fl 1s steps(2) infinite}
@keyframes fl{50%{background:#7a1218}}
#alert .big{font-size:40px;font-weight:800}
#alert button{background:#fff;color:var(--red);font-size:22px;padding:18px 40px}
</style></head><body>

<div id="hero" class="card"><div class="big" id="title">Connecting…</div>
<div class="sub" id="detail"></div><div id="score"></div></div>
<div id="conn">waiting for the cane…</div>

<h2>Walk</h2>
<div class="grid">
<div class="card stat"><div class="k">Steps</div><div class="v" id="n">–</div><div class="b" id="wk"></div></div>
<div class="card stat"><div class="k">Stride time</div><div class="v" id="sm">–</div><div class="b" id="bm"></div></div>
<div class="card stat"><div class="k">Rhythm variability</div><div class="v" id="cv">–</div><div class="b" id="bcv"></div></div>
<div class="card stat"><div class="k">Tilt</div><div class="v" id="tilt">–</div><div class="b">from upright</div></div>
<div class="card stat"><div class="k">Grip</div><div class="v" id="held">–</div><div class="b" id="grip"></div></div>
<div class="card stat"><div class="k">Fatigue / stumbles</div><div class="v" id="fat">–</div><div class="b" id="tip"></div></div>
</div>

<h2>Risk score, last 2 min</h2>
<div class="card"><canvas id="chart"></canvas></div>

<h2>Controls</h2>
<div class="btns">
<button id="ok" class="wide" data-k="o">I'm OK (same as a double tap)</button>
<button data-k="r">Re-calibrate</button>
<button data-k="x">Reset</button>
<button id="snd" class="wide">Turn on alert sound</button>
</div>
<div class="card" style="margin-top:8px">
<div class="tune"><span>Step threshold</span><span class="v" id="sg">–</span>
<button data-k="-">−</button><button data-k="+">+</button></div>
<div class="tune"><span>Impact threshold</span><span class="v" id="ig">–</span>
<button data-k="[">−</button><button data-k="]">+</button></div>
</div>

<h2>Events</h2>
<div class="card"><ul id="events"></ul></div>

<div id="alert"><div class="big" id="atitle">Fall?</div><div id="adetail"></div>
<button data-k="o">I'm OK</button></div>

<script>
const $=id=>document.getElementById(id);
const C=n=>getComputedStyle(document.documentElement).getPropertyValue(n).trim();
const LV=["green","amber","red"];
let lastEv=0,hist=[],fails=0,lastOk=0,sound=false,ctx=null,beepT=0,base=null;

// state number -> [title, detail, colour]
function look(s){
 const lv=s.lv;
 switch(s.st){
 case 0:return["Ready","Grip the cane and walk to learn your walk","grey"];
 case 1:return["Learning your walk",s.cal+" strides so far – keep walking normally","green"];
 case 2:return["Baseline learned","Double tap the grip (or I'm OK) to accept","green"];
 case 3:return lv==2?["Stop and rest","Your walking is much less steady than usual","red"]:
   lv==1?(s.fat?["Slow down","You're much slower than usual – rest soon","amber"]:
   ["Careful","Your rhythm is less steady than usual – walk to the ticks","amber"]):
   ["Steady",s.wk?"Walking like yourself":"Standing","green"];
 case 4:return["Parked","Cane laid down","grey"];
 case 5:return["Dropped cane","Grip it to stop the locator","yellow"];
 case 6:return["Lost grip","Waiting for a re-grip…","amber"];
 case 7:return["Fall?","Countdown – tap I'm OK","red"];
 case 8:return["FALL ALARM","Tap I'm OK to stop","red"];
 }return["?","",""];
}

function render(s){
 const [t,d,c]=look(s);
 $("title").textContent=t;$("detail").textContent=d;
 $("hero").style.background=C("--"+c);
 $("score").textContent=s.st==3?"Risk score "+Math.round(s.sc)+" / 100":"";
 $("n").textContent=s.n;$("wk").textContent=s.wk?"walking":"not walking";
 $("sm").textContent=s.sm?Math.round(s.sm)+" ms":"–";
 $("bm").textContent=s.base?"normal "+Math.round(s.bm)+" ms":"no baseline yet";
 $("cv").textContent=s.sm?Math.round(s.cv*100)+" %":"–";
 $("bcv").textContent=s.base?"normal "+Math.round(s.bcv*100)+" %":"";
 $("tilt").textContent=Math.round(s.tilt)+"°";
 $("held").textContent=s.held?"held":"free";$("grip").textContent="pressure "+s.grip;
 $("fat").textContent=(s.fat?"tired":"ok")+" / "+s.stb;
 $("tip").textContent=s.tip?"tip sensor ok":"tip sensor MISSING";
 $("sg").textContent=s.sg.toFixed(1)+" g";$("ig").textContent=s.ig.toFixed(2)+" g";
 const al=s.st==7||s.st==8;
 $("alert").className=al?"on"+(s.st==8?" flash":""):"";
 $("atitle").textContent=s.st==8?"FALL ALARM":"Fall?";
 $("adetail").textContent=s.st==7?"Alarm in "+Math.max(0,Math.ceil(15-s.ss))+" s":"The cane is sounding its alarm";
 if(al&&sound)beep(s.st==8);
 for(const e of s.ev){if(e[0]>lastEv){lastEv=e[0];addEvent(e[1],e[2]);}}
 if(s.st==3||hist.length)hist.push([Date.now(),s.st==3?s.sc:null]);
 base=s;drawChart();
}

function addEvent(t,m){
 const li=document.createElement("li");
 li.innerHTML='<span class="t"></span><span></span>';
 li.children[0].textContent=t.toFixed(1)+" s";li.children[1].textContent=m;
 const ul=$("events");ul.prepend(li);while(ul.children.length>40)ul.lastChild.remove();
}

function drawChart(){
 const cv=$("chart"),r=devicePixelRatio||1,w=cv.clientWidth,h=cv.clientHeight;
 if(cv.width!=w*r){cv.width=w*r;cv.height=h*r;}
 const g=cv.getContext("2d");g.setTransform(r,0,0,r,0,0);g.clearRect(0,0,w,h);
 const now=Date.now(),span=120000;hist=hist.filter(p=>now-p[0]<=span);
 const y=v=>h-4-(h-8)*v/100,x=t=>w*(1-(now-t)/span);
 g.lineWidth=1;g.font="11px -apple-system,sans-serif";
 for(const [v,col,lab] of [[30,"--amber","amber"],[60,"--red","red"]]){
  g.strokeStyle=C(col);g.setLineDash([4,4]);g.beginPath();g.moveTo(0,y(v));g.lineTo(w,y(v));g.stroke();
  g.fillStyle=C(col);g.fillText(lab,4,y(v)-3);}
 g.setLineDash([]);g.lineWidth=2.5;g.strokeStyle=C("--ink");g.beginPath();let pen=false;
 for(const p of hist){if(p[1]==null){pen=false;continue;}
  if(pen)g.lineTo(x(p[0]),y(p[1]));else{g.moveTo(x(p[0]),y(p[1]));pen=true;}}
 g.stroke();
 if(!hist.some(p=>p[1]!=null)){g.fillStyle=C("--mute");g.fillText("starts once the baseline is accepted",8,h/2);}
}

function beep(alarm){
 const now=Date.now();if(!ctx||now-beepT<(alarm?500:1000))return;beepT=now;
 const o=ctx.createOscillator(),v=ctx.createGain();o.frequency.value=alarm?(now%1000<500?880:660):880;
 v.gain.value=.25;o.connect(v);v.connect(ctx.destination);o.start();o.stop(ctx.currentTime+.25);
}

async function poll(){
 try{
  const ac=new AbortController(),to=setTimeout(()=>ac.abort(),2500);
  const r=await fetch("/s?e="+lastEv,{signal:ac.signal,cache:"no-store"});clearTimeout(to);
  render(await r.json());fails=0;lastOk=Date.now();
  $("conn").className="";$("conn").textContent="connected · cane up "+Math.round(base.up)+" s";
 }catch(e){
  if(++fails>2){$("conn").className="bad";
   $("conn").textContent="no connection – is the phone on the WALKASSIST WiFi?";}
 }
 setTimeout(poll,500);
}

document.querySelectorAll("button[data-k]").forEach(b=>b.onclick=()=>
 fetch("/c?k="+encodeURIComponent(b.dataset.k),{cache:"no-store"}).then(r=>r.json()).then(()=>{}).catch(()=>{}));
$("snd").onclick=()=>{
 sound=!sound;if(sound&&!ctx){ctx=new (window.AudioContext||window.webkitAudioContext)();}
 if(ctx&&ctx.state=="suspended")ctx.resume();
 $("snd").textContent=sound?"Alert sound on (tap to turn off)":"Turn on alert sound";
 if(sound){beepT=0;beep(false);}
};
addEventListener("resize",drawChart);
poll();
</script></body></html>
)HTML";
