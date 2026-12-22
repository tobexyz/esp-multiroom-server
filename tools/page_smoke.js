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
const fetchStub = async (url, opt) => {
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
const ctx = { document: doc, fetch: fetchStub, setInterval() {}, setTimeout() {}, location: { hash: '', reload() {} }, console, confirm() { return true; } };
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
  console.log('page smoke test: ok');
})().catch(e => { console.error(e); process.exit(1); });
