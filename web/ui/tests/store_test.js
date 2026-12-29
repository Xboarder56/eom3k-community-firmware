// store_test.js: Browse plugins (js/plugin_store.js) against a mock device and a fake of the list's site on
// GitHub. Nothing leaves this computer: every other address is refused, and counted.
//
//   node web/ui/tests/store_test.js [word]...   (only the tests whose name has one of the words;
//                                                lib.js: what it needs)
'use strict';

const fs = require('fs');
const path = require('path');
const { UI, sleep, check, mockDevice, launch, dropFiles, stays, run } = require('./lib');

const SITE = 'https://xboarder56.github.io/eom3k-community-plugins/';
const SOURCE = 'https://github.com/Xboarder56/eom3k-community-plugins/tree/main/';
const tests = [];
const test = (name, fn) => tests.push([name, fn]);
let browser = null;

// The common CRC-32 (zlib's), bit by bit: not the page's own table.
function crc32(buf) {
  let c = ~0;
  for (const b of buf) {
    c ^= b;
    for (let i = 0; i < 8; i++) c = (c >>> 1) ^ (c & 1 ? 0xedb88320 : 0);
  }
  return ~c >>> 0;
}

// One plugin of the fake site: its list entry (over: changes to it) and its file.
function plugin(name, more, over) {
  const warning = (over && over.warning) || '';
  const warning_id = warning ? crc32(Buffer.from(warning)).toString(16).padStart(8, '0') : '';
  const doc = Object.assign({ name, display_name: name + ' title', version: '1.0.0', warning_id, type: 'feature', description: 'What ' + name + ' does', author: 'Someone', permissions: [], events: {} }, more);
  const data = Buffer.from(JSON.stringify(doc));
  return {
    data,
    entry: Object.assign({
      name, title: doc.display_name, version: doc.version, group: 'Features', description: doc.description, author: doc.author, warning: '', warning_id: doc.warning_id, firmware: '2.1.0',
      permissions: doc.permissions, size: data.length, crc32: crc32(data), sha256: 'not used by the page', file: name + '.json', path: 'features/' + name,
    }, over),
  };
}
const listOf = (...plugins) => JSON.stringify({ format: 1, plugins: plugins.map((p) => p.entry) });

// The page of a mock device with the fake site. site: { 'index.json': body, ... } or a function
// (file) => a body, a status, 'offline' or 'hang'. page.asked: what it asked of the site; page.other:
// what of anything else.
async function open(dev, site, o) {
  o = o || {};
  const ctx = o.ctx || await browser.newContext({ viewport: o.vp || { width: 1100, height: 900 }, colorScheme: 'dark' });
  const page = await ctx.newPage();
  Object.assign(page, { errors: [], asked: [], other: [], site });
  page.on('pageerror', (e) => page.errors.push(String(e)));
  await page.route((u) => u.origin !== dev.base, async (route) => {
    const req = route.request();
    if (!req.url().startsWith(SITE)) {
      page.other.push(req.url());
      return route.abort();
    }
    const file = req.url().slice(SITE.length);
    page.asked.push({ file, headers: await req.allHeaders(), method: req.method() });
    const got = typeof page.site === 'function' ? page.site(file) : page.site[file];
    if (got === 'hang') return undefined;
    if (got === 'offline') return route.abort('internetdisconnected');
    const status = typeof got === 'number' ? got : got === undefined ? 404 : 200;
    return route.fulfill({ status, headers: { 'access-control-allow-origin': '*' }, contentType: 'application/json', body: typeof got === 'number' || got === undefined ? 'no' : got });
  });
  await page.goto(dev.base + '/#plugins');
  await page.waitForFunction(() => document.querySelector('#stop').dataset.state === 'ready', null, { timeout: 10000 });
  await page.locator('details.pcfg').first().waitFor({ timeout: 8000 });
  await sleep(300);
  return page;
}

const STORE = '#store';
const toasts = async (page) => (await page.locator('.toast').allTextContents()).join(' | ');
const clearToasts = (page) => page.evaluate(() => document.querySelectorAll('.toast').forEach((e) => e.remove()));
const row = (page, name) => page.locator(STORE + ' li[data-name="' + name + '"]');
// An installed plugin: its fold, and Remove in it.
const have = (page, name) => page.locator('#p-plugins details.pcfg[data-plugin="' + name + '"]');
const remove = async (page, name) => {
  if ((await have(page, name).getAttribute('open')) === null) await have(page, name).locator('summary').click();
  await have(page, name).locator('button:has-text("Remove")').click();
};
const button = (page, name) => row(page, name).locator('button');
const show = async (page) => {
  await page.locator(STORE + ' .row button').click();
  await page.locator(STORE + ' li').first().waitFor({ timeout: 5000 });
};
async function until(fn, ms) {
  const t0 = Date.now();
  for (;;) {
    const v = await fn();
    if (v || Date.now() - t0 > (ms || 5000)) return v;
    await sleep(80);
  }
}
const said = async (page, re) => {
  await until(async () => re.test(await toasts(page)));
  return toasts(page);
};
const modal = (page) => page.locator('.modal');
const up = (page) => page.locator('#p-plugins > div > .card').last();
// What the device was sent that has to do with installing, and with the motor.
const installs = async (dev, t) => (await dev.frames(t)).filter((f) => f.pluginInstall).map((f) => f.pluginInstall);
const moves = async (dev, t) => (await dev.frames(t)).filter((f) => f.setMotor !== undefined || f.setMode !== undefined || f.stop !== undefined);

// ---- the list ----

test('list: asked for only on a tap, and compared with what is installed', async () => {
  const dev = await mockDevice();
  const A = plugin('fresh', {}, { group: 'Bluetooth toys', path: 'drivers/fresh' });
  const page = await open(dev, { 'index.json': listOf(A,
    plugin('smart-lock', { version: '0.10.0' }), plugin('sensitivity-per-denial', { version: '0.1.0' }), plugin('tomorrow', {}, { firmware: '2.1.4' })) });
  await sleep(1500);
  check('list: nothing is asked of GitHub before the tap', page.asked.length === 0 && page.other.length === 0, [page.asked, page.other]);
  check('list: one line says that this browser contacts GitHub', /Your browser gets the list from GitHub, only when you ask for it here\. The device does not go online/.test(await page.locator(STORE).innerText()));
  const t = await dev.now();
  await show(page);
  check('list: one file asked for, the list', JSON.stringify(page.asked.map((a) => a.method + ' ' + a.file)) === '["GET index.json"]', page.asked);
  const hd = page.asked[0].headers;
  check('list: GitHub is not told the device\'s address, no cookies', !('referer' in hd) && !('cookie' in hd), hd);
  check('list: what has an update first, then the groups as headings, in the list\'s order', JSON.stringify(await page.locator(STORE + ' h3').allTextContents()) === '["Updates","Bluetooth toys","Features"]' && (await page.locator(STORE + ' ul').first().locator('li').evaluateAll((l) => l.map((x) => x.dataset.name).join())) === 'smart-lock');
  check('list: the line about GitHub goes once the list is there', !(await page.locator(STORE + ' > p').isVisible()));
  check('list: not installed: Install', (await button(page, 'fresh').textContent()) === 'Install');
  check('list: 0.10.0 over 0.2.0: Update, and the installed version', (await button(page, 'smart-lock').textContent()) === 'Update' && (await row(page, 'smart-lock').locator('.pv').textContent()) === '0.2.0 \u2192 0.10.0', await row(page, 'smart-lock').innerText());
  check('list: the same version: Reinstall, and said to be installed', (await button(page, 'sensitivity-per-denial').textContent()) === 'Reinstall' && (await row(page, 'sensitivity-per-denial').locator('.pv').textContent()) === '0.1.0 installed', await row(page, 'sensitivity-per-denial').innerText());
  check('list: too new for this firmware: said, no button', (await button(page, 'tomorrow').count()) === 0 && /Needs\sfirmware 2\.1\.4$/.test(await row(page, 'tomorrow').innerText()) && (await row(page, 'tomorrow').locator('.pa').getAttribute('title')) === 'This device has 2.1.3+mock', await row(page, 'tomorrow').innerText());
  check('list: the installed plugins name their version', (await have(page, 'smart-lock').locator('summary').textContent()) === 'Smart Lock 0.2.0', await have(page, 'smart-lock').locator('summary').textContent());
  check('list: the device was sent nothing for it', !(await dev.frames(t)).some((f) => Object.keys(f).some((k) => /plugin/.test(k))), await dev.frames(t));
  check('list: no page errors', page.errors.length === 0, page.errors);
});

test('list: memory, where the list says it', async () => {
  const dev = await mockDevice();
  const bad = [null, 5, 'x', [], {}, { data: 100 }, { data: '<b>8</b>', code: 0 }, { data: -5, code: 0 }, { data: 1e9, code: 0 }, { data: 100, code: -1 }];
  const A = plugin('sized', {}, { memory: { data: 8460, code: 9276 } });
  const B = plugin('no-code', {}, { memory: { data: 992, code: 0 } });
  const C = plugin('unsized');
  const D = plugin('smart-lock', { version: '0.10.0' }, { memory: { data: 8460, code: 9276 } });
  const page = await open(dev, { 'index.json': listOf(A, B, C, D, ...bad.map((memory, i) => plugin('bad-' + i, {}, { memory }))), 'sized.json': A.data, 'no-code.json': B.data, 'unsized.json': C.data, 'smart-lock.json': D.data });
  await show(page);
  // The parts of a row: its name, version, memory (if any) and description, and what is in its last place.
  const text = (name) => row(page, name).locator('.pn, .pv, .pm, .pd').allTextContents().then((t) => t.join(' | '));
  check('memory: in the list, ordinary memory only', (await text('sized')) === 'sized title | 1.0.0 | 8.3 KB | What sized does', await text('sized'));
  check('memory: a list without it is as good', (await text('unsized')) === 'unsized title | 1.0.0 | What unsized does', await text('unsized'));
  for (let i = 0; i < bad.length; i++) check('memory: not a figure (' + JSON.stringify(bad[i]) + '): not shown', (await text('bad-' + i)) === 'bad-' + i + ' title | 1.0.0 | What bad-' + i + ' does', await text('bad-' + i));
  check('memory: the column is named, once', JSON.stringify(await page.locator(STORE + ' .ph span').allTextContents()) === '["Version","Memory"]');
  const ask = async (name) => {
    await button(page, name).click();
    await modal(page).waitFor();
    const said = await modal(page).innerText();
    await modal(page).getByRole('button', { name: 'Cancel' }).click();
    await modal(page).waitFor({ state: 'detached' });
    return said;
  };
  const sized = await ask('sized');
  check('memory: before the install: both kinds, and what is free', /While installed it takes about 8\.3 KB of memory, and 9\.1 KB of the space kept for plugin code\. Free now: [\d.]+ KB\. Loading it takes more for a moment\./.test(sized), sized);
  const small = await ask('no-code');
  check('memory: no code: not named', /takes about 992 B of memory\. Free now/.test(small), small);
  check('memory: unknown: nothing said', !/memory/i.test(await ask('unsized')));
  const update = await ask('smart-lock');
  check('memory: an update: not compared with what is free, as the old one goes', /takes about 8\.3 KB/.test(update) && !/Free now/.test(update), update);
  check('memory: no page errors', page.errors.length === 0, page.errors);
});

test('list: test versions of the firmware', async () => {
  const dev = await mockDevice();
  const list = listOf(plugin('needs-it', {}, { firmware: '2.1.4' }), plugin('needs-rc', {}, { firmware: '2.1.4-rc.10' }), plugin('later', {}, { firmware: '2.1.5' }));
  await dev.set('fw=2.1.4-rc.9');
  let page = await open(dev, { 'index.json': list, 'needs-it.json': plugin('needs-it').data });
  await show(page);
  check('versions: rc.9 of the firmware needed: offered', (await button(page, 'needs-it').count()) === 1);
  check('versions: rc.9 is older than rc.10: not offered', (await button(page, 'needs-rc').count()) === 0);
  check('versions: a later one: not offered', (await button(page, 'later').count()) === 0);
  await button(page, 'needs-it').click();
  await modal(page).waitFor();
  check('versions: and the dialog says that a test version may lack something', /needs firmware 2\.1\.4\. This test version may lack something/.test(await modal(page).innerText()), await modal(page).innerText());
  await dev.set('fw=2.1.3%2Bab12cd34.feature.x');
  page = await open(dev, { 'index.json': list });
  await show(page);
  check('versions: a developer\'s build on 2.1.3 is not 2.1.4', (await button(page, 'needs-it').count()) === 0);
});

test('list: comparing versions, reading permissions', async () => {
  const page = await (await browser.newContext()).newPage();
  for (const f of ['util.js', 'plugin_store.js']) await page.addScriptTag({ content: fs.readFileSync(path.join(UI, 'src', 'js', f), 'utf8') });
  const order = ['0.9.0', '0.10.0', '1.0.0-beta.2', '1.0.0-beta.10', '1.0.0-rc.1', '1.0.0', '1.0.1-dev.3', '1.0.1', '1.2.0', '1.10.0', '2.0.0'];
  const wrong = await page.evaluate((o) => o.flatMap((a, i) => o.map((b, j) => [a, b, Math.sign(verCmp(a, b)), Math.sign(i - j)])).filter((x) => x[2] !== x[3]), order);
  check('versions: every pair in SemVer\'s order', wrong.length === 0, wrong);
  check('versions: "v" and what follows "+" do not count', await page.evaluate(() => verCmp('v1.0.0+HEAD', '1.0.0') === 0));
  const perms = (p) => page.evaluate((x) => permItems(x).map((li) => (li.className ? '! ' : '') + li.textContent), p);
  check('permissions: in words, the network in a colour', JSON.stringify(await perms(['net:http', 'syscfg:read', 'motor:write'])) ===
    JSON.stringify(['! Uses your network and the internet', 'Reads the device\'s settings', 'Runs the motor']), await perms(['net:http', 'syscfg:read', 'motor:write']));
  check('permissions: a group\'s "*" is all of it', (await perms(['ui:*'])).length === 3 && (await perms(['syscfg:*'])).length === 2, await perms(['ui:*']));
  check('permissions: the Bluetooth ones are one line', JSON.stringify(await perms(['ble:write', 'ble:read', 'ble:notify'])) === '["Talks to its Bluetooth toy"]');
  check('permissions: one the page does not know is shown as it is', JSON.stringify(await perms(['laser:fire', 'constructor'])) === '["laser:fire","constructor"]', await perms(['laser:fire', 'constructor']));
  check('permissions: not a list: none', (await perms('motor:write')).length === 0);
});

// ---- installing ----

test('install: what to know first, then the same install as from a file', async () => {
  const dev = await mockDevice();
  const P = plugin('big-one', { permissions: ['motor:write', 'net:http', 'syscfg:read'], filler: 'é'.repeat(9000), description: 'Pulls and pushes' },
    { warning: 'Untested on real hardware.', path: 'drivers/big', permissions: ['ui:notify'] });
  const page = await open(dev, { 'index.json': listOf(P), 'big-one.json': P.data });
  await show(page);
  const t = await dev.now();
  await button(page, 'big-one').click();
  await modal(page).waitFor();
  const text = await modal(page).innerText();
  check('install: the warning, the version, the author and the size before it', /big-one title 1\.0\.0/.test(text) && /Untested on real hardware/.test(text) && /By Someone, 18 KB/.test(text) && /Try it with nothing attached first/.test(text), text);
  check('install: the permissions are the file\'s, not the list\'s', /Runs the motor/.test(text) && /Reads the device.s settings/.test(text) && /network and the internet/.test(text) && !/Shows messages/.test(text), text);
  const colours = await modal(page).locator('p').evaluateAll((ps) => ps.slice(0, 2).map((p) => getComputedStyle(p).color));
  const amber = await page.evaluate(() => { const e = document.createElement('i'); e.className = 'warn-text'; document.body.appendChild(e); return getComputedStyle(e).color; });
  check('install: the warning comes first, in the warning colour', colours[0] === amber && colours[1] !== amber, [colours, amber]);
  const a = await modal(page).locator('a').evaluate((x) => [x.href, x.target, x.rel]);
  check('install: the link goes to its folder on GitHub', JSON.stringify(a) === JSON.stringify([SOURCE + 'drivers/big', '_blank', 'noopener noreferrer']), a);
  check('install: STOP is usable with the question open', await page.locator('#stop').isEnabled());
  check('install: the device has been sent nothing yet', (await installs(dev, t)).length === 0);
  await page.click('.modal button:has-text("Cancel")');
  await sleep(400);
  check('install: Cancel: nothing sent, nothing installed', (await installs(dev, t)).length === 0 && !(await up(page).isVisible()));
  await button(page, 'big-one').click();
  await page.click('.modal button.primary');
  await until(async () => /Installed big-one/.test(await up(page).innerText()));
  check('install: said when it is done', /Installed big-one 1\.0\.0 at \/plugins\/big-one\/plugin\.json\. It runs now\./.test(await up(page).innerText()), await up(page).innerText());
  const sent = await installs(dev, t);
  const data = Buffer.concat(sent.slice(1).map((s) => Buffer.from(s.data, 'base64')));
  check('install: name, size and CRC-32 first, then the file, byte for byte', sent[0].size === P.data.length && sent[0].crc32 === crc32(P.data) && sent.length === 1 + Math.ceil(P.data.length / 2048) && data.equals(P.data), sent[0]);
  check('install: nothing sent to the motor or the mode', (await moves(dev, t)).length === 0, await moves(dev, t));
  check('install: the list then says Reinstall', (await button(page, 'big-one').textContent()) === 'Reinstall');
  check('install: asked of GitHub: the list, and the file at each tap', page.asked.map((x) => x.file).join() === 'index.json,big-one.json,big-one.json' && page.other.length === 0, [page.asked.map((x) => x.file), page.other]);
  check('install: no page errors', page.errors.length === 0, page.errors);
});

test('install: over one that is there, from anywhere', async () => {
  const dev = await mockDevice();
  const newer = plugin('smart-lock', { version: '0.1.0' });
  await dev.set('fw=2.1.3');
  const page = await open(dev, { 'index.json': listOf(newer, plugin('sensitivity-per-denial', { version: '0.2.0' })), 'smart-lock.json': newer.data, 'sensitivity-per-denial.json': plugin('sensitivity-per-denial', { version: '0.2.0' }).data });
  await show(page);
  check('over: the installed one is newer: Replace', (await button(page, 'smart-lock').textContent()) === 'Replace');
  await button(page, 'smart-lock').click();
  await modal(page).waitFor();
  check('over: and the dialog says so', /Replaces the installed smart-lock 0\.2\.0, wherever it came from, with an older version\. Its settings stay\./.test(await modal(page).innerText()), await modal(page).innerText());
  await page.click('.modal button:has-text("Cancel")');
  await button(page, 'sensitivity-per-denial').click();
  await page.click('.modal button:has-text("Update")');
  await until(async () => /Installed sensitivity/.test(await up(page).innerText()));
  check('over: one question, not two; replaced', /replaced the old one/.test(await up(page).innerText()) && (await modal(page).count()) === 0, await up(page).innerText());
  check('over: the installed list has the new version', /0\.2\.0$/.test(await have(page, 'sensitivity-per-denial').locator('summary').textContent()), await have(page, 'sensitivity-per-denial').locator('summary').textContent());

  // Removed: it runs until the restart, and the list offers it again.
  const t = await dev.now();
  await remove(page, 'smart-lock');
  await page.click('.modal button.danger');
  await said(page, /Removed smart-lock/);
  await until(async () => (await button(page, 'smart-lock').textContent()) === 'Install');
  check('over: one removed before is offered as not installed, although it still runs', (await button(page, 'smart-lock').textContent()) === 'Install' && !/installed/i.test(await row(page, 'smart-lock').innerText()) && /removed, runs until the restart/.test(await have(page, 'smart-lock').locator('summary').textContent()), await row(page, 'smart-lock').innerText());
  await button(page, 'smart-lock').click();
  await page.click('.modal button.primary');
  await until(async () => /Installed smart-lock/.test(await up(page).innerText()));
  check('over: one removed before comes back', /Installed smart-lock 0\.1\.0/.test(await up(page).innerText()) && (await installs(dev, t)).some((f) => f.name === 'smart-lock' && f.data));
});

// ---- Update all ----

// Three installed plugins, at the versions given, then the page with a list of newer ones.
async function withPlugins(dev, installed, site) {
  const page = await open(dev, { 'index.json': listOf(...installed) , ...Object.fromEntries(installed.map((p) => [p.entry.file, p.data])) });
  await show(page);
  for (const p of installed) {
    await button(page, p.entry.name).click();
    await page.click('.modal button.primary');
    await until(async () => new RegExp('Installed ' + p.entry.name).test(await up(page).innerText()));
    await sleep(150);
  }
  page.site = Object.assign({ 'index.json': listOf(...site) }, Object.fromEntries(site.map((p) => [p.entry.file, p.data])));
  page.asked.length = 0;
  await page.locator(STORE + ' .row button').click();
  await until(async () => page.asked.length === 1);
  await sleep(400);
  return page;
}
const all = (page) => page.locator(STORE + ' .ph button');

test('update all: what asks nothing new, one after the other', async () => {
  const dev = await mockDevice();
  const A = ['aa', 'bb', 'cc', 'dd', 'ee'];
  const old = A.map((n) => plugin(n, { permissions: n === 'cc' ? ['ui:notify'] : n === 'ee' ? ['ui:*'] : ['motor:write'] }, n === 'bb' ? { warning: 'Loud.' } : {}));
  const next = [
    plugin('aa', { version: '1.1.0', permissions: [], filler: 'x'.repeat(9000) }),
    plugin('bb', { version: '1.1.0', permissions: ['motor:write'] }, { warning: 'Loud.' }),
    plugin('cc', { version: '2.0.0', permissions: ['ui:notify', 'net:http'] }),
    plugin('dd', { version: '1.0.1', permissions: ['motor:write'] }, { warning: 'Hot.' }),
    plugin('ee', { version: '1.0.1', permissions: ['ui:lock', 'ui:led'] }),
  ];
  const page = await withPlugins(dev, old, next);
  check('update all: offered when there is more than one update', await all(page).isVisible() && (await button(page, 'aa').textContent()) === 'Update');
  let t = await dev.now();
  await all(page).click();
  await modal(page).waitFor();
  const li = await modal(page).locator('li').allTextContents();
  check('update all: names each with both versions', li.length === 5 && li[0] === 'aa title 1.0.0 → 1.1.0', li);
  check('update all: one that asks for more is left out, with what is new', /^cc title 1\.0\.0 → 2\.0\.0: asks for more than before \(net:http\)\. Update it by itself\.$/.test(li[2]), li[2]);
  check('update all: one with a new warning is left out', /^dd title .*: has a new warning\. Update it by itself\.$/.test(li[3]), li[3]);
  check('update all: the same warning, fewer permissions, or ones its "*" had: not left out', !/:/.test(li[1]) && !/:/.test(li[4]), li);
  check('update all: nothing downloaded or sent before the answer', page.asked.length === 1 && (await installs(dev, t)).length === 0);
  await dev.set('slowlog=100');
  // Every frame from here on: is STOP whole on the screen, while the page scrolls to the progress?
  await page.evaluate(() => {
    window.cut = [];
    const look = () => {
      const r = document.querySelector('#stop').getBoundingClientRect();
      if (r.bottom > innerHeight || r.top < 0 || r.height < 44) window.cut.push([r.top, r.bottom]);
      requestAnimationFrame(look);
    };
    look();
  });
  await page.click('.modal button:has-text("Update 3")');
  await sleep(350);
  check('update all: says which one it is at', /Updating 1 of 3/.test(await up(page).innerText()) && /aa title 1\.0\.0 → 1\.1\.0/.test(await up(page).innerText()), await up(page).innerText());
  await dev.set('slowlog=0');
  await until(async () => /Updated 3 of 3/.test(await up(page).innerText()), 9000);
  const cut = await page.evaluate(() => [window.cut.length]);
  check('update all: STOP was whole in every frame', cut[0] === 0, cut);
  const lines = await up(page).locator('li').allTextContents();
  check('update all: a line for each at the end', JSON.stringify(lines) === JSON.stringify(['aa title 1.0.0 → 1.1.0: updated', 'bb title 1.0.0 → 1.1.0: updated', 'ee title 1.0.0 → 1.0.1: updated']), lines);
  const sent = await installs(dev, t);
  check('update all: only those three were sent, whole, in order', sent.filter((x) => x.size).map((x) => x.name).join() === 'aa,bb,ee' && sent[0].crc32 === crc32(next[0].data), sent.filter((x) => x.size));
  check('update all: nothing sent to the motor or the mode', (await moves(dev, t)).length === 0);
  check('update all: the two left are offered by themselves', (await button(page, 'cc').textContent()) === 'Update' && (await button(page, 'dd').textContent()) === 'Update' && (await button(page, 'aa').textContent()) === 'Reinstall');
  await all(page).click();
  await modal(page).waitFor();
  check('update all: none that can: only Cancel', JSON.stringify(await modal(page).locator('button').allTextContents()) === '["Cancel"]');
  await page.keyboard.press('Escape');
  await button(page, 'dd').click();
  await page.click('.modal button:has-text("Update")');
  await until(async () => /Installed dd/.test(await up(page).innerText()));
  check('update all: one update left: no such button', !(await all(page).isVisible()));
  // Two updates again, one of them for a plugin that is removed and still runs: not offered.
  page.site['index.json'] = listOf(...next.map((p) => (p.entry.name === 'aa' ? plugin('aa', { version: '3.0.0' }) : p)));
  await page.locator(STORE + ' .row button').click();
  await until(() => all(page).isVisible());
  await remove(page, 'aa');
  await page.click('.modal button.danger');
  await until(async () => (await button(page, 'aa').textContent()) === 'Install');
  check('update all: a removed plugin is no update', (await button(page, 'aa').textContent()) === 'Install' && !(await all(page).isVisible()));
  check('update all: no page errors', page.errors.length === 0, page.errors);
});

test('update all: a wrong file, a lying list, a lost connection', async () => {
  const dev = await mockDevice();
  const A = ['aa', 'bb', 'cc', 'dd'];
  const page = await withPlugins(dev, A.map((n) => plugin(n)), A.map((n) => plugin(n, { version: '1.1.0', filler: 'x'.repeat(20000) })));
  // aa: damaged; bb: its file asks for what the list does not say.
  page.site['aa.json'] = Buffer.from('<html>');
  const lie = plugin('bb', { version: '1.1.0', permissions: ['syscfg:read'] }, { permissions: [] });
  page.site['bb.json'] = lie.data;
  page.site['index.json'] = JSON.stringify({ format: 1, plugins: JSON.parse(page.site['index.json']).plugins.map((e) => (e.name === 'bb' ? lie.entry : e)) });
  await page.locator(STORE + ' .row button').click();
  await sleep(500);
  const t = await dev.now();
  await dev.set('slowlog=150');
  await all(page).click();
  await page.click('.modal button:has-text("Update 4")');
  await until(async () => /Updating 3 of 4/.test(await up(page).innerText()));
  await sleep(500);
  await dev.get('/_mock/drop');
  await until(async () => /then stopped/.test(await up(page).innerText()));
  const lines = await up(page).locator('li').allTextContents();
  check('stopped: a damaged file is passed over', /^aa .*: The file on GitHub is broken/.test(lines[0]), lines[0]);
  check('stopped: the file\'s own permissions decide', /^bb .*: asks for more than before \(syscfg:read\)$/.test(lines[1]), lines[1]);
  check('stopped: the connection lost: said', /^cc .*: Not connected to the device/.test(lines[2]), lines[2]);
  check('stopped: the rest is not tried, and the summary says it', /^dd .*: not tried$/.test(lines[3]) && /Updated 0 of 4, then stopped/.test(await up(page).innerText()), [lines[3], await up(page).innerText()]);
  const sent = await installs(dev, t);
  check('stopped: only the third was begun', sent.filter((x) => x.size).map((x) => x.name).join() === 'cc', sent.filter((x) => x.size));
});

test('update all: at the restart, a session that starts, the lock', async () => {
  const dev = await mockDevice();
  const A = ['aa', 'bb', 'cc'];
  const page = await withPlugins(dev, A.map((n) => plugin(n)), A.map((n) => plugin(n, { version: '1.1.0', filler: 'x'.repeat(12000) })));
  await dev.set('noload=low_memory&slowlog=150');
  await all(page).click();
  await page.click('.modal button:has-text("Update 3")');
  await until(async () => /Updating 2 of 3/.test(await up(page).innerText()), 9000);
  await dev.set('mode=auto');
  await until(async () => /then stopped/.test(await up(page).innerText()), 9000);
  const lines = await up(page).locator('li').allTextContents();
  check('restart: one that could not be loaded now says so', /^aa .*: updated, runs after the restart$/.test(lines[0]), lines[0]);
  check('session: one that starts meanwhile ends it, and goes on', /^bb .*: A session is running/.test(lines[1]) && /not tried$/.test(lines[2]) && /Updated 1 of 3, then stopped/.test(await up(page).innerText()) && /^AUTO/.test((await dev.state()).mode), lines);
});

test('install: short of memory: loaded at the restart, and said', async () => {
  const dev = await mockDevice();
  await dev.set('noload=low_memory');
  const P = plugin('late');
  const page = await open(dev, { 'index.json': listOf(P), 'late.json': P.data });
  await show(page);
  await button(page, 'late').click();
  await page.click('.modal button.primary');
  await until(async () => /Installed late/.test(await up(page).innerText()));
  check('memory: loaded at the next restart, with the reason', /It is loaded at the next restart \(the device is short of memory now\)/.test(await up(page).innerText()), await up(page).innerText());
  check('memory: the banner offers the restart', /Restart to apply: plugin late/.test(await page.locator('#banners').innerText()));
});

// ---- the box for a file ----

test('file: chosen, dropped, refused, beside the box, locked', async () => {
  const dev = await mockDevice();
  const page = await open(dev, {});
  const dir = fs.mkdtempSync(path.join(require('os').tmpdir(), 'store_test-'));
  const file = (name, data) => {
    fs.writeFileSync(path.join(dir, name), data);
    return path.join(dir, name);
  };
  const one = file('one.json', plugin('one').data);
  const two = file('two.json', plugin('two').data);
  const photo = file('photo.jpg', Buffer.from([0xff, 0xd8, 0xff, 1, 2, 3]));
  const slip = file('slip.json', '{"name": "slip",');
  const drop = page.locator('#p-plugins .drop');
  const text = () => drop.innerText();
  const button = page.locator('#p-plugins button', { hasText: /^Install$/ });
  const install = () => button.click();
  const EMPTY = 'Drop a file here or click to choose';
  const over = () => drop.evaluate((e) => e.classList.contains('over'));
  const t = await dev.now();
  check('file: the empty box says what it takes, and there is no Install yet', (await text()) === EMPTY && !(await button.isVisible()), await text());
  const picker = page.waitForEvent('filechooser', { timeout: 4000 });
  await drop.click();
  await (await picker).setFiles(one);
  check('file: a click opens the picker; name, size and change, and Install is there', /^one\.json\n\d+ B change$/.test(await text()) && await button.isVisible(), await text());
  await page.locator('#p-plugins input[type=file]').focus();
  const keys = page.waitForEvent('filechooser', { timeout: 4000 });
  await page.keyboard.press('Enter');
  await (await keys).setFiles(two);
  check('file: the keyboard opens it too', /^two\.json/.test(await text()), await text());
  let lit = false;
  await dropFiles(page, drop, [one], async () => (lit = await over()));
  check('file: dropped: taken, and the box showed it', lit && !(await over()) && /^one\.json/.test(await text()), [lit, await text()]);
  await dropFiles(page, drop, [one, two]);
  check('file: two at once: said in the box, none taken', /^one\.json\n\d+ B change\nOnly one file at a time\. None was taken\.$/.test(await text()) && (await toasts(page)) === '', [await toasts(page), await text()]);
  for (const at of [{ x: 5, y: 300 }, page.locator('#stop'), page.locator('#p-plugins h2').first()]) await dropFiles(page, at, [two]);
  check('file: dropped beside the box: the page stays, nothing taken', stays(page, dev.base + '/#plugins') && await page.locator('#stop').isVisible() && /^one\.json/.test(await text()), page.url());
  check('file: choosing sends nothing', (await installs(dev, t)).length === 0);
  await clearToasts(page);
  await dropFiles(page, drop, [photo]);
  await install();
  await until(async () => /not a plugin/.test(await text()));
  check('file: the wrong kind is refused, and the box says so and holds it no more', (await text()) === 'photo.jpg\nThis is not a plugin file.\n' + EMPTY && !(await button.isVisible()) && (await toasts(page)) === '' && (await installs(dev, t)).length === 0, [await text(), await toasts(page)]);
  await dropFiles(page, drop, [slip]);
  await install();
  await until(async () => /valid plugin/.test(await text()));
  check('file: a slip in a .json file: the parser\'s words too', /^slip\.json\nThe file is not a valid plugin \(JSON object\)\. \(.+\)\n/.test(await text()) && (await installs(dev, t)).length === 0, await text());
  await dropFiles(page, drop, [photo]);
  check('file: the next choice takes the refusal away', /^photo\.jpg\n\d+ B change$/.test(await text()), await text());
  await dev.set('lock=1');
  await until(() => page.locator('#p-plugins input[type=file]').isDisabled());
  lit = false;
  await dropFiles(page, drop, [one], async () => (lit = await over()));
  check('file: locked: the box takes none, the page stays', !lit && /^photo\.jpg/.test(await text()) && stays(page, dev.base + '/#plugins'), await text());
  await dev.set('lock=0');
  await until(() => page.locator('#p-plugins input[type=file]').isEnabled());
  await dropFiles(page, drop, [one]);
  await install();
  await until(async () => /Installed one/.test(await up(page).innerText()));
  check('file: a dropped file is installed, whole', (await installs(dev, t))[0].crc32 === crc32(plugin('one').data) && /Installed one/.test(await up(page).innerText()), await up(page).innerText());
  check('file: then the box is empty again', (await text()) === EMPTY && !(await button.isVisible()), await text());
  check('file: no page errors', page.errors.length === 0, page.errors);
});

// ---- what comes back from GitHub ----

test('failures: the list', async () => {
  const dev = await mockDevice();
  const good = plugin('good');
  const page = await open(dev, {});
  const bad = (over) => listOf(good, plugin('other', {}, over));
  const NOT = /What came back is not the plugin list/;
  for (const [what, body, re] of [
    ['no internet', 'offline', /GitHub could not be reached: this needs the internet on the computer or phone/],
    ['GitHub down', 503, /GitHub answered with an error \(503\)/],
    ['not published', 404, /GitHub answered with an error \(404\)/],
    ['a login page', '<!DOCTYPE html><title>Hotel Wi-Fi</title>', NOT],
    ['cut off', listOf(good).slice(0, -20), NOT],
    ['null', 'null', NOT],
    ['no plugins member', '{"format":1}', NOT],
    ['an entry that is null', '{"format":1,"plugins":[null]}', NOT],
    ['a name with a path in it', bad({ name: '../../evil' }), NOT],
    ['a folder that leads elsewhere', bad({ path: 'drivers/../../../../evil/repo' }), NOT],
    ['a folder with a script', bad({ path: 'javascript:alert(1)' }), NOT],
    ['a version that is none', bad({ version: 'latest' }), NOT],
    ['a missing text', bad({ warning: undefined }), NOT],
    ['a text that is no text', bad({ firmware: 2 }), NOT],
    ['a very long text', bad({ description: 'x'.repeat(301) }), NOT],
    ['a file over the limit', bad({ size: 49153 }), NOT],
    ['too many', listOf(...Array.from({ length: 101 }, () => good)), NOT],
    ['more than the page reads', listOf(good) + ' '.repeat(200000), NOT],
    ['another format', '{"format":2,"plugins":[]}', /The list is for newer firmware: update the device first/],
  ]) {
    page.site = { 'index.json': body };
    await clearToasts(page);
    await page.locator(STORE + ' .row button').click();
    const t = await said(page, re);
    check('list, ' + what + ': ' + t, re.test(t) && (await page.locator(STORE + ' li').count()) === 0 && (await page.locator(STORE + ' .row button').isEnabled()), t);
  }
  page.site = { 'index.json': listOf(good) };
  await show(page);
  page.site = { 'index.json': 503 };
  await clearToasts(page);
  await page.locator(STORE + ' .row button').click();
  await said(page, /503/);
  check('list: a failed Refresh keeps the list that is shown', (await page.locator(STORE + ' li').count()) === 1 && (await page.locator(STORE + ' .row button').textContent()) === 'Refresh');
  check('list: nothing asked of any other address', page.other.length === 0, page.other);
  check('list: no page errors', page.errors.length === 0, page.errors);
});

test('failures: the file', async () => {
  const dev = await mockDevice();
  const P = plugin('good', { version: '1.0.0' });
  const flipped = Buffer.from(P.data);
  flipped[flipped.length - 5] ^= 1;
  const page = await open(dev, { 'index.json': listOf(P) });
  await show(page);
  const t = await dev.now();
  const NOT = /The file on GitHub is broken or not the one in the list: nothing was installed/;
  const cases = [
    ['no internet', 'offline', /could not be reached/],
    ['gone', 404, /error \(404\)/],
    ['a login page', '<html>', NOT],
    ['one bit changed', flipped, NOT],
    ['cut off', P.data.subarray(0, 40), NOT],
    ['longer', Buffer.concat([P.data, Buffer.from(' ')]), NOT],
    ['endless', Buffer.alloc(3000000, 32), NOT],
  ];
  for (const [what, body, re] of cases) {
    page.site = { 'good.json': body };
    await clearToasts(page);
    await button(page, 'good').click();
    const s = await said(page, re);
    check('file, ' + what + ': ' + s, re.test(s) && (await modal(page).count()) === 0, s);
  }
  // The right checksum on a file that is another plugin, or another version.
  for (const other of [plugin('evil'), plugin('good', { version: '2.0.0' })]) {
    page.site = { 'index.json': listOf({ entry: Object.assign({}, P.entry, { size: other.data.length, crc32: crc32(other.data) }) }), 'good.json': other.data };
    await page.locator(STORE + ' .row button').click();
    await sleep(500);
    await clearToasts(page);
    await button(page, 'good').click();
    check('file: with the list\'s checksum but another name or version: refused', NOT.test(await said(page, NOT)) && (await modal(page).count()) === 0);
  }
  // The right checksum on a file with a member twice: the device would read the first one, this page
  // (JSON.parse) the last. Refused; "permissions" inside something else is no such case.
  const base = JSON.stringify({ name: 'good', version: '1.0.0', warning_id: '', permissions: ['motor:write'] }).slice(1, -1);
  const take = async (text) => {
    const data = Buffer.from(text);
    page.site = { 'index.json': listOf({ entry: Object.assign({}, P.entry, { size: data.length, crc32: crc32(data) }) }), 'good.json': data };
    await page.locator(STORE + ' .row button').click();
    await sleep(400);
    await clearToasts(page);
    await button(page, 'good').click();
    await until(async () => (await modal(page).count()) || (await toasts(page)));
    const open = await modal(page).count();
    const shown = open ? await modal(page).innerText() : await toasts(page);
    if (open) await page.click('.modal button:has-text("Cancel")');
    return [open, shown];
  };
  for (const [what, text] of [
    ['permissions twice', '{"permissions":["net:http"],' + base + '}'],
    ['permissions twice, the other way round', '{' + base + ',"permissions":["net:http"]}'],
    ['in another letter case', '{"Permissions":["net:http"],' + base + '}'],
    ['written with an escape', '{"\\u0070ermissions":["net:http"],' + base + '}'],
    ['only with a capital', '{"name":"good","version":"1.0.0","warning_id":"","Permissions":["net:http"]}'],
    ['with a NUL in its name', '{"permissions\\u0000z":["net:http"],' + base + '}'],
    ['a warning the list does not tell of', '{"name":"good","version":"1.0.0","warning_id":"11111111","permissions":[]}'],
    ['no word of a warning at all', '{"name":"good","version":"1.0.0","permissions":[]}'],
    ['the name twice', '{"name":"evil",' + base + '}'],
    ['the version twice', '{' + base + ',"VERSION":"3.0.0"}'],
    ['after a string that looks like its end', '{"d":"}\\"],{","permissions":["net:http"],' + base + '}'],
  ]) {
    const [open, shown] = await take(text);
    check('file, ' + what + ': refused', !open && NOT.test(shown), shown);
  }
  for (const [what, text] of [
    ['permissions in a setting', '{"config":{"permissions":{"type":"bool"},"Permissions":{"a":1}},' + base + '}'],
    ['permissions in a text', '{"d":"\\"permissions\\": [1], \\\\",' + base + '}'],
    ['a list with objects', '{"x":[{"name":1},{"name":2}],' + base + '}'],
  ]) {
    const [open, shown] = await take(text);
    check('file, ' + what + ': harmless, taken', open === 1 && /Runs the motor/.test(shown), shown);
  }
  check('file: the device was sent nothing', (await installs(dev, t)).length === 0, await installs(dev, t));
  check('file: no page errors', page.errors.length === 0, page.errors);
});

test('failures: GitHub never answers', async () => {
  const dev = await mockDevice();
  const page = await open(dev, { 'index.json': 'hang' });
  const t0 = Date.now();
  await page.locator(STORE + ' .row button').click();
  await until(async () => /could not be reached/.test(await toasts(page)), 25000);
  const s = (Date.now() - t0) / 1000;
  check('no answer: given up after 20 s, and said', /could not be reached/.test(await toasts(page)) && s > 18 && s < 23, [s, await toasts(page)]);
  check('no answer: the button works again', await page.locator(STORE + ' .row button').isEnabled());
});

test('untrusted: everything from the list is text', async () => {
  const dev = await mockDevice();
  const evil = '<img src=x onerror="window.pwned=1"><script>window.pwned=1</script>';
  const P = plugin('evil', { display_name: evil, description: evil, author: evil, permissions: [evil] }, { warning: evil, group: evil });
  const page = await open(dev, { 'index.json': listOf(P), 'evil.json': P.data });
  await show(page);
  await button(page, 'evil').click();
  await modal(page).waitFor();
  await sleep(500);
  const n = await page.evaluate(() => [window.pwned, document.querySelectorAll('#store img, #store script, .modal img, .modal script').length]);
  check('untrusted: no element and no script comes of it', n[0] == null && n[1] === 0, n);
  check('untrusted: shown as it is', (await modal(page).innerText()).split('onerror').length === 6, await modal(page).innerText());
  const wide = await page.evaluate(() => [document.documentElement.scrollWidth, innerWidth]);
  check('untrusted: it does not widen the page', wide[0] <= wide[1], wide);
  check('untrusted: nothing else is asked for', page.other.length === 0, page.other);
});

// ---- the device ----

test('device: a session, the motor, the lock', async () => {
  const dev = await mockDevice();
  const P = plugin('good');
  const page = await open(dev, { 'index.json': listOf(P), 'good.json': P.data });
  await show(page);
  let t = await dev.now();
  const RUNNING = /A session is running/;
  for (const [what, q] of [['automatic mode', 'mode=auto'], ['the motor on by hand', 'mode=manual&motor=90'], ['a plugin with the motor', 'mode=plugin']]) {
    await dev.set(q);
    await sleep(500);
    const motor = (await dev.state()).motor;
    const asked = page.asked.length;
    await clearToasts(page);
    await button(page, 'good').click();
    const s = await said(page, RUNNING);
    check('device, ' + what + ': refused before anything is downloaded', RUNNING.test(s) && page.asked.length === asked && (await modal(page).count()) === 0, s);
    if (/90/.test(q)) check('device: the motor goes on as it was', motor === 90 && (await dev.state()).motor === 90, (await dev.state()).motor);
  }
  await dev.set('mode=manual&motor=0');
  await sleep(500);

  // A session that starts while the question is open: the device refuses it, as for a file.
  await button(page, 'good').click();
  await modal(page).waitFor();
  await dev.set('mode=auto');
  await clearToasts(page);
  await page.click('.modal button.primary');
  check('device: a session that started meanwhile: the device refuses it, said', RUNNING.test(await said(page, RUNNING)) && /Not installed/.test(await up(page).innerText()), await up(page).innerText());
  check('device: and the session goes on', /^AUTO/.test((await dev.state()).mode), (await dev.state()).mode);
  check('device: nothing sent to the motor or the mode', (await moves(dev, t)).length === 0, await moves(dev, t));
  await dev.set('mode=manual&motor=0');
  await sleep(500);

  // The lock comes while the question is open; then it is there from the start.
  t = await dev.now();
  await button(page, 'good').click();
  await modal(page).waitFor();
  await dev.set('lock=1');
  await until(() => page.evaluate(() => document.querySelector('#p-plugins > fieldset').disabled), 15000);
  await clearToasts(page);
  await page.click('.modal button.primary');
  check('device: locked meanwhile: not sent', /Locked · unlock on the Device page/.test(await said(page, /Locked/)) && (await installs(dev, t)).length === 0, await toasts(page));
  check('device: locked: every button of the list is off', (await button(page, 'good').isDisabled()) && (await page.locator(STORE + ' .row button').isDisabled()));
});

test('device: STOP during a download and during an install', async () => {
  const dev = await mockDevice();
  const P = plugin('good', { filler: 'x'.repeat(20000) });
  const page = await open(dev, { 'index.json': listOf(P), 'good.json': 'hang' });
  await show(page);
  await button(page, 'good').click();
  await sleep(300);
  let t = await dev.now();
  await page.click('#stop');
  await until(async () => (await dev.frames(t)).some((f) => f.stop), 1500);
  check('STOP: sent at once while GitHub does not answer', (await dev.frames(t)).some((f) => f.stop), await dev.frames(t));
  const page2 = await open(dev, { 'index.json': listOf(P), 'good.json': P.data });
  await show(page2);
  await dev.set('slowlog=150');
  await button(page2, 'good').click();
  await page2.click('.modal button.primary');
  await sleep(500);
  t = await dev.now();
  await page2.click('#stop');
  await until(async () => (await dev.frames(t)).some((f) => f.stop), 1500);
  check('STOP: sent at once while the file goes to the device', (await dev.frames(t)).some((f) => f.stop));
  await until(async () => /Installed good/.test(await up(page2).innerText()), 8000);
  check('STOP: the install goes on', /Installed good/.test(await up(page2).innerText()), await up(page2).innerText());
});

test('device: no card, a card that fails, a lost connection', async () => {
  const dev = await mockDevice();
  const P = plugin('good', { filler: 'x'.repeat(20000) });
  const page = await open(dev, { 'index.json': listOf(P), 'good.json': P.data });
  await show(page);
  const go = async () => {
    await clearToasts(page);
    await button(page, 'good').click();
    await page.click('.modal button.primary');
  };
  for (const [code, re] of [['no_sd', /There is no SD card/], ['write_failed', /The SD card could not be written/], ['no_memory', /short of memory/], ['updating', /firmware update is running/]]) {
    await button(page, 'good').click();
    await modal(page).waitFor();
    await clearToasts(page);
    await dev.set('fail_next=' + code);
    await page.click('.modal button.primary');
    const s = await said(page, re);
    check('device, ' + code + ': ' + s, re.test(s) && /Not installed/.test(await up(page).innerText()) && /The plugin that was installed before \(if any\) is still in place/.test(await up(page).innerText()), s);
    await dev.set('fail_next=');
  }
  await dev.set('slowlog=200');
  await go();
  await sleep(700);
  await dev.get('/_mock/drop');
  await until(async () => /Not installed/.test(await up(page).innerText()));
  check('device: the connection lost in the middle: not installed, said', /Not installed: Not connected to the device/.test(await up(page).innerText()), await up(page).innerText());
  await page.waitForFunction(() => document.querySelector('#stop').dataset.state === 'ready', null, { timeout: 10000 });
  await dev.set('slowlog=0');
  await until(() => button(page, 'good').isEnabled());
  await sleep(500);
  check('device: the list is still there, not installed', (await button(page, 'good').textContent()) === 'Install');
  await go();
  await until(async () => /Installed good/.test(await up(page).innerText()));
  check('device: and it installs then', /Installed good/.test(await up(page).innerText()));
});

test('device: two pages, a page that is closed, two installs at once', async () => {
  const dev = await mockDevice();
  const A = plugin('aaa', { filler: 'x'.repeat(20000) });
  const B = plugin('bbb');
  const site = { 'index.json': listOf(A, B), 'aaa.json': A.data, 'bbb.json': B.data };
  const one = await open(dev, site);
  const two = await open(dev, site, { ctx: one.context() });
  await show(one);
  await show(two);
  await dev.set('slowlog=150');
  const go = async (page, name) => {
    await button(page, name).click();
    await page.click('.modal button.primary');
  };
  await go(one, 'aaa');
  await sleep(400);
  await clearToasts(one);
  await button(one, 'bbb').click();
  await one.click('.modal button.primary');
  check('two: a second install on the same page waits its turn', /Another plugin is being installed/.test(await said(one, /Another plugin/)), await toasts(one));
  await go(two, 'bbb');
  await until(async () => /Installed bbb/.test(await up(two).innerText()));
  await until(async () => /Not installed/.test(await up(one).innerText()), 8000);
  check('two: another page\'s install takes over: the first one says so', /The upload is no longer open on the device/.test(await up(one).innerText()), await up(one).innerText());
  await go(two, 'aaa');
  await sleep(500);
  await two.close();
  await sleep(1500);
  await dev.set('slowlog=0');
  await one.click('#p-plugins .card button:has-text("Refresh")');
  await sleep(600);
  check('closed: a page closed in the middle leaves nothing installed', (await have(one, 'aaa').count()) === 0 && (await have(one, 'bbb').count()) === 1);
  await go(one, 'aaa');
  await until(async () => /Installed aaa/.test(await up(one).innerText()));
  check('closed: and the next install starts over', /Installed aaa/.test(await up(one).innerText()));
});

// ---- on a phone; the demo; the Bluetooth page ----

test('phone: the list and the dialog fit', async () => {
  const dev = await mockDevice();
  const P = plugin('good', { display_name: 'A Plugin With Quite A Long Name', description: 'On/off pulses at a set rhythm for a machine with a 12 V pilot-operated valve. '.repeat(2), permissions: ['motor:write', 'motor:read', 'arousal:read', 'arousal:write', 'ui:lock', 'ui:led', 'ui:notify', 'syscfg:read', 'net:http'] },
    { warning: 'Runs the motor at Motor Max Speed for minutes, with no stop at the Arousal Limit. Its lock settings switch off the device\'s own STOP button. Read its README first.' });
  for (const w of [320, 390]) {
    const page = await open(dev, { 'index.json': listOf(P, plugin('tomorrow', {}, { firmware: '9.0.0' })), 'good.json': P.data }, { vp: { width: w, height: 700 } });
    await show(page);
    const b = await button(page, 'good').boundingBox();
    check(`(${w}) phone: the button is 44 px and beside the text`, b.height >= 44 && b.width >= 44 && b.x + b.width <= w, b);
    check(`(${w}) phone: no sideways scroll`, (await page.evaluate(() => document.documentElement.scrollWidth)) <= w);
    await button(page, 'good').click();
    await modal(page).waitFor();
    const g = await page.evaluate(() => {
      const m = document.querySelector('.modal');
      m.scrollTop = m.scrollHeight;
      const r = (e) => e.getBoundingClientRect();
      return { top: r(m).top, bottom: r(m).bottom, dock: r(document.querySelector('.bottom')).top, sideways: m.scrollWidth - m.clientWidth, last: r(m.querySelector('.actions')).bottom };
    });
    check(`(${w}) phone: the dialog is above STOP, its buttons can be reached`, g.top >= 0 && g.bottom <= g.dock && g.last <= g.bottom && g.sideways <= 0, g);
    await page.close();
  }
});

test('demo: its own list, no network', async () => {
  const { execFileSync } = require('child_process');
  const out = path.join(fs.mkdtempSync(path.join(require('os').tmpdir(), 'store_test-')), 'demo.html');
  execFileSync(process.env.PYTHON || 'python3', [path.join(UI, 'build_page.py'), '--quiet', '--demo', '--out', out]);
  const page = await (await browser.newContext({ viewport: { width: 1100, height: 900 } })).newPage();
  const asked = [];
  page.on('request', (r) => /^http/.test(r.url()) && asked.push(r.url()));
  await page.goto('file://' + out + '#plugins');
  await page.locator('details.pcfg').first().waitFor({ timeout: 8000 });
  await show(page);
  await button(page, 'demo-toy').click();
  await page.click('.modal button.primary');
  // The demo's own session may have started: then it is refused as on a device.
  const s = await until(async () => /Installed demo-toy/.test(await up(page).innerText()) || /A session is running/.test(await toasts(page)));
  check('demo: Browse plugins works in it', s === true, [await up(page).innerText(), await toasts(page)]);
  check('demo: nothing asked of the network', asked.length === 0, asked);
});

test('Bluetooth page: none of it', async () => {
  const { execFileSync } = require('child_process');
  const out = path.join(fs.mkdtempSync(path.join(require('os').tmpdir(), 'store_test-')), 'phone.html');
  execFileSync(process.env.PYTHON || 'python3', [path.join(UI, 'build_page.py'), '--quiet', '--pages', '--out', out]);
  // (The bar of the project's site has a link to the plugin repository, in its row and in its menu: a link asks
  // for nothing until it is pressed. Those two are known; anything else of the list is not.)
  const link = '<li><a href="https://github.com/Xboarder56/eom3k-community-plugins#readme">Plugins</a></li>';
  const parts = fs.readFileSync(out, 'utf8').split(link);
  const html = parts.join('');
  check('Bluetooth page: the plugin repository is named by the two links of the site\'s bar only', parts.length === 3, parts.length);
  check('Bluetooth page: no list, no address, no fetch', !/Browse plugins|community-plugins|pluginStore|\bfetch\b/.test(html));
  check('Bluetooth page: still no network at all', /default-src 'none'[^"]*connect-src 'none'/.test(html));
});

run(async () => {
  browser = await launch();
  const words = process.argv.slice(2);
  for (const [name, fn] of tests) {
    if (words.length && !words.some((w) => name.includes(w))) continue;
    try {
      await fn();
    } catch (e) {
      check(name + ': ran to its end', false, String(e).slice(0, 500));
    }
  }
  await browser.close();
});
