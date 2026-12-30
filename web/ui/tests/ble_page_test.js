// ble_page_test.js: the Bluetooth build of the page (build_page.py --pages) in a browser, against
// a fake device with Phone Link (web/ui/dev/fake_bluetooth.js in front of demo_device.js). No
// phone, no device, no network: the page is served from 127.0.0.1 (a secure context, as Web
// Bluetooth needs) and the fake is put into it by Playwright, never into a build.
//
//   node web/ui/tests/ble_page_test.js
//
// Needs Playwright (the "playwright" package and its Chromium). PLAYWRIGHT: where the package is
// if require('playwright') does not find it; CHROMIUM: a Chromium (headless shell) to use instead
// of Playwright's own. Builds the page first. Exit status 1 if a check fails. Screenshots for the
// docs with SHOTS=dir.
'use strict';

const fs = require('fs');
const http = require('http');
const path = require('path');
const { execFileSync } = require('child_process');

const UI = path.join(__dirname, '..');
const { chromium } = require(process.env.PLAYWRIGHT || 'playwright');

let pass = 0;
let fail = 0;
function check(name, ok, detail) {
  if (ok) pass++;
  else fail++;
  console.log((ok ? 'ok   ' : 'FAIL ') + name + (ok || detail === undefined ? '' : ' -> ' + JSON.stringify(detail)));
}
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

execFileSync('python3', [path.join(UI, 'build_page.py'), '--pages', '--quiet']);
const PAGE = fs.readFileSync(path.join(UI, 'dist', 'phone', 'index.html'));
// The same page with short time limits for connecting, at /fast.
const FAST = PAGE.toString('utf8').replace(/(BLE_CONNECT_MS\s*=\s*)\d+/, '$11500').replace(/(BLE_DISCOVER_MS\s*=\s*)\d+/, '$11500');
if (!/BLE_CONNECT_MS\s*=\s*1500/.test(FAST) || !/BLE_DISCOVER_MS\s*=\s*1500/.test(FAST)) throw new Error('the time limits are not in the page');
// The same page where the project's site has it, and its test version: there it has the site's bar.
const TEST_OUT = path.join(require('os').tmpdir(), 'ble-page-test-' + process.pid + '.html');
execFileSync('python3', [path.join(UI, 'build_page.py'), '--pages', '--test', '--version', '2.1.3-rc.1', '--quiet', '--out', TEST_OUT]);
const ON_SITE = { '/x/phone/': PAGE, '/x/phone/test/': fs.readFileSync(TEST_OUT) };
fs.unlinkSync(TEST_OUT);
const FIXTURE = fs.readFileSync(path.join(UI, 'dev', 'fixtures', 'device.json'), 'utf8');
const FAKE = 'window.DEMO_FIXTURE = ' + FIXTURE + ';\nwindow.DEMO_NO_AUTOSTART = true;\n' +
  fs.readFileSync(path.join(UI, 'dev', 'demo_device.js'), 'utf8') + '\n' +
  fs.readFileSync(path.join(UI, 'dev', 'fake_bluetooth.js'), 'utf8');
const NO_BT = "Object.defineProperty(Navigator.prototype, 'bluetooth', { configurable: true, get: () => undefined });";

const server = http.createServer((req, res) => {
  if (req.url === '/' || req.url.startsWith('/#')) {
    res.writeHead(200, { 'content-type': 'text/html; charset=utf-8' });
    res.end(PAGE);
  } else if (req.url === '/fast') {
    res.writeHead(200, { 'content-type': 'text/html; charset=utf-8' });
    res.end(FAST);
  } else if (ON_SITE[req.url]) {
    res.writeHead(200, { 'content-type': 'text/html; charset=utf-8' });
    res.end(ON_SITE[req.url]);
  } else {
    res.writeHead(404);
    res.end();
  }
});

async function waitFor(fn, ms, step) {
  const t0 = Date.now();
  for (;;) {
    const v = await fn();
    if (v) return v;
    if (Date.now() - t0 > ms) return v;
    await sleep(step || 100);
  }
}

async function main() {
  await new Promise((r) => server.listen(0, '127.0.0.1', r));
  const url = 'http://127.0.0.1:' + server.address().port + '/';
  const browser = await chromium.launch(process.env.CHROMIUM ? { executablePath: process.env.CHROMIUM } : {});
  const shots = process.env.SHOTS;
  const errors = [];

  async function open(opts) {
    const o = opts || {};
    const ctx = await browser.newContext({ viewport: o.viewport || { width: 390, height: 844 }, userAgent: o.ua, colorScheme: 'dark', deviceScaleFactor: o.scale || 1 });
    if (!o.noFake) await ctx.addInitScript(FAKE);
    if (o.noBt) await ctx.addInitScript(NO_BT);
    if (o.set) await ctx.addInitScript('window.addEventListener("DOMContentLoaded", () => window.__fakeBle && window.__fakeBle.set(' + JSON.stringify(o.set) + '));');
    const page = await ctx.newPage();
    page.on('pageerror', (e) => errors.push(String(e)));
    await page.goto(url + (o.path || ''));
    return { ctx, page };
  }
  const fake = (page, expr) => page.evaluate('window.__fakeBle.' + expr);
  const text = (page, sel) => page.locator(sel).first().innerText().catch(() => '');
  const visible = (page, sel) => page.locator(sel).first().isVisible().catch(() => false);
  async function connected(page) {
    return waitFor(async () => (await fake(page, 'state()')).connected && !(await visible(page, '#ble-start')), 8000);
  }

  // ---- no Web Bluetooth: iPhone, and another browser ----
  {
    const { ctx, page } = await open({ noFake: true, noBt: true, ua: 'Mozilla/5.0 (iPhone; CPU iPhone OS 18_0 like Mac OS X) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/18.0 Mobile/15E148 Safari/604.1' });
    const t = await text(page, '#ble-start');
    check('iPhone: says no browser there can use Bluetooth, and what to use', /iPhone and iPad/.test(t) && /Chrome on an Android phone/.test(t), t);
    check('iPhone: no Connect button', (await page.locator('button.ble-connect').count()) === 0);
    check('iPhone: the pages and STOP are not shown', !(await visible(page, '#main')) && !(await visible(page, '#stop')));
    if (shots) await page.screenshot({ path: path.join(shots, 'phone-link-iphone.png') });
    await ctx.close();
  }
  {
    const { ctx, page } = await open({ noFake: true, noBt: true, viewport: { width: 1000, height: 700 } });
    const t = await text(page, '#ble-start');
    check('no Web Bluetooth: says which browsers', /cannot use Bluetooth/.test(t) && /Chrome or Edge on a computer/.test(t), t);
    await ctx.close();
  }

  // ---- first pairing: start screen, pairing, the knob ----
  let ctx;
  let page;
  {
    ({ ctx, page } = await open({ set: { knobMs: 2500 } }));
    await page.waitForSelector('#ble-start');
    const t = await text(page, '#ble-start');
    check('start: Connect and the three steps', (await visible(page, 'button.ble-connect')) && /Pair a Device/.test(t) && /click the knob/.test(t), t);
    check('start: the lease note', /background or the screen is off/.test(t));
    check('start: Wi-Fi-only note', /over Wi-Fi only/.test(t));
    const r = await page.evaluate(() => [document.documentElement.scrollWidth, innerWidth]);
    check('start: no sideways scroll at 390 px', r[0] <= r[1], r);
    const bh = await page.locator('button.ble-connect').boundingBox();
    check('start: Connect is a large tap target', bh && bh.height >= 44, bh);
    await page.click('button.ble-connect');
    const knob = await waitFor(async () => /Click the knob on the EOM/.test(await text(page, '.ble-msg')), 5000);
    check('pairing: asks for the knob (link state 1)', knob, await text(page, '.ble-msg'));
    if (shots) await page.screenshot({ path: path.join(shots, 'phone-link-pairing.png') });
    await sleep(1200);
    const reads = (await fake(page, 'log("infoRead")')).length;
    check('pairing: Info read again while waiting', reads >= 2, reads);
    check('pairing: nothing written before allowed', (await fake(page, 'log("frame")')).length === 0);
    check('pairing: connected once the knob is clicked', await connected(page));
    check('connected: the Live page shows', await visible(page, '#p-live'));
    const msgs = await waitFor(async () => {
      const m = await fake(page, 'messages()');
      return m.some((x) => /"setTime"/.test(x)) && m.some((x) => /"configSchema"/.test(x)) ? m : null;
    }, 8000);
    const order = (msgs || []).map((x) => Object.keys(JSON.parse(x))[0]);
    check('sequence: info first, then the subscriptions, getState, setTime', order[0] === 'info' && order.includes('streamEvents') && order.includes('getState') && order.includes('setTime'), order.slice(0, 8));
    check('readings over JSON asked at 2 a second', (msgs || []).some((x) => /"streamReadings":\{"hz":2\}/.test(x)), msgs);
    check('Live rate written', (await fake(page, 'log("liveWrite")')).some((e) => e.rate >= 10));
  }

  // ---- this phone's name, for the device's Paired Devices ----
  const names = async (p) => (await fake(p, 'messages()')).filter((x) => /"phoneName"/.test(x)).map((x) => JSON.parse(x).phoneName.name);
  {
    const want = { darwin: 'Mac', win32: 'Windows PC', linux: 'Linux PC' }[process.platform];
    await waitFor(async () => (await fake(page, 'state()')).name, 4000);
    const got = await names(page);
    check('name: sent once, what this computer is', got.length === 1 && (want ? got[0] === want : !!got[0]), got);
    await fake(page, 'dropLink()');
    await waitFor(async () => (await names(page)).length === 2, 12000);
    await sleep(500);
    check('name: once more on the next connection', (await names(page)).length === 2, await names(page));
  }
  {
    const o = await open({ set: { knobMs: 200, phoneName: false } });
    await o.page.click('button.ble-connect');
    await connected(o.page);
    await waitFor(async () => (await fake(o.page, 'messages()')).some((x) => /"configSchema"/.test(x)), 8000);
    await sleep(500);
    check('name: not sent to firmware without the feature, and no message about it', (await names(o.page)).length === 0 && (await text(o.page, '#toasts')) === '', [await names(o.page), await text(o.page, '#toasts')]);
    await o.ctx.close();
  }

  // ---- Live: the charts move at Live's rate ----
  {
    const lives0 = (await fake(page, 'state()')).lives;
    const fig0 = await page.locator('#p-live canvas').first().evaluate((c) => c.toDataURL());
    await sleep(1500);
    const lives1 = (await fake(page, 'state()')).lives;
    const fig1 = await page.locator('#p-live canvas').first().evaluate((c) => c.toDataURL());
    check('Live: about 10 readings a second', lives1 - lives0 >= 10, lives1 - lives0);
    check('Live: the chart is redrawn', fig0 !== fig1);
    check('Live: no GATT operation ran into another', (await fake(page, 'log("gattBusy")')).length === 0);
  }

  // ---- what works over Wi-Fi only is not offered ----
  {
    await page.goto(url + '#plugins');
    await waitFor(() => page.locator('#p-plugins details.pcfg').count(), 5000);
    const t = await text(page, '#p-plugins');
    check('plugins: no Install, a note instead', (await page.locator('#p-plugins input[type=file]').count()) === 0 && /Installing and removing plugins work over Wi-Fi only/.test(t), t.slice(0, 300));
    check('plugins: no Remove buttons', (await page.locator('#p-plugins button.danger').count()) === 0 && (await page.locator('#p-plugins details.pcfg button').count()) > 0);
    // The plugin settings form works.
    await page.click('#p-plugins details.pcfg[data-plugin="sensitivity-per-denial"] summary');
    const inp = page.locator('#p-plugins details.pcfg[data-plugin="sensitivity-per-denial"] [data-key="step_pct"] input');
    await inp.waitFor({ timeout: 5000 });
    await inp.fill('7');
    await page.click('#p-plugins details.pcfg[data-plugin="sensitivity-per-denial"] .pcfg-actions button.primary');
    const set = await waitFor(async () => (await fake(page, 'messages()')).find((x) => /"pluginConfigSet"/.test(x)), 4000);
    check('plugin settings: pluginConfigSet sent with the change', set && /"step_pct":7/.test(set), set);
    const toastOk = await waitFor(async () => /Sensitivity Per Denial: saved/.test(await text(page, '#toasts')), 4000);
    check('plugin settings: saved', toastOk);
    check('plugins: nothing sent that is not offered over Bluetooth', !(await fake(page, 'messages()')).some((x) => /pluginInstall|pluginRemove|logGet/.test(x)));
    await page.goto(url + '#recordings');
    await waitFor(() => page.locator('#p-recordings li').count(), 5000);
    const rt = await text(page, '#p-recordings');
    check('recordings: listed, no Chart or Download, a note instead', (await page.locator('#p-recordings li').count()) >= 1 &&
      (await page.locator('#p-recordings li button').count()) === 0 && /Charts and downloads of recordings work over Wi-Fi only/.test(rt), rt.slice(0, 300));
  }

  // ---- a setting ----
  {
    await page.goto(url + '#settings');
    const f = page.locator('#p-settings [data-key="motor_max_speed"] input').first();
    await f.waitFor({ timeout: 5000 });
    const before = await f.inputValue();
    const want = String(Number(before) === 200 ? 201 : 200);
    await f.fill(want);
    await f.dispatchEvent('change');
    await page.locator('#savebar button.primary').click();
    const sent = await waitFor(async () => (await fake(page, 'messages()')).find((x) => new RegExp('"configSet":\\{"motor_max_speed":' + want).test(x)), 4000);
    check('settings: configSet sent', !!sent, sent);
    const reread = await waitFor(async () => {
      const m = await fake(page, 'messages()');
      const i = m.findIndex((x) => /"configSet"/.test(x));
      return i >= 0 && m.slice(i + 1).some((x) => /"configList"/.test(x));
    }, 4000);
    check('settings: configList read again after it (not broadcast over Bluetooth)', reread);
    await fake(page, 'inject({ configList: { wifi_key: "not-for-the-page-31", motor_max_speed: 200 } })');
    await sleep(500);
    check('settings: the Wi-Fi password never reaches the page', !(await page.content()).includes('not-for-the-page-31'));
  }

  // ---- STOP: the Stop characteristic ----
  {
    await page.goto(url + '#live');
    await fake(page, 'other({ setMode: "automatic" })');
    await waitFor(async () => /Automatic/.test(await text(page, '#p-live')), 3000);
    await sleep(800);
    const n0 = (await fake(page, 'log("stopChar")')).length;
    await page.locator('#stop').dispatchEvent('pointerdown', { button: 0, pointerType: 'touch' });
    const st = await waitFor(async () => /STOPPED/.test(await text(page, '#stop')) && (await text(page, '#stop')), 3000);
    check('STOP: written to the Stop characteristic', (await fake(page, 'log("stopChar")')).length > n0);
    check('STOP: not sent as a message', !(await fake(page, 'messages()')).some((x) => /"stop"/.test(x)));
    check('STOP: the page says STOPPED (from Live)', !!st, await text(page, '#stop'));
  }

  // ---- the lease: keepalives hold it; a hidden page lets it go ----
  {
    await sleep(3000);
    await page.locator('button.orgasm').click();
    const drives = await waitFor(async () => (await fake(page, 'state()')).drives, 3000);
    check('lease: the phone drives after setMotor', drives, [await fake(page, 'state()'), (await fake(page, 'messages()')).slice(-4), await page.locator('button.orgasm').isDisabled()]);
    const toastLease = await waitFor(async () => /Keep this page in front/.test(await text(page, '#toasts')), 3000);
    check('lease: said once when this phone starts driving', toastLease);
    await sleep(4500);
    check('lease: keepalives hold it (4.5 s, nothing else sent)', (await fake(page, 'state()')).drives && (await fake(page, 'log("leaseStop")')).length === 0);
    check('lease: a keepalive about every second', (await fake(page, 'log("keepalive")')).length >= 3);
    await page.evaluate(() => {
      Object.defineProperty(document, 'hidden', { configurable: true, get: () => true });
      Object.defineProperty(document, 'visibilityState', { configurable: true, get: () => 'hidden' });
      document.dispatchEvent(new Event('visibilitychange'));
    });
    const t0 = Date.now();
    const stopped = await waitFor(async () => (await fake(page, 'log("leaseStop")')).length > 0, 6000);
    check('lease: hidden page, no keepalives: the device stops the motor', stopped);
    check('lease: within the lease time + 1 s', Date.now() - t0 <= 4500, Date.now() - t0);
    await page.evaluate(() => {
      delete document.hidden;
      delete document.visibilityState;
      Object.defineProperty(document, 'hidden', { configurable: true, get: () => false });
      Object.defineProperty(document, 'visibilityState', { configurable: true, get: () => 'visible' });
      document.dispatchEvent(new Event('visibilitychange'));
    });
    // The events list is drawn again when Live is shown.
    await page.goto(url + '#device');
    await page.goto(url + '#live');
    const ev = await waitFor(async () => /STOP \(by the device: the remote's link went quiet or was lost\)/.test(await text(page, '#p-live ul.events')), 4000);
    check('lease: the events list says the link stopped it', ev, await text(page, '#p-live ul.events'));
  }

  // ---- link loss while driving ----
  {
    await page.locator('button.orgasm').click();
    await waitFor(async () => (await fake(page, 'state()')).drives, 3000);
    const n0 = (await fake(page, 'log("leaseStop")')).length;
    await fake(page, 'dropLink()');
    const banner = await waitFor(async () => /Bluetooth link lost/.test(await text(page, '#banners')), 3000);
    check('link lost: the banner says so, with what the device did', banner, await text(page, '#banners'));
    check('link lost: STOP says to use the device', /use the STOP button on the device/.test(await text(page, '#stop')));
    check('link lost: the device stopped the motor at once', (await fake(page, 'log("leaseStop")')).length > n0);
    const back = await waitFor(async () => (await fake(page, 'state()')).connected && !/Bluetooth link lost/.test(await text(page, '#banners')), 8000);
    check('link lost: connected again by itself', back);
    const told = await waitFor(async () => ((await text(page, '#toasts')).match(/stopped the motor: this phone stopped keeping it on/g) || []).length >= 2, 4000);
    check('link lost: told after the reconnect (Live flag linkStop)', told, await text(page, '#toasts'));
    const evs = await waitFor(async () => {
      const t = await text(page, '#p-live ul.events');
      return (t.match(/STOP \(by the device/g) || []).length >= 2 && t;
    }, 4000);
    check('link lost: in the events list as a stop by the link', !!evs, await text(page, '#p-live ul.events'));
    check('frames: the device never saw a broken frame', (await fake(page, 'log("frameError")')).length === 0);
    check('GATT: never two operations at once', (await fake(page, 'log("gattBusy")')).length === 0);
  }

  // ---- a reload: back without the chooser ----
  {
    const n = (await fake(page, 'log("requestDevice")')).length;
    await page.reload();
    check('reload: connected again without the chooser', await connected(page));
    check('reload: no chooser opened', (await fake(page, 'log("requestDevice")')).length === 0, n);
    // The Device page's card, then Forget.
    await page.goto(url + '#device');
    const card = await text(page, '#phone-link');
    check('Device page: the Bluetooth Remote card with the lease note', /Bluetooth, connected/.test(card) && /background/.test(card), card);
    const conns = await waitFor(async () => /Bluetooth Remote . this page/.test(await text(page, '#p-device')), 5000);
    check('Device page: this phone in the list of connections', conns, await text(page, '#p-device'));
    await page.click('#phone-link button.danger');
    await page.locator('#modal-root button.danger, #modal-root button.primary').last().click();
    const gone = await waitFor(async () => (await visible(page, '#ble-start')) && /Forgotten on this phone/.test(await text(page, '.ble-msg')), 4000);
    check('Forget: back to the start screen, with what to do on the device', gone, await text(page, '#ble-start'));
    check('Forget: the browser forgot the device', (await fake(page, 'state()')).forgot === 1);
    await ctx.close();
  }

  // ---- one tab holds the link; a remembered device that is not around ----
  {
    ({ ctx, page } = await open({ set: { knobMs: 200 } }));
    await page.click('button.ble-connect');
    await connected(page);
    const p2 = await ctx.newPage();
    p2.on('pageerror', (e) => errors.push(String(e)));
    await p2.goto(url);
    const other = await waitFor(async () => /connected in another tab/.test(await text(p2, '.ble-msg')), 5000);
    check('second tab: does not connect, says the link is in another tab', other && (await fake(p2, 'log("connect")')).length === 0, await text(p2, '.ble-msg'));
    await p2.close();
    await page.close();
    const p3 = await ctx.newPage();
    p3.on('pageerror', (e) => errors.push(String(e)));
    await p3.addInitScript('window.addEventListener("DOMContentLoaded", () => window.__fakeBle.set({ inRange: false }));');
    await p3.goto(url);
    const nf = await waitFor(async () => /Could not reach/.test(await text(p3, '.ble-msg')), 8000);
    check('remembered device out of range: "could not reach", not a pairing failure', nf && !/Pairing/.test(await text(p3, '.ble-msg')), await text(p3, '.ble-msg'));
    check('remembered device out of range: Connect offered', await visible(p3, 'button.ble-connect'));
    await p3.close();
    // A browser without getDevices (behind a flag in some Chrome builds): Connect, no error.
    const p4 = await ctx.newPage();
    p4.on('pageerror', (e) => errors.push(String(e)));
    await p4.addInitScript('if (navigator.bluetooth) delete navigator.bluetooth.getDevices;');
    await p4.goto(url);
    await sleep(1000);
    check('no getDevices: Connect offered, nothing connects by itself',
      (await visible(p4, 'button.ble-connect')) && (await p4.evaluate('typeof navigator.bluetooth.getDevices')) === 'undefined' && (await fake(p4, 'log("connect")')).length === 0,
      await text(p4, '#ble-start'));
    await ctx.close();
  }

  // ---- refused at the knob ----
  {
    ({ ctx, page } = await open({ set: { knob: 'refuse', knobMs: 500 } }));
    await page.click('button.ble-connect');
    const no = await waitFor(async () => /Not allowed/.test(await text(page, '.ble-msg')), 6000);
    check('refused: "Not allowed" with what to do', no && /Pair a Device/.test(await text(page, '.ble-msg')), await text(page, '.ble-msg'));
    await sleep(2500);
    check('refused: not tried again by itself', (await fake(page, 'log("connect")')).length === 1);
    await ctx.close();
  }

  // ---- outside Pair a Device: the device does not allow a new phone ----
  {
    ({ ctx, page } = await open({ set: { pairWindow: false } }));
    await page.click('button.ble-connect');
    const no = await waitFor(async () => /Not allowed|Pairing did not work/.test(await text(page, '.ble-msg')), 6000);
    check('no Pair a Device on the device: says to open it', no && /Pair a Device/.test(await text(page, '.ble-msg')), await text(page, '.ble-msg'));
    await ctx.close();
  }

  // ---- the smallest MTU: everything in many frames ----
  {
    ({ ctx, page } = await open({ set: { mtu: 23, knobMs: 200 } }));
    await page.click('button.ble-connect');
    check('MTU 23: connected', await connected(page));
    await page.goto(url + '#settings');
    const ok = await waitFor(() => page.locator('#p-settings [data-key="motor_max_speed"] input').count(), 20000);
    check('MTU 23: the settings (many frames each way) arrive', ok);
    check('MTU 23: frames of at most 20 bytes', (await fake(page, 'log("frame")')).every((e) => e.len <= 20));
    check('MTU 23: no broken frame', (await fake(page, 'log("frameError")')).length === 0);
    await ctx.close();
  }

  // ---- STOP after a queued setMotor: the setMotor is never written (a slow device) ----
  {
    ({ ctx, page } = await open({ set: { knobMs: 200 } }));
    await page.click('button.ble-connect');
    await connected(page);
    await page.goto(url + '#live');
    await waitFor(() => page.locator('button.orgasm').isEnabled(), 5000);
    await sleep(1500);
    await fake(page, 'set({ runMs: 1500 })');
    // configList is read again after config_changed: it awaits its reply for 1.5 s.
    await fake(page, 'inject({ event: { name: "config_changed", millis: 1 } })');
    const cfg = await waitFor(async () => (await fake(page, 'messages()')).some((m) => /"configList"/.test(m)) &&
      !(await fake(page, 'messages()')).some((m) => /"setMotor"/.test(m)), 2000);
    await page.locator('button.orgasm').click(); // setMotor, queued behind configList
    await sleep(50);
    await page.locator('#stop').dispatchEvent('pointerdown', { button: 0, pointerType: 'touch' });
    await sleep(4000);
    const log = await fake(page, 'log()');
    const stopAt = (log.find((e) => e.kind === 'stopChar') || {}).t;
    const after = log.filter((e) => e.kind === 'message' && e.t > stopAt && /"setMotor"/.test(e.text));
    check('STOP after a queued setMotor: a message was awaited when STOP came', cfg && stopAt !== undefined);
    check('STOP after a queued setMotor: no setMotor reaches the device after the Stop write', after.length === 0, after);
    check('STOP after a queued setMotor: the motor stays off', (await fake(page, 'state()')).drives === false);
    check('STOP: the device dropped the awaited configList and answered "stopped"', log.some((e) => e.kind === 'dropped' && /configList/.test(e.text)));
    await fake(page, 'set({ runMs: 0 })');
    const tq = await page.evaluate(() => performance.now());
    await fake(page, 'inject({ event: { name: "config_changed", millis: 2 } })');
    const goesOn = await waitFor(async () => (await fake(page, 'log()')).some((e) => e.kind === 'message' && e.t > tq && /"configList"/.test(e.text)), 3000);
    check('after STOP: the next request is sent at once (the "stopped" reply freed the slot)', goesOn);

    // ---- Limit Scaling polls: never more than the device holds; a second's pause after ble_busy ----
    await fake(page, 'set({ runMs: 300 })');
    await fake(page, 'other({ setMotor: 0 })');
    await sleep(500);
    await fake(page, 'other({ calibrate: { action: "start" } })');
    await sleep(500);
    await page.locator('#cal-card summary').click();
    await sleep(3000);
    const isCal = (e) => e.kind === 'message' && /"calibrate":\{"action":"status"/.test(e.text);
    let lg = await fake(page, 'log()');
    const t1 = lg[lg.length - 1].t;
    check('calibration: polled over Bluetooth while measuring', lg.filter(isCal).length >= 3, lg.filter(isCal).length);
    check('calibration: the device never answered ble_busy', lg.filter((e) => e.kind === 'bleBusy').length === 0);
    await fake(page, 'inject({ error: "Busy", code: "ble_busy" })');
    const tb = await page.evaluate(() => performance.now());
    await sleep(2000);
    lg = await fake(page, 'log()');
    const soon = lg.filter((e) => isCal(e) && e.t > tb + 150 && e.t < tb + 900);
    const later = lg.filter((e) => isCal(e) && e.t >= tb + 900);
    check('calibration: after ble_busy the polls pause for a second, then go on', soon.length === 0 && later.length >= 1, [soon.length, later.length, t1]);

    // ---- the plain Calibrate Limit over Bluetooth: to the result, and Apply ----
    await fake(page, 'set({ runMs: 0 })');
    await fake(page, 'other({ calibrate: { action: "abort" } })');
    await fake(page, 'other({ configSet: { cal_enabled: false, sensitivity_threshold: 160 } })');
    const cardHas = (re, ms) => waitFor(async () => re.test(await page.locator('#cal-card').innerText()), ms);
    await cardHas(/Calibration stopped/, 5000);
    await page.locator('#cal-card button:has-text("Close")').click();
    check('calibrate limit: offered over Bluetooth', await cardHas(/Stay still for 8 s/, 8000), await page.locator('#cal-card').innerText());
    await page.locator('#cal-card button:has-text("Calibrate")').click();
    const got = await cardHas(/Suggested limit \d+/, 40000);
    check('calibrate limit: a result over Bluetooth', got, await page.locator('#cal-card').innerText());
    if (got) {
      await sleep(900);
      await page.locator('#cal-card button:has-text("Apply")').click();
      const said = await waitFor(async () => /Arousal Limit set to \d+\./.test((await page.locator('.toast').allTextContents()).join()), 8000);
      check('calibrate limit: Apply over Bluetooth', said, await page.locator('.toast').allTextContents());
    }
    await ctx.close();
  }

  // ---- a STOP that got lost with the link; attempts that never end ----
  {
    ({ ctx, page } = await open({ set: { knobMs: 200 } }));
    await page.click('button.ble-connect');
    await connected(page);
    await page.goto(url + '#live');
    await waitFor(() => page.locator('button.orgasm').isEnabled(), 5000);
    const stop = () => page.locator('#stop').dispatchEvent('pointerdown', { button: 0, pointerType: 'touch' });
    const mode = () => page.locator('.seg.modes button', { hasText: 'Automatic' }).getAttribute('aria-pressed');
    const stops = async () => (await fake(page, 'log("stopChar")')).length;
    const relinked = async () => waitFor(async () => (await fake(page, 'log("connect")')).length > links && (await fake(page, 'state()')).connected && !/Bluetooth link lost/.test(await text(page, '#banners')), 8000);
    let links;
    const auto = async () => {
      await page.locator('.seg.modes button', { hasText: 'Automatic' }).click();
      links = (await fake(page, 'log("connect")')).length;
      return waitFor(async () => (await mode()) === 'true', 4000);
    };
    check('lost STOP: automatic mode runs', await auto());
    let n0 = await stops();
    await fake(page, 'set({ stopLost: true })');
    await stop();
    check('lost STOP: the link drops with it, the page connects again', (await relinked()) && (await fake(page, 'log("stopLost")')).length === 1);
    await waitFor(async () => (await stops()) > n0, 3000);
    const lg = await fake(page, 'log()');
    const from = lg.map((e) => e.kind).lastIndexOf('connect');
    const first = lg.slice(from).find((e) => e.kind === 'stopChar' || e.kind === 'message');
    check('lost STOP: sent again on the new link, before any message', first && first.kind === 'stopChar', lg.slice(from, from + 8));
    check('lost STOP: automatic mode has ended', await waitFor(async () => (await mode()) === 'false', 3000));
    check('lost STOP: the page says that it was sent again', /not confirmed before the connection was lost: sent again/.test(await text(page, '#toasts')), await text(page, '#toasts'));

    // Confirmed, then the link drops: nothing is sent again.
    await sleep(4500);
    check('confirmed STOP: automatic mode runs again', await auto());
    await stop();
    await waitFor(async () => (await mode()) === 'false', 3000);
    await sleep(300);
    await fake(page, 'dropLink()');
    await relinked();
    n0 = await stops();
    await auto();
    await sleep(1500);
    check('confirmed STOP: not sent again after a lost link', (await stops()) === n0 && (await mode()) === 'true', [n0, await stops()]);

    // Never answered, and then the user chose a mode before the link was found gone: the choice stands.
    await fake(page, 'set({ stopIgnored: true })');
    await stop();
    await sleep(200);
    await page.locator('.seg.modes button', { hasText: 'Automatic' }).click();
    await sleep(300);
    n0 = await stops();
    links = (await fake(page, 'log("connect")')).length;
    await fake(page, 'set({ stopIgnored: false })');
    await fake(page, 'dropLink()');
    await relinked();
    await sleep(1500);
    check('lost STOP, then a mode chosen: not sent again', (await stops()) === n0 && (await mode()) === 'true', [n0, await stops()]);

    // Pressed while there is no link.
    links = (await fake(page, 'log("connect")')).length;
    await fake(page, 'set({ inRange: false })');
    await fake(page, 'dropLink()');
    await sleep(600);
    await stop();
    check('STOP without a link: says that it is sent later', await waitFor(async () => /The stop is sent if this page connects again within a minute/.test(await text(page, '#toasts')), 2000), await text(page, '#toasts'));
    n0 = await stops();
    await fake(page, 'set({ inRange: true })');
    check('STOP without a link: sent once connected', !!(await waitFor(async () => (await stops()) > n0, 12000)));
    await waitFor(async () => (await mode()) === 'false', 3000);

    // The same, but more than a minute old by then: something new may run on the device.
    await sleep(4500);
    await auto();
    await fake(page, 'set({ inRange: false })');
    await fake(page, 'dropLink()');
    await sleep(600);
    await stop();
    n0 = await stops();
    await page.evaluate(() => {
      const now = Date.now.bind(Date);
      Date.now = () => now() + 70000;
    });
    await fake(page, 'set({ inRange: true })');
    check('STOP without a link, a minute ago: the page says that it is too old', !!(await waitFor(async () => /too old to send/.test(await text(page, '#toasts')), 15000)), await text(page, '#toasts'));
    await sleep(1000);
    check('STOP without a link, a minute ago: not sent', (await stops()) === n0 && (await mode()) === 'true', [n0, await stops(), await mode()]);

    await ctx.close();
  }
  {
    // An attempt to connect that never ends is given up, and does not come up later by itself.
    ({ ctx, page } = await open({ path: 'fast', set: { knobMs: 200 } }));
    await page.click('button.ble-connect');
    await connected(page);
    await sleep(1000);
    const isOpen = async () => (await fake(page, 'state()')).connected && !/Bluetooth link lost/.test(await text(page, '#banners')) && (await text(page, '#stop')) === 'STOP';
    await fake(page, 'set({ connectHang: true })');
    await fake(page, 'dropLink()');
    check('connecting that never ends: given up', !!(await waitFor(async () => (await fake(page, 'log("connectAborted")')).length > 0, 6000)));
    await fake(page, 'set({ connectHang: false, discoverHang: true })');
    const n1 = (await fake(page, 'log("lose")')).length;
    check('looking for the service that never ends: the link is dropped', !!(await waitFor(async () => (await fake(page, 'log("lose")')).length > n1, 12000)));
    await fake(page, 'set({ discoverHang: false })');
    check('after both: connected again by itself', !!(await waitFor(isOpen, 20000)));
    await sleep(3000);
    check('after both: the link stays', await isOpen());
    await ctx.close();
  }

  // ---- the bar of the project's site: on the start screen only, never next to STOP ----
  for (const [name, viewport] of [['phone', { width: 390, height: 844 }], ['narrow phone', { width: 320, height: 568 }], ['phone held sideways', { width: 844, height: 390 }], ['desktop', { width: 1280, height: 800 }]]) {
    const HIDE = (hidden) => {
      Object.defineProperty(document, 'hidden', { configurable: true, get: () => hidden });
      document.dispatchEvent(new Event('visibilitychange'));
    };
    // What there is of the bar and of the page's own top line, where STOP is, and every link that leads away.
    const look = (p) => p.evaluate(() => {
      const box = (e) => (e && e.getClientRects().length ? [e.getBoundingClientRect()].map((r) => [r.x, r.y, r.width, r.height].join())[0] : 'none');
      return { bar: box(document.querySelector('.sitebar')) !== 'none', top: box(document.querySelector('header.top')), stop: box(document.querySelector('#stop')), away: [...document.links].filter((a) => a.getClientRects().length && a.getAttribute('href')[0] !== '#').map((a) => a.getAttribute('href')) };
    });
    // The states one after the other: on the site, and in a copy opened from elsewhere, which has no bar.
    const walk = async (at) => {
      const o = await open({ path: at, viewport, set: { knobMs: 200 } });
      const p = o.page;
      const seen = {};
      await p.waitForSelector('#ble-start');
      seen.start = await look(p);
      if (at && shots && name === 'phone') await p.screenshot({ path: path.join(shots, 'phone-link-start.png') });
      if (at) {
        await p.click('.sitebar-menu summary, .sitebar-name', { trial: true });
        await p.evaluate(() => {
          document.querySelector('.sitebar-menu').open = true;
        });
      }
      await p.click('button.ble-connect', { force: true });
      await connected(p);
      await sleep(1200);
      seen.connected = await look(p);
      for (const hash of ['settings', 'device', 'live']) {
        await p.evaluate((h) => {
          location.hash = h;
        }, hash);
        await sleep(300);
        seen[hash] = await look(p);
      }
      await fake(p, 'set({ inRange: false })');
      await fake(p, 'dropLink()');
      await waitFor(async () => /Bluetooth link lost/.test(await text(p, '#banners')), 3000);
      seen.lost = await look(p);
      await sleep(2500);
      seen.trying = await look(p);
      await fake(p, 'set({ inRange: true })');
      await waitFor(async () => (await fake(p, 'state()')).connected && !/Bluetooth link lost/.test(await text(p, '#banners')), 12000);
      await sleep(500);
      seen.again = await look(p);
      await p.evaluate(() => {
        location.hash = 'device';
      });
      await p.locator('#phone-link button', { hasText: 'Disconnect' }).click();
      await waitFor(() => visible(p, '#ble-start'), 3000);
      seen.disconnected = await look(p);
      // Away and back: it connects by itself, as before. Until then the start screen stays.
      await p.evaluate(HIDE, true);
      await p.evaluate(HIDE, false);
      await connected(p);
      await sleep(500);
      seen.back = await look(p);
      await o.ctx.close();
      return seen;
    };
    const site = await walk('x/phone/' + (name === 'desktop' ? 'test/' : ''));
    const plain = await walk('');
    const states = ['connected', 'settings', 'device', 'live', 'lost', 'trying', 'again', 'back'];
    check('site bar: ' + name + ': there on the start screen, in place of the top line', site.start.bar && site.start.top === 'none' && site.start.stop === 'none', site.start);
    check('site bar: ' + name + ': gone when connected, on every page', states.slice(0, 4).every((s) => !site[s].bar && site[s].top !== 'none'), site);
    check('site bar: ' + name + ': still gone when the link is lost, taken up again, and back', states.slice(4).every((s) => !site[s].bar && site[s].top !== 'none'), site);
    check('site bar: ' + name + ': back after Disconnect, and STOP is not next to it', site.disconnected.bar && site.disconnected.top === 'none' && site.disconnected.stop === 'none', site.disconnected);
    check('site bar: ' + name + ': STOP at the same place and size as without a bar, in every state', states.every((s) => site[s].stop !== 'none' && site[s].stop === plain[s].stop && site[s].top === plain[s].top), states.map((s) => [s, site[s].stop, plain[s].stop, site[s].top, plain[s].top]));
    check('site bar: ' + name + ': no way off the page while there is a device', states.every((s) => site[s].away.length === 0), states.map((s) => site[s].away));
    check('site bar: ' + name + ': a copy opened from elsewhere never has one', Object.values(plain).every((s) => !s.bar && s.top !== 'none'), plain);
  }

  // ---- a wide screen ----
  {
    ({ ctx, page } = await open({ viewport: { width: 1280, height: 800 }, set: { knobMs: 200 } }));
    await page.click('button.ble-connect');
    await connected(page);
    const r = await page.evaluate(() => [document.documentElement.scrollWidth, innerWidth]);
    check('desktop: no sideways scroll', r[0] <= r[1], r);
    await ctx.close();
  }
  {
    ({ ctx, page } = await open({ set: { knobMs: 200 } }));
    await page.click('button.ble-connect');
    await connected(page);
    const r = await page.evaluate(() => [document.documentElement.scrollWidth, innerWidth]);
    check('phone: connected, no sideways scroll', r[0] <= r[1], r);
    await ctx.close();
  }

  check('no page errors', errors.length === 0, errors);
  await browser.close();
  server.close();
  console.log(pass + '/' + (pass + fail) + ' passed');
  process.exit(fail ? 1 : 0);
}

main().catch((e) => {
  console.error(e);
  process.exit(2);
});
