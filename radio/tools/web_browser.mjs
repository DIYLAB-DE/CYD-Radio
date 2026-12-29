#!/usr/bin/env node
// Operates the web interface in a real browser: starts simulated radios, goes through every function in both languages on a phone and on a computer, checks the results in the radio and takes pictures. The parts run at the same time, each with a radio and a browser of its own on free ports.
//
//   tools/web_browser.mjs                 pictures to tools/out/web/pictures/
//   tools/web_browser.mjs FOLDER          pictures to another folder
//   tools/web_browser.mjs FOLDER TEXT...  only the parts with one of these texts in their name, for example "sortieren de"
//
// Needs gcc, Python, Node.js from version 22 and Google Chrome. The environment variable CHROME names another browser of that family.
import { execFileSync, spawn } from 'node:child_process';
import { existsSync, mkdirSync, mkdtempSync, readFileSync, readdirSync, rmSync, writeFileSync } from 'node:fs';
import { connect, createServer } from 'node:net';
import { availableParallelism, tmpdir } from 'node:os';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { inflateSync } from 'node:zlib';

const TOOLS = dirname(fileURLToPath(import.meta.url));
const OUT = resolve(process.argv[2] || join(TOOLS, 'out', 'web', 'pictures'));
const AT_ONCE = Math.max(1, Math.min(8, availableParallelism() - 2));
const PAGE_SETUP = 8, PAGE_RADIO = 0;
const LCD_WIDTH = 320, LCD_HEIGHT = 240;
const SIZES = { handy: { width: 390, height: 844, deviceScaleFactor: 2, mobile: true }, rechner: { width: 1280, height: 860, deviceScaleFactor: 1, mobile: false } };
const WIDTHS = [360, 390, 768, 1280, 1920];
const TITLE = { de: ['Beispiel Quartett', 'Titel des laufenden Stücks'], en: ['Example Quartet', 'Title of the present piece'] };
const FIRST = { de: 'Welle Musterstadt', en: 'Radio Sampletown' }; // first station of the full list
const WIFI = { de: 'Beispiel-WLAN', en: 'Example Wi-Fi' }, HEADPHONES = { de: 'Kopfhörer Beispiel', en: 'Example Headphones' };

const sleep = ms => new Promise(r => setTimeout(r, ms));

// A port that nothing else uses, so that two runs do not disturb each other.
const freePort = () => new Promise(done => {
  const s = createServer().listen(0, '127.0.0.1', () => {
    const { port } = s.address();
    s.close(() => done(port));
  });
});

// One part of the test with its radio and its browser

class Part {
  constructor(program, lang, size) {
    Object.assign(this, { program, lang, size, de: lang === 'de', checks: 0, errors: [] });
    this.temp = mkdtempSync(join(tmpdir(), 'cyd-web-'));
    this.downloads = join(this.temp, 'downloads');
    mkdirSync(this.downloads);
  }

  check(ok, what) {
    this.checks++;
    if (!ok) this.errors.push(what);
  }

  async start() {
    this.port = await freePort();
    this.base = `http://localhost:${this.port}`;
    this.radio = new Radio(this);
    await this.radio.expect('ready');
    this.page = new Page(this);
    await this.page.open();
    if (this.size) await this.page.resize(SIZES[this.size]);
  }

  async stop() {
    this.radio?.process.kill();
    this.page?.process?.kill();
    await sleep(500);
    rmSync(this.temp, { recursive: true, force: true, maxRetries: 5 });
  }

  // Waits for a downloaded file and returns its content.
  async download(name) {
    const path = join(this.downloads, name);
    for (let i = 0; i < 60 && !readdirSync(this.downloads).includes(name); i++) await sleep(100);
    const found = readdirSync(this.downloads);
    this.check(found.length === 1 && found[0] === name, `heruntergeladene Datei ${name}, da ist: ${found}`);
    const data = found.includes(name) ? readFileSync(path) : Buffer.alloc(0);
    for (const f of found) rmSync(join(this.downloads, f)); // otherwise the browser numbers the next one
    return data;
  }
}

// The simulated radio

class Radio {
  constructor(part) {
    this.base = part.base;
    this.folder = part.temp;
    this.lines = [];
    this.waiting = null;
    this.process = spawn(part.program, [part.lang, 'device', this.folder], { env: { ...process.env, CYD_PORT: String(part.port) }, stdio: ['pipe', 'pipe', 'ignore'] });
    let rest = '';
    this.process.stdout.on('data', data => {
      const parts = (rest + data).split('\n');
      rest = parts.pop();
      this.lines.push(...parts);
      if (this.waiting) this.waiting();
    });
  }

  async expect(start) {
    for (;;) {
      const at = this.lines.findIndex(l => l.startsWith(start));
      if (at >= 0) return this.lines.splice(at, 1)[0];
      await new Promise((r, reject) => {
        this.waiting = r;
        setTimeout(() => reject(new Error(`keine Zeile "${start}" vom Radio`)), 15000).unref();
      });
    }
  }

  async tell(line) {
    this.process.stdin.write(line + '\n');
    await this.expect(line.split(' ')[0]);
    await sleep(400);
  }

  async state() {
    return (await fetch(this.base + '/api/state')).json();
  }

  async stations() {
    return (await fetch(this.base + '/api/stations')).json();
  }

  async export() {
    return (await fetch(this.base + '/api/export')).text();
  }

  // A command from another device.
  async command(body) {
    return (await fetch(this.base + '/api/do', { method: 'POST', headers: { 'X-CYD-Radio': '1' }, body })).json();
  }

  // The picture of the display as RGB565 values.
  async picture() {
    await this.tell('shot');
    const data = readFileSync(join(this.folder, 'device.raw'));
    return new Uint16Array(data.buffer, data.byteOffset, data.length / 2);
  }
}

// The browser, controlled over its debugging interface

class Page {
  constructor(part) {
    this.part = part;
    this.base = part.base;
  }

  async open() {
    // The browser chooses a free port itself and writes it to its profile
    const profile = join(this.part.temp, 'profile'), chosen = join(profile, 'DevToolsActivePort');
    this.process = spawn(process.env.CHROME || 'google-chrome', ['--headless=new', '--no-first-run', '--disable-extensions', '--hide-scrollbars', '--remote-debugging-port=0', `--user-data-dir=${profile}`, 'about:blank'], { stdio: 'ignore' });
    let target;
    for (let i = 0; i < 200 && !target; i++) {
      await sleep(100);
      if (existsSync(chosen)) target = await fetch(`http://127.0.0.1:${readFileSync(chosen, 'utf8').split('\n')[0]}/json`).then(r => r.json()).then(l => l.find(t => t.type === 'page')).catch(() => null);
    }
    this.socket = new WebSocket(target.webSocketDebuggerUrl);
    await new Promise(r => { this.socket.onopen = r; });
    this.next = 1;
    this.answers = new Map();
    this.problems = [];
    this.expected = []; // texts of messages in the console that belong to a test
    this.running = new Map(); // requests of the present page
    this.parallel = [];
    this.requests = [];
    this.outside = [];
    this.socket.onmessage = e => this.receive(JSON.parse(e.data));
    for (const domain of ['Page', 'Runtime', 'Log', 'Network', 'DOM']) await this.send(domain + '.enable');
    await this.send('Browser.setDownloadBehavior', { behavior: 'allow', downloadPath: this.part.downloads });
  }

  receive(m) {
    if (m.id) {
      const { resolve, reject } = this.answers.get(m.id);
      this.answers.delete(m.id);
      return m.error ? reject(new Error(m.error.message)) : resolve(m.result);
    }
    const p = m.params;
    if (m.method === 'Runtime.exceptionThrown') this.problems.push(p.exceptionDetails.exception?.description || p.exceptionDetails.text);
    if (m.method === 'Runtime.consoleAPICalled') this.problems.push('console.' + p.type);
    if (m.method === 'Log.entryAdded' && !(p.entry.source === 'network' && this.expected.some(t => p.entry.text.includes(t)))) this.problems.push(p.entry.text);
    if (m.method === 'Network.requestWillBeSent') {
      const url = p.request.url;
      if (url.startsWith(this.base + '/api/')) {
        this.requests.push(url.slice(this.base.length));
        this.running.set(p.requestId, url.slice(this.base.length));
        if (this.running.size > 1) this.parallel.push([...this.running.values()].join(' + '));
      } else if (!url.startsWith(this.base) && !/^(about|blob|data):/.test(url)) {
        this.outside.push(url);
      }
    }
    if (m.method === 'Fetch.requestPaused') this.paused(p);
    if (m.method === 'Network.loadingFinished' || m.method === 'Network.loadingFailed') this.running.delete(p.requestId);
  }

  send(method, params = {}) {
    const id = this.next++;
    return new Promise((resolve, reject) => {
      this.answers.set(id, { resolve, reject });
      this.socket.send(JSON.stringify({ id, method, params }));
    });
  }

  async run(expression) {
    const r = await this.send('Runtime.evaluate', { expression, awaitPromise: true, returnByValue: true });
    if (r.exceptionDetails) throw new Error(expression + ': ' + (r.exceptionDetails.exception?.description || r.exceptionDetails.text));
    return r.result.value;
  }

  // Checks an expression in the page.
  async is(expression, what) {
    this.part.check(await this.run(`Boolean(${expression})`), what);
  }

  // Waits until an expression becomes true.
  async until(expression, what, ms = 9000) {
    for (const end = Date.now() + ms; Date.now() < end; await sleep(50)) {
      if (await this.run(`Boolean(${expression})`)) return this.part.check(true, what);
    }
    this.part.check(false, what || expression);
  }

  // Middle of an element that is scrolled into view, null if something covers it.
  async middle(selector, block = 'center') {
    const at = await this.run(`(() => { const e = document.querySelector(${JSON.stringify(selector)}); if (!e) return null; e.scrollIntoView({ block: '${block}' }); const r = e.getBoundingClientRect(), x = r.x + r.width / 2, y = r.y + r.height / 2, hit = document.elementFromPoint(x, y); return hit && (e.contains(hit) || hit.contains(e)) ? { x, y } : null; })()`);
    if (!at) this.part.check(false, `${selector} lässt sich nicht anklicken`);
    return at;
  }

  mouse(type, x, y, buttons = 1) {
    return this.send('Input.dispatchMouseEvent', { type, x, y, button: 'left', buttons, clickCount: type === 'mouseMoved' ? 0 : 1 });
  }

  touch(type, x, y) {
    return this.send('Input.dispatchTouchEvent', { type, touchPoints: type === 'touchMove' || type === 'touchStart' ? [{ x, y }] : [] });
  }

  async click(selector) {
    const at = await this.middle(selector);
    if (!at) return;
    await this.mouse('mousePressed', at.x, at.y);
    await this.mouse('mouseReleased', at.x, at.y, 0);
  }

  async tap(selector) {
    const at = await this.middle(selector);
    if (!at) return;
    await this.touch('touchStart', at.x, at.y);
    await this.touch('touchEnd');
  }

  // Moves the mouse or a finger in steps like a hand does, `ms` is the time for the whole way.
  async glide(kind, from, to, ms = 300) {
    const steps = Math.max(4, Math.round(ms / 16));
    for (let i = 1; i <= steps; i++) {
      const x = from.x + (to.x - from.x) * i / steps, y = from.y + (to.y - from.y) * i / steps;
      if (kind === 'touch') await this.touch('touchMove', x, y);
      else await this.mouse('mouseMoved', x, y);
      await sleep(12);
    }
    await sleep(50); // the browser hands over the last movement with its next picture
  }

  async key(key, text) {
    const number = { Tab: 9, Enter: 13, Escape: 27, ArrowLeft: 37, ArrowUp: 38, ArrowRight: 39, ArrowDown: 40, ' ': 32 }[key];
    await this.send('Input.dispatchKeyEvent', { type: 'keyDown', key, code: key, windowsVirtualKeyCode: number, text: text ?? (key === 'Enter' ? '\r' : undefined) });
    await this.send('Input.dispatchKeyEvent', { type: 'keyUp', key, code: key, windowsVirtualKeyCode: number });
  }

  async type(selector, content) {
    await this.run(`(() => { const e = document.querySelector(${JSON.stringify(selector)}); e.focus(); e.select(); })()`);
    if (content) await this.send('Input.insertText', { text: content });
    else await this.send('Input.dispatchKeyEvent', { type: 'keyDown', key: 'Delete', code: 'Delete', windowsVirtualKeyCode: 46 });
  }

  // Sets a field like a choice of the user.
  set(selector, value, event = 'change') {
    return this.run(`(() => { const e = document.querySelector(${JSON.stringify(selector)}); e.value = ${JSON.stringify(value)}; e.dispatchEvent(new Event('${event}', { bubbles: true })); e.blur(); })()`);
  }

  text(selector) {
    return this.run(`document.querySelector(${JSON.stringify(selector)}).textContent`);
  }

  async choose(selector, path) {
    const { root } = await this.send('DOM.getDocument');
    const { nodeId } = await this.send('DOM.querySelector', { nodeId: root.nodeId, selector });
    await this.send('DOM.setFileInputFiles', { nodeId, files: [path] });
  }

  async resize(size) {
    await this.send('Emulation.setDeviceMetricsOverride', size);
    await this.send('Emulation.setTouchEmulationEnabled', { enabled: size.mobile });
  }

  async load(path = '/') {
    await this.send('Page.navigate', { url: 'about:blank' });
    await sleep(200);
    this.running.clear(); // leaving the page ends its requests, not all of them are reported as finished
    await this.send('Page.navigate', { url: this.base + path });
    await sleep(300);
  }

  // The page with its station list.
  async ready(count) {
    await this.load();
    await this.unique();
    await this.until(`typeof stations === 'object' && stations && document.querySelector('#count').textContent === '${count}'`, `Senderliste mit ${count} Sendern geladen`);
  }

  // An id that appears twice would make a key useless.
  async unique() {
    const twice = await this.run(`[...document.querySelectorAll('[id]')].map(e => e.id).filter((id, i, all) => all.indexOf(id) !== i)`);
    this.part.check(twice.length === 0, 'doppelte Kennungen: ' + twice);
  }

  // Nothing may be wider than the page, no text may be cut off and every key must be large enough for a finger. The name of the device at the top right is the only text that may end in dots, it is complete on the page of the sound.
  async layout(what) {
    const r = await this.run(`(() => {
      const w = document.documentElement, seen = e => e.getClientRects().length > 0, name = e => e.id || e.dataset.at || e.textContent.slice(0, 40);
      const texts = [...document.querySelectorAll('button, h1, h2, p, dd, dt, label, li, b, i, small, output, #date, #zone-box')].filter(e => seen(e) && !e.closest('.links'));
      const open = [...document.querySelectorAll('dialog[open]')].pop();
      return {
        wide: w.scrollWidth > w.clientWidth || document.body.scrollWidth > w.clientWidth,
        small: [...document.querySelectorAll('button, #list i, select, .choice, .set label:has(.switch), input:not([type=radio], [type=checkbox])')].filter(e => { const r = e.getBoundingClientRect(); return seen(e) && (r.width < 43.9 || r.height < 43.9); }).map(name),
        cut: texts.filter(e => e.scrollWidth > e.clientWidth + 1 && getComputedStyle(e).display !== 'inline' || ['hidden', 'clip'].includes(getComputedStyle(e).overflowY) && e.scrollHeight > e.clientHeight + 1).map(name),
        out: texts.filter(e => { const r = e.getBoundingClientRect(); return r.width && (r.left < -0.5 || r.right > w.clientWidth + 0.5); }).map(name),
        foot: open && [...open.querySelectorAll('.foot button')].filter(e => seen(e) && e.getBoundingClientRect().bottom > innerHeight).map(name)
      };
    })()`);
    this.part.check(!r.wide && !r.small.length && !r.cut.length && !r.out.length && !r.foot?.length, `Aufteilung ${what}: ${JSON.stringify(r).slice(0, 400)}`);
  }

  // Takes a picture of the window or, with `whole`, of the whole page.
  async shot(name, whole) {
    const folder = join(this.part.lang, this.part.size);
    await this.run(`document.activeElement.matches('input, select') || document.activeElement.blur()`);
    await sleep(150);
    await this.layout(folder + '/' + name);
    const { data } = await this.send('Page.captureScreenshot', { format: 'png', captureBeyondViewport: Boolean(whole) });
    mkdirSync(join(OUT, folder), { recursive: true });
    writeFileSync(join(OUT, folder, name + '.png'), Buffer.from(data, 'base64'));
  }
}

const top = 'scrollTo(0, 0)';
const row = slot => `#list li:has([data-at$="play${slot}"], [data-at="edit${slot}"])`;
const shows = (id, content) => `document.querySelector('#${id}').textContent === ${JSON.stringify(content)}`;
const message = content => `document.querySelector('#message').textContent.includes(${JSON.stringify(content)})`;
const inView = id => `(() => { const e = document.querySelector('#${id}'), r = e.getBoundingClientRect(), box = e.closest('.head').getBoundingClientRect(); return r.top >= box.top && r.bottom <= box.bottom + 1; })()`;
const isOpen = id => `document.querySelector('#${id}').open`;

// Unpacks a PNG with 8 bits per channel and returns { width, height, at(x, y) } with red, green and blue of a pixel.
function readPng(data) {
  if (data.readUInt32BE(0) !== 0x89504E47) throw new Error('kein PNG');
  const parts = [];
  let width, height, channels;
  for (let i = 8; i < data.length; i += 12 + data.readUInt32BE(i)) {
    const type = data.toString('latin1', i + 4, i + 8), content = data.subarray(i + 8, i + 8 + data.readUInt32BE(i));
    if (type === 'IHDR') {
      [width, height] = [content.readUInt32BE(0), content.readUInt32BE(4)];
      channels = { 2: 3, 6: 4 }[content[9]];
      if (content[8] !== 8 || !channels || content[12]) throw new Error('unerwartetes PNG');
    }
    if (type === 'IDAT') parts.push(content);
  }
  const packed = inflateSync(Buffer.concat(parts)), length = width * channels, px = Buffer.alloc(length * height);
  for (let y = 0; y < height; y++) {
    const filter = packed[y * (length + 1)];
    for (let x = 0; x < length; x++) {
      const a = x >= channels ? px[y * length + x - channels] : 0, b = y ? px[(y - 1) * length + x] : 0, c = x >= channels && y ? px[(y - 1) * length + x - channels] : 0;
      const p = a + b - c, [pa, pb, pc] = [Math.abs(p - a), Math.abs(p - b), Math.abs(p - c)];
      const guess = [0, a, b, (a + b) >> 1, pa <= pb && pa <= pc ? a : pb <= pc ? b : c][filter];
      px[y * length + x] = packed[y * (length + 1) + 1 + x] + guess;
    }
  }
  return { width, height, at: (x, y) => px.subarray((y * width + x) * channels, (y * width + x) * channels + 3) };
}

// Parts of the test

// Playback, volume, favourites, search, editing, export and import.
async function operate(part) {
  const { page, radio, de, lang, check } = part, [artist, title] = TITLE[lang];
  const ok = check.bind(part), press = part.size === 'handy' ? s => page.tap(s) : s => page.click(s);
  page.expected.push('400');
  await page.ready(25);
  ok(await page.run('document.documentElement.lang') === lang, 'Sprache der Seite');
  await page.is(`document.querySelector('[data-at=play7] b').textContent.includes('<b>') && !document.querySelector('#list b b')`, 'Texte werden nicht als HTML eingesetzt');
  await page.is(`document.querySelectorAll('#list li').length === 25 && document.querySelector('#list li:last-child').textContent.includes('70')`, 'leere Plätze bleiben verborgen');
  ok(await page.run(`[...document.querySelectorAll('#chips button')].map(b => b.textContent).join('|')`) === 'Welle Musterstadt|Jazz|Oldies Beispiel|Beispiel 12', 'Favoriten mit Kurznamen in der Reihenfolge der Liste');

  // Playback
  await press('[data-at=play4]');
  await page.until(shows('first', artist), 'Interpret');
  ok(await page.text('#second') === title && await page.text('#rate') === 'MP3 128 kbit/s' && await page.text('#station') === 'Jazz am Abend', 'Titel, Datenrate und Sender');
  await page.is(`document.querySelectorAll('#list .on').length === 1 && document.querySelector('${row(4)}').matches('.on') && document.querySelectorAll('#chips .on').length === 1 && document.querySelector('#chips .on').textContent === 'Jazz'`, 'laufender Sender in Liste und Favoriten markiert');
  ok(await page.text('#clock') === (await radio.state()).now.slice(11, 16) && await page.text('#date') === (de ? 'Sa, 26. Dezember' : 'Sat, 26 December'), 'Uhrzeit und Datum des Radios: ' + await page.text('#date'));
  await press('#chips button:nth-child(3)');
  await page.until(shows('station', 'Oldies Beispiel'), 'Favorit gewählt');
  await press('#back');
  await page.until(shows('station', 'Rock Beispiel') + ` && document.querySelector('#now').matches('.problem')`, 'Sender nicht erreichbar');
  await page.run(top);
  await page.shot('6-meldung');
  await press('#back');
  await page.until(shows('station', 'Jazz am Abend'), 'voriger Sender');
  await press('#forward');
  await page.until(shows('station', 'Rock Beispiel'), 'nächster Sender');
  await press('[data-at=play4]');
  await page.until(shows('station', 'Jazz am Abend'), 'Sender aus der Liste');
  await press('#play');
  await page.until(`document.querySelector('#play').getAttribute('aria-label') === 'Start'`, 'Stopp');
  ok(!(await radio.state()).wanted, 'Radio hält an');

  // Volume with the keys, with the mouse or a finger over the segments, and with the keyboard
  const lit = `document.querySelectorAll('#segments .lit').length + document.querySelectorAll('#segments .last').length`;
  await press('#louder');
  await press('#louder');
  await page.until(shows('step', '10') + ` && ${lit} === 10`, 'Lautstärke angezeigt');
  await press('#quieter');
  await sleep(600);
  ok((await radio.state()).volume === 9, 'Lautstärke im Radio');
  const bar = await page.run(`(() => { document.querySelector('#segments').scrollIntoView({ block: 'center' }); const r = document.querySelector('#segments').getBoundingClientRect(); return { x: r.x, y: r.y + r.height / 2, width: r.width }; })()`);
  const at = step => ({ x: bar.x + bar.width * (step - 0.5) / 20, y: bar.y });
  if (part.size === 'handy') {
    await page.touch('touchStart', at(3).x, bar.y);
    ok(await page.text('#step') === '9', 'eine Berührung allein ändert noch nichts');
    await page.touch('touchEnd');
    ok(await page.text('#step') === '3', 'Tippen auf ein Segment');
    const before = await page.run('scrollY');
    await page.touch('touchStart', at(12).x, bar.y);
    await page.glide('touch', at(12), { x: at(12).x, y: bar.y - 250 });
    await page.touch('touchEnd');
    await sleep(300);
    ok(await page.text('#step') === '3' && await page.run('scrollY') > before + 100, 'senkrechtes Wischen über der Lautstärke rollt die Seite');
    await page.run(`document.querySelector('#segments').scrollIntoView({ block: 'center' })`);
    await sleep(200);
    await page.touch('touchStart', at(3).x, bar.y);
    await page.glide('touch', at(3), at(7));
    await page.touch('touchEnd');
  } else {
    await page.mouse('mousePressed', at(3).x, bar.y);
    ok(await page.text('#step') === '3', 'Klick auf ein Segment');
    await page.glide('mouse', at(3), { x: bar.x + bar.width + 200, y: bar.y + 90 });
    ok(await page.text('#step') === '20', 'Ziehen über den Rand hinaus endet beim höchsten Wert');
    await page.glide('mouse', { x: bar.x + bar.width, y: bar.y }, { x: bar.x - 100, y: bar.y });
    ok(await page.text('#step') === '0', 'Ziehen nach links bis zur Stille');
    await page.glide('mouse', { x: bar.x, y: bar.y }, at(7));
    await page.mouse('mouseReleased', at(7).x, bar.y, 0);
  }
  ok(await page.text('#step') === '7', 'Ziehen über die Segmente: ' + await page.text('#step'));
  await page.run(`document.querySelector('#volume').focus()`);
  await page.key('ArrowRight');
  await sleep(700);
  ok((await radio.state()).volume === 8 && await page.text('#step') === '8', 'Lautstärke mit den Pfeiltasten');
  const slider = (await page.send('Accessibility.getFullAXTree')).nodes.find(n => n.role?.value === 'slider' && n.name.value === (de ? 'Lautstärke' : 'Volume'));
  ok(slider?.value.value === 8 || slider?.value.value === '8', 'die Lautstärke ist für Vorlesehilfen ein Regler mit Wert');

  // Favourites
  await press('#favourite');
  await page.until(`document.querySelector('#favourite').getAttribute('aria-pressed') === 'false' && !document.querySelector('[data-at=play4] .star') && document.querySelectorAll('#chips button').length === 3`, 'Favorit aus');
  await press('#change');
  await page.is(`document.querySelectorAll('#list li').length === 70 && document.querySelectorAll('#list .empty').length === 45 && document.querySelector('#change').textContent === '${de ? 'Fertig' : 'Done'}'`, 'Bearbeiten zeigt auch die leeren Plätze');
  await press('[data-at=star4]');
  await page.until(`document.querySelector('#favourite').getAttribute('aria-pressed') === 'true' && document.querySelectorAll('#chips button').length === 4`, 'Favorit an');

  // Editing
  await press('[data-at=edit4] ~ [data-at=edit4]');
  await page.until(isOpen('edit'), 'Stift öffnet den Dialog');
  await page.shot('3-sender');
  await page.type('#url', 'example.com');
  await page.key('Enter');
  await page.until(`document.querySelector('#edit-error').textContent.includes('http://')`, 'falsche Adresse gemeldet');
  await page.is(inView('edit-error'), 'Meldung zur Adresse ist zu sehen');
  await page.type('#url', 'http://example.com/neu');
  await page.type('#name', 'Jazz <i>am</i> "Abend"');
  await page.type('#short', 'Jazz <b>');
  await press('#edit .main');
  await page.until(`!${isOpen('edit')} && ` + shows('station', 'Jazz <i>am</i> "Abend"'), 'Sender geändert');
  await page.until(`document.querySelector('#chips .on').textContent === 'Jazz <b>'`, 'neuer Kurzname im Favoriten');
  await press('[data-at=edit30]');
  await page.until(isOpen('edit'), 'leerer Platz offen');
  await page.is(`document.querySelector('#edit-clear').hidden && document.querySelector('#url').value === ''`, 'leerer Platz ist leer');
  await page.type('#url', 'http://example.com/30');
  await press('#edit .main');
  await page.until(`document.querySelector('#edit-error').textContent`, 'fehlender Name gemeldet');
  await page.type('#name', 'Neuer Sender');
  await press('#edit .main');
  await page.until(`document.querySelector('${row(30)}').textContent.includes('Neuer Sender')`, 'Sender eingetragen');
  await press('[data-at=edit30]');
  await page.until(isOpen('edit'));
  await press('#edit-clear');
  await page.until(isOpen('question'), 'Rückfrage beim Leeren');
  await press('#no');
  await page.until(`${isOpen('edit')} && !${isOpen('question')}`, 'Leeren abgelehnt');
  await press('#edit-clear');
  await page.until(isOpen('question'));
  await press('#yes');
  await page.until(`!${isOpen('edit')} && document.querySelector('${row(30)}').matches('.empty')`, 'Platz geleert');
  await press('#change');
  await page.is(`document.querySelectorAll('#list li').length === 25 && !document.querySelector('#list [data-at^=edit]')`, 'Bearbeiten beendet');

  // Search
  await press('#message');
  await page.type('#find', 'mu');
  await page.is(`[...document.querySelectorAll('#list b')].map(e => e.textContent).join('|') === 'Welle Musterstadt|Tanzmusik bis Mitternacht'`, 'Suche filtert beim Tippen');
  await page.type('#find', 'SUED');
  await page.is(`document.querySelectorAll('#list li').length === 1 && document.querySelector('#list .note')`, 'nichts gefunden');
  await page.type('#find', 'süd');
  await page.is(`document.querySelectorAll('#list [data-at]').length === 1 && document.querySelector('#list b').textContent === 'Regional Süd'`, 'Suche mit Umlaut');
  await page.type('#find', 'SUD');
  await page.is(`document.querySelectorAll('#list [data-at]').length === 1`, 'Suche ohne Umlaut und mit großen Buchstaben');
  await press('[data-at=play10]');
  await page.until(shows('station', 'Regional Süd') + ` && document.querySelector('${row(10)}').matches('.on')`, 'gefundener Sender gewählt');
  await press('#play');
  await page.type('#find', '');
  await page.is(`document.querySelectorAll('#list li').length === 25`, 'Suche geleert');
  await exchange(part, press, ok);
  await keyboard(part, ok);
}

async function changedFile(part, name, change) {
  const data = JSON.parse(await part.radio.export());
  change(data);
  const path = join(part.temp, name);
  writeFileSync(path, JSON.stringify(data));
  return path;
}

async function exchange(part, press, ok) {
  const { page, radio, de } = part;
  const before = await radio.export(), name = `cyd-radio-sender_${(await radio.state()).now.slice(0, 10)}.json`;
  await press('#export');
  const file = await part.download(name);
  ok(file.toString() === before, 'gesicherte Datei');
  const many = await changedFile(part, 'neu.json', d => {
    d.format = 'RetroRadio-Crow-Sender';
    for (let i = 0; i < 12; i++) d.stations[i].preset = true;
    d.stations[1].name = 'Aus der Datei';
  });
  await page.choose('#file', many);
  await page.until(isOpen('question'), 'Vorschau');
  await page.shot('5-vorschau');
  ok((await page.text('#question-text')).includes('12'), 'Vorschau nennt die Favoriten');
  await press('#no');
  await sleep(500);
  ok(await radio.export() === before, 'abgelehnte Vorschau ändert nichts');
  await page.choose('#file', many);
  await page.until(isOpen('question'));
  await press('#yes');
  await page.until(`document.querySelector('[data-at=play2]').textContent.includes('Aus der Datei')`, 'Import übernommen');
  await press('#export');
  await page.until(message('12'), 'Hinweis auf zu viele Favoriten');
  await part.download(name);
  await page.choose('#file', await changedFile(part, 'falsch.json', d => { d.stations[6].name = 'x'.repeat(64); }));
  await page.until(`/7.*Name/.test(document.querySelector('#message').textContent)`, 'Fehler nennt Platz und Feld');
  await page.layout('Fehler beim Importieren');
  await press('#message');
  await page.until(shows('message', ''), 'Meldung weggetippt');
  const large = join(part.temp, 'groß.json');
  writeFileSync(large, ' '.repeat(65537));
  await page.choose('#file', large);
  await page.until(message(de ? 'zu groß' : 'too large'), 'zu große Datei');
  const old = join(part.temp, 'alt.json');
  writeFileSync(old, file);
  await page.choose('#file', old);
  await page.until(isOpen('question'));
  await press('#yes');
  await page.until(`document.querySelector('[data-at=play2]').textContent.includes('Klassik')`, 'alte Liste zurückgespielt');
  ok(await radio.export() === before, 'zurückgespielte Liste ist dieselbe');
  await page.choose('#file', old);
  await page.until(message('25'), 'gleiche Liste ist keine Änderung');
}

async function keyboard(part, ok) {
  const { page } = part;
  await page.run(`document.querySelector('#tab-system').focus()`);
  await page.key('ArrowRight');
  await page.is(`!document.querySelector('#radio').hidden && document.activeElement.id === 'tab-radio'`, 'Reiter mit Pfeiltasten');
  const way = [];
  for (let i = 0; i < 20 && !(await page.run(`document.activeElement.matches('[data-at=play1]') && Boolean(document.activeElement.closest('#list'))`)); i++) {
    await page.key('Tab');
    way.push(await page.run(`document.activeElement.id || document.activeElement.dataset.at`));
  }
  ok(way.join(' ') === 'favourite back play forward quieter volume louder play1 play4 play6 play12 find change sort export import play1', 'Reihenfolge mit der Tabulatortaste: ' + way.join(' '));
  await page.key('Enter');
  await page.until(`document.querySelector('${row(1)}').matches('.on')`, 'Sender mit der Eingabetaste');
  await page.run(`document.querySelector('#change').click(); document.querySelector('[data-at=edit1]').focus()`);
  await page.key('Enter');
  await page.until(isOpen('edit'), 'Bearbeiten mit der Eingabetaste');
  await page.key('Escape');
  await page.until(`!${isOpen('edit')}`, 'Dialog mit Escape geschlossen');
  await page.run(`document.querySelector('[data-at=star2]').focus()`);
  await page.key('Enter');
  await page.until(`document.querySelector('[data-at=star2]').getAttribute('aria-pressed') === 'true' && document.activeElement.dataset.at === 'star2'`, 'Stern mit der Eingabetaste behält den Fokus');
}

// The order of the stations, with the mouse or a finger, by tapping and with the keyboard.
async function sorting(part) {
  const { page, radio, de, lang, check } = part, ok = check.bind(part), kind = part.size === 'handy' ? 'touch' : 'mouse';
  const down = (x, y) => kind === 'touch' ? page.touch('touchStart', x, y) : page.mouse('mousePressed', x, y);
  const up = (x, y) => kind === 'touch' ? page.touch('touchEnd') : page.mouse('mouseReleased', x, y, 0);
  const press = s => kind === 'touch' ? page.tap(s) : page.click(s);
  const order = () => page.run(`[...rows.children].map(li => Number(li.dataset.slot))`);
  const moved = (list, from, to) => { const l = [...list]; l.splice(to - 1, 0, ...l.splice(from - 1, 1)); return l.join(); };
  const grip = place => `#rows li:nth-child(${place}) .grip`, plain = Array.from({ length: 70 }, (_, i) => i + 1);
  await radio.tell('stations 70');
  await page.ready(70);
  const names = (await radio.stations()).names;
  await press('#sort');
  await page.is(`${isOpen('sorting')} && rows.children.length === 70 && rows.scrollTop === 0`, 'Sortieren zeigt alle Plätze');

  // Over a few rows, the row follows the pointer and the gap shows its place
  let from = await page.middle(grip(4), 'nearest');
  const height = await page.run(`rows.children[3].offsetHeight`), scrolled = await page.run('scrollY');
  await down(from.x, from.y);
  await page.glide(kind, from, { x: from.x - 60, y: from.y + 2.2 * height });
  await sleep(60);
  const held = await page.run(`(() => { const li = document.querySelector('#rows .gap'), r = li.firstChild.getBoundingClientRect(); return { place: placeOf(li) + 1, middle: r.y + r.height / 2, slot: li.dataset.slot }; })()`);
  ok(held.place === 6 && held.slot === '4' && Math.abs(held.middle - from.y - 2.2 * height) < 3, 'Zeile folgt dem Zeiger, die Lücke zeigt den Platz: ' + JSON.stringify(held));
  await page.shot('4-sortieren');
  ok(await page.run(`rows.scrollTop`) === 0 && await page.run('scrollY') === scrolled, 'Ziehen am Griff rollt weder die Liste noch die Seite');
  await up(from.x, from.y + 2.2 * height);
  ok((await order()).join() === moved(plain, 4, 6), 'Sender von Platz 4 auf 6 gezogen');
  await page.is(`document.querySelector('#sort-hint').textContent.includes('6') && !document.querySelector('#rows .gap') && rows.children[5].firstChild.style.transform === ''`, 'Hinweis nennt den neuen Platz');
  ok((await radio.stations()).names.join() === names.join(), 'vor dem Speichern ist nichts geändert');

  // To the very end and back over the whole list, it scrolls while the row is held at the edge
  from = await page.middle(grip(2), 'nearest');
  const box = await page.run(`(() => { const r = rows.getBoundingClientRect(); return { top: r.top, bottom: r.bottom }; })()`);
  await down(from.x, from.y);
  await page.glide(kind, from, { x: from.x, y: box.bottom - 4 }, 500);
  const start = Date.now();
  await page.until(`rows.scrollTop + rows.clientHeight >= rows.scrollHeight - 1`, 'Liste rollt bis zum Ende', 12000);
  const took = Date.now() - start;
  await page.is(`placeOf(document.querySelector('#rows .gap')) >= 68`, 'die Lücke wandert beim Rollen mit');
  await page.glide(kind, { x: from.x, y: box.bottom - 4 }, { x: from.x, y: box.bottom + 30 }, 150);
  await up(from.x, box.bottom + 30);
  const far = moved(moved(plain, 4, 6).split(',').map(Number), 2, 70);
  ok((await order()).join() === far, 'über die ganze Liste ans Ende gezogen');
  ok(took > 1000 && took < 8000, `Rollen über die ganze Liste dauert ${took} ms`);
  from = await page.middle(grip(70), 'nearest');
  await down(from.x, from.y);
  await page.glide(kind, from, { x: from.x, y: box.top + 4 }, 500);
  await page.until(`rows.scrollTop === 0`, 'Liste rollt bis zum Anfang', 12000);
  await page.glide(kind, { x: from.x, y: box.top + 4 }, { x: from.x, y: box.top - 40 }, 150);
  await up(from.x, box.top - 40);
  ok((await order())[0] === 2, 'zurück an den Anfang gezogen');

  // Escape and an interrupted touch put the row back, the dialog stays open
  const before = (await order()).join();
  from = await page.middle(grip(3), 'nearest');
  await down(from.x, from.y);
  await page.glide(kind, from, { x: from.x, y: from.y + 4 * height });
  await page.key('Escape');
  await sleep(100);
  ok((await order()).join() === before && await page.run(isOpen('sorting')), 'Escape bricht nur das Ziehen ab');
  await up(from.x, from.y + 4 * height);
  ok((await order()).join() === before, 'Loslassen danach ändert nichts');
  if (kind === 'touch') {
    await down(from.x, from.y);
    await page.glide(kind, from, { x: from.x, y: from.y + 4 * height });
    await page.touch('touchCancel');
    await sleep(100);
    ok((await order()).join() === before && await page.run(`!document.querySelector('#rows .gap')`), 'unterbrochene Berührung bricht ab');
    // Beside the grip a finger scrolls the list, on the grip it does not
    const name = await page.middle('#rows li:nth-child(6) .pick', 'nearest');
    await down(name.x, name.y);
    await page.glide(kind, name, { x: name.x, y: name.y - 220 });
    await up();
    await sleep(400);
    ok(await page.run('rows.scrollTop') > 100 && (await order()).join() === before && !(await page.run(`document.querySelector('#rows .on')`)), 'Wischen neben dem Griff rollt die Liste und wählt nichts');
    await page.run('rows.scrollTop = 0');
  }

  // Tap a station, then its new place
  await press('#rows li:nth-child(5) .pick');
  await page.is(`document.querySelector('#rows .on') === rows.children[4] && document.querySelector('#sort-hint').textContent.includes(rowName(rows.children[4]))`, 'angetippter Sender markiert');
  await page.layout('Sortieren mit angetipptem Sender');
  await press('#rows li:nth-child(5) .pick');
  await page.is(`!document.querySelector('#rows .on')`, 'zweites Tippen hebt die Wahl auf');
  await press('#rows li:nth-child(5) .pick');
  await press('#rows li:nth-child(1) .pick');
  let now = moved(before.split(',').map(Number), 5, 1);
  ok((await order()).join() === now, 'Sender und Ziel angetippt');

  // Arrow keys on the grip, the focus stays on it
  await page.run(`document.querySelector('${grip(1)}').focus()`);
  await page.key('ArrowUp');
  ok((await order()).join() === now, 'Pfeiltaste am Anfang der Liste');
  for (let i = 0; i < 3; i++) await page.key('ArrowDown');
  now = moved(now.split(',').map(Number), 1, 4);
  ok((await order()).join() === now && await page.run(`document.activeElement === rows.children[3].querySelector('.grip')`), 'Pfeiltasten verschieben den Sender');

  // Only saving writes
  await press('#sort-cancel');
  await page.is(`!${isOpen('sorting')}`, 'Abbrechen schließt');
  ok((await radio.stations()).names.join() === names.join(), 'Abbrechen ändert nichts');
  await press('#sort');
  ok((await order()).join() === plain.join(), 'nach dem Abbrechen gilt wieder die Liste des Radios');
  await press('#rows li:nth-child(1) .pick');
  await press('#rows li:nth-child(3) .pick');
  await press('#sort-save');
  await page.until(`!${isOpen('sorting')} && document.querySelector('#list li:nth-child(3)').textContent.includes('${FIRST[lang]}')`, 'Reihenfolge gespeichert');
  ok((await radio.stations()).names.slice(0, 4).join() === [names[1], names[2], names[0], names[3]].join(), 'Reihenfolge im Radio');
  await press('#sort');
  await press('#sort-save');
  await page.is(`!${isOpen('sorting')}`, 'Speichern ohne Änderung schließt');

  // A change on the radio in the meantime, noticed by the page or only by the radio
  await press('#sort');
  from = await page.middle(grip(3), 'nearest');
  await down(from.x, from.y);
  await page.glide(kind, from, { x: from.x, y: from.y + 2 * height });
  await radio.command('favourite 9 1');
  await page.until(`!${isOpen('sorting')}`, 'Sortieren endet nach einer Änderung am Radio');
  await page.until(message(de ? 'inzwischen geändert' : 'changed in the meantime'), 'Meldung über die Änderung');
  await up(from.x, from.y + 2 * height);
  await press('#sort');
  await press('#rows li:nth-child(1) .pick');
  await press('#rows li:nth-child(2) .pick');
  page.expected.push('409');
  await radio.command('favourite 9 0');
  await page.run(`document.querySelector('#sort-save').click()`);
  await page.until(`!${isOpen('sorting')}`, 'Speichern nach einer Änderung am Radio');
  await page.until(message(de ? 'inzwischen geändert' : 'changed in the meantime'), 'Meldung beim Speichern');
  ok((await radio.stations()).names[0] === names[1], 'die veraltete Reihenfolge gilt nicht');

  // Empty slots take part, a station can be moved to one of them
  await page.run(`message('')`);
  await radio.tell('stations 1');
  await page.until(shows('count', '1'), 'Liste mit einem Sender');
  await press('#sort');
  await page.is(`document.querySelectorAll('#rows .empty').length === 69`, 'leere Plätze beim Sortieren');
  from = await page.middle(grip(1), 'nearest');
  await down(from.x, from.y);
  await page.glide(kind, from, { x: from.x, y: from.y + 5 * height });
  await up(from.x, from.y + 5 * height);
  await sleep(400); // the browser takes a tap that follows at once as part of the movement
  await press('#sort-save');
  await page.until(`!${isOpen('sorting')} && document.querySelector('[data-at=play6]')`, 'auf einen leeren Platz gezogen');
  const alone = await radio.stations();
  ok(alone.names[5] === FIRST[lang] && alone.names.filter(n => n).length === 1 && alone.favourites.join() === '6', 'einziger Sender steht auf Platz 6 und bleibt Favorit');
}

// The full list, the SD card, the time and a hidden page.
async function radioPage(part) {
  const { page, radio, de, lang, check } = part, ok = check.bind(part), [artist] = TITLE[lang];
  await radio.tell('stations 70');
  await page.ready(70);
  await page.click('[data-at=play1]');
  await page.until(shows('first', artist), 'Sender spielt');
  await page.run(top);
  await page.shot('1-radio', true);
  await page.click('#change');
  await page.run(top);
  await page.shot('2-bearbeiten', part.size === 'rechner');
  await page.click('#change');

  // The SD card shows the album, its star is the switch for playing at random
  await radio.tell('card');
  await page.until(shows('station', de ? 'Sommerabend' : 'Summer Evening') + ' && ' + shows('first', artist), 'SD-Karte spielt');
  await page.is(`document.querySelector('#favourite').hidden && !document.querySelector('#shuffle').hidden && !document.querySelector('#list .on, #chips .on')`, 'Taste für die Zufallswiedergabe, kein Stern und kein Sender gewählt');
  const keys = await page.run(`(() => { const all = [...document.querySelectorAll('.keys button')].map(e => e.getBoundingClientRect()), band = document.querySelector('.band').getBoundingClientRect(), name = document.querySelector('#station').getBoundingClientRect(); return { order: [...document.querySelectorAll('.keys button')].map(e => e.id).join(' '), rows: new Set(all.map(r => r.y)).size, least: Math.min(...all.map(r => r.width)), free: band.right - name.right }; })()`);
  ok(keys.order === 'back play forward shuffle' && keys.rows === 1 && keys.least >= 44, 'vier Wiedergabetasten in einer Zeile: ' + JSON.stringify(keys));
  ok(keys.free < 30, 'der Name im Balken hat die ganze Breite: ' + keys.free);
  await page.is(`document.querySelector('#shuffle').getAttribute('aria-pressed') === 'false' && document.querySelector('#shuffle').getAttribute('aria-label') === '${de ? 'Zufallswiedergabe' : 'Shuffle'}'`, 'Zufallswiedergabe ist aus');
  const look = id => page.run(`(() => { const s = getComputedStyle(document.querySelector('#${id}')); return s.backgroundColor + ' ' + s.color; })()`), off = await look('shuffle');
  ok(off === await look('back') && off === await look('forward'), 'ausgeschaltet sieht die Taste aus wie Zurück und Vor');
  await page.run(top);
  await page.shot('11-sd-karte');
  await page.click('#shuffle');
  await page.until(`document.querySelector('#shuffle').getAttribute('aria-pressed') === 'true'`, 'Zufallswiedergabe an');
  const card = await radio.state();
  ok(card.shuffle && card.state === 'plays' && await look('shuffle') === 'rgb(242, 194, 48) rgb(26, 21, 0)', 'Zufallswiedergabe im Radio, der Titel spielt weiter, die Taste ist gelb mit dunklem Symbol');
  await page.run(top);
  await page.shot('11-sd-karte-zufällig');
  await page.click('#shuffle');
  await page.until(`document.querySelector('#shuffle').getAttribute('aria-pressed') === 'false'`, 'Zufallswiedergabe wieder aus');
  await radio.tell('shuffle 1');
  await page.until(`document.querySelector('#shuffle').getAttribute('aria-pressed') === 'true'`, 'Zufallswiedergabe am Gerät geschaltet');
  await radio.tell('shuffle 0');
  await page.click('[data-at=play4]');
  await page.until(shows('station', de ? 'Jazz am Abend' : 'Jazz at Night') + ` && !document.querySelector('#favourite').hidden && document.querySelector('#shuffle').hidden`, 'zurück zum Sender');

  // The time of the radio
  await radio.tell('time 0');
  await page.until(shows('clock', '--:--') + ' && ' + shows('date', de ? 'Uhrzeit wird geholt...' : 'Getting the time...'), 'Striche ohne Uhrzeit: ' + await page.text('#date'));
  await radio.tell('time 1');
  await page.until(`/^\\d\\d:\\d\\d$/.test(document.querySelector('#clock').textContent)`, 'Uhrzeit wieder da');

  // A hidden page asks nothing
  await sleep(600);
  await page.run(`Object.defineProperty(document, 'hidden', { value: true, configurable: true }); document.dispatchEvent(new Event('visibilitychange'))`);
  await sleep(300);
  const requests = page.requests.length;
  await sleep(6000);
  ok(page.requests.length === requests, 'verdeckte Seite fragt nicht ab');
  await page.run(`delete document.hidden; document.dispatchEvent(new Event('visibilitychange'))`);
  await sleep(500);
  ok(page.requests.length > requests, 'sichtbare Seite fragt wieder ab');
}

// Sound, system, the Wi-Fi and the setup.
async function settings(part) {
  const { page, radio, de, lang, check } = part, ok = check.bind(part);
  await radio.tell('stations 70');
  await page.ready(70);
  await page.click('#tab-sound');
  await page.click('#scan');
  await page.until(`document.querySelectorAll('#devices button').length === 3`, 'Geräte gefunden', 12000);
  await page.until(`document.querySelector('#scan-state').textContent.includes('${de ? 'tippen' : 'Tap'}')`, 'Suche beendet');
  await page.run(top);
  await page.shot('7-ton');
  await page.click('#devices button:nth-child(2)');
  await page.until(shows('device', `${HEADPHONES[lang]}, ${de ? 'verbunden' : 'connected'}`), 'Gerät verbunden');
  await page.is(`document.querySelector('#link-sound').textContent.includes('${HEADPHONES[lang]}') && !document.querySelector('#link-sound').matches('.off')`, 'Gerät oben rechts');
  await page.click('#forget');
  await page.until(isOpen('question'), 'Rückfrage beim Vergessen');
  await page.click('#no');
  ok((await radio.state()).deviceName !== '', 'Gerät behalten');
  await page.click('#forget');
  await page.key('Escape');
  await page.until(`!${isOpen('question')}`, 'Rückfrage mit Escape geschlossen');
  ok((await radio.state()).deviceName !== '', 'Gerät nach Escape behalten');
  await page.click('#forget');
  await page.click('#yes');
  await page.until(`document.querySelector('#forget').hidden`, 'Gerät vergessen');
  await page.until(`document.querySelector('#second').textContent.includes('${de ? 'Ton' : 'Sound'}') && document.querySelector('#link-sound').matches('.off')`, 'Hinweis auf die Gerätesuche');
  await page.click('[name=output][value="0"]');
  await page.until(`document.querySelector('#bluetooth').hidden && document.querySelector('#link-sound').textContent.includes('DAC')`, 'Ausgabe DAC');
  await page.click('[name=output][value="1"]');
  await page.until(`!document.querySelector('#bluetooth').hidden`, 'Ausgabe Bluetooth');

  // System
  await page.click('#tab-system');
  await page.until(`document.querySelectorAll('#zone option').length > 20 && document.querySelector('#version').textContent`, 'System geladen');
  await page.run(top);
  await page.shot('9-system');
  await page.set('#zone', '2');
  await sleep(700);
  ok((await radio.state()).zone === 2, 'Zeitzone im Radio');
  await page.until(`document.querySelector('#zone-box b').textContent && document.querySelector('#zone').selectedOptions[0].textContent.startsWith(document.querySelector('#zone-box b').textContent + ' (') && document.querySelector('#zone').selectedOptions[0].textContent.includes(document.querySelector('#cities').textContent)`, 'gewählte Zeitzone und ihre Städte');

  // Wi-Fi
  await page.click('#wifi');
  await page.click('#search');
  await page.until(`document.querySelectorAll('#networks button').length === 4`, 'WLANs gefunden');
  await page.click('#networks button:nth-child(1)');
  await page.is(`document.querySelector('#password').value === '' && document.querySelector('#password').type === 'password'`, 'Passwort ist nicht vorbelegt und verdeckt');
  await page.type('#password', 'falsch123');
  await page.shot('10-wlan');
  await page.type('#password', 'falsch1');
  await page.key('Enter');
  await page.until(`document.querySelector('#join-error').textContent !== ''`, 'zu kurzes Passwort');
  await page.is(inView('join-error'), 'Meldung im WLAN-Dialog ist zu sehen');
  await page.type('#password', 'falsch123');
  await page.click('#join .main');
  ok(await radio.expect('wifi') === `wifi ${WIFI[lang]}|falsch123`, 'Zugangsdaten im Radio');
  await page.until(message(de ? 'nicht geklappt' : 'did not work'), 'WLAN gescheitert');
  await page.is(`document.querySelector('#password').value === ''`, 'Passwort aus der Seite gelöscht');

  // Restart, only the question
  await page.click('#restart');
  await page.until(isOpen('question'), 'Rückfrage beim Neustart');
  await page.click('#no');

  await setup(part, ok);
}

// The screenshot and the settings of the display.
async function display(part) {
  const { page, radio, de, lang, check } = part, ok = check.bind(part), shots = () => page.requests.filter(r => r === '/api/screenshot').length;
  // The picture must be the one of the display, pixel by pixel in natural colours
  const same = async (what, name) => {
    await page.click('#picture-save');
    const png = readPng(await part.download(name)), px = await radio.picture();
    let wrong = 0;
    for (let i = 0; i < px.length; i++) {
      const [r, g, b] = png.at(i % LCD_WIDTH, Math.floor(i / LCD_WIDTH)), c = px[i];
      if (Math.abs(r - (c >> 11) * 255 / 31) > 1 || Math.abs(g - (c >> 5 & 63) * 255 / 63) > 1 || Math.abs(b - (c & 31) * 255 / 31) > 1) wrong++;
    }
    ok(png.width === LCD_WIDTH && png.height === LCD_HEIGHT && wrong === 0, `${what}: ${png.width}x${png.height}, ${wrong} falsche Pixel`);
  };
  const taken = `!document.querySelector('#picture-again').disabled && !document.querySelector('#picture-save').disabled && document.querySelector('#picture-state').textContent === ''`;
  const fileName = async () => `cyd-radio_${(await radio.state()).now.slice(0, 16).replace('T', '_').replace(':', '-')}.png`;
  await radio.tell('stations 70');
  await radio.command('station 1');
  await page.ready(70);
  await page.until(shows('first', TITLE[lang][0]), 'Sender spielt');
  ok(shots() === 0, 'ohne die Seite Display gibt es keinen Screenshot');
  await page.click('#tab-display');
  await page.until(taken, 'Screenshot beim Öffnen');
  await page.run(top);
  await page.shot('8-display', true);
  await same('Screenshot', await fileName());
  await sleep(5500);
  ok(shots() === 1, `Screenshot nur beim Öffnen, nicht laufend: ${shots()}`);
  await radio.tell('page 1');
  await page.click('#picture-again');
  await page.until(taken, 'neu aufgenommen');
  await same('Screenshot der Senderliste', await fileName());
  ok(shots() === 2, 'ein Screenshot je Tastendruck');
  await radio.tell('page 0');

  // Messages, the last picture stays
  page.expected.push('503');
  await radio.tell('heap 20000');
  await page.click('#picture-again');
  await sleep(1500);
  await radio.tell('heap 60000');
  await page.until(`document.querySelector('#picture-state').textContent.length > 20 && !document.querySelector('#picture-again').disabled`, 'Meldung bei zu wenig Speicher');
  ok(!/speicher|memory|503/i.test(await page.text('#picture-state')), 'verständliche Meldung: ' + await page.text('#picture-state'));
  await page.layout('Meldung unter dem Screenshot');
  await radio.tell('display 0');
  await page.click('#picture-again');
  await page.until(`document.querySelector('#picture-state').textContent.includes('${de ? 'nicht geklappt' : 'did not work'}')`, 'Display nicht lesbar: ' + await page.text('#picture-state'));
  await page.is(`!document.querySelector('#picture-save').disabled && document.querySelector('#message').textContent === ''`, 'das letzte Bild bleibt');
  await radio.tell('display 1');
  // The connection breaks while the picture is on its way
  await page.run(`(() => { const get = window.fetch; window.fetch = async (path, options) => { const r = await get(path, options); if (path !== '/api/screenshot') return r; window.fetch = get; const data = await r.arrayBuffer(); return new Response(data.slice(0, data.byteLength / 2)); }; })()`);
  await page.click('#picture-again');
  await page.until(`document.querySelector('#picture-state').textContent.includes('${de ? 'nicht geklappt' : 'did not work'}')`, 'halbes Bild gilt nicht');
  await page.click('#picture-again');
  await page.until(taken, 'danach wieder ein Bild');

  // Settings beside it
  await page.set('#brightness', '40', 'input');
  await page.click('#rotated');
  await sleep(1000);
  const s = await radio.state();
  ok(s.brightness === 40 && !s.rotated && await page.text('#percent') === '40 %', 'Helligkeit und Bildlage im Radio');
  await page.click('#rotated');
  await page.set('#language', de ? '1' : '0');
  await page.until(`document.documentElement.lang === '${de ? 'en' : 'de'}' && document.querySelector('#tab-sound').textContent === '${de ? 'Sound' : 'Ton'}'`, 'Sprache über die Seite');
  await page.click('#tab-system');
  await page.until(`document.querySelector('#zone-box b').textContent === '${de ? 'Central Europe' : 'Mitteleuropa'}'`, 'Zeitzonen in der neuen Sprache');
  await radio.tell('language ' + (de ? 0 : 1));
  await page.until(`document.documentElement.lang === '${lang}' && document.querySelector('#zone-box b').textContent === '${de ? 'Mitteleuropa' : 'Central Europe'}'`, 'Sprache vom Gerät');
}

async function setup(part, ok) {
  const { page, radio, de, lang } = part;
  await radio.tell('page ' + PAGE_SETUP);
  await page.load();
  await page.until(`document.querySelectorAll('#networks button').length === 4 && document.documentElement.lang === '${lang}'`, 'Einrichtungsseite');
  await page.unique();
  await page.shot('12-einrichtung');
  await page.click('#language');
  await sleep(400);
  ok((await radio.state()).language !== lang, 'Sprache in der Einrichtung');
  await page.click('#language');
  await page.click('#networks button:nth-child(1)');
  await page.is(`document.querySelector('#password').value === '' && document.querySelector('#password').type === 'password'`, 'Passwort in der Einrichtung ist leer und verdeckt');
  await page.click('#show');
  await page.is(`document.querySelector('#password').type === 'text'`, 'Passwort anzeigen');
  await page.click('#show');
  await page.type('#password', 'richtig123');
  await page.click('#save');
  ok(await radio.expect('wifi') === `wifi ${WIFI[lang]}|richtig123`, 'Zugangsdaten aus der Einrichtung');
  await page.until(`document.querySelector('#state').textContent.includes('${de ? 'Verbunden' : 'Connected'}')`, 'Einrichtung gelungen');
  await page.layout('Einrichtung mit Ergebnis');
  await radio.tell('page ' + PAGE_RADIO);
}

// Every view at every width with an empty list, one station, a full list, the longest texts and the SD card.
async function widths(part) {
  const { page, radio, check } = part;
  for (const [command, count] of [['stations 0', 0], ['stations 1', 1], ['stations 70', 70], ['long 70', 70]]) {
    await radio.tell(command);
    if (count) await radio.command('station 1');
    if (command === 'long 70') await radio.tell('title 77'); // 127 times the widest letter
    await page.ready(count);
    for (const width of WIDTHS) {
      const what = `${command}, ${width} Pixel`;
      await page.resize({ width, height: width < 700 ? 740 : 900, deviceScaleFactor: 1, mobile: width < 700 });
      await page.layout(`Radio, ${what}`);
      const columns = await page.run(`new Set([...document.querySelectorAll('#list [data-at^=play]')].map(e => e.getBoundingClientRect().left)).size`);
      if (count === 70) check.call(part, columns === { 360: 1, 390: 1, 768: 2, 1280: 4, 1920: 4 }[width], `${columns} Spalten bei ${width} Pixeln`);
      if (command === 'stations 70') await page.is(`new Set([...document.querySelectorAll('#list li')].map(e => e.offsetHeight)).size === 1`, 'alle Zeilen sind gleich hoch, ' + what);
      await page.run(`setChanging(true)`);
      await page.layout(`Bearbeiten, ${what}`);
      await page.run(`setChanging(false); openSorting()`);
      await page.layout(`Sortieren, ${what}`);
      await page.run(`tapRow(rows.children[0])`);
      await page.layout(`Sortieren mit Auswahl, ${what}`);
      await page.run(`closeSorting()`);
      await page.run(`openEdit(1)`);
      await page.layout(`Sender bearbeiten, ${what}`);
      await page.run(`byId('edit-error').textContent = TEXTS[language].errors.chars; void question(text('clearTitle', 1), text('clearText', stationName(1)), text('clear'))`);
      await page.layout(`Rückfrage, ${what}`);
      await page.run(`answerQuestion(false); byId('edit').close(); message(text('exportMany', 35), 0)`);
      await page.layout(`Meldung, ${what}`);
      await page.run(`message('')`);
      if (command === 'long 70' || command === 'stations 0') {
        for (const tab of ['sound', 'display', 'system']) {
          await page.run(`openTab('${tab}')`);
          await page.until(`queued === 0`, 'geladen');
          await page.layout(`${tab}, ${what}`);
        }
        await page.run(`byId('wifi').click(); searchNetworks()`);
        await page.until(`document.querySelectorAll('#networks button').length === 4`, 'WLANs gefunden');
        await page.layout(`WLAN, ${what}`);
        await page.run(`closeJoin(); openTab('radio')`);
      }
    }
  }
  // The SD card has a fourth key for playback
  await radio.tell('card');
  await page.ready(70);
  await page.until(`!document.querySelector('#shuffle').hidden`, 'SD-Karte gewählt');
  for (const width of WIDTHS) {
    await page.resize({ width, height: width < 700 ? 740 : 900, deviceScaleFactor: 1, mobile: width < 700 });
    await page.layout(`SD-Karte, ${width} Pixel`);
    await page.is(`new Set([...document.querySelectorAll('.keys button')].map(e => e.getBoundingClientRect().y)).size === 1`, `vier Wiedergabetasten in einer Zeile, ${width} Pixel`);
  }
}

// Breaks connections on purpose. A command with a final value is repeated once, everything else is not.
async function broken(part) {
  const { page, radio, check } = part, ok = check.bind(part);
  await page.ready(25);
  await page.run('clearTimeout(pollTimer); poll = () => {}');
  page.expected = ['net::ERR_', 'status of 409'];
  let breaks = 0, seen = [], hold = false, held;
  page.paused = p => {
    seen.push(p.request.postData);
    if (hold) {
      held = p.requestId;
      return;
    }
    if (breaks > 0) {
      breaks--;
      page.send('Fetch.failRequest', { requestId: p.requestId, errorReason: 'ConnectionReset' });
    } else {
      page.send('Fetch.continueRequest', { requestId: p.requestId });
    }
  };
  // Sends a request while the next `count` connections break. Returns the number of attempts and whether an answer arrived.
  const attempt = async (count, body, path = '/api/do') => {
    [breaks, seen] = [count, []];
    const answered = await page.run(`ask(${JSON.stringify(path)}, ${JSON.stringify(body)}).then(() => 'yes', e => e instanceof Refusal ? 'refused' : 'no')`);
    return `${seen.length} ${answered}` + (seen.every(b => b === body) ? '' : ' changed');
  };
  // Before the radio receives the command and after it has carried it out
  for (const requestStage of ['Request', 'Response']) {
    await page.send('Fetch.enable', { patterns: [{ urlPattern: '*/api/*', requestStage }] });
    for (const command of ['bluetooth 0', 'play 1', 'station 3', 'volume 6', 'favourite 3 1', 'brightness 70', 'rotated 1', 'shuffle 0', 'language 0', 'zone 1']) {
      const result = await attempt(1, command);
      ok(result === '2 yes', `${command}: einmal wiederholt (${requestStage}): ${result}`);
    }
    const s = await radio.state();
    ok(s.slot === 3 && s.wanted && s.volume === 6 && s.favourite && s.brightness === 70 && s.zone === 1, 'Zustand nach den Wiederholungen: ' + JSON.stringify(s));
    ok(await attempt(2, 'volume 7') === '2 no', 'nach zwei Abbrüchen kein dritter Versuch');
    await page.is(`document.querySelector('#message').textContent === text('offline')`, 'Meldung nach zwei Abbrüchen');
    ok(await attempt(0, 'volume 5') === '1 yes', 'ohne Abbruch nur ein Versuch');
    await page.is('!offline', 'Meldung verschwindet mit der nächsten Antwort');
    for (const command of ['step 1', 'apply 1', 'discard 1', 'forget', 'scan 0', 'restart']) {
      if (requestStage === 'Response' && command === 'restart') continue;
      ok(await attempt(1, command) === '1 no', `${command}: nicht wiederholt (${requestStage})`);
    }
    ok(await attempt(1, 'play 1\nx', '/api/wifi') === '1 no', 'nur Befehle werden wiederholt');
  }
  await page.send('Fetch.enable', { patterns: [{ urlPattern: '*/api/*' }] });
  ok(await attempt(0, 'station 40') === '1 refused', 'nach einer Ablehnung nicht wiederholt');
  hold = true;
  await page.run('window.timeout = AbortSignal.timeout; AbortSignal.timeout = () => timeout.call(AbortSignal, 300)');
  ok(await attempt(0, 'volume 4') === '1 no', 'nach einer Zeitüberschreitung nicht wiederholt');
  // Without this, the browser may still send the held request when the interception ends
  await page.send('Fetch.failRequest', { requestId: held, errorReason: 'Aborted' }).catch(() => {});
  await page.send('Fetch.disable');
  const { volume } = await radio.state();
  ok(volume === 5, 'Lautstärke unverändert: ' + volume);
}

// Other devices ask for the state all the time, the requests of the page must still arrive. The server keeps two connections and may replace a new one before it has read its request, the page then repeats the command.
async function crowded(part) {
  const { page, port, check } = part;
  let busy = true, others = 0;
  // Opens a connection of its own for each request and sometimes leaves it open like a browser does
  const visit = () => new Promise(done => {
    const c = connect(port, '127.0.0.1');
    c.on('error', () => {});
    c.on('close', done);
    c.once('data', () => { others++; if (Math.random() < 0.5) c.destroy(); });
    c.write(`GET /api/state HTTP/1.1\r\nHost: localhost:${port}\r\n\r\n`);
    setTimeout(() => c.destroy(), 200);
  });
  const visitor = Promise.all([0, 1].map(async () => {
    while (busy) {
      await visit();
      await sleep(Math.random() * 20);
    }
  }));
  await page.ready(25);
  page.expected = ['net::ERR_']; // the browser reports each replaced connection
  const lost = await page.run(`(async () => { let n = 0; for (let i = 0; i < 150; i++) { try { await ask('/api/do', 'volume ' + i % 15); } catch { n++; } await new Promise(r => setTimeout(r, i % 30)); } return n; })()`);
  const pictures = await page.run(`(async () => { let n = 0; for (let i = 0; i < 5; i++) { try { n += (await ask('/api/screenshot', undefined, 'arrayBuffer')).byteLength > 1000; } catch { } } return n; })()`);
  busy = false;
  await visitor;
  // A question that follows another one at once gets its own answer
  const answer = await page.run(`(async () => { question('1', '', ''); byId('no').click(); const second = question('2', '', ''); setTimeout(() => byId('yes').click(), 200); return second; })()`);
  check.call(part, answer === true, 'Antwort auf eine sofort folgende Rückfrage');
  check.call(part, lost === 0 && pictures === 5 && others > 50, `${lost} von 150 Befehlen und ${5 - pictures} von 5 Screenshots verloren, während andere Geräte ${others} Mal abfragten`);
}

const program = execFileSync('python3', ['-B', '-c', 'import web; print(web.build())'], { cwd: TOOLS, encoding: 'utf8' }).trim();
const tasks = [];
for (const [name, test] of [['radio', radioPage], ['system', settings], ['display', display], ['bedienen', operate], ['sortieren', sorting]]) {
  for (const lang of ['de', 'en']) for (const size of Object.keys(SIZES)) tasks.push({ name: `${name} ${lang} ${size}`, test, lang, size });
}
for (const lang of ['de', 'en']) tasks.push({ name: `breiten ${lang}`, test: widths, lang });
tasks.push({ name: 'abbruch', test: broken, lang: 'de', size: 'rechner' });
tasks.push({ name: 'andrang', test: crowded, lang: 'de', size: 'rechner' });
const texts = process.argv.slice(3), wanted = tasks.filter(t => texts.length === 0 || texts.some(text => t.name.includes(text)));
const running = new Set();
for (const signal of ['SIGINT', 'SIGTERM']) {
  process.on(signal, async () => {
    await Promise.all([...running].map(p => p.stop()));
    process.exit(1);
  });
}
let checks = 0, failed = 0, next = 0;
await Promise.all(Array.from({ length: AT_ONCE }, async () => {
  while (next < wanted.length) {
    const task = wanted[next++], part = new Part(program, task.lang, task.size), start = Date.now();
    running.add(part);
    try {
      await part.start();
      await task.test(part);
    } catch (e) {
      part.check(false, 'abgebrochen: ' + e.stack);
    }
    const { problems = [], parallel = [], outside = [] } = part.page || {};
    part.check(problems.length === 0, 'Meldungen in der Konsole des Browsers: ' + problems.join(', '));
    part.check(parallel.length === 0, 'höchstens eine Anfrage gleichzeitig, aber: ' + parallel.slice(0, 5).join(', '));
    part.check(outside.length === 0, 'Anfragen an andere Adressen: ' + outside.join(', '));
    await part.stop();
    running.delete(part);
    checks += part.checks;
    failed += part.errors.length;
    console.log([`${task.name}: ${part.errors.length ? 'fehlgeschlagen' : 'bestanden'}, ${Math.round((Date.now() - start) / 1000)} s`, ...part.errors.map(e => '  Fehler: ' + e)].join('\n'));
  }
}));
console.log(`${checks} Prüfungen, ${failed} Fehler, Bilder in ${OUT}`);
process.exit(failed > 0 ? 1 : 0);
