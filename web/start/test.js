// test.js: the project's public pages together, as on GitHub Pages: the start page (web/start), the
// phone page (web/ui/build_page.py --pages) in phone/ and phone/test/, and the replay page. Which page a
// visitor is on, the ways between them, and what the start page asks of the network: nothing.
//
//   node web/start/test.js
//
// Needs Playwright (the "playwright" package and its Chromium), as web/ui/tests: PLAYWRIGHT is where the
// package is if require('playwright') does not find it, CHROMIUM a Chromium to use instead of its own.
// REPLAY_PAGE: a built replay page (tools/replay/web/build.py), else its top line is not tested.
// SHOTS=dir: screenshots. Only 127.0.0.1 is asked. Exit status 1 if a check fails.
'use strict';

const fs = require('fs');
const http = require('http');
const os = require('os');
const path = require('path');
const { execFileSync } = require('child_process');

const ROOT = path.join(__dirname, '..', '..');
const { chromium } = require(process.env.PLAYWRIGHT || 'playwright');

let n = 0;
let fails = 0;
function check(name, ok, detail) {
  n++;
  if (!ok) fails++;
  console.log((ok ? 'ok   ' : 'FAIL ') + name + (ok || detail === undefined ? '' : ' -> ' + JSON.stringify(detail)));
}

const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'site-'));
function phonePage(name, ...args) {
  const out = path.join(tmp, name);
  execFileSync('python3', [path.join(ROOT, 'web', 'ui', 'build_page.py'), '--pages', '--quiet', '--out', out, ...args]);
  return fs.readFileSync(out);
}
const site = {
  '/x/start/': fs.readFileSync(path.join(__dirname, 'index.html')),
  '/x/phone/': phonePage('phone.html', '--version', '2.1.3'),
  '/x/phone/test/': phonePage('test.html', '--version', '2.1.3-rc.1', '--test'),
};
if (process.env.REPLAY_PAGE) site['/x/replay/'] = site['/x/replay/test/'] = fs.readFileSync(process.env.REPLAY_PAGE);
else site['/x/replay/'] = Buffer.from('<!DOCTYPE html><title>replay</title>');

const server = http.createServer((req, res) => {
  const page = site[req.url];
  res.writeHead(page ? 200 : 404, { 'content-type': 'text/html; charset=utf-8' });
  res.end(page);
});

async function main() {
  await new Promise((r) => server.listen(0, '127.0.0.1', r));
  const base = 'http://127.0.0.1:' + server.address().port + '/x/';
  const browser = await chromium.launch(process.env.CHROMIUM ? { executablePath: process.env.CHROMIUM } : {});
  const problems = [];
  const asked = [];
  async function open(url, opts) {
    const ctx = await browser.newContext(Object.assign({ viewport: { width: 390, height: 844 }, colorScheme: 'dark' }, opts));
    const page = await ctx.newPage();
    page.on('pageerror', (e) => problems.push(url + ': ' + e));
    page.on('console', (m) => m.type() === 'error' && problems.push(url + ': ' + m.text()));
    page.on('request', (r) => asked.push(r.url()));
    await page.goto(base + url);
    return page;
  }
  const text = (page, sel) => page.locator(sel).first().innerText();
  const wide = (page) => page.evaluate(() => document.documentElement.scrollWidth - innerWidth);

  // ---- the start page ----
  let page = await open('start/');
  const t = await text(page, 'body');
  check('start: says what this is, and that it is unofficial', /community firmware/.test(t) && /Unofficial/.test(t));
  check('start: phone control says what it needs', /2\.1\.3 or later, with Phone Link turned on/.test(t) && /Chrome on an Android phone or on a computer/.test(t) && /Experimental/.test(t));
  check('start: the replay needs no device and keeps the files', /No device needed/.test(t) && /nothing is uploaded/.test(t));
  check('start: the device\'s own page is the usual way at home', /usual way to control it/.test(t));
  check('start: nothing but the page itself was asked for', asked.length === 1, asked);
  check('start: no script', (await page.locator('script').count()) === 0);
  for (const [w, h] of [[320, 600], [390, 844], [1280, 800]]) {
    await page.setViewportSize({ width: w, height: h });
    check('start: no sideways scroll at ' + w, (await wide(page)) <= 0);
    const small = await page.$$eval('main a', (as) => as.filter((a) => a.getBoundingClientRect().height < 40).map((a) => a.textContent));
    check('start: every link is big enough for a finger at ' + w, small.length === 0, small);
  }
  const outside = await page.$$eval('a', (as) => as.map((a) => a.getAttribute('href')).filter((u) => /^https?:/.test(u)));
  check('start: outside links go to this project only', outside.length === 3 && outside.every((u) => u.startsWith('https://github.com/Xboarder56/')), outside);
  for (const [name, to] of [['Open phone control', 'phone/'], ['Open the replay', 'replay/']]) {
    await page.goto(base + 'start/');
    await page.getByRole('link', { name }).click();
    check('start: "' + name + '" leads to ' + to, page.url() === base + to, page.url());
  }

  // ---- the phone page: its name, the way back, what is missing ----
  for (const [url, name, about] of [['phone/', 'Edge-o-Matic phone control', 'firmware 2.1.3.'], ['phone/test/', 'Edge-o-Matic phone control, test version', 'firmware 2.1.3-rc.1.']]) {
    page = await open(url, { viewport: { width: 1280, height: 800 } });
    check(url + ': says which page it is', (await text(page, 'header .brand')).trim() === name, await text(page, 'header .brand'));
    check(url + ': names its firmware', (await text(page, '#ble-start')).includes(about));
    await page.setViewportSize({ width: 360, height: 740 });
    await page.waitForTimeout(200);
    check(url + ': says so on a phone too', /^(Edge-o-Matic phone|Phone)/.test((await text(page, 'header .brand')).trim()), await text(page, 'header .brand'));
    check(url + ': no sideways scroll on a phone', (await wide(page)) <= 0);
    await page.getByRole('link', { name: 'All pages' }).click();
    check(url + ': the way back leads to the start page', page.url() === base + 'start/', page.url());
  }
  // A browser without Bluetooth, and one that has it: what is missing is in view without scrolling.
  const noBt = "Object.defineProperty(Navigator.prototype, 'bluetooth', { configurable: true, get: () => undefined });";
  const bt = "Object.defineProperty(Navigator.prototype, 'bluetooth', { configurable: true, get: () => ({ getAvailability: () => Promise.resolve(true), getDevices: () => Promise.resolve([]), requestDevice: () => Promise.reject(new DOMException('cancelled', 'NotFoundError')) }) });";
  for (const [script, no] of [[noBt, true], [bt, false]]) {
    const ctx = await browser.newContext({ viewport: { width: 390, height: 664 }, colorScheme: 'dark' });
    await ctx.addInitScript(script);
    page = await ctx.newPage();
    page.on('pageerror', (e) => problems.push(String(e)));
    await page.goto(base + 'phone/');
    const need = page.locator('.ble-need');
    const box = await need.boundingBox();
    const said = await need.innerText();
    check('phone page: the needs are in view at once' + (no ? ' (no Bluetooth)' : ''), box && box.y + box.height < 664, box);
    check('phone page: names the firmware and Phone Link' + (no ? ' (no Bluetooth)' : ''), /2\.1\.3 or later/.test(said) && /Phone Link on/.test(said), said);
    check('phone page: says whether this browser will do' + (no ? ' (no Bluetooth)' : ''), no ? /this one cannot/.test(said) : /this one can\./.test(said), said);
    check('phone page: Connect only if it can work' + (no ? ' (no Bluetooth)' : ''), (await page.locator('button.ble-connect').count()) === (no ? 0 : 1));
    if (!no) {
      await page.click('button.ble-connect');
      await page.waitForTimeout(200);
      check('phone page: an empty list says what the device needs', /If the list was empty: the device needs firmware 2\.1\.3/.test(await text(page, '.ble-msg')), await text(page, '.ble-msg'));
    }
    await ctx.close();
  }

  // ---- the replay page ----
  if (process.env.REPLAY_PAGE) {
    for (const url of ['replay/', 'replay/test/']) {
      page = await open(url);
      check(url + ': says which page it is', /^Edge-o-Matic replay$/.test((await text(page, 'header h1')).trim()), await text(page, 'header h1'));
      check(url + ': no sideways scroll on a phone', (await wide(page)) <= 0);
      await page.getByRole('link', { name: 'All pages' }).click();
      check(url + ': the way back leads to the start page', page.url() === base + 'start/', page.url());
    }
  } else console.log('     replay page not tested (REPLAY_PAGE)');

  if (process.env.SHOTS) {
    const all = [['start/', 'start', true], ['phone/', 'phone-top', false], ['phone/test/', 'phone-test-top', false]];
    if (process.env.REPLAY_PAGE) all.push(['replay/', 'replay-top', false]);
    for (const [url, name, full] of all) for (const [size, viewport] of [['phone', { width: 390, height: 844 }], ['desktop', { width: 1280, height: 800 }]]) for (const colorScheme of ['dark', 'light']) {
      const ctx = await browser.newContext({ viewport, colorScheme, deviceScaleFactor: 2 });
      await ctx.addInitScript(bt);
      page = await ctx.newPage();
      await page.goto(base + url);
      await page.waitForTimeout(300);
      await page.screenshot({ path: path.join(process.env.SHOTS, `${name}-${size}-${colorScheme}.png`), fullPage: full });
      await ctx.close();
    }
  }

  check('nothing outside this computer was asked for', asked.every((u) => u.startsWith(base)), asked.filter((u) => !u.startsWith(base)));
  check('no errors on any page', problems.length === 0, problems);
  await browser.close();
  server.close();
  console.log(`${n - fails}/${n} passed`);
  process.exit(fails ? 1 : 0);
}

main().catch((e) => {
  console.error(e);
  process.exit(1);
});
