// The website. Plain HTML so the ESP32 can serve it with no internet access.
// Made by Alaric Shiran
#pragma once
#include <pgmspace.h>

static const char PAGE_MAIN[] PROGMEM = R"HTML(<!DOCTYPE html>
<!-- Made by Alaric Shiran -->
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Ender 3 Pro</title>
<script>try{const t=localStorage.theme;if(t)document.documentElement.dataset.theme=t}catch(e){}</script>
<style>
/* Made by Alaric Shiran */
:root{color-scheme:light dark;--ease:cubic-bezier(.23,1,.32,1);
--bg:light-dark(#f3f4f6,#121417);--card:light-dark(#fff,#1c1f24);--ink:light-dark(#16191d,#eceef1);--dim:light-dark(#5b636e,#a0a8b3);
--line:light-dark(#dde0e5,#32373f);--go:light-dark(#0b66c3,#6cb2ff);--stop:light-dark(#b3261e,#ff8a80);--ok:light-dark(#1b7a3d,#6fd392);--hot:light-dark(#b54708,#ffb068)}
:root[data-theme=light]{color-scheme:light}:root[data-theme=dark]{color-scheme:dark}
*{box-sizing:border-box}
body{margin:0;background:var(--bg);color:var(--ink);font:16px/1.45 system-ui,sans-serif}
main{max-width:680px;margin:0 auto;padding:20px 16px 48px}
header{display:flex;justify-content:space-between;align-items:center;gap:12px;flex-wrap:wrap;margin-bottom:16px}
h1{font-size:22px;margin:0}h2{font-size:17px;margin:0 0 12px}
section{background:var(--card);border:1px solid var(--line);border-radius:10px;padding:18px;margin-bottom:14px}
.dim{color:var(--dim)}.num{font-variant-numeric:tabular-nums}
#link{font-weight:600;color:var(--dim)}#link.on{color:var(--ok)}#link.off{color:var(--stop)}
#job{font-size:19px;font-weight:600;overflow-wrap:anywhere}
#msg{margin-top:4px}#msg.bad,#pwmsg.bad,#up.bad{color:var(--stop)}
.row{display:flex;gap:10px;flex-wrap:wrap;margin-top:14px}
.ends{display:flex;justify-content:space-between;align-items:center;gap:12px}

.bar{height:10px;border-radius:5px;background:var(--line);overflow:hidden}
.bar i{display:block;height:100%;border-radius:5px;background:var(--go);transform:scaleX(0);transform-origin:left;transition:transform .5s linear}
.bar.thin{height:4px;margin-top:8px}.bar.warm i{background:var(--hot)}
.bar.wait i,#load i,button.wait::after{width:40%;transform:none;transition:none;animation:slide 1.1s linear infinite}
@keyframes slide{from{transform:translateX(-100%)}to{transform:translateX(250%)}}
#prog .bar{margin:14px 0 6px}
#load{position:fixed;inset:0 0 auto;height:3px;overflow:hidden;opacity:0;transition:opacity .2s var(--ease)}
#load.on{opacity:1;transition-delay:.12s}#load i{display:block;height:100%;background:var(--go)}

.sk{color:transparent!important;border-radius:6px;background:var(--line);animation:pulse 1.2s ease-in-out infinite alternate}
@keyframes pulse{to{opacity:.45}}

.temps{display:grid;grid-template-columns:1fr 1fr;gap:16px}
.temps b{display:block;font-size:30px;font-weight:600;line-height:1.2;transition:color .3s ease}.temps b.warm{color:var(--hot)}
.temps b.sk{width:92px}#job.sk{width:210px}

button,.pick{position:relative;overflow:hidden;font:inherit;font-weight:600;min-height:44px;padding:9px 18px;border-radius:8px;border:1px solid var(--line);background:transparent;color:var(--ink);cursor:pointer;touch-action:manipulation;-webkit-tap-highlight-color:transparent;transition:transform .14s var(--ease),border-color .15s ease,background-color .15s ease,opacity .15s ease}
button:active:not(:disabled),.pick:active{transform:scale(.97)}
button.go,.pick{color:var(--go);border-color:var(--go)}button.stop{color:var(--stop);border-color:var(--stop)}
button:disabled{opacity:.45;cursor:default}
button.wait::after{content:"";position:absolute;left:0;bottom:0;height:3px;background:currentColor;animation-delay:.1s;animation-fill-mode:backwards}
button:focus-visible,input:focus-visible+.pick{outline:3px solid var(--go);outline-offset:2px}
.estop{margin-left:auto;background:#b3261e;border-color:#b3261e;color:#fff}
@media(hover:hover) and (pointer:fine){button:hover:not(:disabled),.pick:hover{border-color:var(--dim)}button.estop:hover{background:#8c1d17;border-color:#8c1d17}}

#theme{display:flex;border:1px solid var(--line);border-radius:8px;background:var(--card);padding:3px}
#theme button{min-height:36px;padding:4px 12px;border:0;border-radius:6px;font-size:15px;color:var(--dim)}
#theme button[aria-pressed=true]{background:var(--bg);color:var(--ink)}

#drop{border:2px dashed var(--line);border-radius:10px;padding:18px;text-align:center;transition:border-color .15s ease,background-color .15s ease}
#drop.over{border-color:var(--go);background:color-mix(in srgb,var(--go) 9%,transparent)}#drop p{margin:10px 0 0}
#upbox{text-align:left}#upbox .bar{margin:10px 0 8px}#upname{font-weight:600;overflow-wrap:anywhere}
.steps{display:flex;gap:8px;border:0;padding:0;margin:16px 0 0;align-items:center;flex-wrap:wrap}.steps legend{float:left;margin-right:6px}
.steps label{display:inline-flex;align-items:center;gap:6px;min-height:44px;padding:0 6px}input[type=radio]{accent-color:var(--go)}
.axes{display:grid;grid-template-columns:repeat(3,1fr);gap:10px;margin-top:10px}.axes div{display:grid;grid-template-columns:1fr 1fr;gap:6px}.axes button{padding:9px 4px}
summary{cursor:pointer;font-weight:600;font-size:17px;min-height:28px}summary:focus-visible{outline:3px solid var(--go);outline-offset:4px}
code{overflow-wrap:anywhere;font-size:15px;background:var(--bg);padding:2px 6px;border-radius:5px}ol{padding-left:22px}ol li{padding:3px 0}
form label{display:block;margin:12px 0 4px;font-weight:600}form input{font:inherit;width:100%;max-width:340px;min-height:44px;padding:9px 12px;border:1px solid var(--dim);border-radius:8px;background:var(--card);color:var(--ink)}
#file{position:absolute;opacity:0;width:1px;height:1px}.pick{display:inline-block}
#list{list-style:none;margin:14px 0 0;padding:0}
#list li{display:flex;align-items:center;gap:10px;min-height:65px;padding:10px 0;border-top:1px solid var(--line);transition:opacity .25s var(--ease),transform .25s var(--ease)}
#list li.new{@starting-style{opacity:0;transform:translateY(-8px)}}#list li.gone{opacity:.4}
#list div{flex:1;min-width:0;overflow-wrap:anywhere}#list small{display:block;color:var(--dim)}#list div.sk{flex:0 1 220px;height:22px}
@media(max-width:520px){#list li{flex-wrap:wrap}#list div{flex-basis:100%}.axes{grid-template-columns:1fr}}
@media(prefers-reduced-motion:reduce){
button:active:not(:disabled),.pick:active{transform:none}#list li.new{@starting-style{transform:none}}
.bar.wait i,#load i,button.wait::after{width:100%;animation:pulse 1.2s ease-in-out infinite alternate}}
[hidden]{display:none!important}
</style></head><body><div id="load" class="on" aria-hidden="true"><i></i></div><main>
<header><div><h1>Ender 3 Pro</h1><span id="link" role="status">Connecting…</span></div>
<div id="theme" role="group" aria-label="Colors"><button data-t="">Auto</button><button data-t="light">Light</button><button data-t="dark">Dark</button></div></header>

<section>
<div id="job" class="sk">Loading</div>
<div id="msg" class="dim" role="status"></div>
<div id="prog" hidden><div class="bar" id="bar" role="progressbar" aria-label="Print progress"><i></i></div>
<div class="ends num"><span id="left"></span><b id="pc"></b></div><div class="dim num" id="when"></div></div>
<div class="row"><span id="ctl" class="row" style="margin:0" hidden>
<button id="pause">Pause</button><button id="resume" class="go">Resume</button><button id="cancel" class="stop">Cancel print</button></span>
<button id="estop" class="estop">Emergency stop</button>
</div></section>

<section class="temps">
<div><span class="dim">Nozzle</span><b class="num sk" id="hot">0</b><span class="dim num" id="hotT">&nbsp;</span><div class="bar thin warm" id="hotB" role="progressbar" aria-label="Nozzle heating"><i></i></div></div>
<div><span class="dim">Bed</span><b class="num sk" id="bed">0</b><span class="dim num" id="bedT">&nbsp;</span><div class="bar thin warm" id="bedB" role="progressbar" aria-label="Bed heating"><i></i></div></div>
</section>

<section id="manual"><h2>Prepare</h2>
<div class="row" style="margin-top:0"><button data-heat="pla" disabled>Preheat PLA</button><button data-heat="petg" disabled>Preheat PETG</button><button data-heat="off" disabled>Cool down</button><button id="home" disabled>Home</button></div>
<fieldset class="steps"><legend>Move by</legend>
<label><input type="radio" name="step" value="0.1">0.1 mm</label><label><input type="radio" name="step" value="1">1 mm</label><label><input type="radio" name="step" value="10" checked>10 mm</label></fieldset>
<div class="axes" id="axes"></div>
<p class="dim" id="hint" style="margin:12px 0 0">&nbsp;</p></section>

<section><h2>Files</h2>
<div id="drop"><div id="pickbox"><input type="file" id="file" accept=".gcode,.gco,.g"><label for="file" class="pick">Upload G-code</label></div>
<div id="upbox" hidden><div class="ends"><span id="upname"></span><b id="uppc" class="num"></b></div>
<div class="bar" id="upbar" role="progressbar" aria-label="Upload progress"><i></i></div>
<div class="ends"><span id="upinfo" class="dim num"></span><button id="upstop">Cancel upload</button></div></div>
<p class="dim" id="up" role="status">or drop a .gcode file here</p></div>
<ul id="list"><li><div class="sk"></div></li><li><div class="sk"></div></li></ul><p class="dim" id="space"></p></section>

<section><details><summary>Send files straight from your slicer</summary>
<p>PrusaSlicer or OrcaSlicer: add a physical printer (OrcaSlicer: the WiFi icon beside the printer) with these settings.<br>
Cura: install the "OctoPrint Connection" plugin, then add this address by hand.</p>
<ol><li>Host type: <b>OctoPrint</b></li><li>Address: <code id="addr"></code></li><li>API key: <code id="key"></code></li></ol>
<p class="dim">Treat the key like a password. Anyone with it can start a print.</p></details></section>

<section><details id="pwbox"><summary id="pwtitle">Website password</summary>
<form id="pwform"><p id="pwnote" class="dim"></p>
<div id="oldbox"><label for="old">Current password</label><input id="old" type="password" autocomplete="current-password" maxlength="63"></div>
<label for="new">New password</label><input id="new" type="password" autocomplete="new-password" minlength="4" maxlength="63" required>
<div class="row"><button class="go">Save password</button><button type="button" id="logout">Log out</button></div>
<p id="pwmsg" role="status"></p></form></details></section>
</main>
<script>
// Made by Alaric Shiran
const $=i=>document.getElementById(i),all=q=>document.querySelectorAll(q);
let st=null,info=null,sending=null,armed=null,wasBusy=null,listSeen=0;
const size=b=>b>=1e9?(b/1e9).toFixed(1)+' GB':b>=1e6?(b/1e6).toFixed(1)+' MB':Math.max(1,Math.round(b/1e3))+' KB';
const time=s=>{const h=Math.floor(s/3600),m=Math.floor(s%3600/60);return h?h+' h '+m+' min':m?m+' min':Math.floor(s)+' s'};
const names={printing:'Printing',pausing:'Pausing',paused:'Paused',resuming:'Resuming',cancelling:'Cancelling',finishing:'Finishing'};
// The page is only touched where something changed, so nothing flickers or jumps.
const put=(e,t)=>{if(e.textContent!==t)e.textContent=t},cls=(e,c)=>{if(e.className!==c)e.className=c};

// Light, dark, or whatever the phone or PC uses
function theme(t){
  if(t)document.documentElement.dataset.theme=t;else delete document.documentElement.dataset.theme;
  all('#theme button').forEach(b=>b.setAttribute('aria-pressed',b.dataset.t===t));
}
theme(document.documentElement.dataset.theme||'');
all('#theme button').forEach(b=>b.onclick=()=>{try{localStorage.theme=b.dataset.t}catch(e){}theme(b.dataset.t)});

// Bars: a number from 0 to 1, or null while there is nothing to count
function bar(e,v){
  e.classList.toggle('wait',v===null);
  if(v===null)return e.removeAttribute('aria-valuenow');
  e.firstChild.style.transform='scaleX('+v+')';e.setAttribute('aria-valuenow',Math.round(v*100));
}
let loads=0;
const loading=n=>$('load').classList.toggle('on',(loads+=n)>0);

async function post(url,btn){
  if(btn){if(btn.classList.contains('wait')&&btn.id!=='estop')return;btn.classList.add('wait')}
  loading(1);let ok=false;
  try{
    const r=await fetch(url,{method:'POST',headers:{'X-Printer':'1'}});
    if(r.status===401)return location.reload();
    ok=r.ok;if(!ok)note(await r.text(),true);
    await status();
  }catch(e){note('The ESP32 did not answer. Try again.',true)}
  finally{loading(-1);if(btn)btn.classList.remove('wait')}
  return ok;
}
let noteUntil=0;
function note(t,bad){noteUntil=Date.now()+5000;put($('msg'),t);cls($('msg'),bad?'bad':'dim')}
function temp(id,now,target){
  put($(id),st.linked?Math.round(now)+' °C':'–');
  cls($(id),'num'+(st.linked&&now>=50?' warm':''));
  const on=st.linked&&target>0,there=now>=target-3;
  put($(id+'T'),!st.linked?'\u00a0':!on?'heater off':(there?'holding ':'heating to ')+Math.round(target)+' °C');
  $(id+'B').style.visibility=on?'':'hidden';
  bar($(id+'B'),on?there?1:Math.max(0,Math.min(1,(now-20)/(target-20))):0);
}
function draw(){
  const s=st,busy=s.state!=='idle';
  put($('link'),s.linked?'Printer connected':'Printer not connected');cls($('link'),s.linked?'on':'off');
  cls($('job'),'');put($('job'),busy?names[s.state]+' '+s.file:s.linked?'Ready to print':'Waiting for the printer');
  if(Date.now()>noteUntil){
    put($('msg'),s.message||(busy&&s.heating?'Heating up':!s.linked?'Check that the printer is on and the wires are in place.':''));
    cls($('msg'),s.failed?'bad':'dim');
  }
  $('prog').hidden=$('ctl').hidden=!busy;$('manual').hidden=busy;
  const part=s.size?Math.min(1,s.pos/s.size):0;
  bar($('bar'),busy&&s.heating&&part<.02?null:part);
  put($('pc'),(part*100).toFixed(1)+'%');
  put($('left'),s.left<0?'':s.left<60?'Less than a minute left':'About '+time(s.left)+' left'+(s.state==='printing'&&!s.heating?', done around '+new Date(Date.now()+s.left*1e3).toLocaleTimeString([],{hour:'2-digit',minute:'2-digit'}):''));
  put($('when'),time(s.elapsed)+' so far');
  $('pause').hidden=s.state==='paused'||s.state==='resuming';$('resume').hidden=!$('pause').hidden;
  $('pause').disabled=s.state!=='printing';$('resume').disabled=s.state!=='paused';
  $('cancel').disabled=s.state==='cancelling'||s.state==='finishing';
  temp('hot',s.hot,s.hotT);temp('bed',s.bed,s.bedT);
  const other=s.uploading&&!sending;
  $('file').disabled=busy||!!sending||other;$('pickbox').style.opacity=busy||other?.45:1;
  if(!sending&&busy){put($('up'),'You can upload again when this print ends.');cls($('up'),'dim')}
  else if(!sending&&other)put($('up'),'Another phone or PC is uploading a file, '+Math.floor(s.got/s.of*100)+'%');
  else if(!sending&&wasBusy)put($('up'),'or drop a .gcode file here');
  all('#list button').forEach(b=>b.disabled=busy||s.uploading||(b.dataset.print&&!s.linked));
  all('[data-heat],#home').forEach(b=>b.disabled=!s.linked);
  all('#axes button').forEach(b=>b.disabled=!s.canMove);
  put($('hint'),(!s.linked?'':(s.canMove?'':'Press Home before moving. Clear the bed first. ')+(info?'Preheat goes off after '+info.offMin+' minutes if no print starts.':''))||'\u00a0');
  wasBusy=busy||other;
  if(sending&&s.uploading)track.show(s.got);
  if(s.files!==listSeen){listSeen=s.files;files()}
}
// Only one question at a time. A quick look while something is going on, a
// slower one otherwise, and none at all while the page is out of sight.
let asking=null,timer=0,denied=0;
function status(){
  if(asking)return asking.then(status);
  clearTimeout(timer);
  return asking=(async()=>{
    try{
      const r=await fetch('/api/status',{signal:AbortSignal.timeout(5000)});
      // Once can be a question that was on its way while the password changed
      if(r.status===401){if(++denied>1)location.reload();return}
      denied=0;const first=!st;st=await r.json();draw();if(first)loading(-1);
    }catch(e){put($('link'),'ESP32 not reachable, trying again');cls($('link'),'off')}
    finally{
      asking=null;clearTimeout(timer);
      if(!document.hidden)timer=setTimeout(status,sending?250:st&&(st.state!=='idle'||st.hotT>0||st.bedT>0)?500:1000);
    }
  })();
}
document.addEventListener('visibilitychange',()=>{if(!document.hidden)status()});
async function getInfo(){
  try{
    info=await(await fetch('/api/info')).json();
    put($('addr'),info.ip);put($('key'),info.key);
    for(const k of['pla','petg'])put(document.querySelector('[data-heat='+k+']'),'Preheat '+k.toUpperCase()+' '+info[k].join('/')+' °C');
    $('oldbox').hidden=$('logout').hidden=!info.password;
    put($('pwtitle'),info.password?'Change the website password':'Set a website password');
    put($('pwnote'),info.password?'Changing it logs out every other phone and PC.':'No password is set, so anyone on your WiFi can control the printer.');
    if(!info.password)$('pwbox').open=true;
  }catch(e){setTimeout(getInfo,3000)}
}
$('pwform').onsubmit=async e=>{
  e.preventDefault();
  const m=(t,bad)=>{put($('pwmsg'),t);cls($('pwmsg'),bad?'bad':'dim')},b=document.querySelector('#pwform .go');
  if(b.classList.contains('wait'))return;
  b.classList.add('wait');m('');
  try{
    const r=await fetch('/api/password',{method:'POST',headers:{'X-Printer':'1'},body:new URLSearchParams({old:$('old').value,new:$('new').value})});
    if(r.status===401)return location.reload();
    if(!r.ok)return m(await r.text(),true);
    $('pwform').reset();m('Password saved.');getInfo();
  }catch(e){m('The ESP32 did not answer. Try again.',true)}
  finally{b.classList.remove('wait')}
};
$('logout').onclick=async e=>{await post('/api/leave',e.target);location.reload()};
for(const a of'XYZ'){
  const d=document.createElement('div');
  for(const sign of['-','+']){
    const b=document.createElement('button');b.textContent=a+(sign==='-'?' −':' +');b.disabled=true;
    b.setAttribute('aria-label','Move '+a+(sign==='-'?' minus':' plus'));
    b.onclick=()=>post('/api/move?axis='+a+'&mm='+(sign==='-'?'-':'')+document.querySelector('[name=step]:checked').value,b);
    d.append(b);
  }
  $('axes').append(d);
}
all('[data-heat]').forEach(b=>b.onclick=()=>post('/api/preheat?what='+b.dataset.heat,b));
$('home').onclick=e=>post('/api/home',e.target);
$('estop').onclick=e=>post('/api/stop',e.target);
// Two clicks, so that a stray click can't cancel a print or delete a file
function confirmClick(b,ask,fn){
  const label=b.textContent;
  b.onclick=()=>{
    if(armed===b){armed=null;b.textContent=label;fn();return}
    armed=b;b.textContent=ask;
    setTimeout(()=>{if(armed===b)armed=null;b.textContent=label},4000);
  };
}
let shown=null;
async function files(){
  try{
    const d=await(await fetch('/api/files')).json();
    if(!d.ready)return setTimeout(files,400);
    const before=shown;shown=new Set(d.files.map(f=>f.name+f.size));
    $('list').replaceChildren(...d.files.map(f=>{
      const li=document.createElement('li'),n=document.createElement('div'),s=document.createElement('small');
      if(before&&!before.has(f.name+f.size))li.className='new';
      n.textContent=f.name;s.textContent=size(f.size);n.append(s);
      const p=document.createElement('button');p.textContent='Print';p.className='go';p.dataset.print=1;
      confirmClick(p,'Bed clear? Start',()=>post('/api/print?name='+encodeURIComponent(f.name),p));
      const x=document.createElement('button');x.textContent='Delete';x.setAttribute('aria-label','Delete '+f.name);
      confirmClick(x,'Really delete?',async()=>{li.className='gone';if(!await post('/api/delete?name='+encodeURIComponent(f.name),x))li.className=''});
      li.append(n,p,x);return li}));
    put($('space'),(d.files.length?'':'No files yet. ')+size(d.free)+' free '+(d.sd?'on the SD card':'in the ESP32 (no SD card found)'));
    if(st)draw();
  }catch(e){setTimeout(files,2000)}
}
// The bar follows what the ESP32 has really stored. The browser's own count runs
// ahead, because it includes data that is still waiting to be sent.
const track={
  reset(total){Object.assign(this,{total,rate:0,at:performance.now(),got:0})},
  show(got){
    const now=performance.now(),dt=(now-this.at)/1e3;
    if(got>this.got&&dt>=.25){const v=(got-this.got)/dt;this.rate=this.rate?this.rate*.7+v*.3:v;this.at=now;this.got=got}
    const done=got>=this.total,part=Math.min(1,got/this.total);
    bar($('upbar'),done?null:part);put($('uppc'),done?'':Math.floor(part*100)+'%');
    put($('upinfo'),done?'Saving':size(got)+' of '+size(this.total)+(this.rate?', '+size(this.rate)+'/s, '+time(Math.ceil((this.total-got)/this.rate))+' left':''));
  }
};
function upload(f){
  if(!f||sending)return;
  const say=(t,bad)=>{put($('up'),t);cls($('up'),bad?'bad':'dim')};
  if(st&&st.state!=='idle')return say('You can upload again when this print ends.',true);
  if(!/\.(gcode|gco|g)$/i.test(f.name))return say('That is not a G-code file. Export it from your slicer first.',true);
  const dot=f.name.lastIndexOf('.');
  const name=(f.name.slice(0,dot).replace(/[^A-Za-z0-9_-]+/g,'_').slice(0,40)||'file')+f.name.slice(dot).toLowerCase();
  const x=sending=new XMLHttpRequest();
  let stopped=false;track.reset(f.size);
  put($('upname'),name);put($('uppc'),'0%');put($('upinfo'),'Starting');bar($('upbar'),0);
  $('upbox').hidden=false;$('pickbox').hidden=$('up').hidden=true;
  $('upstop').onclick=()=>{stopped=true;x.abort()};
  if(st)draw();
  x.open('POST','/api/upload');
  x.setRequestHeader('Content-Type','application/octet-stream');
  x.setRequestHeader('X-Printer','1');x.setRequestHeader('X-Name',name);
  x.onloadend=()=>{
    if(x.status===401)return location.reload();
    sending=null;$('file').value='';
    $('upbox').hidden=true;$('pickbox').hidden=$('up').hidden=false;
    if(stopped)say('Upload cancelled.');
    else if(x.status===200)say('Uploaded '+name);
    else say(x.responseText||'The upload was interrupted. Try again.',true);
    status();
  };
  x.send(f);status();
}
$('file').onchange=e=>upload(e.target.files[0]);
const d=$('drop');
['dragenter','dragover'].forEach(n=>d.addEventListener(n,e=>{e.preventDefault();d.classList.add('over')}));
['dragleave','drop'].forEach(n=>d.addEventListener(n,e=>{e.preventDefault();d.classList.remove('over')}));
d.addEventListener('drop',e=>upload(e.dataTransfer.files[0]));
$('pause').onclick=e=>post('/api/pause',e.target);
$('resume').onclick=e=>post('/api/resume',e.target);
confirmClick($('cancel'),'Really cancel?',()=>post('/api/cancel',$('cancel')));
for(const e of all('[role=progressbar]')){e.setAttribute('aria-valuemin',0);e.setAttribute('aria-valuemax',100)}
$('hotB').style.visibility=$('bedB').style.visibility='hidden';
loading(1);status();getInfo();
</script></body></html>
<!-- Alaric Shiran -->)HTML";

static const char PAGE_LOGIN[] PROGMEM = R"HTML(<!DOCTYPE html>
<!-- Made by Alaric Shiran -->
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Ender 3 Pro</title>
<script>try{const t=localStorage.theme;if(t)document.documentElement.dataset.theme=t}catch(e){}</script><style>
/* Made by Alaric Shiran */
:root{color-scheme:light dark}:root[data-theme=light]{color-scheme:light}:root[data-theme=dark]{color-scheme:dark}
body{font:16px/1.45 system-ui,sans-serif;max-width:360px;margin:0 auto;padding:12vh 16px 24px;background:light-dark(#f3f4f6,#121417);color:light-dark(#16191d,#eceef1)}
label{display:block;margin:16px 0 4px;font-weight:600}
input,button{font:inherit;width:100%;box-sizing:border-box;padding:11px;border:1px solid #8a929d;border-radius:8px}
form button{position:relative;overflow:hidden;margin-top:16px;background:#0b66c3;border-color:#0b66c3;color:#fff;font-weight:600;cursor:pointer;transition:transform .14s cubic-bezier(.23,1,.32,1)}
form button:active{transform:scale(.98)}
.wait::after{content:"";position:absolute;left:0;bottom:0;height:3px;width:40%;background:#fff;animation:s 1.1s linear infinite}
@keyframes s{from{transform:translateX(-100%)}to{transform:translateX(250%)}}@keyframes p{to{opacity:.4}}
@media(prefers-reduced-motion:reduce){form button:active{transform:none}.wait::after{width:100%;animation:p 1s infinite alternate}}
#m{color:light-dark(#b3261e,#ff8a80);min-height:24px}small{color:light-dark(#5b636e,#a0a8b3)}
#t{display:flex;gap:4px;margin-top:28px}#t button{background:none;border-color:transparent;color:inherit;min-height:44px;cursor:pointer}#t [aria-pressed=true]{border-color:#8a929d;font-weight:600}
</style></head><body><h1>Ender 3 Pro</h1>
<form id="f"><label for="p">Password</label><input id="p" type="password" maxlength="63" autocomplete="current-password" required autofocus>
<button id="b">Log in</button><p id="m" role="alert"></p></form>
<small>Forgot it? Hold the BOOT button on the ESP32 for 3 seconds, then set up the WiFi and password again.</small>
<div id="t" role="group" aria-label="Colors"><button data-t="">Auto</button><button data-t="light">Light</button><button data-t="dark">Dark</button></div>
<script>
// Made by Alaric Shiran
const $=i=>document.getElementById(i),r=document.documentElement,T=document.querySelectorAll('#t button');
function theme(t){if(t)r.dataset.theme=t;else delete r.dataset.theme;T.forEach(b=>b.setAttribute('aria-pressed',b.dataset.t===t))}
theme(r.dataset.theme||'');
T.forEach(b=>b.onclick=()=>{try{localStorage.theme=b.dataset.t}catch(e){}theme(b.dataset.t)});
$('f').onsubmit=async e=>{
  e.preventDefault();const b=$('b');if(b.className)return;
  $('m').textContent='';b.className='wait';
  try{
    const r=await fetch('/api/enter',{method:'POST',body:new URLSearchParams({pass:$('p').value})});
    if(r.ok)return location.reload();
    $('m').textContent=await r.text();$('p').select();
  }catch(e){$('m').textContent='The ESP32 did not answer. Try again.'}
  b.className='';
};
</script></body></html>)HTML";

// %OPTIONS% is replaced with the networks that were found.
static const char PAGE_SETUP[] PROGMEM = R"HTML(<!DOCTYPE html>
<!-- Made by Alaric Shiran -->
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Printer WiFi setup</title><style>
/* Made by Alaric Shiran */
:root{color-scheme:light dark}
body{font:16px/1.45 system-ui,sans-serif;max-width:420px;margin:0 auto;padding:24px 16px;background:light-dark(#fff,#121417);color:light-dark(#16191d,#eceef1)}
label{display:block;margin:16px 0 4px;font-weight:600}
input,button{font:inherit;width:100%;box-sizing:border-box;padding:11px;border:1px solid #8a929d;border-radius:8px}
button{margin-top:22px;background:#0b66c3;border-color:#0b66c3;color:#fff;font-weight:600}button:disabled{opacity:.6}
.bar{height:8px;border-radius:4px;overflow:hidden;background:light-dark(#dde0e5,#32373f);margin-top:18px}
.bar i{display:block;height:100%;background:light-dark(#0b66c3,#6cb2ff);transform-origin:left;width:40%;animation:s 1.1s linear infinite}
.bar.go i{width:100%;animation:g 20s linear both}
@keyframes s{from{transform:translateX(-100%)}to{transform:translateX(250%)}}@keyframes g{from{transform:scaleX(0)}}
[hidden]{display:none}
</style></head><body><h1>Connect to your WiFi</h1>
<form id="f" method="post" action="/setup">
<p>Use a 2.4 GHz network. The ESP32 can't see 5 GHz ones.</p>
<label for="s">Network name</label><input id="s" name="ssid" list="n" maxlength="32" required autocapitalize="off"><datalist id="n">%OPTIONS%</datalist>
<label for="p">WiFi password</label><input id="p" name="pass" type="password" maxlength="63">
<label for="w">New password for the printer's website</label><input id="w" name="site" type="password" minlength="4" maxlength="63" required autocomplete="new-password" aria-describedby="wh">
<small id="wh">At least 4 characters. You type it once on each phone or PC.</small>
<button id="b">Save and connect</button></form>
<div class="bar" id="l" hidden><i></i></div><p id="m" role="status"></p>
<script>
// Made by Alaric Shiran
const $=i=>document.getElementById(i);
$('f').onsubmit=async e=>{
  e.preventDefault();const body=new URLSearchParams(new FormData($('f')));
  $('b').disabled=true;$('l').hidden=false;$('m').textContent='';
  try{
    const r=await fetch('/setup',{method:'POST',body});
    $('m').textContent=await r.text();
    if(r.ok){$('f').hidden=true;$('l').className='bar go';return}
  }catch(e){$('m').textContent='The ESP32 did not answer. Try again.'}
  $('b').disabled=false;$('l').hidden=true;
};
</script></body></html>)HTML";
