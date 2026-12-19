// The parts of the web page that are the server's own: the Status tab, the Device card of the System tab and the script of them. The rest of the page (styles, header,
// Wi-Fi tab, Maintenance card, the common script) is in esp-device-kit (web_page.h there).
#pragma once
#ifdef ARDUINO
#include <Arduino.h>
#endif

#include "web_page.h"

static const char kServerNav[] PROGMEM = R"HTML(<button data-t="status" class="on">Status</button>)HTML";

static const char kServerSections[] PROGMEM = R"HTML(<section id="status" class="on">
 <div class="card"><h2>Input</h2><div id="inp"><small>The input is not built yet.</small></div></div>
 <div class="card"><h2>Device</h2><div id="dev"></div></div>
 <div class="card"><h2>Log</h2><pre id="log" style="margin:0;white-space:pre-wrap;font-size:12px;color:var(--mut)"></pre></div>
</section>
)HTML";

static const char kServerDeviceCard[] PROGMEM = R"HTML( <div class="card"><h2>Device</h2>
  <div class="row"><label for="deviceName">Name</label><input id="deviceName" type="text" maxlength="32"></div>
  <div class="row"><label for="webPassword">Web password</label><input id="webPassword" type="password" maxlength="64" placeholder="unchanged" autocomplete="new-password"></div>
  <small>The user name is <b>admin</b>. Leave the field empty to keep the password; type a new one and save to change it; to remove it, use the button below.</small>
  <div class="row"><label></label><button class="b" id="dsave">Save</button><button class="b alt" id="dclear">Remove password</button></div>
  <div class="msg" id="dmsg"></div>
  <small>A new name applies after a restart.</small></div>
)HTML";

static const char kServerScript[] PROGMEM = R"HTML(let S={};
function fill(s){S=s;['deviceName'].forEach(k=>{const e=$(k);if(e&&document.activeElement!==e)e.value=s[k]});$('title').textContent=s.deviceName}
$('dsave').onclick=async()=>{const p={deviceName:$('deviceName').value};if($('webPassword').value)p.webPassword=$('webPassword').value;const r=await jpost('/api/settings',p);if(r.ok){msg('dmsg',r.data.needsRestart?'Saved. Restart for the new name.':'Saved','ok');$('webPassword').value='';fill(r.data.settings);if(p.webPassword)setTimeout(()=>location.reload(),800)}else msg('dmsg',r.data.error||'Not saved','err')};
$('dclear').onclick=async()=>{const r=await jpost('/api/settings',{webPassword:''});msg('dmsg',r.ok?'The web UI is open now':(r.data.error||'Not saved'),r.ok?'ok':'err');if(r.ok)fill(r.data.settings)};
async function status(){try{const s=await jget('/api/status');
 $('dot').className='dot ok';$('connText').textContent='running';
 kv('dev',[['Name',s.name],['Firmware',s.fw],['Network',s.wifi.ssid?s.wifi.ssid+' ('+s.wifi.rssi+' dBm)':(s.wifi.ap?'setup network '+s.wifi.ap:'–')],['Access point',s.wifi.bssid||'–'],['Address',s.wifi.ip],['Host name',s.wifi.host+'.local'],['Free memory',s.heap+' bytes'],['Free PSRAM',s.psram+' bytes'],['Uptime',Math.floor(s.uptime/60)+' min']]);
 $('log').textContent=(s.log||[]).slice().reverse().join('\n');
 $('wnow').textContent=s.wifi.ssid?'Connected to '+s.wifi.ssid:(s.wifi.ap?'Not connected. Setup network: '+s.wifi.ap:'Not connected');$('hostline').textContent=s.wifi.host+'.local'}catch(e){$('connText').textContent='no answer'}}
jget('/api/settings').then(fill);status();setInterval(status,2000);
)HTML";

static const kit::PageParts kServerPage = {"ESP Multiroom Server", kServerNav, kServerSections, kServerDeviceCard, kServerScript};
