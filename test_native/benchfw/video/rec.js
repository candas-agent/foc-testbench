// Records a scripted take of the virtual bench page (web/index.html): video (Playwright), page sound (MediaRecorder
// on the WebAudio output), captions and the studio layout (motor views beside the graph). See README.md.
//   node rec.js <script.json> [--shot]      (--shot: screenshots only, no video)
// Records the virtual bench page: video (Playwright) + page sound (MediaRecorder on the WebAudio output)
const http = require('http'), fs = require('fs'), path = require('path');
const { chromium } = require('playwright');
const DIR = path.join(__dirname, '..', 'web'), OUT = process.env.OUT || path.join(__dirname, 'out');
const TYPES = {'.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm'};
fs.mkdirSync(OUT, {recursive: true});
const SCRIPT = JSON.parse(fs.readFileSync(process.argv[2]));
const shotOnly = process.argv.includes('--shot');
function serve() { return new Promise(ok => { const s = http.createServer((q, r) => {
  const f = path.join(DIR, decodeURIComponent(q.url.split(/[?#]/)[0]).replace(/^\/+/, '') || 'index.html');
  fs.readFile(f, (e, d) => { if (e) { r.writeHead(404); r.end(); return; } r.writeHead(200, {'Content-Type': TYPES[path.extname(f)] || 'application/octet-stream'}); r.end(d); });
}); s.listen(0, '127.0.0.1', () => ok(s)); }); }
const W = 1280, H = 720;
(async () => {
  const srv = await serve(), url = `http://127.0.0.1:${srv.address().port}/index.html#${SCRIPT.hash}`;
  const br = await chromium.launch({args: ['--autoplay-policy=no-user-gesture-required']});
  const ctx = await br.newContext({viewport: {width: W, height: H}, ...(shotOnly ? {} : {recordVideo: {dir: OUT, size: {width: W, height: H}}})});
  await ctx.addInitScript(() => { window.G = id => document.getElementById(id);
    const AC = window.AudioContext; let rec = null;
    const conn = AudioNode.prototype.connect;
    AudioNode.prototype.connect = function (t, ...a) {
      if (t instanceof AudioDestinationNode && !rec) {
        const d = this.context.createMediaStreamDestination(); conn.call(this, d);
        window.__chunks = []; rec = new MediaRecorder(d.stream, {mimeType: 'audio/webm;codecs=opus'});
        rec.ondataavailable = e => window.__chunks.push(e.data); rec.start(250); window.__aT0 = Date.now(); window.__rec = rec;
      }
      return conn.call(this, t, ...a);
    };
  });
  const p = await ctx.newPage(); const vT0 = Date.now();
  // optional firmware override (SCRIPT.fw: a local build served in place of the page's hall build)
  if (SCRIPT.fw) await p.route('**/simfw_sim-hall-dev.js', r => r.fulfill({contentType: 'text/javascript', body: fs.readFileSync(path.join(OUT, SCRIPT.fw))}));
  p.on('pageerror', e => console.log('pageerror', e.message)); p.on('console', m => { if (/HALLMODE|LOGTAIL/.test(m.text())) console.log(m.text()); });
  await p.goto(url); await p.waitForSelector('#app:not([hidden])', {timeout: 30000});
  // studio layout: cross-section (left) and real-time monitor (right) side by side, caption below
  await p.evaluate(({W, H, title}) => {
    send('ME0');
    const st = document.createElement('style'); st.textContent = `
      #rec{position:fixed;inset:0;z-index:999;background:var(--bg,#fff);display:grid;grid-template-columns:370px 1fr;grid-template-rows:auto 1fr auto;gap:6px 14px;padding:14px 18px;box-sizing:border-box;font-family:system-ui,sans-serif;color:var(--ink)}
      #rec h1{grid-column:1/3;margin:0;font-size:22px;font-weight:600} #rec h1 small{font-weight:400;color:var(--mute);font-size:15px;margin-left:10px}
      #rec #lcol{display:grid;grid-template-columns:150px 1fr;grid-template-rows:auto auto;align-items:center} #rec #motor{grid-column:1/3;width:360px;height:360px} #rec #mech{width:150px;height:150px} #rec #legv{font-size:13px;display:flex;flex-direction:column;gap:2px} #rec .gwrap{align-self:stretch;min-height:0} #rec .cv{height:540px}
      #rec #ssig{max-height:none}
      #rec #hb,#rec #hbfz{display:none} #rec.b #hb{display:block;width:1060px;height:530px;margin:0 auto} #rec.b #rcol{display:none} #rec.b #lcol{display:block;grid-column:1/3} #rec.b #motor,#rec.b #mech,#rec.b #legv{display:none} #rec.c #motor,#rec.c #legv{display:none} #rec.c #lcol{display:block} #rec.c #mech{width:360px;height:360px}
      #cap{grid-column:1/3;min-height:96px;font-size:21px;line-height:1.35;border-top:2px solid var(--rule);padding-top:10px}
      #cap b{color:var(--c-cq)} #stat2{font-size:14px;color:var(--mute);margin-left:12px}`;
    document.head.appendChild(st);
    const r = document.createElement('div'); r.id = 'rec';
    r.innerHTML = `<h1 id="rtitle">${title}<small id="rsub"></small></h1><div id="lcol"></div><div id="rcol"></div><div id="cap"></div>`;
    document.body.appendChild(r);
    
    G('rcol').appendChild(document.querySelector('.gwrap'));
    // draw the cross-section too while the page draws the graph
    const v = document.querySelector('#views [data-v="graph"]'); v.click(); for (const id of ['motor','mech','legv','hb','hbfz']) { G('lcol').appendChild(G(id)); G(id).removeAttribute('hidden'); }
    (function loop() { try { drawHB(); if (!G('rec').classList.contains('b')) { drawMech(); drawMotor(); } } catch (e) { window.__err = String(e); } requestAnimationFrame(loop); })();
    window.dispatchEvent(new Event('resize'));
  }, {W, H, title: SCRIPT.title});
  await p.evaluate(sig => document.querySelectorAll('#ssig input[data-s]').forEach(i => { if (sig.includes(i.dataset.s) !== i.checked) i.click(); }), SCRIPT.signals);
  if (SCRIPT.window) await p.evaluate(w => { const b = [...document.querySelectorAll('#swins button')].find(b => b.textContent.trim() === w); if (b) b.click(); }, SCRIPT.window);
  if (!shotOnly) { await p.evaluate(() => G('snd').click()); console.log('rec', await p.evaluate(() => !!window.__rec)); }
  for (const c of SCRIPT.setup || []) await p.evaluate(c => send(c), c);
  await p.waitForTimeout(500);
  const t0 = Date.now(); const marks = [];
  for (const s of SCRIPT.steps) {
    const wait = s.t * 1000 - (Date.now() - t0); if (wait > 0) await p.waitForTimeout(wait);
    if (s.cap !== undefined) await p.evaluate(c => G('cap').innerHTML = c, s.cap);
    if (s.sub !== undefined) await p.evaluate(c => G('rsub').textContent = c, s.sub);
    for (const c of s.cmd || []) await p.evaluate(c => send(c), c);
    if (s.js) await p.evaluate(s.js);
    if (s.shot) console.log(await p.evaluate(() => [typeof drawMech, window.__err, JSON.stringify(G('mech').getBoundingClientRect())])), await p.screenshot({path: path.join(OUT, s.shot)});
    marks.push([s.t, Date.now() - t0]);
  }
  const vStart = (t0 - vT0) / 1000;
  if (!shotOnly) {
    const aOff = await p.evaluate(() => new Promise(ok => { window.__rec.onstop = ok; window.__rec.stop(); }).then(async () => {
      const b = new Blob(window.__chunks, {type: 'audio/webm'}); const u8 = new Uint8Array(await b.arrayBuffer());
      let s = ''; for (let i = 0; i < u8.length; i += 32768) s += String.fromCharCode(...u8.subarray(i, i + 32768));
      return {b64: btoa(s), t0: window.__aT0}; }));
    fs.writeFileSync(path.join(OUT, 'audio.webm'), Buffer.from(aOff.b64, 'base64'));
    const vid = p.video(); await ctx.close(); fs.renameSync(await vid.path(), path.join(OUT, 'video.webm'));
    fs.writeFileSync(path.join(OUT, 'sync.json'), JSON.stringify({audioDelay: (aOff.t0 - vT0) / 1000, trimStart: vStart, dur: (Date.now() - t0) / 1000}));
  }
  console.log('marks', JSON.stringify(marks), 'start', vStart);
  await br.close(); srv.close();
})();
