// The website. Plain HTML so the ESP32 can serve it with no internet access.
#pragma once
#include <pgmspace.h>

static const char PAGE_MAIN[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Ender 3 Pro</title>
<style>
:root{--bg:#f3f4f6;--card:#fff;--ink:#16191d;--dim:#5b636e;--line:#dde0e5;--go:#0b66c3;--stop:#b3261e;--ok:#1b7a3d;--hot:#b54708}
@media(prefers-color-scheme:dark){:root{--bg:#121417;--card:#1c1f24;--ink:#eceef1;--dim:#a0a8b3;--line:#32373f;--go:#6cb2ff;--stop:#ff8a80;--ok:#6fd392;--hot:#ffb068}}
*{box-sizing:border-box}
body{margin:0;background:var(--bg);color:var(--ink);font:16px/1.45 system-ui,sans-serif}
main{max-width:680px;margin:0 auto;padding:20px 16px 48px}
header{display:flex;justify-content:space-between;align-items:baseline;gap:12px;margin-bottom:16px}
h1{font-size:22px;margin:0}h2{font-size:17px;margin:0 0 12px}
section{background:var(--card);border:1px solid var(--line);border-radius:10px;padding:18px;margin-bottom:14px}
.dim{color:var(--dim)}.num{font-variant-numeric:tabular-nums}
#link{font-weight:600}#link.on{color:var(--ok)}#link.off{color:var(--stop)}
#job{font-size:19px;font-weight:600;overflow-wrap:anywhere}
#msg{margin-top:4px}#msg.bad{color:var(--stop)}
progress{width:100%;height:10px;margin:14px 0 4px;accent-color:var(--go)}
.row{display:flex;gap:10px;flex-wrap:wrap;margin-top:14px}
.temps{display:grid;grid-template-columns:1fr 1fr;gap:16px}
.temps b{display:block;font-size:30px;font-weight:600;line-height:1.2}.temps b.warm{color:var(--hot)}
button,.pick{font:inherit;font-weight:600;min-height:44px;padding:9px 18px;border-radius:8px;border:1px solid var(--line);background:transparent;color:var(--ink);cursor:pointer}
button:hover:not(:disabled),.pick:hover{border-color:var(--dim)}
button.go,.pick{color:var(--go);border-color:var(--go)}button.stop{color:var(--stop);border-color:var(--stop)}
button:disabled{opacity:.45;cursor:default}
button:focus-visible,input:focus-visible+.pick{outline:3px solid var(--go);outline-offset:2px}
#drop{border:2px dashed var(--line);border-radius:10px;padding:18px;text-align:center}
#drop.over{border-color:var(--go)}#drop p{margin:10px 0 0}
.estop{margin-left:auto;background:#b3261e;border-color:#b3261e;color:#fff}button.estop:hover{background:#8c1d17;border-color:#8c1d17}
.steps{display:flex;gap:8px;border:0;padding:0;margin:16px 0 0;align-items:center;flex-wrap:wrap}.steps legend{float:left;margin-right:6px}
.steps label{display:inline-flex;align-items:center;gap:6px;min-height:44px;padding:0 6px}
.axes{display:grid;grid-template-columns:repeat(3,1fr);gap:10px;margin-top:10px}.axes div{display:grid;grid-template-columns:1fr 1fr;gap:6px}.axes button{padding:9px 4px}
summary{cursor:pointer;font-weight:600;font-size:17px;min-height:28px}summary:focus-visible{outline:3px solid var(--go);outline-offset:4px}
code{overflow-wrap:anywhere;font-size:15px;background:var(--bg);padding:2px 6px;border-radius:5px}ol{padding-left:22px}ol li{padding:3px 0}
#file{position:absolute;opacity:0;width:1px;height:1px}.pick{display:inline-block}
#list{list-style:none;margin:14px 0 0;padding:0}
#list li{display:flex;align-items:center;gap:10px;padding:10px 0;border-top:1px solid var(--line)}
#list div{flex:1;min-width:0;overflow-wrap:anywhere}#list small{display:block;color:var(--dim)}
@media(max-width:520px){#list li{flex-wrap:wrap}#list div{flex-basis:100%}.axes{grid-template-columns:1fr}}
[hidden]{display:none!important}
</style></head><body><main>
<header><h1>Ender 3 Pro</h1><span id="link" class="off" role="status">Connecting…</span></header>

<section>
<div id="job">Loading…</div>
<div id="msg" class="dim" role="status"></div>
<div id="prog" hidden><progress id="bar" max="100" value="0" aria-label="Print progress"></progress>
<div class="num" id="left"></div><div class="dim num" id="when"></div></div>
<div class="row"><span id="ctl" class="row" style="margin:0" hidden>
<button id="pause">Pause</button><button id="resume" class="go">Resume</button><button id="cancel" class="stop">Cancel print</button></span>
<button id="estop" class="estop">Emergency stop</button>
</div></section>

<section class="temps">
<div><span class="dim">Nozzle</span><b class="num" id="hot">–</b><span class="dim num" id="hotT"></span></div>
<div><span class="dim">Bed</span><b class="num" id="bed">–</b><span class="dim num" id="bedT"></span></div>
</section>

<section id="manual"><h2>Prepare</h2>
<div class="row" style="margin-top:0"><button data-heat="pla">Preheat PLA</button><button data-heat="petg">Preheat PETG</button><button data-heat="off">Cool down</button><button id="home">Home</button></div>
<fieldset class="steps"><legend>Move by</legend>
<label><input type="radio" name="step" value="0.1">0.1 mm</label><label><input type="radio" name="step" value="1">1 mm</label><label><input type="radio" name="step" value="10" checked>10 mm</label></fieldset>
<div class="axes" id="axes"></div>
<p class="dim" id="hint" style="margin:12px 0 0"></p></section>

<section><h2>Files</h2>
<div id="drop"><input type="file" id="file" accept=".gcode,.gco,.g"><label for="file" class="pick">Upload G-code</label>
<p class="dim" id="up" role="status">or drop a .gcode file here</p></div>
<ul id="list"></ul><p class="dim" id="space"></p></section>

<section><details><summary>Send files straight from your slicer</summary>
<p>PrusaSlicer or OrcaSlicer: add a physical printer (OrcaSlicer: the WiFi icon beside the printer) with these settings.<br>
Cura: install the "OctoPrint Connection" plugin, then add this address by hand.</p>
<ol><li>Host type: <b>OctoPrint</b></li><li>Address: <code id="addr"></code></li><li>API key: <code id="key"></code></li></ol>
<p class="dim">Treat the key like a password. Anyone with it can start a print.</p></details></section>
</main>
<script>
const $=i=>document.getElementById(i);
let st=null,uploading=false,armed=null,wasBusy=null;
const size=b=>b>=1e9?(b/1e9).toFixed(1)+' GB':b>=1e6?(b/1e6).toFixed(1)+' MB':Math.max(1,Math.round(b/1e3))+' KB';
const time=s=>{const h=Math.floor(s/3600),m=Math.floor(s%3600/60);return h?h+' h '+m+' min':m?m+' min':s+' s'};
const names={printing:'Printing',pausing:'Pausing',paused:'Paused',resuming:'Resuming',cancelling:'Cancelling',finishing:'Finishing'};

async function post(url){
  try{
    const r=await fetch(url,{method:'POST',headers:{'X-Printer':'1'}});
    if(!r.ok)note(await r.text(),true);
  }catch(e){note('The ESP32 did not answer. Try again.',true)}
  status();
}
let noteUntil=0;
function note(t,bad){noteUntil=Date.now()+5000;$('msg').textContent=t;$('msg').className=bad?'bad':'dim'}
function temp(id,now,target){
  $(id).textContent=st.linked?Math.round(now)+' °C':'–';
  $(id).className='num'+(st.linked&&now>=50?' warm':'');
  $(id+'T').textContent=!st.linked?'':target>0?'heating to '+Math.round(target)+' °C':'heater off';
  if(st.linked&&target>0&&now>=target-3)$(id+'T').textContent='holding '+Math.round(target)+' °C';
}
function draw(){
  const s=st,busy=s.state!=='idle';
  $('link').textContent=s.linked?'Printer connected':'Printer not connected';
  $('link').className=s.linked?'on':'off';
  $('job').textContent=busy?names[s.state]+' '+s.file:s.linked?'Ready to print':'Waiting for the printer';
  if(Date.now()>noteUntil){
    $('msg').textContent=s.message||(busy&&s.heating?'Heating up':!s.linked?'Check that the printer is on and the wires are in place.':'');
    $('msg').className=s.failed?'bad':'dim';
  }
  $('prog').hidden=$('ctl').hidden=!busy;$('manual').hidden=busy;
  const pc=s.size?Math.min(100,s.pos/s.size*100):0;
  $('bar').value=pc;
  $('left').textContent=s.left<0?'':s.left<60?'Less than a minute left':'About '+time(s.left)+' left'+(s.state==='printing'&&!s.heating?', done around '+new Date(Date.now()+s.left*1e3).toLocaleTimeString([],{hour:'2-digit',minute:'2-digit'}):'');
  $('when').textContent=pc.toFixed(1)+'% of the file, '+time(s.elapsed)+' so far';
  $('pause').hidden=s.state==='paused'||s.state==='resuming';$('resume').hidden=!$('pause').hidden;
  $('pause').disabled=s.state!=='printing';$('resume').disabled=s.state!=='paused';
  $('cancel').disabled=s.state==='cancelling'||s.state==='finishing';
  temp('hot',s.hot,s.hotT);temp('bed',s.bed,s.bedT);
  $('file').disabled=busy||uploading;
  if(!uploading&&busy)$('up').textContent='You can upload again when this print ends.';
  else if(!uploading&&wasBusy)$('up').textContent='or drop a .gcode file here';
  document.querySelectorAll('#list button').forEach(b=>b.disabled=busy||uploading||(b.dataset.print&&!s.linked));
  document.querySelectorAll('[data-heat],#home').forEach(b=>b.disabled=!s.linked);
  document.querySelectorAll('#axes button').forEach(b=>b.disabled=!s.canMove);
  $('hint').textContent=!s.linked?'':(s.canMove?'':'Press Home before moving. Clear the bed first. ')+(info?'Preheat goes off after '+info.offMin+' minutes if no print starts.':'');
  wasBusy=busy;
}
async function status(){
  if(uploading)return;
  try{const r=await fetch('/api/status',{signal:AbortSignal.timeout(5000)});st=await r.json();draw()}
  catch(e){$('link').textContent='ESP32 not reachable';$('link').className='off'}
}
let info=null;
async function getInfo(){
  try{
    info=await(await fetch('/api/info')).json();
    $('addr').textContent=info.ip;$('key').textContent=info.key;
    for(const k of['pla','petg'])document.querySelector('[data-heat='+k+']').textContent='Preheat '+k.toUpperCase()+' '+info[k].join('/')+' °C';
  }catch(e){setTimeout(getInfo,5000)}
}
for(const a of'XYZ'){
  const d=document.createElement('div');
  for(const sign of['-','+']){
    const b=document.createElement('button');b.textContent=a+(sign==='-'?' −':' +');b.disabled=true;
    b.setAttribute('aria-label','Move '+a+(sign==='-'?' minus':' plus'));
    b.onclick=()=>post('/api/move?axis='+a+'&mm='+(sign==='-'?'-':'')+document.querySelector('[name=step]:checked').value);
    d.append(b);
  }
  $('axes').append(d);
}
document.querySelectorAll('[data-heat]').forEach(b=>b.onclick=()=>post('/api/preheat?what='+b.dataset.heat));
$('home').onclick=()=>post('/api/home');
$('estop').onclick=()=>post('/api/stop');
// Two clicks, so that a stray click can't cancel a print or delete a file
function confirmClick(b,ask,fn){
  const label=b.textContent;
  b.onclick=()=>{
    if(armed===b){armed=null;b.textContent=label;fn();return}
    armed=b;b.textContent=ask;
    setTimeout(()=>{if(armed===b)armed=null;b.textContent=label},4000);
  };
}
async function files(){
  try{
    const d=await(await fetch('/api/files')).json();
    $('list').replaceChildren(...d.files.map(f=>{
      const li=document.createElement('li'),n=document.createElement('div'),s=document.createElement('small');
      n.textContent=f.name;s.textContent=size(f.size);n.append(s);
      const p=document.createElement('button');p.textContent='Print';p.className='go';p.dataset.print=1;
      confirmClick(p,'Bed clear? Start',()=>post('/api/print?name='+encodeURIComponent(f.name)));
      const x=document.createElement('button');x.textContent='Delete';x.setAttribute('aria-label','Delete '+f.name);
      confirmClick(x,'Really delete?',async()=>{await post('/api/delete?name='+encodeURIComponent(f.name));files()});
      li.append(n,p,x);return li}));
    $('space').textContent=(d.files.length?'':'No files yet. ')+size(d.free)+' free '+(d.sd?'on the SD card':'in the ESP32 (no SD card found)');
    if(st)draw();
  }catch(e){$('space').textContent='The file list could not be loaded.'}
}
function upload(f){
  if(!f||uploading)return;
  if(st&&st.state!=='idle'){$('up').textContent='You can upload again when this print ends.';return}
  if(!/\.(gcode|gco|g)$/i.test(f.name)){$('up').textContent='That is not a G-code file. Export it from your slicer first.';return}
  const dot=f.name.lastIndexOf('.');
  const name=(f.name.slice(0,dot).replace(/[^A-Za-z0-9_-]+/g,'_').slice(0,40)||'file')+f.name.slice(dot).toLowerCase();
  uploading=true;if(st)draw();
  const x=new XMLHttpRequest();
  x.open('POST','/api/upload');
  x.setRequestHeader('Content-Type','application/octet-stream');
  x.setRequestHeader('X-Printer','1');x.setRequestHeader('X-Name',name);x.setRequestHeader('X-Size',f.size);
  x.upload.onprogress=e=>{$('up').textContent='Uploading '+name+', '+Math.floor(e.loaded/e.total*100)+'%'};
  x.onloadend=()=>{
    uploading=false;$('file').value='';
    $('up').textContent=x.status===200?'Uploaded '+name:(x.responseText||'The upload was interrupted. Try again.');
    status();files();
  };
  x.send(f);
}
$('file').onchange=e=>upload(e.target.files[0]);
const d=$('drop');
['dragenter','dragover'].forEach(n=>d.addEventListener(n,e=>{e.preventDefault();d.classList.add('over')}));
['dragleave','drop'].forEach(n=>d.addEventListener(n,e=>{e.preventDefault();d.classList.remove('over')}));
d.addEventListener('drop',e=>upload(e.dataTransfer.files[0]));
$('pause').onclick=()=>post('/api/pause');
$('resume').onclick=()=>post('/api/resume');
confirmClick($('cancel'),'Really cancel?',()=>post('/api/cancel'));
getInfo();status();files();setInterval(status,1500);
</script></body></html>)HTML";

// %OPTIONS% is replaced with the networks that were found.
static const char PAGE_SETUP[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Printer WiFi setup</title><style>
body{font:16px/1.45 system-ui,sans-serif;max-width:420px;margin:0 auto;padding:24px 16px;color:#16191d;background:#fff}
label{display:block;margin:16px 0 4px;font-weight:600}
input,button{font:inherit;width:100%;box-sizing:border-box;padding:11px;border:1px solid #8a929d;border-radius:8px}
button{margin-top:22px;background:#0b66c3;border-color:#0b66c3;color:#fff;font-weight:600}
</style></head><body><h1>Connect to your WiFi</h1>
<p>Use a 2.4 GHz network. The ESP32 can't see 5 GHz ones.</p>
<form method="post" action="/setup">
<label for="s">Network name</label><input id="s" name="ssid" list="n" maxlength="32" required autocapitalize="off"><datalist id="n">%OPTIONS%</datalist>
<label for="p">Password</label><input id="p" name="pass" type="password" maxlength="63">
<button>Save and connect</button></form></body></html>)HTML";
