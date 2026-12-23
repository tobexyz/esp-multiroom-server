// The parts of the web page that are the server's own: the Status tab, the Device card of the System tab and the script of them. The rest of the page (styles, header,
// Wi-Fi tab, Maintenance card, the common script) is in esp-device-kit (web_page.h there).
#pragma once
#ifdef ARDUINO
#include <Arduino.h>
#endif

#include "web_page.h"

static const char kServerNav[] PROGMEM = R"HTML(<button data-t="status" class="on">Status</button><button data-t="stream">Stream</button><button data-t="audio">Audio</button><button data-t="pairing">Pairing</button>)HTML";

static const char kServerSections[] PROGMEM = R"HTML(<section id="status" class="on">
 <div class="msg err" id="nopw" style="display:none"></div>
 <div class="card"><h2>Input</h2><div id="inp"></div></div>
 <div class="card"><h2>DLNA renderer</h2><div id="dl"></div></div>
 <div class="card"><h2>Players</h2><div id="pl"></div></div>
 <div class="card"><h2>Speaker of this device</h2><div id="aud"></div></div>
 <div class="card"><h2>Device</h2><div id="dev"></div></div>
 <div class="card"><h2>Log</h2><pre id="log" style="margin:0;white-space:pre-wrap;font-size:12px;color:var(--mut)"></pre></div>
</section>
<section id="stream">
 <div class="card"><h2>Input</h2>
  <div class="row"><label for="url">Address</label><input id="url" type="text" maxlength="300" autocapitalize="off" autocomplete="off" placeholder="http://radio.example.com:8000/stream.wav"></div>
  <div class="row"><label></label><button class="b" id="play">Save and play</button><button class="b alt" id="stop">Stop</button></div>
  <div class="msg" id="imsg"></div>
  <div class="row"><label for="flac">FLAC to players that take it</label><input id="flac" type="checkbox"></div>
  <div class="row"><label for="viz">Visualizer for displays</label><input id="viz" type="checkbox"></div>
  <small>The analysis of the audio for the displays (the music visualizer, the colours and bars of the phone) takes a large part of a core. Switch it off if the sound stops or the page hangs. Applies when a display connects again.</small>
  <div class="row"><label for="autoplay">Play again after a restart</label><input id="autoplay" type="checkbox"></div>
  <div class="row"><label for="bufferMs">Buffer at the players (ms)</label><input id="bufferMs" type="number" min="200" max="3000" step="100"></div>
  <small>How far ahead of the sound the audio is sent to the players, and how long after the start it begins. A longer buffer hides stalls of the Wi-Fi (a speaker that stutters), a shorter one starts sooner. Applies after a restart.</small>
  <div class="row"><label for="httpsInsecure">Do not check https</label><input id="httpsInsecure" type="checkbox"></div>
  <small>For https addresses the certificate of the server is checked against the usual list of roots. Tick this only for a server that has a certificate of its own (and you trust).</small>
  <small>An http:// or https:// address of an MP3 or AAC stream (internet radio), of a playlist (.m3u or .pls) that names one, of a WAV or FLAC stream or of raw PCM (audio/L16). Other sample rates are converted to 44.1 or 48 kHz, mono is played on both channels. HLS (segments of AAC) and Ogg are not supported.</small></div>
 <div class="card"><h2>Stations</h2>
  <div id="stl"></div>
  <div class="row"><label for="stname">Name</label><input id="stname" type="text" maxlength="48" autocomplete="off" placeholder="NDR 2"></div>
  <div class="row"><label></label><button class="b alt" id="stsave">Save the address above as a station</button></div>
  <div class="msg" id="stmsg"></div>
  <div class="row"><label for="rbq">Search stations</label><input id="rbq" type="text" maxlength="48" autocomplete="off" placeholder="name of a station"></div>
  <div class="row"><label for="rbplay">Only what this device plays</label><input id="rbplay" type="checkbox" checked></div>
  <div class="row"><label></label><button class="b alt" id="rbgo">Search</button></div>
  <div id="rbl"></div>
  <div class="msg" id="rbmsg"></div>
  <small>The search asks the open directory radio-browser.info <b>from this browser</b> (the device is not involved, and it needs no internet for it); the browser needs internet. This device plays MP3, AAC (also HE-AAC, but a HE-AAC v2 station only in mono) and FLAC; Ogg (Vorbis, Opus) and HLS stations are not played.</small>
  <small>Radio stations that you use: <b>Play</b> sets the address and starts it. Up to 20; the same address is saved once. Save the address from the Input card above under the name that you type here.</small></div>
 <div class="card"><h2>Volume and delay of each player</h2>
  <div id="pctl"></div>
  <small>The volume and the mute of one player (the group volume of a controller moves them all). The output delay shifts one player against the others (for a player that sounds early or late); <b>Own</b> leaves the delay that the player has itself.</small></div>
 <div class="card"><h2>Players</h2>
  <div id="plist"></div>
  <div class="row"><button class="b alt" id="rescan">Search again</button></div>
  <div class="msg" id="pmsg"></div>
  <small>Tick the players that play together. They are found when they announce themselves on the network (Sendspin players).</small></div>
</section>
<section id="pairing">
 <div class="card"><h2>Clients</h2><div id="cl"></div>
  <small>The players and controllers that are connected to this server. A client that does not take unpaired servers (YAACC does not, by default) waits here: enter its token below. A client that
  takes unpaired servers but is not yours yet waits for your approval.</small></div>
 <div class="card"><h2>Pair with a token</h2>
  <div class="row"><label for="ptoken">Token</label><input id="ptoken" type="text" maxlength="160" placeholder="SP:0..." autocapitalize="off" autocomplete="off"></div>
  <div class="row"><label></label><button class="b" id="ptok">Pair</button></div>
  <div class="msg" id="ptmsg"></div>
  <small>The token of a speaker or a visualizer is on its web page (System tab, Pairing card); that of YAACC is in its Sendspin settings. It identifies the device, so it can be entered before or after the device connects.
  Pairing makes both sides keep a shared secret: nobody else can pretend to be this server or this device.</small></div>
 <div class="card"><h2>Pair with a code</h2>
  <div class="row"><label for="pcid">Device</label><select id="pcid"></select><button class="b alt" id="pcstart">Start</button></div>
  <div class="row"><label for="pcode">Code</label><input id="pcode" type="text" inputmode="numeric" maxlength="12" placeholder="1234-5678" autocomplete="off"><button class="b" id="pcsend">Enter</button></div>
  <div class="msg" id="pcmsg"></div>
  <small>For a device that shows a pairing code on its web page (the speaker and the visualizer: System tab, Pairing card). Press Start, then open the device's pairing window with its BOOT button
  (hold it for two seconds), then type the 8 digits here. Only type a code that you read on the page of the device itself. Both sides prove to each other that they know the code; nothing of it crosses the network.</small></div>
 <div class="card"><h2>Paired</h2><div id="recs"></div></div>
</section>
<section id="audio">
 <div class="card"><h2>Speaker of this device</h2>
  <div class="row"><label for="output">Output</label><select id="output"><option value="headphone">Headphones (3.5 mm jack)</option><option value="speaker">Loudspeakers (terminals)</option><option value="line">Line out (3.5 mm jack, fixed level)</option></select></div>
  <div class="row"><label for="volume">Volume</label><input id="volume" type="range" min="0" max="100"><output></output></div>
  <div class="row"><label for="muted">Mute</label><input id="muted" type="checkbox"></div>
  <div class="row"><label for="outputDelayMs">Output delay (ms)</label><input id="outputDelayMs" type="number" min="0" max="5000"></div>
  <small>This is the speaker of the board; tick <b>This device</b> in the list of players on the Stream tab to play on it. The delay is that of what is behind the DAC (an external amplifier or wireless speakers).</small>
 </div>
 <div class="card"><h2>Test tone</h2>
  <div class="row"><button class="b alt" id="tl">Left</button><button class="b alt" id="tb">Both</button><button class="b alt" id="tr">Right</button></div>
  <small>A 1 kHz tone for one and a half seconds. The left button must sound on the left.</small>
 </div>
 <div class="msg" id="amsg"></div>
</section>
)HTML";

static const char kServerDeviceCard[] PROGMEM = R"HTML( <div class="card"><h2>Device</h2>
  <div class="row"><label for="deviceName">Name</label><input id="deviceName" type="text" maxlength="32"></div>
  <div class="row"><label for="controller">Controllers</label><input id="controller" type="checkbox"></div>
  <small>Allow Sendspin controllers (YAACC and others) to play, stop and set the volume of the group. A change of this switch applies after a restart.</small>
  <div class="row"><label for="dlna">DLNA renderer</label><input id="dlna" type="checkbox"></div>
  <small>Show this device as a renderer to DLNA / UPnP control points (YAACC, BubbleUPnP, Kodi...): they can play an address on the group. UPnP has no password: anyone on the network can use it while this is on.</small>
  <div class="row"><label for="webPassword">Web password</label><input id="webPassword" type="password" maxlength="64" placeholder="unchanged" autocomplete="new-password"></div>
  <small>The user name is <b>admin</b>. Leave the field empty to keep the password; type a new one and save to change it; to remove it, use the button below.</small>
  <div class="row"><label></label><button class="b" id="dsave">Save</button><button class="b alt" id="dclear">Remove password</button></div>
  <div class="msg" id="dmsg"></div>
  <small>A new name applies after a restart.</small></div>
)HTML";

static const char kServerScript[] PROGMEM = R"HTML(let S={},plist='',timer=null,pend={};
const AF=['output','volume','muted','outputDelayMs'];
function fillAudio(s){AF.forEach(k=>{const e=$(k);if(!e||document.activeElement===e)return;if(e.type==='checkbox')e.checked=!!s[k];else e.value=s[k];const o=e.nextElementSibling;if(o&&o.tagName==='OUTPUT')o.textContent=s[k]})}
AF.forEach(k=>{const e=$(k);e.oninput=e.onchange=()=>{const v=e.type==='checkbox'?e.checked:(e.type==='range'||e.type==='number')?+e.value:e.value;const o=e.nextElementSibling;if(o&&o.tagName==='OUTPUT')o.textContent=v;pend[k]=v;clearTimeout(timer);timer=setTimeout(saveAudio,300)}});
async function saveAudio(){const p=pend;pend={};const r=await jpost('/api/settings',p);if(r.ok){msg('amsg','Saved','ok');fill(r.data.settings)}else msg('amsg',r.data.error||'Not saved','err')}
[['tl','left'],['tb','both'],['tr','right']].forEach(([id,channel])=>$(id).onclick=async()=>{const r=await jpost('/api/tone',{channel});msg('amsg',r.ok?'Playing the test tone':(r.data.error||'No tone'),r.ok?'ok':'err')});
function fillStations(s){const L=$('stl');if(!L)return;L.textContent='';const a=s.stations||[];if(!a.length){const d=document.createElement('div');d.className='msg';d.textContent='No stations saved yet.';L.appendChild(d);return}a.forEach((st,i)=>{const r=document.createElement('div');r.className='row';const l=document.createElement('label');l.textContent=(s.inputUrl===st.url?'\u25B6 ':'')+st.name;l.title=st.url;const p=document.createElement('button');p.className='b';p.textContent='Play';p.onclick=()=>playStation(st);const x=document.createElement('button');x.className='b alt';x.textContent='Remove';x.onclick=()=>removeStation(i);r.appendChild(l);r.appendChild(p);r.appendChild(x);L.appendChild(r)})}
async function setStations(list,ok){const w=await jpost('/api/settings',{stations:list});if(w.ok){fill(w.data.settings);if(ok)msg('stmsg',ok,'ok')}else msg('stmsg',w.data.error||'Not saved','err');return w.ok}
async function playStation(st){const w=await jpost('/api/settings',{inputUrl:st.url});if(!w.ok){msg('stmsg',w.data.error||'Not saved','err');return}fill(w.data.settings);$('url').value=st.url;const r=await jpost('/api/play');msg('stmsg',r.ok?'Starting '+st.name+'...':(r.data.error||'Cannot start'),r.ok?'ok':'err')}
async function removeStation(i){const a=(S.stations||[]).slice();a.splice(i,1);await setStations(a,'Removed')}
const RBHOSTS=['de1.api.radio-browser.info','nl1.api.radio-browser.info','at1.api.radio-browser.info'];let rbList=null;
async function rbGet(url){const c=new AbortController();const t=setTimeout(()=>c.abort(),8000);try{const r=await fetch(url,{signal:c.signal});if(!r.ok)throw new Error('HTTP '+r.status);return await r.json()}finally{clearTimeout(t)}}
async function rbHosts(){if(!rbList){let l=[];try{const a=await rbGet('https://all.api.radio-browser.info/json/servers');l=[...new Set((Array.isArray(a)?a:[]).map(x=>x&&x.name).filter(n=>typeof n==='string'&&/^[a-z0-9.-]+\.radio-browser\.info$/.test(n)))]}catch(e){}rbList=l.length?l:RBHOSTS.slice()}const a=rbList.slice();for(let i=a.length-1;i>0;i--){const j=Math.floor(Math.random()*(i+1));[a[i],a[j]]=[a[j],a[i]]}return a}
function cut48(t){return Array.from(String(t||'').trim()).slice(0,48).join('').trim()}
function rbMap(a){const seen=new Set(),out=[];for(const x of Array.isArray(a)?a:[]){if(!x)continue;const url=String(x.url_resolved||x.url||'');const name=cut48(x.name);if(!name||+x.hls===1||!/^https?:\/\/\S+$/i.test(url)||url.length>300||seen.has(url))continue;seen.add(url);out.push({name,url,codec:String(x.codec||''),bitrate:+x.bitrate||0,country:String(x.countrycode||'')})}return out}
const RBPLAYS=['MP3','AAC','AAC+','FLAC'];
async function rbSearch(q,only){const hosts=await rbHosts();const qs='name='+encodeURIComponent(q)+'&limit=100&hidebroken=true&order=votes&reverse=true';let last=null;for(const h of hosts){try{const l=rbMap(await rbGet('https://'+h+'/json/stations/search?'+qs));return (only?l.filter(x=>RBPLAYS.includes(x.codec.toUpperCase())):l).slice(0,30)}catch(e){last=e}}throw last||new Error('no server')}
function rbRender(list){const L=$('rbl');L.textContent='';list.forEach(st=>{const r=document.createElement('div');r.className='row';const l=document.createElement('label');l.textContent=st.name+' ('+[st.codec,st.bitrate?st.bitrate+' kbit/s':'',st.country,/^https:/i.test(st.url)?'https':''].filter(Boolean).join(', ')+')';l.title=st.url;const p=document.createElement('button');p.className='b';p.textContent='Play';p.onclick=()=>playStation(st);const v=document.createElement('button');v.className='b alt';v.textContent='Save';v.onclick=()=>saveStation(st);r.appendChild(l);r.appendChild(p);r.appendChild(v);L.appendChild(r)})}
async function saveStation(st){const a=(S.stations||[]).slice();const at=a.findIndex(x=>x.url===st.url);if(at>=0)a[at]={name:st.name,url:st.url};else{if(a.length>=20){msg('stmsg','20 stations are saved: remove one first','err');return}a.push({name:st.name,url:st.url})}await setStations(a,'Saved '+st.name)}
function fill(s){S=s;const np=$('nopw');if(np){np.style.display=s.hasPassword?'none':'';np.textContent='The web page of this device has no password: anyone on the network can change the settings and play. Set one in the System tab.'+(s.dlna!==false?' The DLNA renderer has no password in any case (UPnP has none): switch it off in the System tab if you do not want other devices to play through this one.':'')}const n=$('deviceName'),u=$('url'),c=$('controller');if(c)c.checked=!!s.controller;const dn=$('dlna');if(dn&&document.activeElement!==dn)dn.checked=s.dlna!==false;const ap=$('autoplay');if(ap&&document.activeElement!==ap)ap.checked=!!s.autoplay;const fl=$('flac');if(fl&&document.activeElement!==fl)fl.checked=s.flac!==false;const vz=$('viz');if(vz&&document.activeElement!==vz)vz.checked=s.visualizer!==false;const bm=$('bufferMs');if(bm&&document.activeElement!==bm)bm.value=s.bufferMs;const hi=$('httpsInsecure');if(hi&&document.activeElement!==hi)hi.checked=!!s.httpsInsecure;fillStations(s);fillAudio(s);if(n&&document.activeElement!==n)n.value=s.deviceName;if(u&&document.activeElement!==u)u.value=s.inputUrl||'';$('title').textContent=s.deviceName}
$('dsave').onclick=async()=>{const p={deviceName:$('deviceName').value,controller:$('controller').checked,dlna:$('dlna').checked};if($('webPassword').value)p.webPassword=$('webPassword').value;const r=await jpost('/api/settings',p);if(r.ok){msg('dmsg',r.data.needsRestart?'Saved. Restart for the new name.':'Saved','ok');$('webPassword').value='';fill(r.data.settings);if(p.webPassword)setTimeout(()=>location.reload(),800)}else msg('dmsg',r.data.error||'Not saved','err')};
$('dclear').onclick=async()=>{const r=await jpost('/api/settings',{webPassword:''});msg('dmsg',r.ok?'The web UI is open now':(r.data.error||'Not saved'),r.ok?'ok':'err');if(r.ok)fill(r.data.settings)};
$('bufferMs').onchange=async()=>{const w=await jpost('/api/settings',{bufferMs:+$('bufferMs').value});if(w.ok){fill(w.data.settings);msg('imsg','Saved. Restart the device for the new buffer.','ok')}else msg('imsg',w.data.error||'Not saved','err')};
$('viz').onchange=async()=>{const w=await jpost('/api/settings',{visualizer:$('viz').checked});if(w.ok)fill(w.data.settings);else msg('imsg',w.data.error||'Not saved','err')};
$('flac').onchange=async()=>{const w=await jpost('/api/settings',{flac:$('flac').checked});if(w.ok)fill(w.data.settings);else msg('imsg',w.data.error||'Not saved','err')};
$('autoplay').onchange=async()=>{const w=await jpost('/api/settings',{autoplay:$('autoplay').checked});if(w.ok)fill(w.data.settings);else msg('imsg',w.data.error||'Not saved','err')};
$('play').onclick=async()=>{const u=$('url').value.trim();const hv=$('httpsInsecure').checked;if(u!==(S.inputUrl||'')||hv!==!!S.httpsInsecure){const w=await jpost('/api/settings',{inputUrl:u,httpsInsecure:hv});if(!w.ok){msg('imsg',w.data.error||'Not saved','err');return}fill(w.data.settings)}const r=await jpost('/api/play');msg('imsg',r.ok?'Starting...':(r.data.error||'Cannot start'),r.ok?'ok':'err')};
$('stsave').onclick=async()=>{const u=$('url').value.trim(),n=cut48($('stname').value);if(!u||!n){msg('stmsg','Type the address above and a name here','err');return}const a=(S.stations||[]).slice();const at=a.findIndex(x=>x.url===u);if(at>=0)a[at]={name:n,url:u};else a.push({name:n,url:u});if(await setStations(a,'Saved')){$('stname').value=''}};
$('rbgo').onclick=async()=>{const q=$('rbq').value.trim();if(!q){msg('rbmsg','Type the name of a station','err');return}msg('rbmsg','Searching...','');$('rbl').textContent='';try{const l=await rbSearch(q,$('rbplay').checked);rbRender(l);msg('rbmsg',l.length?l.length+' stations':'No station found','ok')}catch(e){msg('rbmsg','Cannot reach the directory from this browser ('+((e&&e.message)||'error')+')','err')}};
$('rbq').onkeydown=e=>{if(e.key==='Enter')$('rbgo').onclick()};
$('stop').onclick=async()=>{await jpost('/api/stop');msg('imsg','Stopped','ok')};
$('rescan').onclick=async()=>{await jpost('/api/players/scan');msg('pmsg','Searching...','ok')};
async function chose(){const all=[...document.querySelectorAll('#plist input')].filter(c=>c.checked).map(c=>c.dataset.id);const ids=all.filter(i=>i!=='local');const r=await jpost('/api/settings',{players:ids,localOutput:all.includes('local')});msg('pmsg',r.ok?'Saved':(r.data.error||'Not saved'),r.ok?'ok':'err')}
function renderPlayers(list){const key=JSON.stringify(list.map(p=>[p.id,p.name,p.selected,p.found]));if(key===plist)return;plist=key;const box=$('plist');box.innerHTML='';if(!list.length){box.innerHTML='<div class="msg">No player found yet.</div>';return}
 list.forEach(p=>{const d=document.createElement('div');d.className='row';const c=document.createElement('input');c.type='checkbox';c.checked=p.selected;c.dataset.id=p.id;c.onchange=chose;const l=document.createElement('label');l.style.flex='1';l.style.color='inherit';l.textContent=' '+p.name+(p.found?'':(p.local?' (not ready)':' (not found)'));l.prepend(c);d.appendChild(l);box.appendChild(d)})}
let pvKey='';
function renderPlayerControls(list){const sel=list.filter(p=>p.selected&&!p.local&&p.connected);const key=JSON.stringify(sel.map(p=>[p.id,p.name,p.supportsVolume,p.supportsMute]));const box=$('pctl');
 if(key!==pvKey){pvKey=key;box.innerHTML='';if(!sel.length){box.innerHTML='<div class="msg">No player of the group is connected.</div>';return}
  sel.forEach(p=>{const d=document.createElement('div');d.className='k';d.dataset.id=p.id;const n=document.createElement('span');n.textContent=p.name;d.appendChild(n);
   if(p.supportsVolume){const v=document.createElement('input');v.type='range';v.min=0;v.max=100;v.className='pv';v.oninput=()=>{clearTimeout(v.t);v.t=setTimeout(()=>jpost('/api/player',{id:p.id,volume:+v.value}),200)};d.appendChild(v)}
   if(p.supportsMute){const m=document.createElement('input');m.type='checkbox';m.className='pm';m.title='Mute';m.onchange=()=>jpost('/api/player',{id:p.id,muted:m.checked});d.appendChild(m)}
   const dl=document.createElement('input');dl.type='number';dl.min=0;dl.max=5000;dl.step=10;dl.className='pd';dl.style.width='5em';dl.placeholder='own';d.appendChild(dl);
   const set=pairBtn('Set',async()=>{const r=await jpost('/api/player',{id:p.id,delayMs:dl.value===''?null:+dl.value});if(!r.ok)msg('pmsg',r.data.error||'Not set','err')});const own=pairBtn('Own',async()=>{dl.value='';await jpost('/api/player',{id:p.id,delayMs:null})});d.appendChild(set);d.appendChild(own);box.appendChild(d)})}
 sel.forEach(p=>{const d=box.querySelector('[data-id="'+p.id.replace(/"/g,'\\"')+'"]');if(!d)return;const v=d.querySelector('.pv'),m=d.querySelector('.pm'),dl=d.querySelector('.pd');
  if(v&&document.activeElement!==v&&p.volume>=0)v.value=p.volume;if(m&&document.activeElement!==m)m.checked=p.muted===1;if(dl&&document.activeElement!==dl)dl.value=p.delayMs>=0?p.delayMs:''})}
const HOLD={pairing_required:'does not take unpaired servers: pair it with its token or its code',approval_required:'waits for your approval',credential_mismatch:'has lost its pairing: pair it again with its token',pairing_failed:'pairing did not finish: try again'};
function pairBtn(label,fn,cls){const b=document.createElement('button');b.className='b '+(cls||'alt');b.textContent=label;b.onclick=fn;return b}
const CODE={wait_device:'Waiting for the device: hold its BOOT button for two seconds.',enter_code:'The device is ready: type its code.',running:'Checking the code…'};
function codeCard(list){const sel=$('pcid');const cand=list.filter(c=>c.offersCode);const key=JSON.stringify(cand.map(c=>[c.id,c.name]));if(sel.dataset.k!==key){const keep=sel.value;sel.dataset.k=key;sel.innerHTML='';cand.forEach(c=>{const o=document.createElement('option');o.value=c.id;o.textContent=(c.name||'device')+' ('+c.id.slice(0,8)+')';sel.appendChild(o)});if(keep)sel.value=keep}
 const c=cand.find(x=>x.id===sel.value);if(!cand.length){msg('pcmsg','No connected device offers pairing with a code.','')}else if(c&&c.codeState){msg('pcmsg',(CODE[c.codeState]||'')+(c.deviceMessage?' The device says: '+c.deviceMessage:''),'ok')}else{msg('pcmsg','Choose the device and press Start.','')}}
async function pairing(){try{const r=await jget('/api/pairing');const box=$('cl');box.innerHTML='';codeCard(r.clients);
 if(!r.clients.length)box.innerHTML='<div class="msg">No client is connected.</div>';
 r.clients.forEach(c=>{const d=document.createElement('div');d.className='k';const t=document.createElement('span');t.textContent=(c.name||'(connecting)')+(c.id?' ('+c.id.slice(0,8)+')':'')+', '+c.source+': '+(c.state==='active'?(c.paired?'paired, in use':'unpaired, in use'):c.state==='held'?(HOLD[c.hold]||'waiting'):c.state);d.appendChild(t);
  if(c.state==='held'&&c.hold==='approval_required')d.appendChild(pairBtn('Approve',async()=>{await jpost('/api/pairing/approve',{id:c.id});pairing()}));
  if(c.paired)d.appendChild(pairBtn('Unpair',async()=>{if(confirm('Unpair this client?')){await jpost('/api/pairing/unpair',{id:c.id});pairing()}}));box.appendChild(d)});
 const rb=$('recs');rb.innerHTML='';if(!r.records.length)rb.innerHTML='<div class="msg">Not paired with any client.</div>';
 r.records.forEach(x=>{const d=document.createElement('div');d.className='k';const t=document.createElement('span');t.textContent=(x.name||'Client')+' ('+x.id.slice(0,8)+')';d.appendChild(t);d.appendChild(pairBtn('Unpair',async()=>{if(confirm('Remove this pairing?')){await jpost('/api/pairing/unpair',{id:x.id});pairing()}}));rb.appendChild(d)})}catch(e){}}
$('pcstart').onclick=async()=>{if(!$('pcid').value)return;const r=await jpost('/api/pairing/code',{id:$('pcid').value});if(!r.ok)msg('pcmsg',r.data.error||'Not started','err');pairing()};
$('pcsend').onclick=async()=>{if(!$('pcid').value)return;const r=await jpost('/api/pairing/code',{id:$('pcid').value,code:$('pcode').value});if(r.ok){$('pcode').value='';pairing()}else msg('pcmsg',r.data.error||'Not accepted','err')};
$('ptok').onclick=async()=>{const t=$('ptoken').value.trim();if(!t){msg('ptmsg','Enter the token','err');return}const r=await jpost('/api/pairing/token',{token:t});msg('ptmsg',r.ok?'Token accepted. A client that is connected pairs now; others pair when they connect.':(r.data.error||'Not a token'),r.ok?'ok':'err');if(r.ok){$('ptoken').value='';pairing()}};
function kv2(id,rows){if(!rows.length){$(id).innerHTML='<div class="msg">-</div>';return}kv(id,rows)}
async function status(){try{const s=await jget('/api/status');const i=s.input;
 $('dot').className='dot'+(i.streaming?' ok':'');$('connText').textContent=i.streaming?'streaming':i.state;
 kv('inp',[['State',i.state+(i.error?' ('+i.error+')':'')],['Station',i.station||'-'],['Title',i.title||'-'],['Format',i.format||'-'],['Buffer',i.bufferMs+' ms'],['Chunks sent',i.chunks],['Stalls',i.stalls],['Reconnects',i.reconnects]]);
 {const d=s.dlna;kv('dl',d.enabled?[['State',d.announced?'announced on the network':'starting'],['Transport',d.state],['Track',d.title||'-'],['Subscribers',d.subscribers],['Actions handled',d.actions]].concat(d.error?[['Error',d.error]]:[]):[['State','off']])}
 kv2('pl',s.players.filter(p=>p.selected).map(p=>[p.name,(p.state||'-')+(p.codec&&p.state==='streaming'?' '+p.codec.toUpperCase():'')+(p.visualizer?(p.player?' and visualizer':' visualizer')+(p.state==='streaming'?', '+p.vizFrames+' frames'+(p.vizDropped?', '+p.vizDropped+' dropped':''):''):'')+(p.error&&p.state!=='streaming'?' ('+p.error+')':'')+(p.chunks?', '+p.chunks+' chunks':'')+(p.late?', '+p.late+' late':'')+(p.dropped?', '+p.dropped+' dropped':'')+(p.refused?', '+p.refused+' refused':'')]));
 renderPlayers(s.players);
 {const a=s.audio;kv('aud',[['Speaker',a.enabled?(a.playing?'in sync':'ready'):(a.ready?'switched off':(a.error||'the DAC is not ready'))],['Board',a.board],['Output',a.output],['Volume',a.muted?a.volume+' % (muted)':a.volume+' %'],['Sample rate',a.rate+' Hz'],['Queued',a.queuedMs+' ms'],['Error',(a.errorUs/1000).toFixed(2)+' ms'],['Corrections (added / dropped)',a.softInserted+' / '+a.softDropped],['Resynchronisations',a.resyncs],['Underruns',a.underruns],['Late frames dropped',a.lateDropped]])}
 kv('dev',[['Name',s.name],['Firmware',s.fw],['Network',s.wifi.ssid?s.wifi.ssid+' ('+s.wifi.rssi+' dBm)':(s.wifi.ap?'setup network '+s.wifi.ap:'-')],['Access point',s.wifi.bssid||'-'],['Address',s.wifi.ip],['Host name',s.wifi.host+'.local'],['Free memory',s.heap+' bytes'+(s.heapBlock!==undefined?' (largest block '+s.heapBlock+(s.heapMin!==undefined?', lowest since start '+s.heapMin:'')+')':'')],['Free PSRAM',s.psram+' bytes'],['CPU load (core 0 / core 1)',(s.cpu0>=0?s.cpu0+' % / '+s.cpu1+' %':'-')],['Controllers',s.controllers+' connected'],['Uptime',Math.floor(s.uptime/60)+' min']]);
 $('log').textContent=(s.log||[]).slice().reverse().join('\n');
 $('wnow').textContent=s.wifi.ssid?'Connected to '+s.wifi.ssid:(s.wifi.ap?'Not connected. Setup network: '+s.wifi.ap:'Not connected');$('hostline').textContent=s.wifi.host+'.local'}catch(e){$('connText').textContent='no answer'}}
jget('/api/settings').then(fill);status();pairing();setInterval(status,2000);setInterval(pairing,3000);
)HTML";

static const kit::PageParts kServerPage = {"ESP Multiroom Server", kServerNav, kServerSections, kServerDeviceCard, kServerScript};
