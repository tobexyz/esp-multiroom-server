// The parts of the web page that are the server's own: the Status tab, the Device card of the System tab and the script of them. The rest of the page (styles, header,
// Wi-Fi tab, Maintenance card, the common script) is in esp-device-kit (web_page.h there).
#pragma once
#ifdef ARDUINO
#include <Arduino.h>
#endif

#include "web_page.h"

static const char kServerNav[] PROGMEM = R"HTML(<button data-t="status" class="on">Status</button><button data-t="stream">Stream</button>)HTML";

static const char kServerSections[] PROGMEM = R"HTML(<section id="status" class="on">
 <div class="card"><h2>Input</h2><div id="inp"></div></div>
 <div class="card"><h2>Players</h2><div id="pl"></div></div>
 <div class="card"><h2>Device</h2><div id="dev"></div></div>
 <div class="card"><h2>Log</h2><pre id="log" style="margin:0;white-space:pre-wrap;font-size:12px;color:var(--mut)"></pre></div>
</section>
<section id="stream">
 <div class="card"><h2>Input</h2>
  <div class="row"><label for="url">Address</label><input id="url" type="text" maxlength="300" autocapitalize="off" autocomplete="off" placeholder="http://radio.example.com:8000/stream.wav"></div>
  <div class="row"><label></label><button class="b" id="play">Save and play</button><button class="b alt" id="stop">Stop</button></div>
  <div class="msg" id="imsg"></div>
  <small>An http:// address of an MP3 stream (internet radio), of a WAV stream or of raw PCM (audio/L16). 44.1 or 48 kHz; a mono MP3 is played on both channels. FLAC and https come later.</small></div>
 <div class="card"><h2>Players</h2>
  <div id="plist"></div>
  <div class="row"><button class="b alt" id="rescan">Search again</button></div>
  <div class="msg" id="pmsg"></div>
  <small>Tick the players that play together. They are found when they announce themselves on the network (Sendspin players).</small></div>
</section>
)HTML";

static const char kServerDeviceCard[] PROGMEM = R"HTML( <div class="card"><h2>Device</h2>
  <div class="row"><label for="deviceName">Name</label><input id="deviceName" type="text" maxlength="32"></div>
  <div class="row"><label for="controller">Controllers</label><input id="controller" type="checkbox"></div>
  <small>Allow Sendspin controllers (YAACC and others) to play, stop and set the volume of the group. A change of this switch applies after a restart.</small>
  <div class="row"><label for="webPassword">Web password</label><input id="webPassword" type="password" maxlength="64" placeholder="unchanged" autocomplete="new-password"></div>
  <small>The user name is <b>admin</b>. Leave the field empty to keep the password; type a new one and save to change it; to remove it, use the button below.</small>
  <div class="row"><label></label><button class="b" id="dsave">Save</button><button class="b alt" id="dclear">Remove password</button></div>
  <div class="msg" id="dmsg"></div>
  <small>A new name applies after a restart.</small></div>
)HTML";

static const char kServerScript[] PROGMEM = R"HTML(let S={},plist='';
function fill(s){S=s;const n=$('deviceName'),u=$('url'),c=$('controller');if(c)c.checked=!!s.controller;if(n&&document.activeElement!==n)n.value=s.deviceName;if(u&&document.activeElement!==u)u.value=s.inputUrl||'';$('title').textContent=s.deviceName}
$('dsave').onclick=async()=>{const p={deviceName:$('deviceName').value,controller:$('controller').checked};if($('webPassword').value)p.webPassword=$('webPassword').value;const r=await jpost('/api/settings',p);if(r.ok){msg('dmsg',r.data.needsRestart?'Saved. Restart for the new name.':'Saved','ok');$('webPassword').value='';fill(r.data.settings);if(p.webPassword)setTimeout(()=>location.reload(),800)}else msg('dmsg',r.data.error||'Not saved','err')};
$('dclear').onclick=async()=>{const r=await jpost('/api/settings',{webPassword:''});msg('dmsg',r.ok?'The web UI is open now':(r.data.error||'Not saved'),r.ok?'ok':'err');if(r.ok)fill(r.data.settings)};
$('play').onclick=async()=>{const u=$('url').value.trim();if(u!==(S.inputUrl||'')){const w=await jpost('/api/settings',{inputUrl:u});if(!w.ok){msg('imsg',w.data.error||'Not saved','err');return}fill(w.data.settings)}const r=await jpost('/api/play');msg('imsg',r.ok?'Starting...':(r.data.error||'Cannot start'),r.ok?'ok':'err')};
$('stop').onclick=async()=>{await jpost('/api/stop');msg('imsg','Stopped','ok')};
$('rescan').onclick=async()=>{await jpost('/api/players/scan');msg('pmsg','Searching...','ok')};
async function chose(){const ids=[...document.querySelectorAll('#plist input')].filter(c=>c.checked).map(c=>c.dataset.id);const r=await jpost('/api/settings',{players:ids});msg('pmsg',r.ok?'Saved':(r.data.error||'Not saved'),r.ok?'ok':'err')}
function renderPlayers(list){const key=JSON.stringify(list.map(p=>[p.id,p.name,p.selected,p.found]));if(key===plist)return;plist=key;const box=$('plist');box.innerHTML='';if(!list.length){box.innerHTML='<div class="msg">No player found yet.</div>';return}
 list.forEach(p=>{const d=document.createElement('div');d.className='row';const c=document.createElement('input');c.type='checkbox';c.checked=p.selected;c.dataset.id=p.id;c.onchange=chose;const l=document.createElement('label');l.style.flex='1';l.style.color='inherit';l.textContent=' '+p.name+(p.found?'':' (not found)');l.prepend(c);d.appendChild(l);box.appendChild(d)})}
function kv2(id,rows){if(!rows.length){$(id).innerHTML='<div class="msg">-</div>';return}kv(id,rows)}
async function status(){try{const s=await jget('/api/status');const i=s.input;
 $('dot').className='dot'+(i.streaming?' ok':'');$('connText').textContent=i.streaming?'streaming':i.state;
 kv('inp',[['State',i.state+(i.error?' ('+i.error+')':'')],['Station',i.station||'-'],['Title',i.title||'-'],['Format',i.format||'-'],['Buffer',i.bufferMs+' ms'],['Chunks sent',i.chunks],['Stalls',i.stalls],['Reconnects',i.reconnects]]);
 kv2('pl',s.players.filter(p=>p.selected).map(p=>[p.name,(p.state||'-')+(p.error&&p.state!=='streaming'?' ('+p.error+')':'')+(p.chunks?', '+p.chunks+' chunks':'')+(p.late?', '+p.late+' late':'')+(p.dropped?', '+p.dropped+' dropped':'')+(p.refused?', '+p.refused+' refused':'')]));
 renderPlayers(s.players);
 kv('dev',[['Name',s.name],['Firmware',s.fw],['Network',s.wifi.ssid?s.wifi.ssid+' ('+s.wifi.rssi+' dBm)':(s.wifi.ap?'setup network '+s.wifi.ap:'-')],['Access point',s.wifi.bssid||'-'],['Address',s.wifi.ip],['Host name',s.wifi.host+'.local'],['Free memory',s.heap+' bytes'],['Free PSRAM',s.psram+' bytes'],['Controllers',s.controllers+' connected'],['Uptime',Math.floor(s.uptime/60)+' min']]);
 $('log').textContent=(s.log||[]).slice().reverse().join('\n');
 $('wnow').textContent=s.wifi.ssid?'Connected to '+s.wifi.ssid:(s.wifi.ap?'Not connected. Setup network: '+s.wifi.ap:'Not connected');$('hostline').textContent=s.wifi.host+'.local'}catch(e){$('connText').textContent='no answer'}}
jget('/api/settings').then(fill);status();setInterval(status,2000);
)HTML";

static const kit::PageParts kServerPage = {"ESP Multiroom Server", kServerNav, kServerSections, kServerDeviceCard, kServerScript};
