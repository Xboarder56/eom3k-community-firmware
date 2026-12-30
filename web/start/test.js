// test.js: the project's public pages together, as on GitHub Pages: the home page (web/start), phone control
// (web/ui/build_page.py --pages) in phone/ and phone/test/, and the replay page. The bar they share
// (web/site), the ways between them, the versions on the home page, and what it asks of the network: this
// site's update feeds, nothing else.
//
//   node web/start/test.js
//
// Needs Playwright (the "playwright" package and its Chromium), as web/ui/tests: PLAYWRIGHT is where the
// package is if require('playwright') does not find it, CHROMIUM a Chromium to use instead of its own.
// BROWSER=webkit runs it in WebKit (WEBKIT: its program, if not Playwright's own). REPLAY_PAGE: a built
// replay page (tools/replay/web/build.py), else that page is not tested. SHOTS=dir: screenshots. PYTHON: the
// Python that builds the pages. Only 127.0.0.1 is asked. Exit status 1 if a check fails.
'use strict';

const fs = require('fs');
const http = require('http');
const os = require('os');
const path = require('path');
const { execFileSync, spawnSync } = require('child_process');

const ROOT = path.join(__dirname, '..', '..');
const playwright = require(process.env.PLAYWRIGHT || 'playwright');
const PY = process.env.PYTHON || 'python3';
const WEBKIT = process.env.BROWSER === 'webkit';
const REL = 'https://github.com/Xboarder56/eom3k-community-firmware/releases/tag/v';
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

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
  execFileSync(PY, [path.join(ROOT, 'web', 'ui', 'build_page.py'), '--pages', '--quiet', '--out', out, ...args]);
  return fs.readFileSync(out);
}

// The home page as web/start/build.py makes it for this version, with a copy of the site that has these
// files (path: text); null for a site without any. What it said if it refused.
let sites = 0;
function homePage(version, files) {
  const args = [path.join(__dirname, 'build.py'), '--version', version, '--out', path.join(tmp, 'home.html')];
  if (files) {
    const dir = path.join(tmp, 'copy-' + ++sites);
    fs.mkdirSync(dir);
    for (const [name, text] of Object.entries(files)) {
      fs.mkdirSync(path.dirname(path.join(dir, name)), { recursive: true });
      fs.writeFileSync(path.join(dir, name), text);
    }
    args.push('--site', dir);
  }
  const done = spawnSync(PY, args, { encoding: 'utf8' });
  return done.status === 0 ? { page: fs.readFileSync(path.join(tmp, 'home.html')) } : { refused: done.stderr };
}
const FEED = 'firmware/version.txt';
const BETA = 'firmware/beta/version.txt';

const site = {
  '/x/start/': homePage('2.1.2', { [FEED]: '2.1.2\n', [BETA]: '2.1.3-rc.4\n' }).page,
  '/x/phone/': phonePage('phone.html', '--version', '2.1.3'),
  '/x/phone/test/': phonePage('test.html', '--version', '2.1.3-rc.1', '--test'),
};
if (process.env.REPLAY_PAGE) site['/x/replay/'] = site['/x/replay/test/'] = fs.readFileSync(process.env.REPLAY_PAGE);
else site['/x/replay/'] = Buffer.from('<!DOCTYPE html><title>replay</title>');
site['/elsewhere/'] = site['/x/phone/'];
const today = site['/x/start/'];
function feeds(stable, beta) {
  for (const [name, text] of [['/x/' + FEED, stable], ['/x/' + BETA, beta]]) {
    if (text === null) delete site[name];
    else site[name] = Buffer.from(text);
  }
}

const server = http.createServer((req, res) => {
  const page = site[req.url];
  res.writeHead(page ? 200 : 404, { 'content-type': /\.txt$/.test(req.url) ? 'text/plain' : 'text/html; charset=utf-8' });
  res.end(page);
});

// Every text of the page that is hard to read on what is behind it: under 4.5:1, or 3:1 for large text.
const LOW_CONTRAST = () => {
  const rgb = (s) => {
    let m = s.match(/[\d.]+/g).map(Number);
    if (/^color\(/.test(s)) m = [m[0] * 255, m[1] * 255, m[2] * 255].concat(m.length > 3 ? m[3] : 1);
    return m.length > 3 ? m : m.concat(1);
  };
  const lum = (c) => {
    const f = (v) => (v / 255 <= 0.03928 ? v / 255 / 12.92 : Math.pow((v / 255 + 0.055) / 1.055, 2.4));
    return 0.2126 * f(c[0]) + 0.7152 * f(c[1]) + 0.0722 * f(c[2]);
  };
  const over = (top, under) => [0, 1, 2].map((i) => top[i] * top[3] + under[i] * (1 - top[3])).concat(1);
  const behind = (e) => {
    const stack = [];
    for (let p = e; p; p = p.parentElement) {
      const c = rgb(getComputedStyle(p).backgroundColor);
      if (c[3] > 0) stack.push(c);
      if (c[3] === 1) break;
    }
    return stack.reduceRight((under, c) => over(c, under), [255, 255, 255, 1]);
  };
  const out = new Set();
  let texts = 0;
  const walk = document.createTreeWalker(document.body, NodeFilter.SHOW_TEXT);
  for (let t; (t = walk.nextNode());) {
    const e = t.parentElement;
    if (!t.nodeValue.trim() || !e.getClientRects().length || e.closest('script,style')) continue;
    texts++;
    const s = getComputedStyle(e);
    const bg = behind(e);
    const [a, b] = [lum(over(rgb(s.color), bg)), lum(bg)];
    const ratio = (Math.max(a, b) + 0.05) / (Math.min(a, b) + 0.05);
    const px = parseFloat(s.fontSize);
    if (ratio < (px >= 24 || (px >= 18.66 && +s.fontWeight >= 700) ? 3 : 4.5)) out.add(t.nodeValue.trim().slice(0, 30) + ' ' + ratio.toFixed(2));
  }
  return { texts, low: [...out] };
};

async function main() {
  await new Promise((r) => server.listen(0, '127.0.0.1', r));
  const origin = 'http://127.0.0.1:' + server.address().port;
  const base = origin + '/x/';
  const exe = WEBKIT ? process.env.WEBKIT : process.env.CHROMIUM;
  const browser = await playwright[WEBKIT ? 'webkit' : 'chromium'].launch(exe ? { executablePath: exe } : {});
  const problems = [];
  const asked = [];
  const contexts = [];
  async function open(url, opts, init) {
    const ctx = await browser.newContext(Object.assign({ viewport: { width: 390, height: 844 }, colorScheme: 'dark', reducedMotion: 'reduce' }, opts));
    contexts.push(ctx);
    if (init) await ctx.addInitScript(init);
    const page = await ctx.newPage();
    page.asked = [];
    page.on('pageerror', (e) => problems.push(url + ': ' + e));
    // (A feed that is missing is one of the cases below: the browser says so by itself.)
    page.on('console', (m) => m.type() === 'error' && !/404/.test(m.text()) && problems.push(url + ': ' + m.text()));
    page.on('request', (r) => {
      if (r.url().startsWith('data:')) return;
      asked.push(r.url());
      page.asked.push(r.url().slice(base.length));
    });
    await page.goto(url.startsWith('/') ? origin + url : base + url);
    return page;
  }
  async function done() {
    while (contexts.length) await contexts.pop().close();
  }
  const text = (page, sel) => page.locator(sel).first().innerText();
  const wide = (page) => page.evaluate(() => document.documentElement.scrollWidth - innerWidth);
  const DESK = { viewport: { width: 1440, height: 900 } };
  const PHONE = WEBKIT ? {} : { isMobile: true, hasTouch: true };
  const noBt = "Object.defineProperty(Navigator.prototype, 'bluetooth', { configurable: true, get: () => undefined });";
  const bt = "Object.defineProperty(Navigator.prototype, 'bluetooth', { configurable: true, get: () => ({ getAvailability: () => Promise.resolve(true), getDevices: () => Promise.resolve([]), requestDevice: () => Promise.reject(new DOMException('cancelled', 'NotFoundError')) }) });";
  const LINKS = 'Features,Install,Plugins,Docs,Changelog,GitHub';

  // ---- the home page: what it says and where it leads ----
  feeds('2.1.2\n', '2.1.3-rc.4\n');
  let page = await open('start/', PHONE, bt);
  const t = await text(page, 'body');
  check('home: says what this is, and that it is unofficial', /Community firmware for the Edge/.test(t) && /Not an official Maus-Tec release/.test(t));
  check('home: phone control says what it needs', /2\.1\.3 or later \(not released yet\) with Bluetooth Remote turned on/.test(t) && /Chrome on Android or a computer, not on iPhone/.test(t) && /experimental/.test(t));
  check('home: the replay needs no device and keeps the files', /No device needed\. Your file stays in your browser/.test(t));
  check('home: the device\'s own page is the usual way at home', /On your home network, use the device's own control page instead/.test(t));
  check('home: the control page has no password, said before the install', /The control page has no password/.test(t));
  await sleep(300);
  check('home: asks for the two update feeds of its own site and nothing else', page.asked.sort().join() === [BETA, FEED, 'start/'].join(), page.asked);
  check('home: phone: both entries, Install and the versions are on the first screen', await page.evaluate(() => [...document.querySelectorAll('.entry .btn, .third a')].every((a) => {
    const b = a.getBoundingClientRect();
    return b.top > 0 && b.bottom < innerHeight;
  })));
  check('home: phone: what is tapped is big enough for a finger', await page.evaluate(() => [...document.querySelectorAll('.btn, .sitebar-menu summary, .sitebar-theme')].every((a) => a.getBoundingClientRect().height >= 40)));
  check('home: phone: the two versions on one line', await page.evaluate(() => {
    const [a, b] = ['stable', 'beta'].map((v) => document.querySelector('.vers [data-version="' + v + '"]').getBoundingClientRect());
    return Math.abs(a.top - b.top) < 2 && b.right <= innerWidth - 16;
  }));
  const outside = await page.$$eval('a', (as) => as.map((a) => a.getAttribute('href')).filter((u) => /^https?:/.test(u)));
  check('home: outside links lead to this project and to Maus-Tec\'s guide only', outside.length > 10 && outside.every((u) => u.startsWith('https://github.com/Xboarder56/') || u === 'https://maustec.io/eom'), outside);
  check('home: every picture has a text and is inside the page', await page.evaluate(() => document.images.length === 4 && [...document.images].every((i) => i.alt.length > 40 && i.src.startsWith('data:'))));
  for (const [name, to] of [['Open Bluetooth Remote', 'phone/'], ['Open the replay', 'replay/']]) {
    await page.goto(base + 'start/');
    await page.getByRole('link', { name }).click();
    check('home: "' + name + '" leads to ' + to, page.url() === base + to, page.url());
  }
  await done();

  for (const w of [320, 360, 390, 761, 800, 880, 881, 900, 1024, 1440]) {
    page = await open('start/', { viewport: { width: w, height: 800 } });
    const r = await page.evaluate(() => {
      const i = document.querySelector('.sitebar-in');
      return { bar: Math.round(document.querySelector('.sitebar').getBoundingClientRect().height), spill: i.scrollWidth - i.clientWidth, links: !!document.querySelector('.sitebar-links').getClientRects().length, menu: !!document.querySelector('.sitebar-menu').getClientRects().length };
    });
    r.wide = await wide(page);
    check('home: ' + w + ' px: no sideways scroll, the bar on one line, ' + (w > 880 ? 'links' : 'menu'), r.wide <= 0 && r.bar <= 54 && r.spill <= 0 && r.links === w > 880 && r.menu === w <= 880, r);
    await done();
  }
  for (const colorScheme of ['dark', 'light']) for (const viewport of [{ width: 1440, height: 900 }, { width: 390, height: 844 }]) {
    page = await open('start/', { viewport, colorScheme }, noBt);
    const r = await page.evaluate(LOW_CONTRAST);
    check('home: ' + colorScheme + ', ' + viewport.width + ' px: every text can be read (4.5:1)', r.texts > 80 && r.low.length === 0, r);
    await done();
  }
  if (!WEBKIT) { // (WebKit on a Mac steps from link to link only if the system is set to.)
    page = await open('start/', DESK);
    const bare = [];
    let stops = 0;
    for (; stops < 90; stops++) {
      await page.keyboard.press('Tab');
      const f = await page.evaluate(() => {
        const e = document.activeElement;
        return e === document.body ? null : [e.textContent.trim().slice(0, 20), getComputedStyle(e).outlineStyle, parseFloat(getComputedStyle(e).outlineWidth)];
      });
      if (!f) break;
      if (f[1] === 'none' || f[2] < 2) bare.push(f[0]);
    }
    check('home: by keyboard: every stop shows where one is', stops > 20 && bare.length === 0, [stops, bare]);
    await done();
  }

  // ---- the bar on the home page ----
  page = await open('start/', DESK);
  const marked = () => page.evaluate(() => [...document.querySelectorAll('.sitebar-links a[aria-current]')].map((a) => a.textContent + ':' + a.getAttribute('aria-current')).join());
  const goTo = async (part) => {
    await page.click('.sitebar-links a[data-part="' + part + '"]');
    await sleep(300);
    return page.evaluate((p) => Math.round(document.getElementById(p).getBoundingClientRect().top), part);
  };
  check('bar: the six links, and no tab for the two tools', (await page.locator('.sitebar-links a').allTextContents()).join() === LINKS && (await page.locator('.sitebar-menu a').allTextContents()).join() === LINKS);
  const hrefs = (p) => p.evaluate(() => ['.sitebar-links a', '.sitebar-menu a'].map((s) => [...document.querySelectorAll(s)].map((a) => a.getAttribute('href')).join(' ')));
  const OUT = 'https://github.com/Xboarder56/eom3k-community-plugins#readme https://github.com/Xboarder56/eom3k-community-firmware/blob/main/doc/README.md https://github.com/Xboarder56/eom3k-community-firmware/blob/main/CHANGELOG.md https://github.com/Xboarder56/eom3k-community-firmware';
  check('bar: where they lead', (await hrefs(page)).every((l) => l === '#why #install ' + OUT), await hrefs(page));
  check('bar: nothing is marked on the first screen', (await marked()) === '', await marked());
  let y = await goTo('why');
  check('bar: Features leads to its part, below the bar, and is marked', y > 50 && y < 90 && (await marked()) === 'Features:location', [y, await marked()]);
  y = await goTo('install');
  check('bar: Install the same, and only it', y > 50 && y < 90 && (await marked()) === 'Install:location', [y, await marked()]);
  await page.evaluate(() => scrollTo(0, document.documentElement.scrollHeight));
  await sleep(200);
  check('bar: Install stays marked to the end of the page', (await marked()) === 'Install:location', await marked());
  await page.evaluate(() => scrollTo(0, 0));
  await sleep(200);
  check('bar: at the top nothing is marked again', (await marked()) === '', await marked());
  check('bar: the page shows through it, blurred', await page.evaluate(() => {
    const s = getComputedStyle(document.querySelector('.sitebar'));
    return /blur/.test(s.backdropFilter || s.webkitBackdropFilter) && !/^rgb\(/.test(s.backgroundColor);
  }));
  if (!WEBKIT) {
    const cdp = await page.context().newCDPSession(page);
    await cdp.send('Emulation.setEmulatedMedia', { features: [{ name: 'prefers-reduced-transparency', value: 'reduce' }] });
    check('bar: solid for those who ask for less transparency', await page.evaluate(() => {
      const s = getComputedStyle(document.querySelector('.sitebar'));
      return s.backdropFilter === 'none' && s.backgroundColor === 'rgb(16, 17, 18)';
    }));
  }
  const theme = (p) => p.evaluate(() => [document.documentElement.getAttribute('data-theme'), localStorage.getItem('eom.theme'), document.getElementById('sitebar-theme').getAttribute('aria-label'), getComputedStyle(document.body).backgroundColor].join('|'));
  check('theme: follows the system at first', (await theme(page)) === '||Theme: follows the system. Change to light.|rgb(16, 17, 18)', await theme(page));
  await page.click('#sitebar-theme');
  check('theme: light, kept under the control page\'s key', (await theme(page)) === 'light|"light"|Theme: light. Change to dark.|rgb(255, 255, 255)', await theme(page));
  check('theme: only the light pictures show', await page.evaluate(() => [...document.images].filter((i) => i.getClientRects().length).every((i) => i.className === 'only-light')));
  await page.reload();
  check('theme: light after a reload', /^light\|/.test(await theme(page)), await theme(page));
  await page.goto(base + 'phone/');
  check('theme: phone control has it too', (await theme(page)).startsWith('light|"light"|Theme: light.'), await theme(page));
  await page.goto(base + 'start/');
  await page.click('#sitebar-theme');
  check('theme: dark', /^dark\|/.test(await theme(page)), await theme(page));
  await page.click('#sitebar-theme');
  check('theme: the system\'s again', /^\|"auto"\|/.test(await theme(page)), await theme(page));
  await done();

  page = await open('start/', PHONE);
  const menu = () => page.isVisible('.sitebar-menu ul');
  await page.click('.sitebar-menu summary');
  check('menu: opens', await menu());
  await page.keyboard.press('Escape');
  check('menu: Escape closes it', !(await menu()));
  await page.click('.sitebar-menu summary');
  // Beside it, and on nothing that leads elsewhere: where the links are depends on the system's fonts.
  const free = await page.evaluate(() => {
    for (let y = 800; y > 400; y -= 5) {
      const el = document.elementFromPoint(20, y);
      if (el && !el.closest('a, button, summary, label, input, .sitebar')) return y;
    }
    return 0;
  });
  await page.mouse.click(20, free);
  check('menu: a tap beside it closes it', free > 0 && !(await menu()), free);
  check('menu: that tap leads nowhere', page.url() === base + 'start/', page.url());
  await page.click('.sitebar-menu summary');
  await page.click('.sitebar-menu a[data-part="install"]');
  await sleep(300);
  y = await page.evaluate(() => document.querySelector('#install').getBoundingClientRect().top);
  check('menu: Install leads to its part and closes the menu', !(await menu()) && y > 40 && y < 100 && (await page.getAttribute('.sitebar-menu a[data-part="install"]', 'aria-current')) === 'location', y);
  await done();

  page = await open('start/', Object.assign({ javaScriptEnabled: false }, PHONE));
  check('no script: the versions it was built with, no theme button, the plain needs of phone control', (await text(page, '.vers')).replace(/\s+/g, ' ') === 'Stable version: 2.1.2 Beta: 2.1.3-rc.4' && !(await page.isVisible('#sitebar-theme')) && !(await page.isVisible('#bt-no')) && /Chrome on Android/.test(await text(page, '.entry .need')));
  check('no script: nothing is asked for', page.asked.join() === 'start/', page.asked);
  await page.click('.sitebar-menu summary');
  check('no script: the menu opens', await menu());
  await done();

  // ---- Bluetooth, said before the tap ----
  for (const [name, opts, init, want] of [
    ['a browser with Bluetooth', {}, bt, null],
    ['a browser without', {}, noBt, /^This browser does not support Bluetooth\. Use Chrome on Android or a computer\.$/],
    ['an iPhone', { userAgent: 'Mozilla/5.0 (iPhone; CPU iPhone OS 18_0 like Mac OS X) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/18.0 Mobile/15E148 Safari/604.1' }, noBt, /^Bluetooth Remote does not work on iPhone or iPad\.$/],
  ]) {
    page = await open('start/', opts, init);
    const said = (await page.isVisible('#bt-no')) ? await text(page, '#bt-no') : null;
    check('home: ' + name + ': ' + (want ? 'says that phone control does not work here' : 'nothing to say'), want ? want.test(said) : said === null, said);
    await done();
  }

  // ---- the versions: what the page is built with, and what its script makes of the update feeds ----
  const state = (p) => p.evaluate(() => {
    const seen = (e) => !!e.getClientRects().length;
    const all = (s) => [...document.querySelectorAll(s)];
    return {
      stable: [...new Set(all('[data-version="stable"]').map((e) => e.textContent))].join(),
      links: [...new Set(all('a[data-version="stable"], [data-version-link="stable"]').map((e) => e.getAttribute('href')))].join(),
      beta: [...new Set(all('[data-testing]').map((e) => (seen(e) ? e.querySelector('a').textContent + ' ' + e.querySelector('a').getAttribute('href') : 'none')))].join(),
      marks: ((shown, of) => (of > 2 && shown === of ? 'all' : shown))(all('[data-since]').filter(seen).length, all('[data-since]').length),
      exp: all('.tag.exp').length > 1 && all('.tag.exp').every(seen),
    };
  });
  const says = async (name, stable, beta, marks, opts) => {
    page = await open('start/', Object.assign({}, DESK, opts));
    if (!opts) await sleep(300);
    const s = await state(page);
    check('versions: ' + name, s.stable === stable && s.links === REL + stable && s.beta === beta && s.marks === marks && s.exp, s);
    return page;
  };
  const RC4 = '2.1.3-rc.4 ' + REL + '2.1.3-rc.4';
  const NOJS = { javaScriptEnabled: false };
  await says('2.1.2 and a beta: as built', '2.1.2', RC4, 'all');
  await done();
  feeds('2.1.3\n', '2.1.3\n');
  await says('2.1.3 comes out: numbers and links follow, the marks and the "Beta" line go', '2.1.3', 'none', 0);
  check('versions: and the sentences read right', /Needs firmware 2\.1\.3 or later with Bluetooth Remote turned on\./.test(await text(page, '.entry .need')) && !/not finished yet/.test(await text(page, '#install')));
  await done();
  for (const [name, stable, beta, wantStable, wantBeta, marks] of [
    ['a test build as beta: no link, as it has no release', '2.1.3', '2.1.4-dev.12', '2.1.3', '2.1.4-dev.12 null', 0],
    ['a test build after a release candidate: the same', '2.1.3', '2.1.4-rc.1.dev.3', '2.1.3', '2.1.4-rc.1.dev.3 null', 0],
    ['a beta older than the stable one: not shown', '2.2.0', '2.1.3', '2.2.0', 'none', 0],
    ['no version in the feeds: nothing changes', '<img src=x onerror=alert(1)>', '2.1.3-rc.5<script>', '2.1.2', RC4, 'all'],
    ['too long a number, or a tail: nothing changes', '99999.1.2', '2.1.3-rc.4-extra', '2.1.2', RC4, 'all'],
    ['no feeds (404): nothing changes', null, null, '2.1.2', RC4, 'all'],
    ['no beta feed: the stable one counts', '2.1.3', null, '2.1.3', 'none', 0],
  ]) {
    feeds(stable, beta);
    await says(name, wantStable, wantBeta, marks);
    await done();
  }
  // As built, read without script: a release, by hand from any commit, and before the first feed with the new address.
  for (const [name, version, files, wantStable, wantBeta, marks] of [
    ['a release: the version being published', '2.1.3', { [FEED]: '2.1.3', [BETA]: '2.1.3' }, '2.1.3', 'none', 0],
    ['a release, with a newer beta', '2.1.3', { [FEED]: '2.1.3', [BETA]: '2.1.4-rc.1' }, '2.1.3', '2.1.4-rc.1 ' + REL + '2.1.4-rc.1', 0],
    ['a release, without a copy of the site', '2.1.3', null, '2.1.3', 'none', 0],
    ['by hand, from a later commit: the feeds', '2.1.3-5-g0a1b2c3', { [FEED]: '2.1.3', [BETA]: '2.1.4-dev.12' }, '2.1.3', '2.1.4-dev.12 null', 0],
    ['by hand, from an old tag: the newer version of the feed', '2.1.2', { [FEED]: '2.1.3', [BETA]: '2.1.3' }, '2.1.3', 'none', 0],
    ['by hand, before /firmware exists: the old addresses', '2.1.3-rc.4-2-g0a1b2c3', { 'version.txt': '2.1.2', 'test/version.txt': '2.1.3-rc.4' }, '2.1.2', RC4, 'all'],
  ]) {
    const made = homePage(version, files);
    site['/x/start/'] = made.page || Buffer.from(made.refused);
    await says('built: ' + name, wantStable, wantBeta, marks, NOJS);
    await done();
  }
  site['/x/start/'] = today;
  for (const [name, version, files, why] of [
    ['a release candidate without a copy of the site', '2.1.3-rc.4', null, /which version is stable/],
    ['a feed that is no version', '2.1.3', { [FEED]: '<h1>404</h1>' }, /not a version/],
    ['a stable feed with a release candidate', '2.1.3', { [FEED]: '2.1.4-rc.1' }, /not a final version/],
  ]) {
    const made = homePage(version, files);
    check('built: refused: ' + name, !made.page && why.test(made.refused), made.refused);
  }
  feeds('2.1.2\n', '2.1.3-rc.4\n');

  // ---- phone control: the bar on its start screen (ble_page_test.js: gone with a device), what is missing ----
  for (const [url, here, about] of [['phone/', 'Bluetooth Remote', 'firmware 2.1.3.'], ['phone/test/', 'Remote, test', 'firmware 2.1.3-rc.1.']]) {
    page = await open(url, { viewport: { width: 1280, height: 800 } }, bt);
    check(url + ': the bar says which page it is', (await text(page, '.sitebar-here')) === here && (await text(page, '.sitebar-name')) === 'EOM3000', await text(page, '.sitebar'));
    check(url + ': it stands in for the page\'s own top line', !(await page.isVisible('header.top')));
    check(url + ': names its firmware', (await text(page, '#ble-start')).includes(about));
    check(url + ': the bar\'s links lead to the home page', (await hrefs(page)).every((l) => l === '/x/start/#why /x/start/#install ' + OUT), await hrefs(page));
    for (const w of [320, 360]) {
      await page.setViewportSize({ width: w, height: 740 });
      await sleep(200);
      const bar = await page.evaluate(() => [document.querySelector('.sitebar').offsetHeight, document.querySelector('.sitebar-in').scrollWidth - innerWidth]);
      check(url + ': ' + w + ' px: the name on the bar, on one line, no sideways scroll', (await page.isVisible('.sitebar-here')) && bar[0] <= 54 && bar[1] <= 0 && (await wide(page)) <= 0, bar);
    }
    check(url + ': the last line leads to the replay', (await page.getAttribute('#ble-start .card > p:last-child a', 'href')) === '/x/replay/');
    await page.click('.sitebar-name');
    check(url + ': the name leads to the home page', page.url() === base + 'start/', page.url());
    await done();
  }
  page = await open('/elsewhere/', {}, bt);
  check('phone page opened from elsewhere: no bar, no way to a page that is not there', !(await page.isVisible('.sitebar')) && (await page.isVisible('header.top')) && (await text(page, 'header .brand')).startsWith('Edge-o-Matic Bluetooth Remote') && (await page.locator('#ble-start a').count()) === 0);
  await done();
  // A browser without Bluetooth, and one that has it: what is missing is in view without scrolling.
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
    check('phone page: names the firmware and Bluetooth Remote' + (no ? ' (no Bluetooth)' : ''), /2\.1\.3 or later/.test(said) && /Bluetooth Remote on/.test(said), said);
    check('phone page: says whether this browser will do' + (no ? ' (no Bluetooth)' : ''), no ? /this one cannot/.test(said) : /this one can\./.test(said), said);
    check('phone page: Connect only if it can work' + (no ? ' (no Bluetooth)' : ''), (await page.locator('button.ble-connect').count()) === (no ? 0 : 1));
    if (!no) {
      await page.click('button.ble-connect');
      await page.waitForTimeout(200);
      check('phone page: an empty list says what the device needs', /If the list was empty: the EOM needs firmware 2\.1\.3/.test(await text(page, '.ble-msg')), await text(page, '.ble-msg'));
    }
    await ctx.close();
  }

  // ---- the replay page ----
  if (process.env.REPLAY_PAGE) {
    for (const url of ['replay/', 'replay/test/']) {
      page = await open(url);
      check(url + ': says which page it is', /^Edge-o-Matic replay$/.test((await text(page, 'header.top h1')).trim()) && (await text(page, '.sitebar-here')) === 'Replay', await text(page, 'header.top h1'));
      check(url + ': no sideways scroll on a phone', (await wide(page)) <= 0);
      check(url + ': the bar\'s links lead to the home page', (await hrefs(page)).every((l) => l === '/x/start/#why /x/start/#install ' + OUT), await hrefs(page));
      check(url + ': the footer leads to phone control', (await page.getAttribute('footer p:first-of-type a', 'href')) === '/x/phone/' && (await page.isVisible('#other-tool')));
      await page.click('.sitebar-name');
      check(url + ': the name leads to the home page', page.url() === base + 'start/', page.url());
      await done();
    }
    page = await open('replay/', DESK);
    check('replay: the first sentence speaks of a CSV recording', (await text(page, '.lede')).startsWith('Open a CSV recording from the device\'s SD card.'));
    await page.click('#example');
    await page.waitForFunction(() => Number(document.body.dataset.runs || 0) > 0);
    check('replay: the example passes its check', (await text(page, '#verdict-badge')) === 'PASS');
    // The chart is a picture. In the stops' marks of the replay (the upper line of the first lane): the colour of
    // the mark and of the letter on it, as painted.
    const marks = () => page.evaluate(() => new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(() => {
      const c = document.getElementById('chart');
      const s = c.width / c.clientWidth;
      const row = c.getContext('2d').getImageData(0, Math.round(3 * s), c.width, Math.round(14 * s)).data;
      const count = {};
      for (let i = 0; i < row.length; i += 4) if (row[i + 3] === 255) count[row.slice(i, i + 3).join()] = (count[row.slice(i, i + 3).join()] || 0) + 1;
      const hex = (v) => {
        const h = getComputedStyle(c).getPropertyValue(v).trim();
        return [1, 3, 5].map((k) => parseInt(h.slice(k, k + 2), 16));
      };
      const lum = (rgb) => rgb.map((v) => (v / 255 <= 0.03928 ? v / 255 / 12.92 : Math.pow((v / 255 + 0.055) / 1.055, 2.4))).reduce((sum, v, k) => sum + v * [0.2126, 0.7152, 0.0722][k], 0);
      const on = (a, b) => (Math.max(lum(a), lum(b)) + 0.05) / (Math.min(lum(a), lum(b)) + 0.05);
      const out = { painted: count[hex('--c-stop').join()] || 0, letter: count[hex('--c-stop-ink').join()] || 0 };
      out.solid = [['--c-stop', '--c-stop-ink'], ['--c-orgasm', '--surface'], ['--muted', '--surface']].map(([m, l]) => +on(hex(m), hex(l)).toFixed(2));
      out.hollow = +on(hex('--surface'), hex('--text')).toFixed(2);
      r(out);
    }))));
    for (const [name, steps, bg] of [['dark (the system\'s)', 0, 'rgb(16, 17, 18)'], ['light', 1, 'rgb(255, 255, 255)'], ['dark', 1, 'rgb(16, 17, 18)']]) {
      for (let i = 0; i < steps; i++) await page.click('#sitebar-theme');
      const m = await marks();
      check('replay: ' + name + ': the page and the chart are in it', (await theme(page)).endsWith(bg) && m.painted > 50, [await theme(page), m]);
      check('replay: ' + name + ': the letters in the chart\'s marks can be read (4.5:1)', m.solid.concat(m.hollow).every((v) => v >= 4.5), m);
      const r = await page.evaluate(LOW_CONTRAST);
      // (Controls that are off are faint on purpose.)
      const low = r.low.filter((l) => !/^Undo/.test(l));
      check('replay: ' + name + ': every text can be read (4.5:1)', low.length === 0, r);
      check('replay: ' + name + ': still passes', (await text(page, '#verdict-badge')) === 'PASS');
    }
    await page.evaluate(() => scrollTo(0, 700));
    await sleep(300);
    const r = await page.evaluate(() => [document.querySelector('.sitebar').getBoundingClientRect().bottom, Math.round(document.querySelector('#whatif').getBoundingClientRect().top)]);
    check('replay: scrolled: the bar has gone with the page, the settings are at the top', r[0] < 0 && r[1] === 0, r);
    await done();
  } else console.log('     replay page not tested (REPLAY_PAGE)');

  if (process.env.SHOTS) {
    const all = [['start/', 'home', true], ['phone/', 'phone-top', false], ['phone/test/', 'phone-test-top', false]];
    if (process.env.REPLAY_PAGE) all.push(['replay/', 'replay-top', false]);
    for (const [url, name, fullPage] of all) for (const [size, viewport] of [['phone', { width: 390, height: 844 }], ['desktop', { width: 1280, height: 800 }]]) for (const colorScheme of ['dark', 'light']) {
      page = await open(url, { viewport, colorScheme, deviceScaleFactor: 2 }, bt);
      await sleep(300);
      await page.screenshot({ path: path.join(process.env.SHOTS, `${name}-${size}-${colorScheme}.png`), fullPage });
      await done();
    }
  }

  check('nothing outside this computer was asked for', asked.every((u) => u.startsWith(origin)), asked.filter((u) => !u.startsWith(origin)));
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
