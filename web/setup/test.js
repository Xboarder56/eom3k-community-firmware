// test.js: WiFi Setup's page against the device's own code.
//
// The page is not tested against a pretended device written in JavaScript: tools/wifi-setup/sim.c
// is built from the firmware's files (the rules, the request handlers, the name answers, the
// sockets, the packed page) and runs on this computer's own address. Only the ESP-IDF calls are
// pretended, and this test steers them: a phone joins, the station comes up or fails, the motor
// starts. First the answers are checked over plain sockets, then the page in a browser.
//
//   node web/setup/test.js
//
// Needs a C compiler, and Playwright as web/ui/tests does (PLAYWRIGHT, CHROMIUM). SHOTS=dir:
// screenshots. Only 127.0.0.1 is asked. Exit status 1 if a check fails.
'use strict';

const dgram = require('dgram');
const fs = require('fs');
const http = require('http');
const net = require('net');
const os = require('os');
const path = require('path');
const zlib = require('zlib');
const { execFileSync, spawn } = require('child_process');

const ROOT = path.join(__dirname, '..', '..');
const { chromium } = require(process.env.PLAYWRIGHT || 'playwright');
const SHOTS = process.env.SHOTS;

let n = 0;
let fails = 0;
function check(name, ok, detail) {
  n++;
  if (!ok) fails++;
  console.log((ok ? 'ok   ' : 'FAIL ') + name + (ok || detail === undefined ? '' : ' -> ' + JSON.stringify(detail)));
}
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

function freePort(udp) {
  return new Promise((resolve) => {
    if (udp) {
      const s = dgram.createSocket('udp4');
      s.bind(0, '127.0.0.1', () => {
        const p = s.address().port;
        s.close(() => resolve(p));
      });
    } else {
      const s = net.createServer();
      s.listen(0, '127.0.0.1', () => {
        const p = s.address().port;
        s.close(() => resolve(p));
      });
    }
  });
}

// The simulator: a line in, lines out until one that begins with "ok" or "error".
class Sim {
  static async start(dir, ...flags) {
    const sim = new Sim();
    sim.port = await freePort(false);
    sim.dns = await freePort(true);
    sim.base = 'http://127.0.0.1:' + sim.port;
    sim.calls = [];
    sim.waiting = [];
    sim.proc = spawn(path.join(dir, 'sim-checked'), [String(sim.port), String(sim.dns), ...flags], { stdio: ['pipe', 'pipe', 'pipe'] });
    sim.err = '';
    sim.proc.stderr.on('data', (d) => (sim.err += d));
    sim.exit = new Promise((r) => sim.proc.on('exit', (code, signal) => r({ code, signal })));
    let buf = '';
    const ready = new Promise((r) => (sim.onReady = r));
    sim.proc.stdout.on('data', (d) => {
      buf += d;
      let i;
      while ((i = buf.indexOf('\n')) >= 0) {
        const line = buf.slice(0, i);
        buf = buf.slice(i + 1);
        if (line === 'ready') sim.onReady();
        else if (line.startsWith('call ')) sim.calls.push(line.slice(5));
        else if (sim.waiting.length) sim.waiting.shift()(line);
      }
    });
    await ready;
    return sim;
  }
  cmd(line) {
    return new Promise((r) => {
      this.waiting.push(r);
      this.proc.stdin.write(line + '\n');
    });
  }
  // "ok state=choose result= phones=1 ..." as an object.
  async state() {
    const out = {};
    for (const part of (await this.cmd('state')).split(' ').slice(1)) {
      const i = part.indexOf('=');
      out[part.slice(0, i)] = part.slice(i + 1);
    }
    return out;
  }
  async until(name, limit = 5000) {
    const end = Date.now() + limit;
    let s;
    do {
      s = await this.state();
      if (s.state === name) return s;
      await sleep(50);
    } while (Date.now() < end);
    return s;
  }
  count(prefix) {
    return this.calls.filter((c) => c.startsWith(prefix)).length;
  }
  async stop() {
    this.proc.stdin.write('quit\n');
    const how = await this.exit;
    return how;
  }
}

// One request over a plain socket, as bytes: what comes back until the device closes.
function raw(port, text, opts = {}) {
  return new Promise((resolve) => {
    const s = net.connect(port, '127.0.0.1');
    const chunks = [];
    const t0 = Date.now();
    s.on('connect', async () => {
      const parts = Array.isArray(text) ? text : [text];
      for (let i = 0; i < parts.length; i++) {
        if (i) await sleep(opts.gap || 200);
        if (!s.destroyed) s.write(parts[i]);
      }
    });
    s.on('data', (d) => chunks.push(d));
    const done = (how) => resolve({ how, ms: Date.now() - t0, bytes: Buffer.concat(chunks), text: Buffer.concat(chunks).toString('latin1') });
    s.on('close', () => done('closed'));
    s.on('error', (e) => done(e.code));
    s.setTimeout(opts.timeout || 8000, () => {
      s.destroy();
      done('timeout');
    });
  });
}
const get = (sim, p, host) => raw(sim.port, 'GET ' + p + ' HTTP/1.1\r\nHost: ' + (host || '127.0.0.1:' + sim.port) + '\r\n\r\n');
const post = (sim, p, body, extra = '') =>
  raw(sim.port, 'POST ' + p + ' HTTP/1.1\r\nHost: 127.0.0.1:' + sim.port + '\r\n' + extra + 'Content-Length: ' + Buffer.byteLength(body) + '\r\n\r\n' + body);
const bodyOf = (r) => r.bytes.slice(r.bytes.indexOf('\r\n\r\n') + 4);

function dnsAsk(port, name, type) {
  return new Promise((resolve) => {
    const s = dgram.createSocket('udp4');
    const labels = name.split('.').map((l) => Buffer.concat([Buffer.from([l.length]), Buffer.from(l)]));
    const q = Buffer.concat([Buffer.from([0x12, 0x34, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0]), ...labels, Buffer.from([0, type >> 8, type & 255, 0, 1])]);
    const t = setTimeout(() => {
      s.close();
      resolve(null);
    }, 600);
    s.on('message', (m) => {
      clearTimeout(t);
      s.close();
      resolve({ q, m });
    });
    s.send(name === '!' ? Buffer.from('hello?') : q, port, '127.0.0.1');
  });
}

async function sockets(dir, served) {
  const sim = await Sim.start(dir);
  let r = await get(sim, '/');
  check('nothing listens before a setup has begun', r.how === 'ECONNREFUSED', r.how);

  const begun = await sim.cmd('begin');
  check('the setup begins, with a name and a password of its own', /^ok begin=0 ssid=EOM-[A-Z2-9]{4} pass=[a-z]{4}-[a-z]{4}-[a-z]{4}$/.test(begun), begun);
  const pass = begun.split('pass=')[1];
  let st = await sim.until('wait_phone');
  check('its network opens after the look for networks, on the strongest one\'s channel',
    st.state === 'wait_phone' && sim.calls.join('|').startsWith('sta_idle|scan_start|ap_open ') && /channel=6$/.test(sim.calls[2]) && sim.calls[3] === 'serve_start', sim.calls);

  r = await get(sim, '/');
  const page = zlib.gunzipSync(bodyOf(r));
  check('the page is served, packed, and is the source', /^HTTP\/1\.1 200 OK\r\n/.test(r.text) && /Content-Encoding: gzip\r\n/.test(r.text) && page.equals(served), r.text.slice(0, 200));
  check('the answer says how long it is, and the connection is closed after it', r.how === 'closed' && new RegExp('Content-Length: ' + bodyOf(r).length + '\r\n').test(r.text));
  check('nothing may be loaded into the page from elsewhere, and no page may frame it', /Content-Security-Policy: default-src 'none';.*frame-ancestors 'none'/.test(r.text));

  for (const [host, p] of [['captive.apple.com', '/hotspot-detect.html'], ['connectivitycheck.gstatic.com', '/generate_204'], ['example.org', '/']]) {
    r = await get(sim, p, host);
    check('a phone\'s check at ' + host + ' is sent to the page', /^HTTP\/1\.1 302 /.test(r.text) && r.text.includes('Location: ' + sim.base + '/\r\n') && bodyOf(r).length > 0, r.text.slice(0, 160));
  }
  r = await get(sim, '/status');
  const status = JSON.parse(bodyOf(r).toString('utf8'));
  check('the status lists each network once, strongest first', status.networks.map((x) => x.ssid + x.rssi).join() === 'Home-48,Café "Q" & <b>-63,Guests-70,Old router-80', status.networks);
  check('an open network of the home network\'s name does not stand for it', status.networks[0].sec === 'psk', status.networks[0]);
  check('the status has no password in it', !r.text.includes(pass) && !('pass' in status) && status.ap === begun.match(/ssid=(\S+)/)[1]);
  st = await sim.until('choose');
  check('a request from the page counts as a phone', st.state === 'choose', st);

  for (const p of ['/ws', '/config', '/api/config', '/index.html', '/update']) {
    r = await get(sim, p);
    check('the setup network does not serve ' + p, /^HTTP\/1\.1 404 /.test(r.text), r.text.slice(0, 40));
  }
  const form = 's=Home&k=correct+horse';
  r = await post(sim, '/join', form);
  check('a join without the token is refused', /^HTTP\/1\.1 403 /.test(r.text), r.text.slice(0, 40));
  r = await post(sim, '/join', 't=aaaaaaaaaaaa&' + form);
  check('a join with a guessed token is refused', /^HTTP\/1\.1 403 /.test(r.text), r.text.slice(0, 40));
  r = await post(sim, '/join', 't=' + status.t + '&' + form, 'Origin: http://evil.example\r\n');
  check('a join that another page asks for is refused', /^HTTP\/1\.1 403 /.test(r.text), r.text.slice(0, 40));
  r = await post(sim, '/join', 't=' + status.t + '&s=Home&k=', 'Origin: ' + sim.base + '\r\n');
  check('a join without a password is refused where the name was heard with one', /^HTTP\/1\.1 409 /.test(r.text) && bodyOf(r).toString() === '{"ok":false,"error":"needs_password"}', r.text.slice(0, 60));
  r = await post(sim, '/join', 't=' + status.t + '&s=Old+router&k=', 'Origin: ' + sim.base + '\r\n');
  check('and where it was heard with security the device does not join', /^HTTP\/1\.1 409 /.test(r.text) && bodyOf(r).toString() === '{"ok":false,"error":"security"}', r.text.slice(0, 60));
  await sleep(100);
  check('none of them reached the driver', sim.count('sta_try') === 0, sim.calls);

  // A browser's spare connection that says nothing, and a request that comes in two pieces.
  const silent = raw(sim.port, [], { timeout: 9000 });
  const t0 = Date.now();
  r = await get(sim, '/status');
  check('a silent connection does not hold up the next one', /^HTTP\/1\.1 200 /.test(r.text) && Date.now() - t0 < 1000, Date.now() - t0);
  r = await raw(sim.port, ['GET /status HTTP/1.1\r\nHo', 'st: 127.0.0.1:' + sim.port + '\r\n\r\n']);
  check('a request in two pieces is answered', /^HTTP\/1\.1 200 /.test(r.text), r.text.slice(0, 40));
  const s = await silent;
  check('the silent connection is closed after a few seconds', s.how === 'closed' && s.ms > 3000 && s.ms < 7000 && s.bytes.length === 0, { how: s.how, ms: s.ms });
  r = await raw(sim.port, 'GET / HTTP/1.1\r\nHost: 127.0.0.1:' + sim.port + '\r\nX: ' + 'a'.repeat(3000) + '\r\n\r\n');
  check('a request that is too long is refused', /^HTTP\/1\.1 400 /.test(r.text), r.text.slice(0, 40));
  r = await raw(sim.port, '\x16\x03\x01\x02\x00\x01\x00\x01\xfc\x03\x03' + '\x00'.repeat(40) + '\r\n\r\n');
  check('what is not HTTP is refused', /^HTTP\/1\.1 400 /.test(r.text), r.text.slice(0, 40));

  let d = await dnsAsk(sim.dns, 'captive.apple.com', 1);
  check('every name is the device', d && d.m.length === d.q.length + 16 && d.m.readUInt16BE(0) === 0x1234 && d.m.readUInt16BE(6) === 1 && d.m.slice(-4).join('.') === '127.0.0.1', d && d.m.toString('hex'));
  d = await dnsAsk(sim.dns, 'captive.apple.com', 28);
  check('a question for an IPv6 address gets "none", at once', d && d.m.length === d.q.length && d.m.readUInt16BE(6) === 0 && (d.m[3] & 15) === 0, d && d.m.toString('hex'));
  d = await dnsAsk(sim.dns, '!', 1);
  check('what is not a question gets no answer', d === null);

  // A real join over the socket, then every ending closes the sockets.
  r = await post(sim, '/join', 't=' + status.t + '&' + form, 'Origin: ' + sim.base + '\r\n');
  check('a join with the token is taken', /^HTTP\/1\.1 200 /.test(r.text) && bodyOf(r).toString() === '{"ok":true}', r.text.slice(0, 60));
  st = await sim.until('joining');
  check('the driver gets the name, and the log only the password\'s length', sim.calls.includes('sta_try ssid=Home key_len=13') && !sim.calls.join().includes('correct'), sim.calls.slice(-2));
  await sim.cmd('motor 40');
  st = await sim.until('off');
  check('a motor that starts ends the setup', st.state === 'off' && st.result === 'session', st);
  check('the attempt is given up, the network closed, the station given back',
    sim.calls.slice(-4).join('|') === 'sta_drop|serve_stop|ap_close|sta_restore' && sim.count('bt_restore') === 0, sim.calls.slice(-5));
  r = await get(sim, '/');
  check('nothing listens after it', r.how === 'ECONNREFUSED', r.how);
  d = await dnsAsk(sim.dns, 'captive.apple.com', 1);
  check('and no name is answered', d === null);
  const how = await sim.stop();
  check('the checked build found no fault (sockets)', how.code === 0 && !sim.err, { how, err: sim.err.slice(0, 400) });

  // As on the device: only what comes over its own network. On a computer that is nothing.
  const strict = await Sim.start(dir, '--strict');
  await strict.cmd('begin');
  await strict.until('wait_phone');
  r = await get(strict, '/status');
  check('a connection from outside the device\'s network is closed without an answer', (r.how === 'closed' || r.how === 'ECONNRESET') && r.bytes.length === 0, { how: r.how, n: r.bytes.length });
  await strict.stop();
}

async function browserTests(dir) {
  const browser = await chromium.launch(process.env.CHROMIUM ? { executablePath: process.env.CHROMIUM } : {});
  const problems = [];
  const asked = new Set();
  let shot = 0;

  async function open(sim, opts) {
    const ctx = await browser.newContext(Object.assign({ viewport: { width: 390, height: 844 }, colorScheme: 'dark' }, opts));
    const page = await ctx.newPage();
    page.on('pageerror', (e) => problems.push(String(e)));
    page.on('console', (m) => m.type() === 'error' && !/Failed to load resource|ERR_/.test(m.text()) && problems.push(m.text()));
    page.on('request', (q) => asked.add(new URL(q.url()).origin));
    await page.goto(sim.base + '/');
    return page;
  }
  const text = (page, sel) => page.locator(sel).innerText();
  const snap = async (page, name) => {
    if (SHOTS) await page.screenshot({ path: path.join(SHOTS, String(++shot).padStart(2, '0') + '-' + name + '.png') });
  };
  async function begun(...cmds) {
    const sim = await Sim.start(dir);
    for (const c of cmds) await sim.cmd(c);
    await sim.cmd('begin');
    await sim.until('wait_phone');
    await sim.cmd('phones 1');
    return sim;
  }
  async function finish(sim, name) {
    const how = await sim.stop();
    check('the checked build found no fault (' + name + ')', how.code === 0 && !sim.err, { how, err: sim.err.slice(0, 400) });
  }

  // ---- the good way (Bluetooth ran before it, and the device has a network already) ----
  let sim = await begun('bt 1', 'saved Old place');
  let page = await open(sim);
  await page.waitForSelector('button.net');
  check('the page opens on the list of networks', (await text(page, 'h2')) === 'Choose the network');
  const rows = await page.locator('ul li').allInnerTexts();
  check('the list: names as they are, what is open, what is too old', rows.map((r) => r.replace(/\s+/g, ' ').trim()).join('|') === 'Home|Café "Q" & <b>|Guests open|Old router old security|Other network…', rows);
  check('a name is text, never markup', (await page.locator('ul b').count()) === 0);
  check('a network that cannot be joined cannot be chosen', await page.locator('button.net', { hasText: 'Old router' }).isDisabled());
  check('the device knows that the page is open', (await sim.until('choose')).state === 'choose');
  await snap(page, 'list');

  await page.locator('button.net', { hasText: 'Home' }).click();
  check('choosing a network asks for its password', (await text(page, 'h2')) === 'Home' && (await page.locator('input[type=password]').count()) === 1);
  check('the password box has the keyboard', await page.evaluate(() => document.activeElement && document.activeElement.type === 'password'));
  check('before Join, the page says which saved network this one replaces', (await text(page, '#body')).includes('Replaces “Old place”, once joined.'));
  const joinBtn = page.locator('button.primary');
  await page.fill('input', 'short');
  check('Join waits for a password that can be one', await joinBtn.isDisabled());
  await page.fill('input', 'correct horse');
  check('and is there for one that can', await joinBtn.isEnabled());
  await snap(page, 'password');
  await joinBtn.click();
  await page.waitForFunction(() => document.getElementById('msg').textContent.startsWith('Joining'));
  check('the page says what the device is doing', (await text(page, '#msg')) === 'Joining “Home”…');
  check('the password is gone from the page', (await page.locator('input').count()) === 0 && !(await page.content()).includes('correct horse'));
  await sim.until('joining');
  check('the device tries it', sim.calls.includes('sta_try ssid=Home key_len=13'), sim.calls);
  check('nothing is saved before it works', sim.count('save') === 0);
  await snap(page, 'joining');

  await sim.cmd('sta up');
  await page.waitForSelector('.addr');
  check('joined: the page says so, with the address', (await text(page, '#msg')) === 'The device is on “Home”.' && (await text(page, '.addr')) === 'http://192.168.1.20');
  check('the page promises no link: the phone is not on that network yet', (await page.locator('a').count()) === 0);
  check('saved, with nothing but the length in the log', sim.calls.includes('save ssid=Home key_len=13'), sim.calls);
  check('Cancel has gone: there is nothing left to cancel', await page.locator('#cancel').isHidden());
  await snap(page, 'joined');
  let st = await sim.state();
  check('the device\'s network is still open for the page to read it', st.state === 'joined' && sim.count('ap_close') === 0, st);
  await sim.cmd('skip ' + 3000);
  st = await sim.until('done');
  check('it closes a few seconds after the page has read it', st.state === 'done' && sim.calls.slice(-3).join('|') === 'serve_stop|ap_close|sta_keep' && sim.count('bt_restore') === 0, sim.calls.slice(-4));
  await sim.cmd('skip 2000');
  check('Bluetooth is asked back two seconds later, once the web server had its turn', sim.calls.slice(-1)[0] === 'bt_restore joined=1' && sim.count('bt_restore') === 1, sim.calls.slice(-2));
  await sleep(4500);
  check('the page keeps the address when the network has gone', (await text(page, '.addr')) === 'http://192.168.1.20' && (await text(page, '#msg')) === 'The device is on “Home”.');
  check('the page kept nothing', await page.evaluate(() => localStorage.length === 0 && sessionStorage.length === 0 && document.cookie === ''));
  await sim.cmd('opened');
  st = await sim.until('off');
  check('the control page opened over the home network ends it', st.state === 'off' && st.result === 'done' && sim.count('bt_restore') === 1, st);
  await page.context().close();
  await finish(sim, 'the good way');

  // ---- a wrong password: back to the box, no new scan ----
  sim = await begun();
  page = await open(sim);
  await page.locator('button.net', { hasText: 'Home' }).click();
  await page.fill('input', 'wrong horse');
  await page.locator('button.primary').click();
  await sim.until('joining');
  await sim.cmd('sta fail 5');
  await sim.cmd('skip 8000');
  await page.waitForSelector('input[type=password]');
  check('wrong password: back at the password, with the reason', (await text(page, '#msg')) === 'Wrong password? Type it again.' && (await text(page, 'h2')) === 'Home');
  check('the box is empty', (await page.inputValue('input')) === '');
  check('no new look for networks was needed', sim.count('scan_start') === 1 && sim.count('ap_open') === 1, sim.calls);
  await snap(page, 'wrong-password');
  // The page is opened again (the phone had lost the device's network): straight to the same place.
  const again = await open(sim);
  await again.waitForSelector('input[type=password]');
  check('opened again after a failure: the same network, the same reason', (await text(again, 'h2')) === 'Home' && (await text(again, '#msg')) === 'Wrong password? Type it again.');
  await again.context().close();
  await sim.cmd('sta none');
  await page.fill('input', 'correct horse');
  await page.locator('button.primary').click();
  await sim.until('joining');
  await sleep(1300);
  check('the second attempt is shown as one, not as the old failure', (await text(page, '#msg')) === 'Joining “Home”…');
  await sim.cmd('sta up');
  await page.waitForSelector('.addr');
  check('the second attempt joins', sim.count('sta_try') === 2 && sim.calls.includes('save ssid=Home key_len=13'));
  await page.context().close();
  await finish(sim, 'wrong password');

  // ---- the phone loses the device's network during the attempt ----
  sim = await begun();
  page = await open(sim);
  await page.locator('button.net', { hasText: 'Home' }).click();
  await page.fill('input', 'correct horse');
  await page.locator('button.primary').click();
  await sim.until('joining');
  await page.context().setOffline(true);
  await page.waitForFunction(() => document.getElementById('msg').textContent.startsWith('No answer'), null, { timeout: 15000 });
  check('dropped: the page says only that, and points at the device\'s screen', (await text(page, '#msg')) === 'No answer from the device. Its screen shows how it ended, and what to do next.' && (await text(page, '#body')).trim() === '');
  await snap(page, 'no-answer');
  await sim.cmd('sta up');
  st = await sim.until('joined');
  check('the device goes on without the phone', st.state === 'joined' && sim.count('save') === 1, st);
  await page.context().setOffline(false);
  await page.waitForSelector('.addr');
  check('came back: the page shows how it ended', (await text(page, '#msg')) === 'The device is on “Home”.');
  await page.context().close();
  await finish(sim, 'dropped and back');

  // ---- dropped for good: the device closes its network by itself ----
  sim = await begun();
  page = await open(sim);
  await page.locator('button.net', { hasText: 'Home' }).click();
  await page.fill('input', 'correct horse');
  await page.locator('button.primary').click();
  await sim.until('joining');
  await page.context().setOffline(true);
  await sim.cmd('phones 0');
  await sim.cmd('skip 5000');
  await sim.cmd('sta up');
  await sim.until('joined');
  await sim.cmd('skip 3000');
  st = await sim.until('done');
  check('nobody left to read it: the network closes after 3 s, and the screen has the result', st.state === 'done' && st.ip === '192.168.1.20', st);
  await page.context().close();
  await finish(sim, 'dropped for good');

  // ---- look again; no networks; another network; an open one ----
  sim = await begun('nets none');
  page = await open(sim);
  await page.waitForSelector('button.other');
  check('nothing found: the page says what to do', (await text(page, '#body')).includes('No network found. Move the device closer to the router, then look again.'));
  await snap(page, 'none');
  await sim.cmd('scan hold');
  await sim.cmd('nets more');
  await page.locator('button', { hasText: 'Look again' }).click();
  await page.waitForSelector('.wait');
  check('looking again: it says so, and the button waits', (await text(page, '.wait')) === 'Looking for networks…' && (await page.locator('button', { hasText: 'Look again' }).isDisabled()));
  await sim.cmd('scan report');
  await page.waitForSelector('button.net:not(.other)');
  check('the new list is shown', (await page.locator('ul li').first().innerText()).trim() === 'Garden');
  check('no saved network: nothing is said to be replaced', !(await text(page, '#body')).includes('Replaces'));
  // A look whose result the device cannot have: the list stays, and the page says so.
  await sim.cmd('scan lost');
  await page.locator('button', { hasText: 'Look again' }).click();
  await sim.cmd('scan report');
  await page.waitForFunction(() => document.getElementById('body').textContent.includes('could not look'));
  check('a look that failed: said, and the list from before stays', (await text(page, '#body')).includes('The device could not look for networks just now. Look again.') &&
    (await page.locator('ul li').first().innerText()).trim() === 'Garden' && (await page.locator('button', { hasText: 'Look again' }).isEnabled()));
  // A busy place: more access points than the device reads.
  await sim.cmd('nets many');
  await page.locator('button', { hasText: 'Look again' }).click();
  await sim.cmd('scan report');
  await page.waitForFunction(() => document.getElementById('body').textContent.includes('More networks here'));
  const crowd = await page.locator('ul li').allInnerTexts();
  check('more networks than the device reads: none without a password is listed, and the page says why',
    crowd.length === 13 && !crowd.join('|').includes('Free WiFi') && !crowd.join('|').includes('open') && crowd[0].trim() === 'Garden' &&
    (await text(page, '#body')).includes('those without a password are not listed and cannot be joined'), crowd);
  await snap(page, 'crowd');

  await page.locator('button.other').click();
  check('another network: its name is typed', (await text(page, 'h2')) === 'Other network' && (await page.locator('input').count()) === 2);
  await page.locator('input[aria-label="Network name"]').fill('Hidden é');
  await page.locator('input[aria-label="Password"]').fill('p%ss w+rd=1&x');
  await snap(page, 'other');
  await page.locator('button.primary').click();
  await sim.until('joining');
  check('name and password arrive as they were typed', sim.calls.includes('sta_try ssid=Hidden é key_len=13'), sim.calls.slice(-1));
  await sim.cmd('sta fail 2');
  await sim.cmd('skip 8000');
  await page.waitForSelector('input[aria-label="Network name"]');
  check('not found: back where the name is typed, name kept', (await text(page, '#msg')).startsWith('“Hidden é” was not found.') && (await page.inputValue('input[aria-label="Network name"]')) === 'Hidden é');
  await page.locator('button.back').click();
  await page.context().close();
  await finish(sim, 'lists');

  sim = await begun();
  page = await open(sim);
  // "Home" has a password, and an open network of the same name is in the air.
  await page.locator('button.other').click();
  await page.locator('input[aria-label="Network name"]').fill('Home');
  await page.locator('button', { hasText: 'No password' }).click();
  await page.locator('button.primary').click();
  await page.waitForFunction(() => document.getElementById('msg').textContent.includes('needs a password'));
  check('no password for a network that has one: said at once, and not tried',
    (await text(page, '#msg')) === '“Home” needs a password.' && (await page.inputValue('input[aria-label="Network name"]')) === 'Home' &&
    !(await page.locator('input[aria-label="Password"]').isDisabled()) && sim.count('sta_try') === 0 && (await sim.until('choose')).state === 'choose', sim.calls.slice(-2));
  await page.locator('button.back').click();
  await page.locator('button.net', { hasText: 'Guests' }).click();
  check('an open network: said plainly, no password asked', (await text(page, '#body')).includes('No password: anyone nearby can join this network') && (await page.locator('input').count()) === 0);
  await snap(page, 'open');
  await page.locator('button.primary').click();
  await sim.until('joining');
  check('it is tried without a password', sim.calls.includes('sta_try ssid=Guests key_len=0'), sim.calls.slice(-1));

  // ---- Cancel on the page ----
  await page.locator('#cancel').click();
  await page.waitForFunction(() => document.getElementById('msg').textContent.startsWith('Wi-Fi setup has ended'));
  st = await sim.until('off');
  check('Cancel ends it on the device', st.state === 'off' && st.result === 'ended' && sim.calls.slice(-4).join('|') === 'sta_drop|serve_stop|ap_close|sta_restore' && sim.count('bt_restore') === 0, sim.calls.slice(-5));
  check('and the page says so', (await text(page, '#msg')) === 'Wi-Fi setup has ended. The device’s network closes, and this phone goes back to its own Wi-Fi.' && (await page.locator('#cancel').isHidden()));
  await snap(page, 'ended');
  await page.context().close();
  await finish(sim, 'cancel');

  // ---- the first look for networks fails; a network is saved ----
  sim = await begun('scan lost', 'saved Old place', 'bt 1');
  page = await open(sim);
  await page.waitForSelector('button.other');
  check('no look has worked yet: the page says so, not "no network found"', (await text(page, '#body')).includes('The device could not look for networks just now. Look again.') && !(await text(page, '#body')).includes('No network found'));
  await page.locator('button.other').click();
  check('another network: the saved one is named too', (await text(page, '#body')).includes('Replaces “Old place”, once joined.'));
  await page.locator('input[aria-label="Network name"]').fill('Guests');
  await page.locator('button', { hasText: 'No password' }).click();
  await page.locator('button.primary').click();
  await page.waitForFunction(() => document.getElementById('msg').textContent.includes('not found any network'));
  check('without a password nothing is joined that the device has not heard', (await text(page, '#msg')) === 'The device has not found any network yet. Go back and look again.' && sim.count('sta_try') === 0, sim.calls.slice(-2));
  await page.locator('button.back').click();
  await page.locator('button', { hasText: 'Look again' }).click();
  await page.waitForSelector('button.net:not(.other)');
  await page.locator('button.net', { hasText: 'Guests' }).click();
  check('an open network: the saved one is named before Join as well', (await text(page, '#body')).includes('Replaces “Old place”, once joined.'));
  await snap(page, 'open-replaces');
  // BACK on the device: the saved network is the device's still, and Bluetooth is back at once.
  await sim.cmd('end');
  st = await sim.until('off');
  check('ended without a join: nothing saved, the station given back to the saved network, Bluetooth back',
    sim.count('save') === 0 && sim.calls.slice(-4).join('|') === 'serve_stop|ap_close|sta_restore|bt_restore joined=0', sim.calls.slice(-5));
  await page.context().close();
  await finish(sim, 'saved network');

  // ---- ended on the device while the page is open ----
  sim = await begun();
  page = await open(sim, { colorScheme: 'light' });
  await page.waitForSelector('button.net');
  await snap(page, 'list-light');
  await sim.cmd('end');
  await page.waitForFunction(() => document.getElementById('msg').textContent.startsWith('No answer'), null, { timeout: 15000 });
  check('ended on the device: the page stops showing what is no longer true', (await text(page, '#body')).trim() === '' && (await page.locator('#cancel').isHidden()));
  await page.context().close();
  await finish(sim, 'ended on the device');

  // ---- a page from somewhere else in the same browser ----
  sim = await begun();
  page = await open(sim);
  await page.waitForSelector('button.net');
  const token = await page.evaluate(() => fetch('/status').then((r) => r.json()).then((j) => j.t));
  const evil = http.createServer((req, res) => {
    res.writeHead(200, { 'content-type': 'text/html' });
    res.end('<!doctype html><title>elsewhere</title>');
  });
  await new Promise((r) => evil.listen(0, '127.0.0.1', r));
  const ctx = page.context();
  const other = await ctx.newPage();
  await other.goto('http://127.0.0.1:' + evil.address().port + '/');
  const tried = await other.evaluate(async ([base, t]) => {
    const out = {};
    try {
      out.read = (await (await fetch(base + '/status')).json()).t;
    } catch (e) {
      out.read = 'blocked';
    }
    // A form's kind of request needs no permission to be sent; with the right token, even.
    for (const body of ['s=Home&k=12345678', 't=' + t + '&s=Home&k=12345678']) {
      try {
        await fetch(base + '/join', { method: 'POST', mode: 'no-cors', headers: { 'Content-Type': 'application/x-www-form-urlencoded' }, body });
      } catch (e) {
        out.send = 'failed';
      }
    }
    try {
      await fetch(base + '/end', { method: 'POST', mode: 'no-cors', body: 't=' + t });
    } catch (e) {
      out.send = 'failed';
    }
    return out;
  }, [sim.base, token]);
  await sleep(300);
  st = await sim.state();
  check('a page from elsewhere cannot read the status, so not the token', tried.read === 'blocked', tried);
  check('and what it sends changes nothing, even with the token', st.state === 'choose' && sim.count('sta_try') === 0 && sim.count('ap_close') === 0, { st, calls: sim.calls });
  evil.close();
  await ctx.close();
  await finish(sim, 'elsewhere');

  check('the page asked its own device and nobody else', [...asked].every((o) => /^http:\/\/127\.0\.0\.1:\d+$/.test(o)), [...asked]);
  check('no errors in the page', problems.length === 0, problems);
  await browser.close();
}

async function main() {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'wifi-setup-'));
  execFileSync(path.join(ROOT, 'tools', 'wifi-setup', 'build.sh'), [dir], { stdio: ['ignore', 'ignore', 'inherit'] });
  const served = execFileSync('python3', [path.join(ROOT, 'tools', 'wifi-setup', 'page.py'), '--print']);
  let ok = true;
  try {
    execFileSync('python3', [path.join(ROOT, 'tools', 'wifi-setup', 'page.py'), '--check'], { stdio: 'ignore' });
  } catch (e) {
    ok = false;
  }
  check('the page in the firmware is the page in web/setup', ok);
  if (SHOTS) fs.mkdirSync(SHOTS, { recursive: true });
  await sockets(dir, served);
  await browserTests(dir);
  console.log(n + ' checks, ' + fails + ' failed');
  process.exit(fails ? 1 : 0);
}

main().catch((e) => {
  console.error(e);
  process.exit(1);
});
