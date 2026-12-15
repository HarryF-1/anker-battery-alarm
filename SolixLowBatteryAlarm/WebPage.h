// WebPage.h — the single page served by the ESP32 (no internet needed).
#pragma once

static const char WEB_PAGE[] = R"rawliteral(<!doctype html>
<html lang="en"><head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>SOLIX Alarm</title>
<style>
:root{--bg:#f4f5f2;--card:#fff;--ink:#1d2320;--mute:#6b736e;--line:#dfe3dd;--acc:#1f7a4d;
--warn:#c27a00;--bad:#c23a2b;--mono:ui-monospace,SFMono-Regular,Menlo,Consolas,monospace}
@media (prefers-color-scheme:dark){:root{--bg:#121513;--card:#1b1f1c;--ink:#e7ebe8;--mute:#93a097;
--line:#2b312d;--acc:#46c083;--warn:#e9a53a;--bad:#ef6a5a}}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--ink);
font:15px/1.45 system-ui,-apple-system,Segoe UI,Roboto,sans-serif}
header{display:flex;align-items:center;justify-content:space-between;padding:14px 16px 6px;max-width:720px;margin:auto}
h1{font-size:17px;margin:0;letter-spacing:.2px}h1 small{color:var(--mute);font-weight:500}
main{max-width:720px;margin:auto;padding:0 16px 40px}
nav{display:flex;gap:4px;background:var(--card);border:1px solid var(--line);border-radius:12px;padding:4px;margin:8px 0 14px}
nav button{flex:1;border:0;background:none;color:var(--mute);padding:9px;border-radius:9px;font:inherit;font-weight:600}
nav button.on{background:var(--acc);color:#fff}
.card{background:var(--card);border:1px solid var(--line);border-radius:14px;padding:16px;margin-bottom:12px}
.big{font-size:56px;font-weight:700;line-height:1;font-variant-numeric:tabular-nums}
.bar{height:12px;border-radius:6px;background:var(--line);overflow:hidden;margin:14px 0 6px}
.bar i{display:block;height:100%;background:var(--acc);transition:width .4s}
.grid{display:grid;grid-template-columns:1fr 1fr;gap:10px}.kv{color:var(--mute);font-size:13px}
.kv b{display:block;color:var(--ink);font-size:17px}
.pill{display:inline-block;padding:3px 10px;border-radius:99px;font-size:12px;font-weight:700;background:var(--line)}
.ok{background:#1f7a4d22;color:var(--acc)}.warn{background:#c27a0022;color:var(--warn)}.bad{background:#c23a2b22;color:var(--bad)}
button.b{border:1px solid var(--line);background:var(--card);color:var(--ink);border-radius:10px;padding:10px 14px;font:inherit;font-weight:600}
button.p{background:var(--acc);border-color:var(--acc);color:#fff}
.row{display:flex;gap:8px;flex-wrap:wrap;align-items:center}
#log{font:12px/1.5 var(--mono);background:#0e110f;color:#cfe8d6;border-radius:12px;padding:12px;height:60vh;
overflow:auto;-webkit-overflow-scrolling:touch;overscroll-behavior:contain;white-space:pre-wrap;word-break:break-all;margin:0}
.modal{position:fixed;inset:0;background:#0009;display:flex;align-items:center;justify-content:center;padding:16px;z-index:10}
.modal.hide{display:none}
.sheet{background:var(--card);border-radius:16px;padding:18px;max-width:460px;width:100%;max-height:90vh;overflow:auto}
.sheet h2{margin:0 0 6px;font-size:18px}
.dev{display:flex;align-items:center;gap:12px;padding:12px 0;border-top:1px solid var(--line)}
.dev .di{flex:1;min-width:0}.dev .di b{display:block}
.sig{display:inline-flex;align-items:flex-end;gap:2px;height:18px}
.sig i{width:4px;background:var(--line);border-radius:1px}.sig i.on{background:var(--acc)}
.lk{display:inline-block;vertical-align:-3px;margin-right:6px}
fieldset{border:0;padding:0;margin:0 0 6px}legend{font-weight:700;margin-bottom:8px}
label{display:flex;justify-content:space-between;align-items:center;gap:10px;padding:8px 0;border-top:1px solid var(--line)}
label:first-of-type{border-top:0}label span{color:var(--mute);font-size:13px;display:block}
input[type=number],input[type=text],input[type=password]{width:120px;padding:8px;border:1px solid var(--line);border-radius:8px;
background:var(--bg);color:var(--ink);font:inherit;text-align:right}input[type=text]{width:170px}
input[type=checkbox]{width:22px;height:22px;accent-color:var(--acc)}
.al{display:grid;gap:8px}
.ar{display:grid;grid-template-columns:1fr 1fr auto auto;gap:8px;align-items:center}
.ar input{width:100%}.ah{color:var(--mute);font-size:12px}
.ar button{padding:8px 10px}.ar button.x{color:var(--bad)}
.kv strong{color:var(--ink)}
.addrow{display:flex;justify-content:space-between;align-items:center;gap:8px;flex-wrap:wrap;margin-top:12px}
#msg{min-height:22px;font-weight:600}.hide{display:none}
#login{max-width:340px;margin:12vh auto;text-align:center}
#login input{width:100%;text-align:center;font-size:28px;letter-spacing:8px;padding:12px;margin:14px 0}
</style></head><body>

<section id="login" class="card hide">
<h1>SOLIX Alarm</h1><p class="kv">Enter PIN</p>
<input id="pin" type="password" inputmode="numeric" autocomplete="current-password" maxlength="8">
<button class="b p" style="width:100%" onclick="login()">Unlock</button><p id="lerr" class="kv"></p>
</section>

<div id="pick" class="modal hide"><div class="sheet">
 <h2>Which power station?</h2>
 <p class="kv" style="margin:0 0 8px">More than one C1000 is in range. Pick the one to monitor; the alarm will then lock to it.
 Distance is measured from this alarm and is only a rough guess from signal strength.</p>
 <div id="devs"></div><p id="pickErr" class="kv" style="color:var(--bad);margin:6px 0 0"></p>
 <div class="row" style="margin-top:10px"><button type="button" class="b" onclick="dismissPick()">Not now</button></div>
</div></div>

<div id="app" class="hide">
<header><h1>SOLIX Alarm <small id="hdr"></small></h1><button class="b" onclick="logout()">Lock</button></header>
<main>
<nav><button data-t="st" class="on">Status</button><button data-t="mon">Monitor</button><button data-t="set">Settings</button></nav>

<div id="st">
 <div class="card">
  <div class="row" style="justify-content:space-between"><span id="link" class="pill">…</span><span id="age" class="kv"></span></div>
  <div style="margin-top:14px"><span class="big" id="pct">--</span><span class="kv"> %</span></div>
  <div class="bar"><i id="barf" style="width:0"></i></div>
  <div id="alarm" class="kv"></div>
 </div>
 <div class="card" id="lockCard"><div class="row" style="justify-content:space-between;flex-wrap:nowrap">
  <div><b id="lockTxt"></b><div class="kv" id="lockSub"></div></div><button class="b" id="lockBtn" type="button"></button></div></div>
 <div class="card grid">
  <div class="kv">Input<b id="in">-</b></div><div class="kv">Output<b id="out">-</b></div>
  <div class="kv">Main battery<b id="main">-</b></div><div class="kv">Expansion<b id="exp">-</b></div>
 </div>
 <div class="card">
  <div class="row"><button class="b" onclick="test(1)">Test 1 beep</button><button class="b" onclick="test(2)">2</button>
  <button class="b" onclick="test(3)">3</button><button class="b" id="mute" onclick="post('/api/mute')">Mute repeats</button></div>
  <p class="kv" id="dev" style="margin:12px 0 0"></p>
 </div>
</div>

<div id="mon" class="hide">
 <div class="row" style="margin-bottom:10px"><label style="border:0;padding:0"><input type="checkbox" id="follow" checked> Auto-scroll</label>
 <button class="b" onclick="clearLog()">Clear view</button>
 <button class="b" id="copyBtn" type="button" onclick="copyLog()">Copy</button></div>
 <pre id="log"></pre>
</div>

<form id="set" class="hide" onsubmit="save(event)">
 <div class="card"><fieldset><legend>Alarms</legend>
  <div class="al"><div class="ar ah"><div>At or below %</div><div>Beeps</div><div></div><div></div></div>
  <div id="alarms" class="al"></div></div>
  <div class="addrow"><button type="button" class="b" id="addAl" onclick="addAlarm()">+ Add alarm</button>
  <span class="kv" id="alHint"></span></div></fieldset></div>
 <div class="card"><fieldset><legend>Behaviour</legend>
  <label><div>Repeat every (min)<span>0 = warn once per alarm</span></div><input type="number" name="repeat"></label>
  <label><div>Re-arm margin (%)<span>Must charge this far above an alarm to reset it</span></div><input type="number" name="hyst"></label>
  <label><div>Charging above (W)<span>No repeats while charging</span></div><input type="number" name="chargeW"></label>
  <label><div>Include expansion battery<span>Average of C1000 + BP1000</span></div><input type="checkbox" name="exp"></label>
  <label><div>Chirp on first reading</div><input type="checkbox" name="chirp"></label>
  <label><div>Beep if connection lost</div><input type="checkbox" name="lostAlarm"></label>
  <label><div>…after (min)</div><input type="number" name="lostMin"></label></fieldset></div>
 <div class="card"><fieldset><legend>Buzzer</legend>
  <label><div>Passive buzzer / piezo<span>Off for an active buzzer</span></div><input type="checkbox" name="passive"></label>
  <label><div>Tone (Hz)<span>Passive only</span></div><input type="number" name="toneHz"></label>
  <label><div>Beep length (ms)</div><input type="number" name="beepMs"></label>
  <label><div>Gap between beeps (ms)</div><input type="number" name="gapMs"></label></fieldset></div>
 <div class="card"><fieldset><legend>Connection &amp; access</legend>
  <label><div>Power station MAC<span>Set by Lock/Unlock on Status. Blank = unlocked (choose from a list)</span></div><input type="text" name="mac" placeholder="any"></label>
  <label><div>Wi-Fi name</div><input type="text" name="apSsid"></label>
  <label><div>New Wi-Fi password<span>Blank = keep current</span></div><input type="password" name="newApPass" autocomplete="new-password"></label>
  <label><div>Open network (no password)<span>PIN still protects this page</span></div><input type="checkbox" name="apOpen"></label>
  <label><div>New PIN<span>4–8 digits, blank = keep</span></div><input type="password" name="newPin" inputmode="numeric" autocomplete="new-password"></label>
 </fieldset></div>
 <div class="card"><fieldset><legend>Firmware</legend>
  <p class="kv" id="fwInfo" style="margin:0 0 10px"></p>
  <p class="kv" style="margin:0 0 12px">In Arduino IDE use <strong>Sketch → Export Compiled Binary</strong>, then upload the <strong>.bin</strong> file
  <strong>without</strong> "merged" in its name. Your settings are kept.</p>
  <div class="row"><input type="file" id="fwFile" accept=".bin,application/octet-stream" style="max-width:100%">
  <button type="button" class="b p" id="fwBtn" onclick="uploadFw()">Install update</button></div>
  <div class="bar hide" id="fwBar"><i id="fwFill" style="width:0"></i></div>
  <p class="kv" id="fwMsg" style="margin:8px 0 0;min-height:20px"></p>
 </fieldset></div>
 <p id="msg"></p>
 <div class="row"><button class="b p">Save</button><button type="button" class="b" onclick="resetDefaults()">Reset to defaults</button>
 <button type="button" class="b" onclick="post('/api/restart').then(()=>flash('Restarting…'))">Restart</button></div>
</form>
</main></div>

<script>
const $=id=>document.getElementById(id);let tab='st',next=0,timer=null;
async function api(u,o){const r=await fetch(u,Object.assign({credentials:'same-origin'},o));
 if(r.status==401){show(false);throw 'auth'}return r.json()}
function post(u,body){return api(u,{method:'POST',body:body||new URLSearchParams()})}
function show(ok){$('login').classList.toggle('hide',ok);$('app').classList.toggle('hide',!ok);
 if(ok)start();else{clearInterval(timer);timer=null;$('pin').value='';$('pin').focus()}}
async function login(){const b=new URLSearchParams({pin:$('pin').value});
 const r=await fetch('/api/login',{method:'POST',body:b});const j=await r.json();
 if(j.ok)show(true);else{$('lerr').textContent=j.error;$('pin').value=''}}
$('pin').addEventListener('keydown',e=>{if(e.key=='Enter')login()});
async function logout(){await fetch('/api/logout',{method:'POST'});show(false)}
document.querySelectorAll('nav button').forEach(b=>b.onclick=()=>{tab=b.dataset.t;
 document.querySelectorAll('nav button').forEach(x=>x.classList.toggle('on',x==b));
 ['st','mon','set'].forEach(t=>$(t).classList.toggle('hide',t!=tab));if(tab=='set')loadSettings();
 if(tab=='mon'){const el=$('log');if($('follow').checked)logToBottom();else el.scrollTop=logTop}tick()});
const w=v=>v<0?'-':v+' W',p=v=>v<0?'-':v+' %';
async function status(){const s=await api('/api/status');
 const l=$('link');l.textContent=s.link;l.className='pill '+(s.link=='Connected'?'ok':s.link=='Scanning'?'bad':'warn');
 $('pct').textContent=s.battery<0?'--':s.battery;$('barf').style.width=Math.max(0,s.battery)+'%';
 $('barf').style.background=!s.level?'var(--acc)':s.level==s.levels?'var(--bad)':'var(--warn)';
 $('alarm').textContent=s.level?`Alarm: at or below ${s.levelPct}% · ${s.beeps} beep${s.beeps>1?'s':''}${s.muted?' · muted':''}`:'Battery OK';
 $('age').textContent=s.age<0?'no data yet':s.age<5?'live':`updated ${s.age}s ago`;
 $('in').textContent=w(s.inW);$('out').textContent=w(s.outW);$('main').textContent=p(s.main);
 $('exp').textContent=s.expCount>0?p(s.exp):'none';$('mute').disabled=!s.level||s.muted;
 $('dev').textContent=(s.device||'No power station yet')+` · up ${Math.floor(s.uptime/60)} min · ${s.clients} device(s) on Wi-Fi`;
 $('hdr').textContent=s.battery<0?'':s.battery+'%';lockCard(s)}
const LOCK='<svg class="lk" width="18" height="18" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round"><rect x="5" y="11" width="14" height="10" rx="2"/><path d="M8 11V8a4 4 0 0 1 8 0v3"/></svg>';
const UNLOCK='<svg class="lk" width="18" height="18" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round"><rect x="5" y="11" width="14" height="10" rx="2"/><path d="M8 11V8a4 4 0 0 1 7.5-2"/></svg>';
let pickNeeded=false,pickDismissed=false;
function lockCard(s){const t=$('lockTxt'),u=$('lockSub'),b=$('lockBtn');pickNeeded=!!s.pick&&!s.locked;
 if(s.locked){t.innerHTML=LOCK+'Locked to one power station';u.textContent=s.lockMac;b.textContent='Unlock';b.className='b';b.style.display='';b.onclick=unlockDev}
 else if(pickNeeded){t.innerHTML=UNLOCK+'More than one C1000 found';u.textContent='Choose which one to monitor';b.textContent='Choose…';b.className='b p';b.style.display='';b.onclick=()=>{pickDismissed=false;tick()}}
 else{t.innerHTML=UNLOCK+(s.link=='Scanning'?'Searching for a C1000…':'Connecting…');
  u.textContent=s.autoIn>0?`Only one found so far: connecting to it in ${s.autoIn}s`:'Not locked to a power station';b.style.display='none'}
 const open=pickNeeded&&!pickDismissed;$('pick').classList.toggle('hide',!open);if(!pickNeeded)pickDismissed=false;
 if(open)devices().catch(()=>{})}
function dismissPick(){pickDismissed=true;$('pick').classList.add('hide')}
async function unlockDev(){if(!confirm('Unlock and search for other C1000 power stations? The alarm disconnects while it searches.'))return;
 await post('/api/unlock');pickDismissed=false;tick()}
const esc=x=>String(x).replace(/[&<>"]/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;'}[c]));
const bars=r=>{const n=r>=-55?4:r>=-67?3:r>=-78?2:1;return '<span class="sig" title="'+r+' dBm">'+[1,2,3,4].map(i=>'<i class="'+(i<=n?'on':'')+'" style="height:'+(4+i*3)+'px"></i>').join('')+'</span>'};
const dist=d=>d<1?'under 1 m':'~'+(d>=10?Math.round(d):d.toFixed(1))+' m';
async function devices(){const j=await api('/api/devices');
 $('devs').innerHTML=j.list.length?j.list.map(d=>`<div class="dev">${bars(d.rssi)}<div class="di"><b>${esc(d.name)}</b>`+
  `<div class="kv">${esc(d.mac)} · ${d.rssi} dBm · ${dist(d.dist)}</div></div>`+
  `<button type="button" class="b p" onclick="pickDev('${esc(d.mac)}')">Connect</button></div>`).join(''):'<p class="kv">Searching…</p>'}
async function pickDev(mac){const r=await fetch('/api/pick',{method:'POST',credentials:'same-origin',body:new URLSearchParams({mac})});
 if(r.status==401)return show(false);const j=await r.json();$('pickErr').textContent=j.ok?'':j.error;if(j.ok){$('pick').classList.add('hide');tick()}}
// Monitor: append to one text node (never rewrite the whole <pre>) so scrolling back is not disturbed.
// Auto-scroll switches itself off when you scroll up and back on when you reach the bottom.
let logNode=null,logTop=0;
const atBottom=el=>el.scrollHeight-el.scrollTop-el.clientHeight<30;
function logToBottom(){const el=$('log');el.scrollTop=el.scrollHeight}
$('log').addEventListener('scroll',()=>{if(tab!='mon')return;const el=$('log');logTop=el.scrollTop;$('follow').checked=atBottom(el)},{passive:true});
$('follow').onchange=()=>{if($('follow').checked)logToBottom()};
async function log(){const j=await api('/api/log?since='+next);next=j.next;if(!j.lines.length)return;
 const el=$('log');if(!logNode){el.textContent='';logNode=document.createTextNode('');el.appendChild(logNode)}
 const follow=$('follow').checked;logNode.appendData(j.lines.join('\n')+'\n');
 if(logNode.length>120000){const h=el.scrollHeight;logNode.deleteData(0,logNode.length-80000);if(!follow)el.scrollTop-=h-el.scrollHeight}
 if(follow)logToBottom()}
function clearLog(){logNode=null;$('log').textContent=''}
async function copyLog(){const txt=$('log').textContent,b=$('copyBtn');let ok=false;
 try{if(navigator.clipboard&&window.isSecureContext){await navigator.clipboard.writeText(txt);ok=true}}catch(e){}
 if(!ok){const ta=document.createElement('textarea');ta.value=txt;ta.style.cssText='position:fixed;top:0;left:0;opacity:0';
  document.body.appendChild(ta);ta.focus();ta.select();ta.setSelectionRange(0,txt.length);try{ok=document.execCommand('copy')}catch(e){}ta.remove()}
 b.textContent=ok?'Copied!':'Copy failed';setTimeout(()=>b.textContent='Copy',1500)}
let ticking=false;
async function tick(){if(ticking)return;ticking=true;try{await status();if(tab=='mon')await log()}catch(e){}ticking=false}
function start(){next=0;clearLog();tick();if(!timer)timer=setInterval(tick,1000)}
async function test(n){await post('/api/test',new URLSearchParams({beeps:n}))}
const F=()=>$('set').elements;
let maxL=10,maxB=20;
function alarmRows(){return [...$('alarms').querySelectorAll('.ar')]}
function addAlarm(p,b){if(alarmRows().length>=maxL)return;
 if(p===undefined){const v=alarmRows().map(r=>+r.querySelector('.p').value||0);const lo=v.length?Math.min(...v):30;
  p=Math.max(1,lo-10);while(v.includes(p)&&p>1)p--;b=Math.min(maxB,v.length+1)}
 const r=document.createElement('div');r.className='ar';
 r.innerHTML=`<input class="p" type="number" min="1" max="99" value="${p}" aria-label="At or below percent">`+
  `<input class="bp" type="number" min="1" max="${maxB}" value="${b}" aria-label="Beeps">`+
  `<button type="button" class="b" title="Test these beeps">Test</button><button type="button" class="b x" title="Remove this alarm">✕</button>`;
 const [t,x]=r.querySelectorAll('button');t.onclick=()=>test(Math.min(maxB,Math.max(1,+r.querySelector('.bp').value||1)));
 x.onclick=()=>{if(alarmRows().length>1){r.remove();alarmHint()}else flash('Keep at least one alarm',true)};
 $('alarms').appendChild(r);alarmHint()}
function alarmHint(){const n=alarmRows().length;$('addAl').disabled=n>=maxL;
 $('alHint').textContent=`${n} of ${maxL} · up to ${maxB} beeps each · sorted highest first when saved`}
async function loadSettings(){const s=await api('/api/settings');maxL=s.maxLevels||10;maxB=s.maxBeeps||20;
 fwMax=s.otaMax||0;$('fwInfo').innerHTML=`Running <strong>${s.fw}</strong> · built ${s.built} · ${s.chip}`;
 $('alarms').innerHTML='';(s.levels||[]).forEach(l=>addAlarm(l[0],l[1]));
 for(const k in s){const e=F()[k];if(!e||!e.name)continue;
 if(e.type=='checkbox')e.checked=s[k];else e.value=s[k]}F().newPin.value='';F().newApPass.value='';flash('')}
function flash(t,bad){$('msg').textContent=t;$('msg').style.color=bad?'var(--bad)':'var(--acc)'}
async function save(e){e.preventDefault();const b=new URLSearchParams();
 for(const el of F()){if(!el.name)continue;b.append(el.name,el.type=='checkbox'?(el.checked?'1':'0'):el.value)}
 b.append('levels',alarmRows().map(r=>r.querySelector('.p').value+':'+r.querySelector('.bp').value).join(','));
 const r=await fetch('/api/settings',{method:'POST',body:b});if(r.status==401)return show(false);const j=await r.json();
 if(!j.ok)return flash(j.error,true);
 flash(j.restart?'Saved. Restarting — reconnect to the new Wi-Fi network.':'Saved.');if(!j.restart)loadSettings()}
function fwMsg(t,bad){$('fwMsg').textContent=t;$('fwMsg').style.color=bad?'var(--bad)':'var(--mute)'}
function uploadFw(){const f=$('fwFile').files[0];if(!f)return fwMsg('Choose a .bin file first',true);
 if(/merged/i.test(f.name))return fwMsg('That is the "merged" file. Choose the .bin without "merged" in its name',true);
 if(fwMax&&f.size>fwMax)return fwMsg(`File is ${(f.size/1048576).toFixed(2)} MB, too big for this board (${(fwMax/1048576).toFixed(2)} MB max)`,true);
 const fd=new FormData();fd.append('firmware',f,f.name);const x=new XMLHttpRequest();
 $('fwBtn').disabled=true;$('fwBar').classList.remove('hide');$('fwFill').style.width='0';fwMsg('Uploading… keep this page open and stay close to the alarm');
 x.upload.onprogress=e=>{if(e.lengthComputable){const pc=Math.round(e.loaded/e.total*100);$('fwFill').style.width=pc+'%';
  fwMsg(pc<100?`Uploading… ${pc}%`:'Checking firmware…')}};
 x.onload=()=>{let j={};try{j=JSON.parse(x.responseText)}catch(e){}
  if(x.status==401){$('fwBtn').disabled=false;return show(false)}
  if(j.ok){fwMsg('Installed. Restarting… reconnect to the Wi-Fi in about 20 seconds, then reload this page.');
   clearInterval(timer);timer=null}
  else{$('fwBtn').disabled=false;fwMsg('Update failed: '+(j.error||('HTTP '+x.status))+'. The current firmware is still running.',true)}};
 x.onerror=()=>{$('fwBtn').disabled=false;fwMsg('Connection lost during upload. The current firmware is still running; try again closer to the alarm.',true)};
 x.open('POST','/api/update');x.send(fd)}
let fwMax=0;
async function resetDefaults(){if(!confirm('Reset all settings, Wi-Fi name, password and PIN to defaults?'))return;
 await post('/api/defaults');flash('Reset. Restarting with default Wi-Fi and PIN…')}
fetch('/api/status').then(r=>show(r.status!=401)).catch(()=>show(false));
</script></body></html>)rawliteral";
