// A smoke test of the stations in the script of the web page, without a browser: the script is taken from src/server_page.h, the helpers of esp-device-kit's common script
// ($, api, jget, jpost, msg) are written here in short, the document and fetch are stubs. Checks that the list is drawn as text (a name with markup stays text), that saving
// adds or renames by the address, that a missing name is refused, that Play sets the address and then starts, and that Remove takes one out.
//   node tools/page_smoke.js
const fs = require('fs'), vm = require('vm'), assert = require('assert');
const header = fs.readFileSync(__dirname + '/../src/server_page.h', 'utf8');
const m = /static const char kServerScript\[\] PROGMEM = R"HTML\(([\s\S]*?)\)HTML";/.exec(header);
assert(m, 'the script of the page was not found in server_page.h');
const prelude = `const $=id=>document.getElementById(id);
async function api(p,o){return fetch(p,o)}
async function jget(p){const r=await api(p);return await r.json()}
async function jpost(p,b){const r=await api(p,{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(b||{})});let d={};try{d=await r.json()}catch(e){}return {ok:r.ok,data:d}}
function msg(id,t,c){const e=$(id);e.textContent=t;e.className='msg '+(c||'')}
function kv(id,rows){}
`;
function el(id) {
  return { id, children: [], style: {}, className: '', _text: '', value: '', checked: false, dataset: {}, classList: { add() {}, remove() {}, toggle() {} },
    appendChild(c) { this.children.push(c); return c; }, querySelectorAll() { return []; }, setAttribute() {}, addEventListener() {},
    set textContent(v) { this._text = String(v); if (v === '') this.children = []; }, get textContent() { return this._text; },
    set innerHTML(v) { this._html = v; }, get innerHTML() { return this._html || ''; } };
}
const els = {};
const doc = { getElementById: id => els[id] || (els[id] = el(id)), createElement: t => el(t), querySelectorAll: () => [], body: el('body'), addEventListener() {} };
const calls = [];
const settings = { inputUrl: '', stations: [] };
const directory = { servers: [{ ip: '1.1.1.1', name: 'de1.api.radio-browser.info' }, { ip: '2.2.2.2', name: 'nl1.api.radio-browser.info' }], failing: new Set(), searches: [], serverFetches: 0, results: [] };
const fetchStub = async (url, opt) => {
  if (/^https:\/\/[a-z0-9.-]*radio-browser\.info\//.test(url)) {
    const host = /^https:\/\/([^/]+)/.exec(url)[1];
    if (/\/json\/servers$/.test(url)) {
      directory.serverFetches++;
      if (directory.failing.has('servers')) throw new Error('offline');
      return { ok: true, status: 200, json: async () => directory.servers };
    }
    directory.searches.push(url);
    if (directory.failing.has(host)) throw new Error('unreachable');
    if (directory.failing.has('500:' + host)) return { ok: false, status: 500, json: async () => ({}) };
    return { ok: true, status: 200, json: async () => directory.results };
  }
  const body = opt && opt.body ? JSON.parse(opt.body) : null;
  calls.push([url, body]);
  if (url === '/api/settings' && body) {
    if (body.stations) {
      for (const s of body.stations) if (!s.name || !s.url) return { ok: false, status: 400, json: async () => ({ error: 'bad' }) };
      settings.stations = body.stations;
    }
    if (body.inputUrl !== undefined) settings.inputUrl = body.inputUrl;
    return { ok: true, status: 200, json: async () => ({ ok: true, settings: JSON.parse(JSON.stringify(settings)) }) };
  }
  return { ok: true, status: 200, json: async () => ({ ok: true }) };
};
const ctx = { document: doc, fetch: fetchStub, setInterval() {}, setTimeout() { return 1; }, clearTimeout() {}, AbortController, location: { hash: '', reload() {} }, console, confirm() { return true; } };
ctx.window = ctx;
vm.createContext(ctx);
vm.runInContext(prelude + m[1], ctx);
const E = id => doc.getElementById(id);
const setS = o => vm.runInContext('S=' + JSON.stringify(o), ctx);
(async () => {
  ctx.fillStations({ inputUrl: 'http://a/1', stations: [{ name: '<b>A</b>', url: 'http://a/1' }, { name: 'B', url: 'http://b/2' }] });
  assert.strictEqual(E('stl').children.length, 2);
  assert(E('stl').children[0].children[0].textContent.endsWith('<b>A</b>'), 'a name with markup stays text');
  assert(E('stl').children[0].children[0].textContent.startsWith('\u25B6'), 'the station that plays is marked');
  assert(!E('stl').children[1].children[0].textContent.startsWith('\u25B6'));
  ctx.fillStations({ stations: [] });
  assert(E('stl').children[0].textContent.includes('No stations'));

  setS({ stations: [{ name: 'A', url: 'http://a/1' }], inputUrl: '' });
  settings.stations = [{ name: 'A', url: 'http://a/1' }];
  E('url').value = 'http://c/3'; E('stname').value = 'C';
  await E('stsave').onclick();
  assert.deepStrictEqual(settings.stations.map(s => s.name), ['A', 'C']);
  E('url').value = 'http://c/3'; E('stname').value = 'C2';
  await E('stsave').onclick();
  assert.deepStrictEqual(settings.stations.map(s => s.name), ['A', 'C2'], 'the same address is renamed, not added');
  E('stname').value = '';
  await E('stsave').onclick();
  assert(E('stmsg').textContent.includes('name'), 'no name: refused');
  assert.strictEqual(settings.stations.length, 2);

  calls.length = 0;
  await ctx.playStation({ name: 'C2', url: 'http://c/3' });
  assert.deepStrictEqual(calls.map(c => c[0]), ['/api/settings', '/api/play'], 'the address first, then the start');
  assert.strictEqual(calls[0][1].inputUrl, 'http://c/3');

  setS({ stations: settings.stations });
  await ctx.removeStation(0);
  assert.deepStrictEqual(settings.stations.map(s => s.name), ['C2']);

  // ---- the directory (radio-browser.info), asked from the browser
  directory.results = [
    { name: '  NDR 2 Hamburg  ', url: 'http://ndr.example/pls.m3u', url_resolved: 'http://icecast.ndr.de/ndr2/mp3', codec: 'MP3', bitrate: 128, countrycode: 'DE' },
    { name: 'NDR 2 again', url: 'http://x/1', url_resolved: 'http://icecast.ndr.de/ndr2/mp3', codec: 'MP3', bitrate: 64, countrycode: 'DE' },  // the same address
    { name: 'No url', url: '', url_resolved: '', codec: 'MP3', bitrate: 128, countrycode: 'DE' },
    { name: 'Not http', url: 'rtmp://x/y', url_resolved: 'rtmp://x/y', codec: 'MP3', bitrate: 1, countrycode: 'DE' },
    { name: 'Too long', url: 'http://h.example/' + 'x'.repeat(300), url_resolved: 'http://h.example/' + 'x'.repeat(300), codec: 'MP3', bitrate: 1, countrycode: 'DE' },
    { name: '', url: 'http://noname/1', url_resolved: 'http://noname/1', codec: 'MP3', bitrate: 1, countrycode: 'DE' },
    { name: '<i>Jazz</i> ' + 'j'.repeat(60), url: 'https://jazz.example:8443/live', url_resolved: '', codec: 'MP3', bitrate: 0, countrycode: '' },
    { name: 'AAC station', url: 'http://aac.example/live', url_resolved: '', codec: 'AAC', bitrate: 64, countrycode: 'FR' },
    { name: 'AAC+ station', url: 'http://aacp.example/live', url_resolved: '', codec: 'aac+', bitrate: 32, countrycode: 'FR' },
    { name: 'FLAC station', url: 'http://flac.example/live', url_resolved: '', codec: 'FLAC', bitrate: 900, countrycode: 'FR' },
    { name: 'OGG station', url: 'http://ogg.example/live', url_resolved: '', codec: 'OGG', bitrate: 128, countrycode: 'FR' },
    { name: 'Unknown station', url: 'http://unknown.example/live', url_resolved: '', codec: 'UNKNOWN', bitrate: 0, countrycode: 'FR' },
    { name: 'HLS station', url: 'http://hls.example/live.m3u8', url_resolved: '', codec: 'AAC', bitrate: 128, countrycode: 'FR', hls: 1 },
  ];
  E('rbq').value = ''; E('rbplay').checked = true;
  directory.searches.length = 0;
  await E('rbgo').onclick();
  assert.strictEqual(directory.searches.length, 0, 'nothing is asked for an empty search');
  assert(E('rbmsg').textContent.length > 0);

  E('rbq').value = 'ndr 2';
  await E('rbgo').onclick();
  const q = directory.searches[0];
  assert(/\/json\/stations\/search\?/.test(q), q);
  assert(q.includes('name=ndr%202'), 'the text is encoded: ' + q);
  assert(q.includes('hidebroken=true') && /limit=\d+/.test(q) && !q.includes('codec='), 'the formats are filtered here, not by the directory: ' + q);
  assert(/^https:\/\/(de1|nl1)\.api\.radio-browser\.info\//.test(q), 'a server of the list: ' + q);
  const R = E('rbl');
  assert.strictEqual(R.children.length, 5, 'MP3, AAC, AAC+ and FLAC stay; the same address once; no address, a wrong scheme, a too long address, no name, OGG, unknown and HLS are left out');
  const first = R.children[0].children[0];
  assert(first.textContent.includes('NDR 2 Hamburg') && first.textContent.includes('128') && first.textContent.includes('DE'), 'name, rate and country: ' + first.textContent);
  assert(R.children[1].children[0].textContent.includes('<i>Jazz</i>'), 'markup stays text');
  const shown = Array.from(R.children).map(r => r.children[0].textContent).join('|');
  assert(shown.includes('AAC station') && shown.includes('AAC+ station') && shown.includes('FLAC station'), shown);
  assert(!/OGG|Unknown|HLS/.test(shown), 'what the device cannot play is not offered: ' + shown);
  E('rbplay').checked = false;
  await E('rbgo').onclick();
  assert(/OGG station/.test(Array.from(E('rbl').children).map(r => r.children[0].textContent).join('|')), 'filter off: all formats are shown');
  assert(!/HLS station/.test(Array.from(E('rbl').children).map(r => r.children[0].textContent).join('|')), 'HLS cannot be played in any case');
  const keep = directory.results;
  directory.results = Array.from({ length: 100 }, (_, i) => ({ name: 'S' + i, url: 'http://many.example/' + i, url_resolved: '', codec: i % 2 ? 'MP3' : 'OGG', bitrate: 1, countrycode: 'DE' }));
  E('rbplay').checked = true;
  await E('rbgo').onclick();
  assert.strictEqual(E('rbl').children.length, 30, 'at most 30 are shown');
  E('rbplay').checked = false;
  await E('rbgo').onclick();
  assert.strictEqual(E('rbl').children.length, 30, 'at most 30 are shown, whatever the format');
  directory.results = keep;
  E('rbplay').checked = true;
  assert.strictEqual(directory.serverFetches, 1, 'the list of servers is asked for once');

  // a server that fails is skipped, all failing says so
  directory.searches.length = 0;
  directory.failing = new Set(['de1.api.radio-browser.info', '500:nl1.api.radio-browser.info']);
  await E('rbgo').onclick();
  assert(directory.searches.length >= 2, 'the next server is tried');
  assert.strictEqual(E('rbl').children.length, 0, 'no results are shown for a failed search');
  assert(/cannot|could not|reach/i.test(E('rbmsg').textContent), E('rbmsg').textContent);
  directory.failing = new Set();

  // Save and Play of a result
  E('rbq').value = 'ndr';
  await E('rbgo').onclick();
  setS({ stations: [], inputUrl: '' });
  settings.stations = [];
  await E('rbl').children[0].children[1].onclick();  // Play
  assert(calls.some(c => c[0] === '/api/play'), 'Play starts the stream');
  assert.strictEqual(settings.inputUrl, 'http://icecast.ndr.de/ndr2/mp3', 'the resolved address is used');
  await E('rbl').children[0].children[2].onclick();  // Save
  assert.deepStrictEqual(settings.stations.map(s => s.name), ['NDR 2 Hamburg'], 'the name is trimmed');
  await E('rbl').children[1].children[2].onclick();
  assert(settings.stations[1].name.length <= 48, 'a long name is cut to 48');
  assert.strictEqual(settings.stations[1].url, 'https://jazz.example:8443/live', 'the address when there is no resolved one');

  // twenty are saved: a new one is refused with the reason, without a request
  setS({ stations: Array.from({ length: 20 }, (_, i) => ({ name: 'S' + i, url: 'http://s/' + i })), inputUrl: '' });
  calls.length = 0;
  await ctx.saveStation({ name: 'One more', url: 'http://s/new' });
  assert(/remove/i.test(E('stmsg').textContent) && calls.length === 0, 'twenty stations: ' + E('stmsg').textContent);
  // no list of servers (the first request fails): the known ones are tried
  vm.runInContext('rbList=null', ctx);
  directory.failing = new Set(['servers']);
  directory.searches.length = 0;
  E('rbq').value = 'jazz';
  await E('rbgo').onclick();
  assert(directory.searches.length > 0 && /^https:\/\/(de1|nl1|at1)\.api\.radio-browser\.info\//.test(directory.searches[0]), 'the known servers: ' + directory.searches[0]);
  assert(E('rbl').children.length > 0);
  directory.failing = new Set();
  // a name from the directory that is no host of radio-browser.info is not used
  vm.runInContext('rbList=null', ctx);
  directory.servers = [{ name: 'evil.example.com' }, { name: 'x.api.radio-browser.info.evil.com' }, { name: 'ok.api.radio-browser.info' }];
  directory.searches.length = 0;
  directory.failing = new Set(['ok.api.radio-browser.info']);  // so that every server that is used shows up in the list of requests
  await E('rbgo').onclick();
  assert(directory.searches.length === 1 && directory.searches[0].startsWith('https://ok.api.radio-browser.info/'), String(directory.searches));
  directory.failing = new Set();
  console.log('page smoke test: ok');
})().catch(e => { console.error(e); process.exit(1); });
