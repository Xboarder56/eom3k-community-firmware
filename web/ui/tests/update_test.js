// update_test.js: firmware updates from the Device page (js/page_update.js) against a mock device and a
// fake of the update server. Nothing leaves this computer: every other address is refused, and counted.
//
//   node web/ui/tests/update_test.js [word]...   (only the tests whose name has one of the words;
//                                                 lib.js: what it needs). SHOTS=<folder>: screenshots.
'use strict';

const path = require('path');
const { UI, sleep, check, mockDevice, launch, dropFiles, stays, run } = require('./lib');

const FEED = 'https://xboarder56.github.io/eom3k-community-firmware/firmware';
const tests = [];
const test = (name, fn) => tests.push([name, fn]);
let browser = null;

// A firmware file as the real ones are laid out (src/util/firmware_image.h); over: bytes to change.
function firmware(version, o) {
  o = o || {};
  const lengths = o.lengths || [60004, 9000, 90012];
  let end = 24;
  for (const n of lengths) end += 8 + n;
  const b = Buffer.alloc(((end + 16) & ~15) + 32, 7);
  b.fill(0, 0, 288);
  b[0] = 0xe9;
  b[1] = lengths.length;
  b[23] = 1;
  for (let i = 0, at = 24; i < lengths.length; at += 8 + lengths[i++]) {
    b.writeUInt32LE(0x3f400020, at);
    b.writeUInt32LE(lengths[i], at + 4);
  }
  b.writeUInt32LE(0xabcd5432, 32);
  b.write(version, 48);
  b.write(o.project || 'edge-o-matic-3000', 80);
  b[12] = o.chip || 0;
  if (o.damaged) b[b.length - 1] = 33;
  return b;
}
function crc32(buf) {
  let c = ~0;
  for (const v of buf) {
    c ^= v;
    for (let i = 0; i < 8; i++) c = (c >>> 1) ^ (c & 1 ? 0xedb88320 : 0);
  }
  return ~c >>> 0;
}

// The Device page of a mock device. feed: what version.txt at the update server gives: a text, a
// status, or 'offline'.
async function open(dev, feed, vp) {
  const ctx = await browser.newContext({ viewport: vp || { width: 1100, height: 900 }, colorScheme: 'dark' });
  const page = await ctx.newPage();
  Object.assign(page, { errors: [], asked: [], other: [], feed });
  page.on('pageerror', (e) => page.errors.push(String(e)));
  await page.route((u) => u.origin !== dev.base, async (route) => {
    const url = route.request().url();
    if (!url.startsWith(FEED)) {
      page.other.push(url);
      return route.abort();
    }
    page.asked.push(route.request().method() + ' ' + url.slice(FEED.length));
    if (page.feed === 'offline') return route.abort('internetdisconnected');
    return route.fulfill({ status: typeof page.feed === 'number' ? page.feed : 200, headers: { 'access-control-allow-origin': '*' }, body: String(page.feed) });
  });
  await page.goto(dev.base + '/#device');
  await page.waitForFunction(() => document.querySelector('#stop').dataset.state === 'ready', null, { timeout: 10000 });
  await sleep(500);
  return page;
}
const box = (page) => page.locator('#fw-update');
const line = (page) => page.locator('#fw-update > p').textContent();
const button = (page, text) => box(page).locator('button', { hasText: new RegExp('^' + text + '$') });
const drop = (page) => box(page).locator('.drop');
const modal = (page) => page.locator('.modal');
const toasts = async (page) => (await page.locator('.toast').allTextContents()).join(' | ');
// A refused file: the box says why, under the file's name.
const told = async (page) => (await drop(page).locator('[role=alert]').allTextContents()).join(' | ');
async function until(fn, ms) {
  const t0 = Date.now();
  for (;;) {
    const v = await fn();
    if (v || Date.now() - t0 > (ms || 5000)) return v;
    await sleep(60);
  }
}
const says = async (page, re, ms) => {
  await until(async () => re.test(await line(page)), ms);
  return line(page);
};
const pick = (page, data) => page.locator('#fw-update input[type=file]').setInputFiles({ name: 'eom3k-firmware.bin', mimeType: 'application/octet-stream', buffer: data });
async function install(page, data, label) {
  await pick(page, data);
  await modal(page).waitFor({ timeout: 5000 });
  await modal(page).locator('button', { hasText: label || 'Install' }).click();
}
async function shot(page, name) {
  if (process.env.SHOTS) await page.screenshot({ path: path.join(process.env.SHOTS, name + '.png') });
}
const sent = async (dev, t) => (await dev.frames(t)).flatMap((f) => Object.keys(f).filter((k) => /^firmware(Upload|Online)/.test(k) && !f[k].check));

test('check: asked for only on a tap, newer, same, unreadable', async () => {
  const dev = await mockDevice();
  const page = await open(dev, 'v2.1.4\n');
  check('check: nothing is asked before the tap', !page.asked.length && !page.other.length, page.asked);
  check('check: no Update button yet', !(await button(page, 'Update').isVisible()));
  await button(page, 'Check for updates').click();
  check('check: a newer version is named', /^Version 2\.1\.4 is available\.$/.test(await says(page, /available/)), await line(page));
  check('check: one file asked for, at the device\'s own address', page.asked.join() === 'GET /version.txt', page.asked);
  check('check: Update is there', await button(page, 'Update').isVisible());
  await shot(page, 'available');
  for (const v of ['2.1.3', '2.1.3-rc.1', '2.1.2']) {
    page.feed = v;
    await button(page, 'Check for updates').click();
    check('check: ' + v + ' is not newer than 2.1.3+mock', (await says(page, new RegExp('newest version is ' + v.replace(/\./g, '\\.') + '\\.$'))).startsWith('Up to date.') && !(await button(page, 'Update').isVisible()), await line(page));
  }
  for (const bad of ['offline', 404, '<html>log in</html>', '']) {
    page.feed = bad;
    await button(page, 'Check for updates').click();
    check('check: "' + bad + '": said, and the device can look itself', /could not read the update server.*tap Update/.test(await says(page, /could not/)) && await button(page, 'Update').isVisible(), await line(page));
    page.feed = '2.1.3';
    await button(page, 'Check for updates').click();
    await says(page, /Up to date/);
  }
  // Another address, and none.
  await dev.set('cfg_remote_update_url=' + encodeURIComponent(FEED + '/beta'));
  await page.reload();
  await page.waitForFunction(() => document.querySelector('#stop').dataset.state === 'ready');
  await sleep(800);
  page.asked = [];
  page.feed = '2.1.4-rc.1';
  await button(page, 'Check for updates').click();
  check('check: the beta channel is asked when the device is on it', /2\.1\.4-rc\.1 is available/.test(await says(page, /available/)) && page.asked.join() === 'GET /beta/version.txt', page.asked);
  check('check: nothing else was asked, nothing sent to the device', !page.other.length && !(await sent(dev)).length, page.other);
  check('check: no page errors', !page.errors.length, page.errors);
});

test('beta updates: the switch is the update address', async () => {
  const dev = await mockDevice();
  const page = await open(dev, '2.1.4');
  const sw = page.locator('#fw-beta');
  const url = async () => (await dev.state()).config.remote_update_url;
  const text = () => box(page).locator('.field p').textContent();
  await sw.waitFor({ timeout: 8000 });
  check('beta: off at the project\'s address, with what it means', !(await sw.isChecked()) && await sw.isEnabled() && /still being tested.*keep your version/.test(await text()), await text());
  check('beta: the name belongs to the switch', await page.getByRole('switch', { name: 'Beta updates' }).count() === 1);
  await shot(page, 'beta-off');
  await button(page, 'Check for updates').click();
  await says(page, /2\.1\.4 is available/);
  await sw.click();
  check('beta: on: the device has the beta address', await until(async () => (await url()) === FEED + '/beta'), await url());
  check('beta: on: said', await until(async () => /Beta updates are on\./.test(await toasts(page))), await toasts(page));
  check('beta: what the other address offered is gone', !(await button(page, 'Update').isVisible()) && !(await box(page).locator('p').first().isVisible()));
  page.asked = [];
  page.feed = '2.1.5-rc.1';
  await button(page, 'Check for updates').click();
  check('beta: on: the check asks there', /2\.1\.5-rc\.1 is available/.test(await says(page, /available/)) && page.asked.join() === 'GET /beta/version.txt', page.asked);
  await shot(page, 'beta-on');
  await button(page, 'Update').click();
  check('beta: on: no warning about a foreign address', !/does not come from/.test(await modal(page).innerText()));
  await modal(page).locator('button', { hasText: 'Cancel' }).click();
  await page.reload();
  await sw.waitFor({ timeout: 8000 });
  check('beta: on after a reload', await until(() => sw.isChecked()));
  await sw.click();
  check('beta: off again: the project\'s address', await until(async () => (await url()) === FEED), await url());
  // Changed elsewhere (the device's menu, another page), and the forms with a slash at the end.
  for (const [u, on, can, why] of [['/beta', true, true, /still being tested/], ['/', false, true, /still being tested/], ['/beta/', true, true, /still being tested/], [null, false, false, /turned off/], ['https://elsewhere.example/feed', false, false, /an address of your own/]]) {
    const v = u === null ? '' : u[0] === '/' ? FEED + u : u;
    await dev.set('cfg_remote_update_url=' + encodeURIComponent(v));
    await page.reload();
    await sw.waitFor({ timeout: 8000 });
    check('beta: at "' + v + '": ' + (on ? 'on' : 'off') + (can ? '' : ', and not to be changed here'), await until(async () => (await sw.isChecked()) === on && (await sw.isEnabled()) === can && why.test(await text())), [await sw.isChecked(), await sw.isEnabled(), await text()]);
    check('beta: at "' + v + '": the address stays', (await url()) === v, await url());
  }
  await shot(page, 'beta-own');
  check('beta: no page errors', !page.errors.length, page.errors);
});

test('beta updates: locked, no card, phone size, the row in Settings', async () => {
  const dev = await mockDevice();
  const page = await open(dev, '2.1.4', { width: 360, height: 740 });
  const sw = page.locator('#fw-beta');
  await sw.waitFor({ timeout: 8000 });
  await sw.scrollIntoViewIfNeeded();
  await shot(page, 'beta-phone');
  check('beta: phone: no sideways scrolling', (await page.evaluate(() => document.documentElement.scrollWidth - innerWidth)) <= 0);
  await dev.set('lock=1');
  await sleep(600);
  await sw.click();
  check('beta: locked: refused, said, and the switch shows what is', await until(async () => /Locked/.test(await toasts(page)) && !(await sw.isChecked())) && (await dev.state()).config.remote_update_url === FEED, await toasts(page));
  await dev.set('lock=0&sd=0');
  await sleep(600);
  await sw.click();
  check('beta: no card: in use, but not saved', await until(async () => /not saved/.test(await toasts(page))) && (await sw.isChecked()), await toasts(page));
  await page.evaluate(() => (location.hash = '#settings'));
  await page.locator('#p-settings [data-row="Beta Updates"]').waitFor({ state: 'attached', timeout: 20000 });
  await page.evaluate(() => document.querySelectorAll('#p-settings details').forEach((d) => (d.open = true)));
  await page.locator('#p-settings [data-row="Beta Updates"] button').click();
  check('beta: the row in Settings leads to the switch', await until(() => sw.isVisible()));
  check('beta: no page errors there', !page.errors.length, page.errors);
});

test('online: from the tap to the new version', async () => {
  const dev = await mockDevice();
  await dev.set('fwonline=2.1.4&fwtrial=7000');
  const page = await open(dev, '2.1.4');
  await button(page, 'Check for updates').click();
  await button(page, 'Update').click();
  const text = await modal(page).innerText();
  check('online: asked first: how long, do not switch off, toys', /Update to 2\.1\.4\?/.test(text) && /about a minute\. Do not switch the device off/.test(text) && /Toys are disconnected/.test(text) && !/does not come from/.test(text), text);
  await shot(page, 'ask');
  await modal(page).locator('button', { hasText: 'Cancel' }).click();
  await sleep(300);
  check('online: Cancel starts nothing', !(await sent(dev)).length);
  await button(page, 'Update').click();
  await modal(page).locator('button', { hasText: 'Update' }).click();
  check('online: progress', /^The device downloads: \d+ %\. Do not switch it off\.$/.test(await says(page, /downloads: [1-9]/)), await line(page));
  check('online: a bar that moves, Cancel, and no other button', await page.locator('#fw-update progress').evaluate((e) => !e.hidden && e.value > 0) && await button(page, 'Cancel').isVisible() && !(await drop(page).isVisible()));
  await shot(page, 'progress');
  check('online: the page says that the device restarts, before the connection goes', /Installed\. The device restarts/.test(await says(page, /Installed/, 8000)), await line(page));
  check('online: it says so while there is no connection', /restarts\. This page connects again by itself/.test(await says(page, /by itself/, 5000)), await line(page));
  check('online: the new version on trial', /Version 2\.1\.4 runs\. Leave the device on/.test(await says(page, /Leave the device on/, 15000)), await line(page));
  await shot(page, 'trial');
  check('online: and kept', /^Updated: version 2\.1\.4 runs\.$/.test(await says(page, /^Updated/, 12000)), await line(page));
  check('online: Reload is offered for the new page', /another firmware now/.test(await page.locator('#banners').innerText()));
  check('online: one command, once', (await dev.get('/_mock/log')).counts.firmwareOnline === 1);
  await shot(page, 'done');
  check('online: no page errors', !page.errors.length, page.errors);
});

test('online: the old version again, and what goes wrong', async () => {
  const dev = await mockDevice();
  await dev.set('fwonline=2.1.4&fwbad=1');
  const page = await open(dev, '2.1.4');
  const go = async () => {
    await button(page, 'Check for updates').click();
    await button(page, 'Update').click();
    await modal(page).locator('button', { hasText: 'Update' }).click();
  };
  await go();
  check('old: the new one did not start', /^2\.1\.4 did not start properly or was cut off: the device runs the old version, 2\.1\.3\+mock\.$/.test(await says(page, /old version/, 20000)), await line(page));
  await shot(page, 'old');
  await dev.set('fwback=1');
  await sleep(2500);
  await go();
  await says(page, /Leave the device on/, 20000);
  check('old: back before it kept itself', /^2\.1\.4 did not start properly/.test(await says(page, /old version/, 15000)), await line(page));
  await sleep(2500);
  for (const [code, re] of [['toy_connected', /toy would not disconnect/], ['feed_failed', /could not reach the update server/], ['accessory_no_answer', /unplugged it, just try again/]]) {
    await dev.set('fwend=' + code);
    await go();
    const t = await says(page, re);
    check('fails: ' + code, re.test(t) && /^Not updated\..* Nothing was changed\.$/.test(t), t);
    check('fails: the buttons are back', await drop(page).isVisible() && !(await button(page, 'Cancel').isVisible()));
  }
  await dev.set('fwonline=2.1.4');
  await go();
  await says(page, /downloads: [1-9]/);
  await button(page, 'Cancel').click();
  check('cancel: said', /^Not updated\. Cancelled\. Nothing was changed\.$/.test(await says(page, /Cancelled/)), await line(page));
  // The connection drops in the middle: the device goes on, and so does the page.
  await go();
  await says(page, /downloads: [1-9]/);
  await dev.get('/_mock/drop');
  check('drop: the page finds it again', /downloads/.test(await says(page, /downloads/, 8000)), await line(page));
  // Loaded again in the middle.
  await page.reload();
  check('reload: the page follows an update it did not start', /downloads|Checking|Installed/.test(await says(page, /downloads|Checking|Installed/, 6000)), await line(page));
  check('reload: until it is done', /Version 2\.1\.4 runs/.test(await says(page, /Version 2\.1\.4/, 20000)), await line(page));
  check('old: no page errors', !page.errors.length, page.errors);
});

test('file: sent whole, in order', async () => {
  const dev = await mockDevice();
  await dev.set('fwtrial=1500&fwpiece=30');
  const page = await open(dev, '');
  const data = firmware('2.1.4', { lengths: [60004, 9000, 400012] });
  await pick(page, data);
  await modal(page).waitFor();
  const text = await modal(page).innerText();
  check('file: the version in the file is named', /Install 2\.1\.4\?/.test(text) && /Keep this page open/.test(text) && !/older/.test(text), text);
  await shot(page, 'file');
  await modal(page).locator('button', { hasText: 'Install' }).click();
  await says(page, /device: [1-9]/);
  const a = Number(/(\d+) %/.exec(await line(page))[1]);
  // STOP goes through in the middle of it.
  const t = await dev.now();
  await page.locator('#stop').click();
  check('file: STOP reaches the device during the upload', await until(async () => (await dev.frames(t)).some((f) => 'stop' in f), 1500));
  const b = Number(/(\d+) %/.exec(await says(page, /device: ([5-9]\d|1\d\d)/))[1]);
  check('file: real progress', b > a && a > 0, [a, b]);
  await says(page, /^Updated/, 20000);
  const s = await dev.state();
  check('file: the device got the file, byte for byte', s.fwfile === crc32(data) && s.fwpieces === Math.ceil(data.length / 4092), [s.fwfile, crc32(data), s.fwpieces]);
  check('file: and runs it', (await line(page)) === 'Updated: version 2.1.4 runs.' && s.fw === '2.1.4', await line(page));
  check('file: nothing was asked of the internet', !page.asked.length && !page.other.length);
  check('file: no page errors', !page.errors.length, page.errors);
});

test('refused: wrong files and the device\'s refusals', async () => {
  const dev = await mockDevice();
  const page = await open(dev, '');
  const good = firmware('2.1.4');
  const cases = [
    ['an empty file', Buffer.alloc(0), /not a firmware file/],
    ['a text', Buffer.from('hello'), /not a firmware file/],
    ['a partition table', Buffer.concat([Buffer.from([0xaa, 0x50]), Buffer.alloc(3070, 0xff)]), /not a firmware file/],
    ['a merged image', Buffer.concat([Buffer.alloc(4096, 0xff), good]), /not a firmware file/],
    ['an ELF', Buffer.concat([Buffer.from('\x7fELF'), Buffer.alloc(5000)]), /not a firmware file/],
    ['another project', firmware('1.0.0', { project: 'blink' }), /not firmware for the Edge-o-Matic 3000/],
    ['another chip', firmware('2.1.4', { chip: 9 }), /for another chip/],
    ['half a file', good.subarray(0, good.length >> 1), /not whole\. Download it again/],
    ['one byte short', good.subarray(0, good.length - 1), /not whole/],
    ['too large', firmware('2.1.4', { lengths: [60004, 2000000] }), /too large/],
  ];
  for (const [what, data, re] of cases) {
    await page.evaluate(() => document.querySelectorAll('.toast').forEach((e) => e.remove()));
    await pick(page, data);
    await until(async () => (await told(page)) !== '');
    check('refused: ' + what, re.test(await told(page)) && !(await modal(page).count()) && (await toasts(page)) === '', [await told(page), await toasts(page)]);
  }
  for (const [what, on, off, re] of [
    ['a session', 'mode=auto', 'mode=manual&motor=0', /A session is running/],
    ['the motor', 'motor=80', 'motor=0', /A session is running/],
    ['the lock', 'lock=1', 'lock=0', /controls are locked\. Unlock them first/],
  ]) {
    await dev.set(on);
    await page.evaluate(() => document.querySelectorAll('.toast').forEach((e) => e.remove()));
    await pick(page, good);
    await until(async () => (await told(page)) !== '');
    check('refused: during ' + what, re.test(await told(page)), await told(page));
    await dev.set(off);
  }
  check('refused: nothing was started', !(await sent(dev)).length && (await dev.state()).fwpieces === 0, await sent(dev));
  await dev.set('nofirmware=1');
  await page.reload();
  await sleep(1500);
  check('refused: older firmware has no such buttons', !(await box(page).isVisible()));
  check('refused: no page errors', !page.errors.length, page.errors);
});

test('file: older, cancelled, cut off, damaged, a second page', async () => {
  const dev = await mockDevice();
  await dev.set('fwpiece=40');
  const page = await open(dev, '');
  await pick(page, firmware('2.1.2', { lengths: [60004, 9000, 1500012] }));
  await modal(page).waitFor();
  const text = await modal(page).innerText();
  check('older: a clear warning', /older than the version that runs, 2\.1\.3\+mock/.test(text) && /way back/.test(text) && /install 2\.1\.2 first/.test(text), text);
  check('older: the button says it', (await modal(page).locator('button').last().textContent()) === 'Install the older version');
  await shot(page, 'older');
  await modal(page).locator('button').last().click();
  await says(page, /device: [1-9]/);
  const second = await open(dev, '');
  check('second page: sees it, cannot cancel it', /Sending/.test(await says(second, /Sending/)) && !(await button(second, 'Cancel').isVisible()), await line(second));
  await second.context().close();
  await button(page, 'Cancel').click();
  check('cancel: said, nothing changed', /^Not updated\. Cancelled\. Nothing was changed\.$/.test(await says(page, /Cancelled/)), await line(page));
  const n = (await dev.state()).fwpieces;
  await sleep(500);
  check('cancel: no more pieces', (await dev.state()).fwpieces === n);
  await install(page, firmware('2.1.4'));
  await says(page, /device: [1-9]/);
  await dev.get('/_mock/drop');
  check('cut off: said after the reconnect', /^Not updated\. The connection was lost\. Nothing was changed\.$/.test(await says(page, /connection was lost/, 10000)), await line(page));
  await install(page, firmware('2.1.4', { damaged: true }));
  check('damaged: said', /What arrived was damaged/.test(await says(page, /damaged/, 15000)), await line(page));
  await install(page, firmware('2.1.4'));
  await says(page, /device: [1-9]/);
  await page.close();
  check('page closed: the device ends it', await until(async () => (await dev.state()).fwresult === 'disconnected', 3000), await dev.state());
  check('none of it changed the firmware', (await dev.state()).fw === '2.1.3+mock');
  check('older: no page errors', !page.errors.length, page.errors);
});

// A reverse proxy in front of the device on a port of its own; head(text): what it makes of each request's head.
async function proxy(dev, head) {
  const net = require('net');
  const server = net.createServer((from) => {
    const to = net.connect(dev.port, '127.0.0.1');
    let got = Buffer.alloc(0);
    const first = (d) => {
      got = Buffer.concat([got, d]);
      const end = got.indexOf('\r\n\r\n');
      if (end < 0) return;
      from.off('data', first);
      to.write(head(got.subarray(0, end).toString()) + '\r\n\r\n');
      to.write(got.subarray(end + 4));
      from.pipe(to);
    };
    from.on('data', first);
    to.pipe(from);
    for (const s of [from, to]) s.on('error', () => { from.destroy(); to.destroy(); });
  });
  await new Promise((r) => server.listen(0, '127.0.0.1', r));
  server.unref();
  return 'http://localhost:' + server.address().port;
}

test('own page: other names, a port forward, proxies, the demo, a file', async () => {
  const dev = await mockDevice();
  const ctx = await browser.newContext({ viewport: { width: 1100, height: 900 }, colorScheme: 'dark' });
  const page = await ctx.newPage();
  const replaced = (h) => h.replace(/^Host: .*$/im, 'Host: 127.0.0.1:' + dev.port);
  for (const [what, base] of [['another name', 'http://localhost:' + dev.port], ['a port forward', await proxy(dev, (h) => h)],
    ['a proxy that sends X-Forwarded-Host', await proxy(dev, (h) => replaced(h) + '\r\nX-Forwarded-Host: ' + /^Host: (.*)$/im.exec(h)[1] + ', inner.lan')]]) {
    await page.goto(base + '/#device');
    await box(page).waitFor({ timeout: 8000 });
    check('own page: ' + what + ': updates work', await drop(page).isVisible() && !(await box(page).locator('a').count()), await box(page).innerText());
  }
  await page.goto(await proxy(dev, replaced) + '/#device');
  await box(page).waitFor({ timeout: 8000 });
  check('own page: a proxy that replaces Host: one sentence, with what to do', (await box(page).innerText()).trim() === 'For updates from this page, the proxy between it and the device must pass on the Host header; or open ' + dev.base + '/ for the update.', await box(page).innerText());
  check('own page: a link there, no buttons', (await box(page).locator('a').getAttribute('href')) === dev.base + '/' && !(await box(page).locator('button').count()));
  check('own page: the rest of the page works', await until(() => page.locator('#stop').evaluate((e) => e.dataset.state === 'ready')));
  await shot(page, 'other-address');
  // What a page elsewhere sends by itself: straight to the device, which then has its own Host.
  const r = await page.evaluate((host) => new Promise((resolve) => {
    const ws = new WebSocket('ws://' + host + '/');
    ws.onopen = () => ws.send(JSON.stringify({ firmwareOnline: {}, firmwareUpload: { size: 1, head: '', segments: [] } }));
    ws.onmessage = (e) => /firmware/.test(e.data) && resolve(JSON.parse(e.data));
  }), '127.0.0.1:' + dev.port);
  check('own page: the commands are refused', r.firmwareOnline.code === 'not_own_page' && r.firmwareUpload.code === 'not_own_page', r);
  // Nor may it change where updates come from: the other settings of the same save are taken.
  await page.evaluate(() => (location.hash = '#settings'));
  // Built once the device has described its settings: folds opened before that would be closed again.
  await page.locator('#p-settings [data-key="remote_update_url"] input').first().waitFor({ state: 'attached', timeout: 20000 });
  await page.locator('button', { hasText: /^Advanced$/ }).first().click();
  await page.evaluate(() => document.querySelectorAll('#p-settings details').forEach((d) => (d.open = true)));
  const field = (key) => page.locator('#p-settings [data-key="' + key + '"] input').first();
  await field('remote_update_url').fill('https://evil.example');
  await field('screen_dim_seconds').fill('33');
  await page.locator('#savebar button', { hasText: 'Save' }).click();
  const t = await until(async () => /Not taken/.test(await toasts(page)) && toasts(page), 8000);
  check('own page: the update address is not changed from elsewhere, and why', /Not taken: Update Channel URL\. To change the update address here, the proxy between this page and the device must pass on the Host header; or open http:\/\/127/.test(t), t);
  const conf = (await dev.state()).config;
  check('own page: the other setting is', conf.remote_update_url === FEED && conf.screen_dim_seconds === 33, [conf.remote_update_url, conf.screen_dim_seconds]);
  // An update address that is not the project's is named before it is used.
  await dev.set('cfg_remote_update_url=https%3A%2F%2Felsewhere.example%2Ffeed&fwonline=9.9.9');
  const mine = await open(dev, 'offline');
  await button(mine, 'Check for updates').click();
  await says(mine, /could not/);
  await button(mine, 'Update').click();
  check('own page: an update address of someone else is named', /does not come from this project but from https:\/\/elsewhere\.example\/feed/.test(await modal(mine).innerText()), await modal(mine).innerText());
  const fs = require('fs');
  const dir = fs.mkdtempSync(path.join(require('os').tmpdir(), 'eom-update-'));
  for (const [what, args] of [['demo', ['--demo', '--out', path.join(dir, 'demo.html')]], ['file', ['--out', dir]]]) {
    require('child_process').execFileSync(process.env.PYTHON || 'python3', [path.join(UI, 'build_page.py'), '--quiet', ...args]);
    await page.goto('file://' + path.join(dir, what === 'demo' ? 'demo.html' : 'index.html') + '#device');
    await box(page).waitFor({ timeout: 8000 });
    check('own page: ' + what + ': says that it cannot', (await box(page).innerText()).trim() === "This page cannot update a device. For that, open the page at the device's own address.", await box(page).innerText());
  }
});

test('box: dropped, the picker, two files, beside it, locked', async () => {
  const dev = await mockDevice();
  await dev.set('fwtrial=1000');
  const page = await open(dev, '');
  const fs = require('fs');
  const dir = fs.mkdtempSync(path.join(require('os').tmpdir(), 'eom-update-'));
  const good = path.join(dir, 'eom3k-firmware-2.1.4.bin');
  const photo = path.join(dir, 'photo.jpg');
  fs.writeFileSync(good, firmware('2.1.4'));
  fs.writeFileSync(photo, Buffer.alloc(5000, 3));
  const EMPTY = 'Drop a file here or click to choose';
  const empty = async () => (await drop(page).innerText()) === EMPTY;
  const clean = () => page.evaluate(() => document.querySelectorAll('.toast').forEach((e) => e.remove()));
  check('box: empty', await empty(), await drop(page).innerText());
  await dropFiles(page, drop(page), [good, photo]);
  check('box: two files: said in the box, none taken', (await drop(page).innerText()) === 'Only one file at a time. None was taken.\n' + EMPTY && !(await modal(page).count()), await drop(page).innerText());
  await clean();
  await dropFiles(page, { x: 200, y: 500 }, [good]);
  check('box: beside it: the page stays, nothing asked', stays(page, dev.base + '/#device') && !(await modal(page).count()), page.url());
  await dropFiles(page, drop(page), [photo]);
  check('box: the wrong kind: the box says so and holds it no more', await until(async () => (await drop(page).innerText()) === 'photo.jpg\nThis is not a firmware file.\n' + EMPTY) && (await toasts(page)) === '', [await drop(page).innerText(), await toasts(page)]);
  await clean();
  await dev.set('lock=1');
  await dropFiles(page, drop(page), [good]);
  check('box: locked: refused as before, said in the box', await until(async () => /controls are locked\. Unlock them first/.test(await told(page))) && !(await modal(page).count()), await told(page));
  await dev.set('lock=0');
  const picker = page.waitForEvent('filechooser', { timeout: 4000 });
  await drop(page).click();
  await (await picker).setFiles(good);
  await modal(page).waitFor();
  check('box: the picker: asked first, the file named in the box', /Install 2\.1\.4\?/.test(await modal(page).innerText()) && /^eom3k-firmware-2\.1\.4\.bin/.test(await drop(page).innerText()), await drop(page).innerText());
  await dropFiles(page, { x: 200, y: 500 }, [photo]);
  check('box: a drop over the question: nothing', /Install 2\.1\.4\?/.test(await modal(page).innerText()) && stays(page, dev.base + '/#device'));
  await modal(page).locator('button', { hasText: 'Cancel' }).click();
  check('box: Cancel: empty, nothing started', await until(empty) && !(await sent(dev)).length);
  await dropFiles(page, drop(page), [good]);
  await modal(page).locator('button', { hasText: 'Install' }).click();
  await says(page, /device/);
  check('box: gone while it is sent', !(await drop(page).isVisible()));
  check('box: a dropped file is installed', /^Updated: version 2\.1\.4 runs/.test(await says(page, /^Updated/, 20000)) && await drop(page).isVisible() && await empty(), await line(page));
  check('box: no page errors', !page.errors.length, page.errors);
});

test('phone: fits', async () => {
  const dev = await mockDevice();
  await dev.set('fwonline=2.1.4');
  const page = await open(dev, '2.1.4', { width: 360, height: 740 });
  await button(page, 'Check for updates').click();
  await says(page, /available/);
  await box(page).scrollIntoViewIfNeeded();
  await shot(page, 'phone-available');
  const over = () => page.evaluate(() => document.documentElement.scrollWidth - innerWidth);
  check('phone: no sideways scrolling', (await over()) <= 0, await over());
  await button(page, 'Update').click();
  await shot(page, 'phone-ask');
  const m = await modal(page).boundingBox();
  check('phone: the question fits', m.x >= 0 && m.x + m.width <= 360, m);
  await modal(page).locator('button', { hasText: 'Update' }).click();
  await says(page, /downloads: [1-9]/);
  await shot(page, 'phone-progress');
  check('phone: progress fits', (await over()) <= 0);
});

run(async () => {
  browser = await launch();
  const words = process.argv.slice(2);
  for (const [name, fn] of tests) {
    if (words.length && !words.some((w) => name.includes(w))) continue;
    console.log('-- ' + name);
    await fn();
  }
  await browser.close();
});
