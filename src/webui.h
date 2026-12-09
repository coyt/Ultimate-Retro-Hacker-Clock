#pragma once
#include <Arduino.h>

static const char WEB_UI[] PROGMEM = R"VFDHTML(<!doctype html>
<html lang="en"><head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<meta name="color-scheme" content="dark"><title>VFD control</title>
<style>
:root{color-scheme:dark;--ink:#e6ede8;--muted:#9eada4;--edge:#33413a;--bg:#111713;--card:#19221c;--mint:#89f2b8;--warn:#ffbe8e;--mono:ui-monospace,SFMono-Regular,Consolas,monospace}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--ink);font:16px/1.45 system-ui,sans-serif}main{width:min(960px,100%);margin:auto;padding:24px 22px 72px}header,.titlebar,.row,.action,.peer{display:flex;align-items:center;justify-content:space-between;gap:12px;flex-wrap:wrap}header{padding:4px 0 16px;border-bottom:1px solid var(--edge)}h1,h2,h3,p{margin:0}h1{font-size:1.32rem;letter-spacing:-.035em}h2{font-size:1.45rem;letter-spacing:-.035em}h3{font-size:1.02rem}small,.hint,.fieldnote,.meta,.statusmsg{color:var(--muted);font-size:.85rem}.meta,.digits,.value,.host,.peer{font-family:var(--mono)}.warn{color:var(--warn)}.good{color:var(--mint)}
.signal{display:inline-block;width:.63rem;height:.63rem;background:var(--muted);border-radius:50%;margin-right:.45em}.online .signal{background:var(--mint)}.offline .signal{background:var(--warn)}
.overview{padding:23px 0 13px}.clock-label,dt{color:var(--muted);font-size:.83rem}.digits{font-size:clamp(2rem,6.4vw,4.3rem);letter-spacing:-.06em;color:var(--mint);line-height:1.14;overflow-wrap:anywhere;font-variant-numeric:tabular-nums}.facts{display:grid;grid-template-columns:repeat(4,minmax(0,1fr));gap:15px 20px;margin:17px 0 0}.facts dd{font-family:var(--mono);margin:2px 0 0;overflow-wrap:anywhere;font-size:.91rem}
section.card{padding:22px;margin-top:17px;background:var(--card);border:1px solid var(--edge);border-radius:10px}.titlebar{margin-bottom:18px}.subsection{border-top:1px solid var(--edge);margin-top:18px;padding-top:16px}fieldset{border:0;padding:0;margin:0;min-width:0}.grid{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:14px}.field{display:flex;flex-direction:column;gap:5px;color:var(--ink);font-size:.91rem;font-weight:560;min-width:0}.fieldnote,.hint{font-weight:400}.fieldnote{display:block}input,select,button{font:inherit}input:not([type=checkbox]):not([type=radio]),select{width:100%;padding:8px 10px;min-height:40px;background:#0e1711;color:var(--ink);border:1px solid #526158;border-radius:5px}input[type=checkbox]{width:1.12rem;height:1.12rem;accent-color:var(--mint);cursor:pointer}input:focus-visible,select:focus-visible,button:focus-visible,summary:focus-visible,a:focus-visible{outline:2px solid var(--mint);outline-offset:3px}button{border:1px solid var(--mint);border-radius:5px;background:var(--mint);color:#102019;padding:8px 15px;font-weight:650;cursor:pointer}button.subtle{background:transparent;color:var(--mint);border-color:var(--edge)}button:disabled{opacity:.55;cursor:wait}a{color:var(--mint)}.check{display:flex;align-items:center;gap:6px;font-size:.9rem;font-weight:400;min-height:30px}.action{justify-content:flex-start;margin-top:18px}.statusmsg{overflow-wrap:anywhere}.statusmsg.error{color:var(--warn)}.statusmsg.saved{color:var(--mint)}.peer{border-top:1px solid var(--edge);padding:9px 0;font-size:.85rem}.peer span:first-child{flex:1}.peer a{margin-right:.45em}
.matrixwrap{overflow:auto}.matrix{width:100%;border-collapse:collapse;font-size:.88rem}.matrix th,.matrix td{text-align:center;border-bottom:1px solid var(--edge);padding:6px 3px}.matrix thead th{height:40px;color:var(--muted);font-family:var(--mono);font-weight:500}.matrix tbody th,.matrix th:first-child{text-align:left;white-space:nowrap}.matrix td label{display:flex;align-items:center;justify-content:center;min-width:32px;min-height:30px;cursor:pointer}.matrix td input{margin:0}.tiny{font-size:.82rem}.timing{border-bottom:1px solid var(--edge)}.timing summary{padding:11px 2px;color:var(--ink);cursor:pointer}.timing[open]{padding-bottom:13px}.timing summary::marker{color:var(--mint)}.timingcols{display:grid;grid-template-columns:1fr 1fr;gap:16px}.timingcols fieldset{background:var(--bg);padding:10px 12px 12px;border-radius:5px}.timingcols fieldset>legend{font-size:.86rem;font-weight:600}.pair{display:grid;grid-template-columns:1fr 1fr;gap:9px}.timing .field{font-size:.8rem}.unitgroup{margin-top:14px}.gap{margin-top:8px}.pill{font-size:.8rem;color:var(--muted)}[hidden]{display:none!important}.sr{position:absolute;clip-path:inset(50%);width:1px;height:1px;overflow:hidden}
.format legend{font-size:.91rem;font-weight:560;margin-bottom:5px}.format-options{display:flex;width:max-content;background:var(--bg);border:1px solid #526158;border-radius:5px;overflow:hidden}.format-options label{position:relative;cursor:pointer}.format-options span{display:block;padding:8px 15px}.format-options input:checked+span{background:var(--mint);color:var(--bg);font-weight:650}.format-options input:focus-visible+span{outline:2px solid currentColor;outline-offset:-4px}
.playback-row{position:relative;border-bottom:1px solid var(--edge)}.playback-row .timing{border:0}.playback-row summary,.clock-row-name{padding:12px 0;padding-right:9rem;min-height:44px}.playback-row .hold{position:absolute;right:0;top:5px}.hold input:checked+span{color:var(--mint)}.ticker-list summary{cursor:pointer;padding:7px 0}.ticker-list summary::marker{color:var(--mint)}.ticker-list summary h3{display:inline}.symbols{margin-top:12px}.symbols table{width:100%;border-collapse:collapse;table-layout:fixed}.symbols th{text-align:left;color:var(--muted);font-size:.82rem;font-weight:500}.symbols th,.symbols td{padding:3px 5px}.symbols th:first-child{width:34%}.symbols th:last-child,.symbols td:last-child{width:4.2rem;text-align:center}.symbols input[type=text]{min-width:0}.symbols td:first-child input{font-family:var(--mono)}.matrix .groupSelect{display:block;padding:2px 6px;margin-top:2px;font-size:.75rem}
@media(max-width:680px){main{padding:13px 12px 45px}section.card{padding:15px}.facts{grid-template-columns:repeat(2,minmax(0,1fr))}.matrix{font-size:.77rem}.matrix td,.matrix th{padding-inline:1px}.matrix td label{min-width:24px}.grid{gap:12px}.digits{font-size:clamp(1.9rem,7.5vw,3rem)}}
@media(max-width:460px){.timingcols,.grid{grid-template-columns:1fr}.matrix td input{height:1rem;width:1rem}.action{align-items:flex-start}.peer{gap:4px}.peer a{margin:0}}
</style></head>
<body><main><header><h1>VFD control</h1><span id="live" class="meta" role="status"><i class="signal"></i><span>Connecting</span></span></header>
<div class="overview"><div class="clock-label">Panel time</div><div class="digits" id="time">--:--:--</div>
<dl class="facts" id="facts"></dl><p id="configWarning" class="warn gap" role="status" hidden></p>
<details class="subsection ticker-list" id="memoryPanel" hidden><summary>Panel memory</summary><dl class="facts" id="memoryFacts"></dl></details></div>
<div id="loadError" role="alert" hidden><p class="warn" id="loadMessage"></p><button type="button" id="retryLoad" class="subtle gap">Reload configuration</button></div>
<section class="card" id="unitCard" hidden>
<div class="titlebar"><h2>Unit settings</h2><span class="meta" id="firmware"></span></div>
<form id="unit"><fieldset id="unitFields"><div class="grid">
<label class="field">Operating mode<select id="role"><option value="standalone">Standalone unit</option><option value="master">Master unit</option><option value="slave">Slave unit</option></select></label>
<label class="field">Wi-Fi network (SSID)<input id="ssid" type="text" maxlength="32" autocapitalize="none" spellcheck="false" autocomplete="off"><small class="fieldnote">Leave empty to use setup Wi-Fi.</small></label>
<div><label class="field">Wi-Fi password<input id="password" type="password" maxlength="64" autocomplete="new-password" placeholder="Enter a new password"></label>
<label class="check"><input type="checkbox" id="clearPassword">Clear saved Wi-Fi password</label><small class="fieldnote" id="wifiHint"></small></div>
<div><label class="field">Admin / OTA password<input id="otaPassword" type="password" minlength="8" maxlength="64" autocomplete="new-password" placeholder="Enter a new password"></label>
<label class="check"><input type="checkbox" id="clearOta">Disable OTA and reset web password to admin</label><small class="fieldnote" id="otaHint"></small></div>
</div>
<div class="subsection" id="masterSettings" hidden><h3>Slave addresses</h3><p class="hint">This master drives digit 1. Enter the other panels from left to right.</p><div class="grid gap" id="slaveIps"></div></div>
<div class="subsection" id="slaveSettings" hidden><label class="field">Master IPv4 address<input id="masterIp" type="text" autocomplete="off" inputmode="decimal" placeholder="192.168.1.100"></label></div>
<div class="action"><button type="submit">Save unit settings</button><span id="unitMsg" class="statusmsg" role="status"></span></div>
</fieldset></form></section>
<section class="card" id="program" hidden><div class="titlebar"><h2>Display program</h2><span id="programMsg" class="statusmsg" role="status">Changes save automatically</span></div>
<form id="showForm"><fieldset id="showFields"><div class="grid">
<label class="field" id="fontWrap">Clock typeface<select id="font"></select></label>
<fieldset class="format"><legend>Clock format</legend><div class="format-options">
<label><input class="sr" type="radio" name="clockFormat" id="format12"><span>12-hour</span></label>
<label><input class="sr" type="radio" name="clockFormat" id="format24"><span>24-hour</span></label></div></fieldset>
<label class="field">Time zone (POSIX rule)<input id="timezone" type="text" required maxlength="96" autocomplete="off" autocapitalize="none" spellcheck="false"></label>
<label class="field" id="sourceWrap">Slave time source<select id="source"><option value="master">Time from master</option><option value="ntp">Independent NTP on each slave</option></select></label>
<label class="field">Weather location<input id="weatherLocation" type="text" maxlength="80" required placeholder="Riverview, Florida, USA"><small class="fieldnote">Enter a city, state and country, or latitude and longitude.</small></label>
<label class="field">Gallery source (optional)<input id="galleryUrl" type="url" placeholder="http://192.168.1.25:8787" autocapitalize="none" spellcheck="false"><small class="fieldnote">Leave empty for built-in art. Enter a gallery feed or LAN bridge address to use it.</small></label>
</div>
<div class="subsection"><h3>Scenes by display</h3><p class="hint" id="matrixHelp"></p><div class="matrixwrap"><table class="matrix"><thead id="matrixHead"></thead><tbody id="matrixBody"></tbody></table></div></div>
<div class="subsection"><h3>Playback timing</h3><p class="hint">Expand a demo to set how often it runs and how long it stays on screen. Hold one scene to show it continuously on its checked displays. Countdown timers keep running during a hold. Release it to resume the schedule.</p>
<div class="grid gap"><label class="field">Minimum duration (seconds)<input id="minDurationSec" type="number" min="1" max="86400" required step="1"></label><label class="field">Maximum duration (seconds)<input id="maxDurationSec" type="number" min="1" max="86400" required step="1"></label></div>
<div id="timings" class="gap"></div><p id="holdStatus" class="hint gap" role="status" hidden></p></div>
<details class="subsection ticker-list"><summary><h3>Market ticker symbols</h3></summary><p class="hint">Enter up to 10 lookup symbols. For example, enter GC=F with the display name GOLD. Leave the name empty to show the symbol.</p><div id="marketTickers" class="symbols"></div></details>
<details class="subsection ticker-list"><summary><h3>Crypto ticker symbols</h3></summary><p class="hint">Enter up to 10 base symbols for USD quotes, such as BTC, ETC or XMR. Leave the display name empty to show the symbol.</p><div id="cryptoTickers" class="symbols"></div></details>
</fieldset></form>
<button id="retryShow" type="button" class="subtle gap" hidden>Retry program save</button></section>
<section class="card" id="peersCard" hidden><div class="titlebar"><h2>Slave links</h2></div><div id="peerList"></div></section>
</main>
<script>
'use strict';
const $ = id => document.getElementById(id);
const slots = ['Hours tens','Hours ones','Minutes tens','Minutes ones','Seconds tens','Seconds ones'];
const scenes = ['Clock','Matrix rain','WarGames','Market ticker','Game of Life','Immanence art','Crypto ticker','Local weather','Breaking news','DHARMA','WOPR Command'];
const groupFrames = [9,10];
const fonts = ['Classic Seven','Wireframe','Scanline','Dot Matrix','Terminal','Stencil','Circuit','Neon','MDA Text','BIOS Block','Vector CRT','HP 150 Half-Dot'];
const roleNames = {standalone:'Standalone',master:'Master',slave:'Slave'};
let config, savedShow, wantsSave = false, saveTimer, revision = 0, jobs = Promise.resolve();
function make(tag, text) { const el=document.createElement(tag); if(text !== undefined) el.textContent=text; return el; }
function message(id, text, kind='') { const el=$(id); el.textContent=text; el.className='statusmsg '+kind; }
function serial(run) { const job=jobs.then(run); jobs=job.catch(()=>{}); return job; }
async function api(path, data) {
  const controller = new AbortController(), timeout = setTimeout(()=>controller.abort(),10000);
  try {
    const options = {cache:'no-store',signal:controller.signal};
    if(data !== undefined) { options.method='POST'; options.headers={'Content-Type':'application/json'}; options.body=JSON.stringify(data); }
    const response = await fetch('/api/'+path,options);
    const body = await response.json().catch(()=>({}));
    if(!response.ok || body.error || (data !== undefined && body.ok!==true))
      throw Error(body.error || ('Device returned HTTP '+response.status));
    return body;
  } catch(e) { if(e.name==='AbortError') throw Error('Device timed out'); throw e; }
  finally { clearTimeout(timeout); }
}
function updateRoles() {
  $('masterSettings').hidden = $('role').value!=='master';
  $('slaveSettings').hidden = $('role').value!=='slave';
}
function validateIPv4(value) {
  return !value || (/^(\d{1,3}\.){3}\d{1,3}$/.test(value) && value.split('.').every(n=>String(Number(n))===n && Number(n)<=255));
}
function fillUnit() {
  $('ssid').value=config.ssid; $('role').value=config.role; $('masterIp').value=config.masterIp;
  $('slaveIps').replaceChildren();
  config.slaveIps.forEach((ip,i)=>{
    const label=make('label','Digit '+(i+2)+' · '+slots[i+1]); label.className='field';
    const input=make('input'); input.id='peer'+i; input.value=ip; input.placeholder='IPv4 address'; input.autocomplete='off'; input.inputMode='decimal'; label.append(input); $('slaveIps').append(label);
  });
  secretState(); updateRoles();
}
function secretState() {
  $('wifiHint').textContent=config.hasPassword?'A password is saved. Leave blank to keep it.':'No password saved.';
  $('otaHint').textContent=config.hasOtaPassword?'Web login: admin and your OTA password. Leave blank to keep it. Clearing it restores admin / admin and disables OTA.':'Web login: admin / admin. Set 8–64 characters to use one password for web login and Wi-Fi uploads.';
  for(const id of ['clearOta','clearPassword']) $(id).checked=false;
  for(const id of ['password','otaPassword']) { $(id).disabled=false; $(id).value=''; }
}
function fieldNumber(id, label, value, max) {
  const tag=make('label',label); tag.className='field';
  const input=make('input'); input.id=id; input.type='number'; input.required=true; input.min=1; input.max=max; input.step=1; input.value=value;
  tag.append(input); return tag;
}
function buildTiming(rule,index,kind) {
  const duration=kind==='Duration', key=duration?'duration':'interval', prefix='t'+index+'-';
  const box=make('fieldset'); box.append(make('legend',kind+' (seconds)'));
  const toggle=make('input'); toggle.type='checkbox'; toggle.id=prefix+'random'+kind; toggle.checked=rule['random'+kind];
  const label=make('label'); label.className='check'; label.append(toggle,document.createTextNode('Random '+key)); box.append(label);
  const fixed=fieldNumber(prefix+key+'Sec','Fixed',rule[key+'Sec'],duration?86400:604800);
  const pair=make('div'); pair.className='pair';
  for(const side of ['Min','Max']) pair.append(fieldNumber(prefix+key+side+'Sec',side,rule[key+side+'Sec'],duration?86400:604800));
  function activate() {
    fixed.hidden=toggle.checked; pair.hidden=!toggle.checked;
    fixed.querySelector('input').disabled=toggle.checked;
    pair.querySelectorAll('input').forEach(el=>{el.disabled=!toggle.checked;});
  }
  toggle.addEventListener('change',activate); activate(); box.append(fixed,pair); return box;
}
function buildPlaybackRow(name,frame,show) {
  const row=make('div'); row.className='playback-row';
  if(frame===0){
    const title=make('div',name); title.className='clock-row-name'; row.append(title);
  } else {
    const detail=make('details'), body=make('div'), index=frame-1;
    detail.className='timing'; body.className='timingcols';
    body.append(buildTiming(show.demos[index],index,'Interval'),buildTiming(show.demos[index],index,'Duration'));
    detail.append(make('summary',name),body); row.append(detail);
  }
  const label=make('label'), box=make('input');
  label.className='hold check'; box.type='checkbox'; box.name='hold'; box.value=frame;
  box.checked=show.forceFrame===frame; box.setAttribute('aria-label','Hold '+name+' continuously');
  box.addEventListener('change',()=>{
    if(box.checked) for(const other of document.querySelectorAll('input[name=hold]')) if(other!==box) other.checked=false;
  });
  label.append(box,make('span','Hold continuously')); row.append(label); return row;
}
function heldFrame() {
  const choice=$('timings').querySelector('input[name=hold]:checked');
  return choice ? Number(choice.value) : -1;
}
function showHoldTargets() {
  const frame=heldFrame(), message=$('holdStatus'); message.hidden=frame<0;
  if(frame<0) return;
  const targets=[];
  for(let i=0;i<(config.role==='master'?6:1);i++) if($('scene'+i+'-'+frame).checked) targets.push(config.role==='master'?slots[i]:'this panel');
  message.textContent=targets.length ? scenes[frame]+' will stay on '+targets.join(', ')+'.' : 'Select a display in the '+scenes[frame]+' row to hold it there.';
}
function buildTickers(key,items) {
  const section=$(key), group=key==='marketTickers'?'Market':'Crypto';
  const table=make('table'), head=table.createTHead().insertRow(), body=table.createTBody();
  table.setAttribute('aria-label',group+' tickers');
  for(const text of ['Lookup symbol','Display name','Enabled']){
    const heading=make('th',text); heading.scope='col'; head.append(heading);
  }
  items.forEach((item,index)=>{
    const name=group+' symbol '+(index+1), id=key+index;
    const row=body.insertRow(), input=make('input'), alias=make('input'), check=make('input');
    input.id=id; input.type='text'; input.value=item.symbol; input.maxLength=16;
    input.placeholder='Symbol '+(index+1); input.autocomplete='off'; input.spellcheck=false; input.autocapitalize='characters';
    input.setAttribute('aria-label',name);
    alias.id=id+'Name'; alias.type='text'; alias.maxLength=24; alias.value=item.displayName||'';
    alias.autocomplete='off'; alias.placeholder='Optional'; alias.setAttribute('aria-label',group+' display name '+(index+1));
    check.id=id+'Enabled'; check.type='checkbox'; check.checked=item.enabled; check.setAttribute('aria-label','Enable '+name);
    for(const control of [input,alias,check]) row.insertCell().append(control);
  });
  section.replaceChildren(table);
}
function buildProgram() {
  const s=savedShow, master=config.role==='master';
  $('program').hidden=config.role==='slave'; $('sourceWrap').hidden=!master; $('fontWrap').hidden=!master;
  if(config.role==='slave') return;
  $('timezone').value=s.timezone; $('font').value=s.font; $('source').value=s.slaveNtp?'ntp':'master'; $('galleryUrl').value=s.galleryUrl||'';
  $('format12').checked=s.hour12; $('format24').checked=!s.hour12; $('weatherLocation').value=s.weatherLocation;
  for(const key of ['marketTickers','cryptoTickers']) buildTickers(key,s[key]);
  $('minDurationSec').value=s.minDurationSec; $('maxDurationSec').value=s.maxDurationSec;
  $('matrixHelp').textContent=(master?'H, M and S mark the hour, minute and second digits. ':'')+'Check Clock to show the time between demos. Leave it clear for a blank screen between demos.';
  const labels=master?['H1','H2','M1','M2','S1','S2']:['Panel'];
  const head=make('tr'); head.append(make('th','Scene'));
  labels.forEach((label,i)=>{const th=make('th',label); th.scope='col'; th.title=master?slots[i]:'This panel'; head.append(th);});
  $('matrixHead').replaceChildren(head); $('matrixBody').replaceChildren();
  scenes.forEach((scene,bit)=>{
    const row=make('tr'), th=make('th',scene); th.scope='row'; row.append(th);
    labels.forEach((_,i)=>{ const cell=make('td'),label=make('label'),input=make('input'); input.type='checkbox';
      input.id='scene'+i+'-'+bit; input.checked=Boolean(s.masks[i]&(1<<bit));
      input.setAttribute('aria-label',scene+' on '+(master?slots[i]:'this panel')); label.append(input); cell.append(label); row.append(cell);});
    if(master && groupFrames.includes(bit)){
      const button=make('button'), boxes=Array.from(row.querySelectorAll('input'));
      button.type='button'; button.className='subtle groupSelect';
      function syncButton(){
        button.textContent=boxes.every(box=>box.checked)?'Clear all six':'Select all six';
        button.setAttribute('aria-label',button.textContent+' for '+scene);
      }
      button.onclick=()=>{
        const enable=boxes.some(box=>!box.checked);
        boxes.forEach(box=>{box.checked=enable;}); syncButton(); scheduleShow();
      };
      row.addEventListener('change',syncButton); syncButton(); th.append(button);
    }
    $('matrixBody').append(row);
  });
  $('timings').replaceChildren(...scenes.map((scene,frame)=>buildPlaybackRow(scene,frame,s)));
  showHoldTargets();
}
function collectShow() {
  const s=JSON.parse(JSON.stringify(savedShow));
  const number=(id)=>$(id).valueAsNumber;
  for(const el of $('showForm').querySelectorAll('input')) el.setCustomValidity('');
  s.timezone=$('timezone').value.trim(); if(!s.timezone) $('timezone').setCustomValidity('Enter a POSIX time zone.');
  s.font=Number($('font').value); s.slaveNtp=$('source').value==='ntp';
  s.hour12=$('format12').checked; s.forceFrame=heldFrame(); s.weatherLocation=$('weatherLocation').value.trim();
  if(!s.weatherLocation || new TextEncoder().encode(s.weatherLocation).length>80)
    $('weatherLocation').setCustomValidity('Enter a location up to 80 bytes long.');
  for(const key of ['marketTickers','cryptoTickers']) {
    const allowed=key==='marketTickers'?/^[A-Z0-9^=.\-]+$/:/^[A-Z0-9]+$/;
    s[key]=s[key].map((_,i)=>{
      const el=$(key+i), symbol=el.value.trim().toUpperCase(), enabled=$(key+i+'Enabled').checked;
      const alias=$(key+i+'Name'), displayName=alias.value;
      if(symbol && !allowed.test(symbol)) el.setCustomValidity(key==='marketTickers'?'Use letters, numbers or ^ = . - in a market symbol.':'Use letters and numbers in a crypto symbol.');
      if(enabled && !symbol) el.setCustomValidity('Enter a symbol or clear Enable.');
      if(!/^[ -~]{0,24}$/.test(displayName)) alias.setCustomValidity('Use up to 24 printable ASCII characters for the display name.');
      return {symbol,enabled,displayName};
    });
  }
  s.galleryUrl=$('galleryUrl').value.trim();
  if(s.galleryUrl){try{const u=new URL(s.galleryUrl); if(!['http:','https:'].includes(u.protocol)||u.username||u.password||u.pathname!=='/'||u.search||u.hash) throw Error();}
    catch{ $('galleryUrl').setCustomValidity('Enter an HTTP or HTTPS origin without a path.');}}
  for(const key of ['minDurationSec','maxDurationSec']) s[key]=number(key);
  if(s.minDurationSec>s.maxDurationSec) $('maxDurationSec').setCustomValidity('Maximum must be at least the minimum.');
  for(let i=0; i<(config.role==='master'?6:1); i++) {
    let mask=0; scenes.forEach((_,bit)=>{if($('scene'+i+'-'+bit).checked) mask|=1<<bit;}); s.masks[i]=mask;
  }
  s.demos.forEach((rule,i)=>{
    for(const kind of ['Interval','Duration']){
      const key=kind.toLowerCase(),p='t'+i+'-';
      rule['random'+kind]=$(p+'random'+kind).checked;
      const fixed=number(p+key+'Sec'), min=number(p+key+'MinSec'), max=number(p+key+'MaxSec');
      const limit=kind==='Duration'?86400:604800;
      const allowed=n=>Number.isInteger(n) && n>=1 && n<=limit;
      if(allowed(fixed)) rule[key+'Sec']=fixed;
      if(allowed(min) && allowed(max) && min<=max){
        rule[key+'MinSec']=min; rule[key+'MaxSec']=max;
      } else if(rule['random'+kind] && min>max) $(p+key+'MaxSec').setCustomValidity('Maximum must be at least the minimum.');
    }
  });
  const bad=$('showForm').querySelector('input:invalid');
  if(bad){ const details=bad.closest('details'); if(details) details.open=true; bad.reportValidity(); throw Error(bad.validationMessage); }
  return s;
}
function scheduleShow() {
  showHoldTargets();
  revision++; wantsSave=true; $('retryShow').hidden=true; clearTimeout(saveTimer);
  message('programMsg','Saving…'); saveTimer=setTimeout(flushShow,160);
}
function flushShow() {
  clearTimeout(saveTimer); if(!wantsSave || $('program').hidden) return;
  let show; try { show=collectShow(); } catch(e){ message('programMsg',e.message,'error'); return; }
  wantsSave=false; const ticket=revision;
  serial(async()=>{
    try { await api('config',{show}); savedShow=show; if(ticket===revision) message('programMsg','Program saved','saved'); }
    catch(e){ if(ticket===revision){ wantsSave=true; message('programMsg',e.message,'error'); $('retryShow').hidden=false; } }
  });
}
async function saveUnit(event) {
  event.preventDefault(); if($('unitFields').disabled)return;
  const role=$('role').value, ssid=$('ssid').value, patch={role,ssid};
  if(role==='master') patch.slaveIps=Array.from({length:5},(_,i)=>$('peer'+i).value.trim());
  if(role==='slave') patch.masterIp=$('masterIp').value.trim();
  for(const el of [ ...(role==='master'?Array.from({length:5},(_,i)=>$('peer'+i)):[]),...(role==='slave'?[$('masterIp')]:[]) ]) {
    if(!validateIPv4(el.value.trim())){ el.setCustomValidity('Enter an IPv4 address or leave empty.'); el.reportValidity(); return; }
  }
  if($('clearPassword').checked || $('password').value) patch.password=$('clearPassword').checked?'':$('password').value;
  if($('clearOta').checked || $('otaPassword').value) patch.otaPassword=$('clearOta').checked?'':$('otaPassword').value;
  flushShow();
  $('unitFields').disabled=true; $('showFields').disabled=true; message('unitMsg','Saving…');
  try {
    await serial(()=>api('config',patch));
    const oldRole=config.role, wifiChanged=ssid!==config.ssid || 'password' in patch;
    if('password' in patch){config.hasPassword=Boolean(patch.password); delete patch.password;}
    if('otaPassword' in patch){config.hasOtaPassword=Boolean(patch.otaPassword); delete patch.otaPassword;}
    Object.assign(config,patch); secretState();
    if(oldRole!==role){wantsSave=false; $('retryShow').hidden=true; message('programMsg','Changes save automatically'); buildProgram();}
    message('unitMsg',wifiChanged?'Saved. Reconnect at the address shown on the panel.':'Unit settings saved','saved');
  } catch(e){ message('unitMsg',e.message,'error'); }
  finally { $('unitFields').disabled=false; $('showFields').disabled=false; }
}
function facts(data) {
  const info=[['Device ID',data.id],['Mode',roleNames[data.role]],['IP address',data.ip],['Network',data.network],['Internet',data.internet],['Active scene',data.scene],['OTA host',data.otaHost]];
  if(data.role!=='standalone') info.splice(2,0,['Array position',data.slot?'Digit '+data.slot+' of 6':'Awaiting assignment']);
  if(data.role==='slave') info.push(['Master link',data.masterOnline?'Online':'Awaiting master']);
  if(data.galleryStatus) info.push(['Gallery feed',data.galleryStatus]);
  if(data.ap===true) info.push(['Wi-Fi mode','Setup access point']);
  displayFacts('facts',info);
}
function displayFacts(id,info) {
  const list=[]; for(const [name,value] of info){const div=make('div'); div.append(make('dt',name),make('dd',value||'-')); list.push(div);} $(id).replaceChildren(...list);
}
function memoryFacts(memory) {
  $('memoryPanel').hidden=!memory;
  if(!memory) return;
  const size=n=>{
    if(!Number.isFinite(n)||n<0) return 'Unavailable';
    if(n>=1048576) return (n/1048576).toFixed(2)+' MiB';
    if(n>=1024) return (n/1024).toFixed(1)+' KiB';
    return n+' B';
  };
  const {imageBytes,otaSlotBytes,freeInternalBytes,largestInternalBlockBytes,freePsramBytes,totalPsramBytes}=memory;
  const room=imageBytes>0 && otaSlotBytes>0 ? Math.max(0,otaSlotBytes-imageBytes) : undefined;
  displayFacts('memoryFacts',[
    ['Firmware image',size(imageBytes)],['OTA slot capacity',size(otaSlotBytes)],['Room for firmware growth',size(room)],
    ['Internal RAM free',size(freeInternalBytes)],['Largest free internal block',size(largestInternalBlockBytes)],
    ['PSRAM free / total',size(freePsramBytes)+' / '+size(totalPsramBytes)]
  ]);
}
function updateStatus(data) {
  $('time').textContent=data.time||'--:--:--'; $('firmware').textContent=data.version?'Firmware '+data.version:'';
  $('live').className='meta online'; $('live').lastElementChild.textContent='Live'; facts(data); memoryFacts(data.memory);
  $('configWarning').textContent=data.warning||''; $('configWarning').hidden=!data.warning;
  $('peersCard').hidden=data.role!=='master';
  if(data.role==='master'){ const list=[];
    for(const peer of (data.peers||[])){ const row=make('div'); row.className='peer';
      row.append(make('span','Digit '+peer.slot+' · '+(slots[peer.slot-1]||'')));
      if(peer.ip && validateIPv4(peer.ip)){const a=make('a',peer.ip); a.href='http://'+peer.ip+'/'; row.append(a);}
      const status=make('span',peer.ip?(peer.online?(peer.synced?'Applied':'Applying…'):'Waiting'):'Unassigned'); status.className=peer.online && peer.synced?'good':'pill'; row.append(status); list.push(row);
    } $('peerList').replaceChildren(...list);
  }
}
async function pollStatus() {
  try {updateStatus(await api('status'));}
  catch(e){$('live').className='meta offline'; $('live').lastElementChild.textContent='Disconnected · last reading';}
  finally {setTimeout(pollStatus,2200);}
}
async function loadConfig() {
  $('retryLoad').disabled=true;
  try {config=await api('config'); savedShow=config.show; fillUnit(); buildProgram(); $('loadError').hidden=true; $('unitCard').hidden=false;}
  catch(e){$('loadMessage').textContent='Could not load settings. '+e.message; $('loadError').hidden=false;}
  finally {$('retryLoad').disabled=false;}
}
fonts.forEach((font,i)=>{const opt=make('option',font);opt.value=i;$('font').append(opt);});
$('role').onchange=updateRoles;
$('unit').addEventListener('input',e=>{if(typeof e.target.setCustomValidity==='function') e.target.setCustomValidity('');});
for(const [check,id] of [['clearPassword','password'],['clearOta','otaPassword']]) $(check).onchange=()=>{$(id).disabled=$(check).checked;};
$('unit').onsubmit=saveUnit; $('showForm').onsubmit=e=>{e.preventDefault();scheduleShow();};
$('showForm').addEventListener('change',scheduleShow); $('retryShow').onclick=scheduleShow; $('retryLoad').onclick=loadConfig;
loadConfig(); pollStatus();
</script></body></html>)VFDHTML";
