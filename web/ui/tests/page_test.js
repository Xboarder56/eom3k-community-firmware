// page_test.js: single behaviours of the page, each with a mock device and a browser page of its own.
//
//   node web/ui/tests/page_test.js [word]...   (only the tests whose name has one of the words;
//                                               lib.js: what it needs)
'use strict';

const fs = require('fs');
const http = require('http');
const net = require('net');
const path = require('path');
const { UI, sleep, check, mockDevice, launch, run } = require('./lib');

const tests = [];
const test = (name, fn) => tests.push([name, fn]);
let browser = null;

// The page of a mock device, connected. o: vp, scheme, hash, init (a script that runs before it).
async function open(dev, o) {
  o = o || {};
  const ctx = await browser.newContext({ viewport: o.vp || { width: 1100, height: 900 }, colorScheme: o.scheme || 'dark', timezoneId: o.zone });
  const page = await ctx.newPage();
  page.errors = [];
  page.on('pageerror', (e) => page.errors.push(String(e)));
  if (o.init) await page.addInitScript(o.init);
  await page.goto(dev.base + '/' + (o.hash || ''));
  await page.waitForFunction(() => document.querySelector('#stop').dataset.state === 'ready', null, { timeout: 10000 });
  await sleep(1200);
  return page;
}

// An empty page with some of the page's own files as plain scripts, to call their functions.
async function bare(files) {
  const page = await (await browser.newContext({ viewport: { width: 800, height: 500 } })).newPage();
  for (const f of files) await page.addScriptTag({ content: fs.readFileSync(path.join(UI, 'src', 'js', f), 'utf8') });
  return page;
}

const toasts = (page) => page.locator('.toast').allTextContents();
const text = (page, sel) => page.locator(sel).first().innerText();
// Waits until fn (in Node) gives something true; its last value.
async function until(fn, ms) {
  const t0 = Date.now();
  for (;;) {
    const v = await fn();
    if (v || Date.now() - t0 > (ms || 5000)) return v;
    await sleep(100);
  }
}

// ---- charts ----

const CHART = ['util.js', 'conn.js', 'store.js', 'session.js', 'chart.js'];

test('chart: the pressure lane is as high as the highest clench', async () => {
  const page = await bare(CHART);
  const low = await page.evaluate(() => {
    const out = [];
    for (let v = 1; v <= 4095; v++) {
      const top = niceTop(Math.max(100, v * 1.08));
      if (top < v || top > Math.max(100, v * 1.08) * 1.51) out.push([v, top]);
    }
    return out;
  });
  check('chart: the top of the pressure lane is at or above every value, and at most half as much again', low.length === 0, low.slice(0, 5));
});

// Draws a chart with a gap in it and gives the lines and areas drawn: [style, [[x, y], ...]].
async function drawGap(page) {
  return page.evaluate(() => {
    document.body.innerHTML = '<canvas style="width:700px;height:400px"></canvas>';
    document.documentElement.style.cssText = '--c-arousal:#010101;--c-limit:#020202;--c-pressure:#030303;--c-motor:#040404;--c-cool:#050505;--c-grid:#111111;--muted:#121212;--font:sans-serif';
    const cv = document.querySelector('canvas');
    const x = cv.getContext('2d');
    const lines = [];
    const bands = [];
    let cur = [];
    const wrap = (k, fn) => {
      const old = x[k].bind(x);
      x[k] = (...a) => (fn(...a), old(...a));
    };
    wrap('beginPath', () => (cur = []));
    wrap('moveTo', (a, b) => cur.push([[a, b]]));
    wrap('lineTo', (a, b) => (cur.length ? cur[cur.length - 1].push([a, b]) : cur.push([[a, b]])));
    wrap('stroke', () => cur.forEach((l) => lines.push([x.strokeStyle, l])));
    wrap('fillRect', (l, t, w) => bands.push([x.fillStyle, l, l + w]));
    const d = newSeries();
    const add1 = (t, st) => {
      d.t.push(t); d.a.push(50); d.lim.push(200); d.m.push(100); d.p.push(20); d.st.push(st);
    };
    // Readings from 10 to 20 s (its end in a cooldown) and from 40 to 60 s, in a view of 0 to 60 s.
    for (let t = 10000; t <= 20000; t += 100) add1(t, t > 19000 ? ST_COOL : ST_RUN);
    for (let t = 40000; t <= 60000; t += 100) add1(t, ST_RUN);
    const g = drawLanes(cv, d, [], { t0: 0, t1: 60000, showP: true, live: true });
    const at = (px) => ((px - g.G) / g.pw) * 60;
    const span = (l) => [Math.min(...l.map((p) => at(p[0]))), Math.max(...l.map((p) => at(p[0])))];
    const of = (c) => lines.filter((l) => l[0] === c && l[1].length > 1).map((l) => span(l[1]));
    return { arousal: of('#010101'), limit: of('#020202'), pressure: of('#030303'), motor: of('#040404'),
      cool: bands.filter((b) => b[0] === '#050505').map((b) => [at(b[1]), at(b[2])]) };
  });
}

test('chart: time without readings is a gap', async () => {
  const page = await bare(CHART);
  const r = await drawGap(page);
  const over = (l) => l.filter(([a, b]) => a < 39 && b > 21);
  for (const k of ['arousal', 'motor', 'pressure', 'limit']) {
    check('chart: no ' + k + ' line across 20 s without readings', r[k].length >= 2 && over(r[k]).length === 0, r[k]);
  }
  check('chart: no limit line before the first reading', r.limit.every((l) => l[0] > 9), r.limit);
  check('chart: a cooldown band ends with its readings', r.cool.length > 0 && r.cool.every((b) => b[1] < 21), r.cool);
  const said = await page.evaluate(() => {
    const d = newSeries();
    for (const t of [0, 100, 9000]) for (const k in d) d[k].push(k === 't' ? t : 5);
    const el = document.createElement('p');
    const say = (t) => (chartReadout(el, d, t, fmtDur), el.textContent);
    return [say(100), say(5000), say(9000)];
  });
  check('chart: a moment without readings is read out as that', /Arousal/.test(said[0]) && /no readings/.test(said[1]) && !/Arousal/.test(said[1]) && /Arousal/.test(said[2]), said);
});

test('recording: rounds and denials have the same numbers', async () => {
  const page = await bare(CHART);
  // The file's own parser, without the page object around it.
  const src = fs.readFileSync(path.join(UI, 'src', 'js', 'page_recordings.js'), 'utf8');
  await page.addScriptTag({ content: src.slice(src.indexOf('function parseRecording'), src.indexOf('// Seconds rounded')) });
  const r = await page.evaluate(() => {
    // Two automatic sessions: two denials and a final run, then manual, then one denial.
    const rows = ['millis,pressure,arousal,motor_speed,sensitivity_threshold,baseline,events'];
    let t = 0;
    const part = (ms, motor, ev) => {
      for (let i = 0; i < ms; i += 100) rows.push([t += 100, 1000, 50, motor, 100, 1000, i ? '' : ev || ''].join(','));
    };
    part(8000, 90, 'mode_auto'); part(2000, 0, 'denial'); part(8000, 90); part(2000, 0, 'denial');
    part(8000, 90); part(5000, 0, 'mode_manual');
    part(8000, 90, 'mode_auto'); part(2000, 0, 'denial'); part(8000, 90);
    const rec = parseRecording(rows.join('\n'));
    return { denials: rec.ev.filter((e) => e.k === 'denial').map((e) => [e.n, e.t]), rounds: rec.rounds.filter((q) => !q.fin).map((q) => [q.n, q.stop]), fin: rec.rounds.filter((q) => q.fin).length };
  });
  check('recording: with two sessions in one file, each round has the number of its denial', JSON.stringify(r.denials) === JSON.stringify(r.rounds) && r.denials.length === 3 && r.fin === 2, r);
});

test('recording: chart texts', async () => {
  const dev = await mockDevice();
  await dev.set('fixture=rounds');
  const page = await open(dev, { hash: '#recordings' });
  await page.locator('#p-recordings li', { hasText: 'fixture-rounds' }).locator('button:has-text("Chart")').click();
  await page.waitForSelector('#p-recordings canvas.lanes', { timeout: 20000 });
  const chips = await page.locator('.rchip').allInnerTexts();
  check('recording: a round says its peak and the limit, not "stopped at" it', /peak \d+, limit 170/.test(chips[0]) && !/stopped at/.test(chips.join()), chips);
  check('recording: the legend says what the numbers count', /Denial \(in this recording\)/.test(await text(page, '#p-recordings .legend')));
  const facts = await text(page, '#p-recordings dl.facts');
  check('recording: settings and plugins in the file are no events; its vibration mode is named', /Denials\s*3\b/.test(facts) && /Vibration mode\s*Tide/.test(facts) && /2\.1\.1-dev\.17/.test(facts), facts);
  check('recording: the help names Early Stop', /Early Stop/.test(await page.locator('.howto').textContent()));
});

test('recordings: the whole list, newest first', async () => {
  const dev = await mockDevice();
  await dev.set('manylogs=150');
  const page = await open(dev, { hash: '#recordings' });
  const names = () => page.locator('#p-recordings .fname').allTextContents();
  await until(async () => (await names()).length > 100, 4000);
  let l = await names();
  // The mock's own: two dated ones of December, and log-boot3-120 from before the clock was set.
  check('recordings: all 153 of them, with no "Load more"', l.length === 153 && !(await page.locator('button:has-text("Load more")').count()), l.length);
  const dated = l.filter((x) => /^log-2/.test(x));
  check('recordings: the dated ones newest first', dated[0] === 'log-20261204-093000.csv' && dated.every((x, i) => !i || x < dated[i - 1]), dated.slice(0, 4));
  check('recordings: without a clock the ones named by the start come first', l[0] === 'log-boot3-120.csv', l.slice(0, 2));
  await page.click('button:has-text("Start recording")');
  await sleep(1500);
  await page.click('button:has-text("Stop recording")');
  await until(async () => (await names()).length === 154, 5000);
  l = await names();
  check('recordings: one just made without a clock is in sight', /^log-boot/.test(l[0]) && /^log-boot/.test(l[1]) && l.length === 154, l.slice(0, 3));
  await dev.set('time_valid=1');
  await sleep(4000); // the page's next look at the device's state: 3 s at most here
  await page.click('#p-recordings button:has-text("Refresh")');
  await until(async () => /^log-2/.test((await names())[0]), 4000);
  l = await names();
  check('recordings: with a clock the dated ones come first', l[0] === 'log-20261204-093000.csv' && /^log-boot/.test(l[153]), [l[0], l[153]]);
});

// ---- the session on Live ----

const hide = (page, on) => page.evaluate((x) => {
  Object.defineProperty(document, 'hidden', { configurable: true, get: () => x });
  document.dispatchEvent(new Event('visibilitychange'));
}, on);
const secs = (s) => {
  const m = /(\d+):(\d\d)/.exec(s);
  return m ? Number(m[1]) * 60 + Number(m[2]) : -1;
};

test('live: denials on the chart have the device\'s numbers', async () => {
  const page = await bare(CHART);
  const n = await page.evaluate(() => {
    document.body.innerHTML = '<canvas></canvas><p></p>';
    const c = new LiveChart(document.querySelector('canvas'), document.querySelector('p'));
    const read = (t, denials) => c.push({ millis: t, sampleMs: t, denials, runMode: 'AUTOMAITC_CONTROL', arousal: 1, motor: 1, threshold: 9 });
    const deny = (t) => c.event({ name: 'orgasm_denial', millis: t });
    read(1000, 7);
    deny(1500); // the event first, then its reading
    read(1600, 8);
    read(3000, 9); // the reading first
    deny(2990);
    deny(9000); // two while the page is hidden
    deny(12000);
    read(20000, 11);
    deny(21000);
    return c.ev.filter((e) => e.k === 'denial').map((e) => e.n);
  });
  check('live: the chart numbers denials as the device counts them', JSON.stringify(n) === '[8,9,10,11,12]', n);
});

test('session: seen from hidden tabs and lost connections', async () => {
  const dev = await mockDevice();
  await dev.set('cfg_sensitivity_threshold=6000');
  const page = await open(dev);
  const sess = () => text(page, '.hero .sess');
  await hide(page, true);
  await sleep(300);
  await dev.set('mode=auto');
  await sleep(6000);
  await hide(page, false);
  await sleep(1500);
  let s = await sess();
  check('session: one that began in a hidden tab is timed from its start', secs(s) >= 7 && secs(s) <= 9, s);
  await hide(page, true);
  await sleep(300);
  await dev.set('mode=manual&motor=0');
  await sleep(3000);
  await dev.set('mode=auto');
  await sleep(2000);
  await hide(page, false);
  await sleep(1500);
  s = await sess();
  check('session: stopped and started again in a hidden tab: the new one is shown', secs(s) >= 3 && secs(s) <= 5, s);
  await dev.set('mode=manual&motor=0');
  await sleep(500);
  await dev.get('/_mock/down?s=4');
  await dev.set('mode=auto');
  await page.waitForFunction(() => document.querySelector('#stop').dataset.state === 'offline', null, { timeout: 9000 });
  await page.waitForFunction(() => document.querySelector('#stop').dataset.state === 'ready', null, { timeout: 20000 });
  await sleep(1500);
  s = await sess();
  check('session: one that began while the page was not connected is marked as joined', /^Session \d+:\d\d\+$/.test(s), s);
  await dev.get('/_mock/down?s=11');
  await page.waitForFunction(() => document.querySelector('#stop').dataset.state === 'offline', null, { timeout: 9000 });
  await page.waitForFunction(() => document.querySelector('#stop').dataset.state === 'ready', null, { timeout: 40000 });
  await sleep(1500);
  s = await sess();
  check('session: "~" once the connection was lost for more than 10 s', /^Session ~\d+:\d\d\+$/.test(s), s);
  check('session: no page errors', page.errors.length === 0, page.errors);
});

// ---- buttons that stay while their part is updated ----

const focused = (page) => page.evaluate(() => document.activeElement.textContent.slice(0, 20));

test('calibration: Stop takes every click', async () => {
  const dev = await mockDevice();
  await dev.set('cfg_cal_enabled=1&calrest=60000');
  const page = await open(dev);
  await page.click('#cal-card > summary');
  const stop = page.locator('#cal-card .cal-actions button', { hasText: 'Stop' });
  const again = page.locator('#cal-card button', { hasText: /^(Calibrate|Try again)$/ });
  let sent = 0;
  const rounds = 10;
  for (let i = 0; i < rounds; i++) {
    await again.click();
    await stop.waitFor({ timeout: 6000 });
    await sleep(400 + i * 30);
    await stop.scrollIntoViewIfNeeded();
    const b = await stop.boundingBox();
    const t = await dev.now();
    // A click as a hand does it: 0.12 s between press and release.
    await page.mouse.move(b.x + b.width / 2, b.y + b.height / 2);
    await page.mouse.down();
    await sleep(120);
    await page.mouse.up();
    if (await until(async () => (await dev.frames(t)).some((f) => f.calibrate && f.calibrate.action === 'abort'), 800)) sent++;
    else await stop.dispatchEvent('click');
    await again.waitFor({ timeout: 6000 });
  }
  check('calibration: every click on Stop arrives (' + rounds + ' of 0.12 s)', sent === rounds, sent);
  await again.click();
  await stop.waitFor({ timeout: 6000 });
  await stop.focus();
  await sleep(1200);
  check('calibration: Stop keeps the keyboard focus', (await focused(page)) === 'Stop', await focused(page));
  const left = page.locator('#cal-card .cal p.small.muted');
  const a = await left.innerText();
  await sleep(1500);
  check('calibration: its texts go on', a !== (await left.innerText()) && /s left/.test(a), a);
  await page.keyboard.press('Enter');
  await again.waitFor({ timeout: 6000 });
  check('calibration: stopped with the keyboard', /Calibration stopped/.test(await text(page, '#cal-card .cal')));
  check('calibration: no page errors', page.errors.length === 0, page.errors);
});

test('banner and save bar keep the focus', async () => {
  const dev = await mockDevice();
  const page = await open(dev, { hash: '#settings' });
  const box = page.locator('#p-settings [data-key="cooldown_delay_ms"] input').first();
  await box.fill('2500');
  await page.locator('#savebar button', { hasText: 'Discard' }).focus();
  await sleep(6500); // a poll of the state on the way
  check('save bar: its button keeps the focus', (await focused(page)) === 'Discard', await focused(page));
  await page.keyboard.press('Enter');
  check('save bar: Discard with the keyboard', (await box.inputValue()) === '1000' && !(await page.locator('#savebar').isVisible()), await box.inputValue());
  await dev.get('/_mock/down?s=12');
  await page.locator('#banners button', { hasText: 'Reconnect' }).waitFor({ timeout: 5000 });
  await sleep(4200); // well into the retries, 2 s or more apart
  await page.locator('#banners button', { hasText: 'Reconnect' }).focus();
  await sleep(2500);
  check('banner: Reconnect keeps the focus while the seconds count down', (await focused(page)) === 'Reconnect', await focused(page));
});

// ---- settings and plugin forms ----

test('wheel: a number box is not changed by it', async () => {
  const dev = await mockDevice();
  const page = await open(dev, { vp: { width: 1000, height: 500 } });
  const wheel = async (sel, open1) => {
    await open1();
    const box = page.locator(sel).first();
    await box.waitFor({ timeout: 5000 });
    await box.scrollIntoViewIfNeeded();
    await box.click();
    const before = await box.inputValue();
    const y0 = await page.evaluate(() => scrollY);
    await box.hover();
    await page.mouse.wheel(0, y0 > 60 ? -60 : 60);
    await sleep(400);
    return [before, await box.inputValue(), Math.abs((await page.evaluate(() => scrollY)) - y0)];
  };
  const spots = [
    ['Quick settings', '#p-live [data-key="sensitivity_threshold"] input', () => page.click('#p-live summary:has-text("Quick settings")')],
    ['Settings', '#p-settings [data-key="sensitivity_threshold"] input', () => page.evaluate(() => (location.hash = '#settings'))],
    ['a plugin\'s settings', '#p-plugins [data-key="lock_min"] input', async () => {
      await page.evaluate(() => (location.hash = '#plugins'));
      await page.click('details.pcfg summary:has-text("Smart Lock")');
    }],
  ];
  for (const [name, sel, go] of spots) {
    const [a, b, moved] = await wheel(sel, go);
    check('wheel: over a number box in ' + name + ' it scrolls the page, the value stays', a === b && a !== '' && moved > 20, [a, b, moved]);
  }
});

test('settings: every setting of the firmware has its place and names', async () => {
  const page = await bare(['util.js', 'settings_meta.js']);
  const items = JSON.parse(fs.readFileSync(path.join(UI, 'dev', 'fixtures', 'device.json'), 'utf8')).schemaPagesHelp.flatMap((p) => p.items);
  const r = await page.evaluate((list) => {
    const rows = TREE.flatMap((s) => [s].concat(s.subs || [])).flatMap((p) => p.rows.concat(p.web || [])).filter((x) => typeof x === 'string');
    const keys = list.map((i) => i.key);
    const old = ['store_command_history', 'console_basic_mode']; // only firmware before 2.1.1 describes them
    return {
      nowhere: keys.filter((k) => !rows.includes(k)), gone: rows.filter((k) => !keys.includes(k) && !old.includes(k)), unnamed: keys.filter((k) => !LABELS[k]),
      choices: list.filter((i) => ENUM_LABELS[i.key] && ENUM_LABELS[i.key].length !== i.values.length).map((i) => i.key),
    };
  }, items);
  check('settings: all ' + items.length + ' settings are in a menu of the page, with a name', items.length > 60 && !r.nowhere.length && !r.unnamed.length, r);
  check('settings: no menu row for a setting the firmware does not have', !r.gone.length, r.gone);
  check('settings: every choice of a list has its name', !r.choices.length, r.choices);
});

test('settings: what is typed during a save stays', async () => {
  const dev = await mockDevice();
  await dev.set('rtt=400');
  const page = await open(dev, { hash: '#settings' });
  await sleep(1500);
  const box = (k) => page.locator('#p-settings [data-key="' + k + '"] input').first();
  await box('sensitivity_threshold').fill('450');
  await page.locator('#savebar button', { hasText: 'Save' }).click();
  await box('cooldown_delay_ms').fill('2500');
  await until(async () => /Saved|not taken/.test((await toasts(page)).join()), 8000);
  await sleep(600);
  check('settings: another box typed into during a save keeps it, unsaved', (await box('cooldown_delay_ms').inputValue()) === '2500' && /1 unsaved change/.test(await text(page, '#savebar')), await box('cooldown_delay_ms').inputValue());
  check('settings: the saved one is saved', (await dev.state()).config.sensitivity_threshold === 450 && (await box('sensitivity_threshold').inputValue()) === '450');
  await page.locator('#savebar button', { hasText: 'Save' }).click();
  await box('cooldown_delay_ms').fill('3500');
  await until(async () => (await dev.state()).config.cooldown_delay_ms === 2500, 5000);
  await sleep(2500);
  check('settings: the box being saved, changed again: the newer value stays, unsaved', (await box('cooldown_delay_ms').inputValue()) === '3500' && /1 unsaved change/.test(await text(page, '#savebar')), await box('cooldown_delay_ms').inputValue());
  // The device corrects a value: the box shows what it uses.
  await page.locator('#savebar button', { hasText: 'Discard' }).click();
  await box('sensitivity_threshold').fill('99999999');
  await page.locator('#savebar button', { hasText: 'Save' }).click();
  await until(async () => (await box('sensitivity_threshold').inputValue()) !== '99999999', 6000);
  check('settings: a corrected value is shown', (await box('sensitivity_threshold').inputValue()) === String((await dev.state()).config.sensitivity_threshold), await box('sensitivity_threshold').inputValue());
});

test('plugins: unsaved settings outlive a lost connection', async () => {
  const dev = await mockDevice();
  const page = await open(dev, { hash: '#plugins' });
  const form = page.locator('details.pcfg[data-plugin="smart-lock"]');
  await form.locator('summary').first().click();
  const lock = form.locator('[data-key="lock_min"] input');
  const goal = form.locator('[data-key="game_goal"] input');
  await lock.waitFor({ timeout: 5000 });
  await lock.fill('45');
  const same = (what) => until(async () => (await form.getAttribute('open')) !== null && (await lock.inputValue()) === '45' && !(await form.locator('button:has-text("Save")').isDisabled()), 6000)
    .then(async (ok) => check('plugins: ' + what + ': the form stays open with what was typed', ok, [await form.getAttribute('open'), await lock.inputValue().catch(() => 'no box')]));
  await dev.get('/_mock/down?s=1');
  await page.waitForFunction(() => document.querySelector('#stop').dataset.state === 'offline', null, { timeout: 5000 });
  await page.waitForFunction(() => document.querySelector('#stop').dataset.state === 'ready', null, { timeout: 15000 });
  await sleep(1500);
  await same('a short connection loss');
  await page.click('#p-plugins button:has-text("Refresh")');
  await sleep(700);
  await same('Refresh');
  await page.evaluate(() => (location.hash = '#live'));
  await sleep(300);
  await page.evaluate(() => (location.hash = '#plugins'));
  await sleep(700);
  await same('another page and back');
  // A change made elsewhere shows in the boxes that hold nothing unsaved.
  await page.evaluate(() => new Promise((ok) => {
    const ws = new WebSocket('ws://' + location.host + '/');
    ws.onopen = () => ws.send(JSON.stringify({ pluginConfigSet: { name: 'smart-lock', values: { game_goal: 7 } } }));
    ws.onmessage = () => (ws.close(), ok());
  }));
  await page.click('#p-plugins button:has-text("Refresh")');
  await sleep(700);
  check('plugins: the other boxes follow the device', (await goal.inputValue()) === '7' && (await lock.inputValue()) === '45', await goal.inputValue());
  const t = await dev.now();
  await form.locator('button:has-text("Save")').click();
  await sleep(900);
  const sent = (await dev.frames(t)).filter((f) => f.pluginConfigSet).map((f) => f.pluginConfigSet.values);
  check('plugins: Save then sends the typed value, once', JSON.stringify(sent) === '[{"lock_min":45}]', sent);
  check('plugins: saved: nothing is marked changed', (await form.locator('.field.dirty').count()) === 0 && (await form.locator('button:has-text("Save")').isDisabled()));
  await lock.fill('50');
  await form.locator('button:has-text("Reload")').click();
  await sleep(700);
  check('plugins: Reload drops what was typed', (await lock.inputValue()) === '45', await lock.inputValue());
  check('plugins: no page errors', page.errors.length === 0, page.errors);
});

test('saving: what was not taken or not saved is said', async () => {
  const dev = await mockDevice();
  const page = await open(dev, { hash: '#settings' });
  const box = (k) => page.locator('#p-settings [data-key="' + k + '"] input').first();
  const banner = () => page.locator('#banners').innerText();
  // Changes a setting, saves, and gives the notice that came.
  const save = async (k, v) => {
    if (k) await box(k).fill(String(v));
    await page.evaluate(() => document.querySelectorAll('.toast').forEach((e) => e.remove()));
    await page.locator('#savebar button', { hasText: 'Save' }).click();
    await until(async () => (await toasts(page)).length, 8000);
    return (await toasts(page)).join(' | ');
  };
  let t = await save('cooldown_delay_ms', 2000);
  check('saving: all well: "Saved." and no banner', t === 'Saved.' && (await banner()) === '', [t, await banner()]);
  t = await save('motor_max_speed', 999);
  check('saving: a value the device cannot hold is named, and stays in its box, unsaved', /^Not taken: Motor Max Speed\./.test(t) && !/Saved/.test(t) && (await box('motor_max_speed').inputValue()) === '999' && /1 unsaved/.test(await text(page, '#savebar')), t);
  await box('cooldown_delay_ms').fill('2100');
  t = await save('motor_max_speed', 999);
  check('saving: one taken, one not: both are said', /^Saved\. Not taken: Motor Max Speed\./.test(t) && (await dev.state()).config.cooldown_delay_ms === 2100, t);
  await page.click('#savebar button:has-text("Discard")');
  await dev.set('savefail=1');
  t = await save('cooldown_delay_ms', 2200);
  check('saving: the card cannot be written: in use, not saved', /^In use, but not saved: the SD card could not be written/.test(t), t);
  check('saving: a banner says it as long as it is so', /in use but not saved/.test(await banner()), await banner());
  await dev.set('savefail=0');
  t = await save('cooldown_delay_ms', 2300);
  check('saving: saved again: "Saved." and the banner goes', t === 'Saved.' && (await banner()) === '', [t, await banner()]);
  await dev.set('sd=0');
  t = await save('cooldown_delay_ms', 2400);
  check('saving: no card: in use, not saved', /^In use, but not saved: there is no SD card/.test(t), t);
  await page.evaluate(() => (location.hash = '#device'));
  await page.click('#p-device button:has-text("Restart the device")');
  t = await text(page, '.modal');
  check('saving: the restart question says what is lost', /not saved: there is no SD card/.test(t), t);
  await page.keyboard.press('Escape');
  await dev.set('sd=1');
  await page.click('#p-device button:has-text("Save settings to the card")');
  await sleep(600);
  check('saving: written from the Device page: the banner goes', (await banner()) === '', await banner());
  // A quick setting, as soon as it changes.
  await dev.set('sd=0');
  await page.evaluate(() => (location.hash = '#live'));
  await page.click('#p-live summary:has-text("Quick settings")');
  await page.click('button[aria-label="Arousal Limit up"]');
  await until(async () => /not saved/.test(await banner()), 4000);
  check('saving: a quick setting without a card: the banner', /there is no SD card/.test(await banner()), await banner());
  const m = page.locator('#p-live [data-key="motor_max_speed"] input');
  await m.fill('300');
  await m.press('Enter');
  await sleep(1200);
  t = (await toasts(page)).join(' | ');
  check('saving: a quick setting that is not taken', /Motor Max Speed: not taken\. The device keeps 128/.test(t) && (await m.inputValue()) === '128', t);
  // SSL without its files.
  await page.evaluate(() => (location.hash = '#settings'));
  await page.click('.levels button:has-text("Advanced")');
  await page.click('#p-settings details.group > summary:has-text("Networking")');
  await page.click('#p-settings [data-key="use_ssl"] input');
  t = await save();
  check('saving: Use SSL without its files: the reason', /Not taken: Use SSL\. Use SSL needs its certificate and key files/.test(t), t);
  check('saving: no page errors', page.errors.length === 0, page.errors);
  // Firmware before the two members.
  await dev.set('noconfigresult=1&sd=0');
  const old = await open(dev, { hash: '#settings' });
  await old.locator('#p-settings [data-key="cooldown_delay_ms"] input').first().fill('2600');
  await old.locator('#savebar button', { hasText: 'Save' }).click();
  await sleep(900);
  check('saving: older firmware: "Saved." at once, as before', (await toasts(old)).join() === 'Saved.', await toasts(old));
});

test('network: Wi-Fi off and Bluetooth on', async () => {
  const dev = await mockDevice();
  const page = await open(dev, { hash: '#settings' });
  await page.click('.levels button:has-text("Advanced")');
  await page.click('#p-settings details.group > summary:has-text("Networking")');
  const sw = (k) => page.locator('#p-settings [data-key="' + k + '"] input');
  const save = () => page.locator('#savebar button', { hasText: 'Save' }).click();
  check('network: Bluetooth With WiFi is on from the start', await sw('force_bt_coex').isChecked());
  await sw('force_bt_coex').click();
  await save();
  await sleep(1500);
  await sw('bt_on').click();
  await save();
  await sleep(1500);
  let t = (await toasts(page)).join(' | ');
  check('network: Bluetooth refused beside Wi-Fi: the reason, and what to turn on', /Bluetooth stays off because Wi-Fi is on/.test(t) && /Bluetooth With WiFi/.test(t) && !/limits/.test(t) && !(await sw('bt_on').isChecked()), t);
  await sw('bt_on').click();
  await sw('force_bt_coex').click();
  await save();
  await sleep(1500);
  check('network: with both on it stays on', (await dev.state()).config.bt_on === true && (await sw('bt_on').isChecked()));
  await sw('wifi_on').click();
  const t0 = await dev.now();
  await save();
  const ask = await text(page, '.modal');
  check('network: turning Wi-Fi off asks, and says that only the device can undo it', /cannot connect, until Wi-Fi is turned on again at the device/.test(ask), ask);
  await page.click('.modal button:has-text("Cancel")');
  await sleep(500);
  check('network: Cancel sends nothing and keeps the change unsaved', !(await dev.frames(t0)).some((f) => f.configSet) && /1 unsaved/.test(await text(page, '#savebar')));
  await save();
  await page.click('.modal button:has-text("Turn off")');
  await sleep(1500);
  await page.click('#banners button:has-text("Restart")');
  const q = await text(page, '.modal');
  check('network: the restart question says so too, and does not promise to come back', /cannot connect/.test(q) && !/connects again by itself/.test(q), q);
  await page.keyboard.press('Escape');
});

// A recording as another client reads it, in base64, piece by piece.
async function readLog(dev, name) {
  const ws = new WebSocket(dev.base.replace('http', 'ws'));
  await new Promise((r) => (ws.onopen = r));
  const parts = [];
  for (let offset = 0, eof = false; !eof;) {
    const r = await new Promise((resolve) => {
      ws.onmessage = (ev) => JSON.parse(ev.data).logGet && resolve(JSON.parse(ev.data).logGet);
      ws.send(JSON.stringify({ logGet: { name, offset } }));
    });
    parts.push(Buffer.from(r.data, 'base64'));
    offset = r.next;
    eof = r.eof;
  }
  ws.close();
  return Buffer.concat(parts);
}

test('recordings: a download is the file, byte for byte', async () => {
  const dev = await mockDevice();
  const page = await open(dev, { hash: '#recordings' });
  const rows = page.locator('#p-recordings ul.files li');
  await rows.first().waitFor();
  const card = page.locator('#p-recordings');
  const names = await page.locator('#p-recordings .fname').allTextContents();
  const get = async (name) => {
    const got = page.waitForEvent('download', { timeout: 20000 });
    await rows.filter({ hasText: name }).locator('button:has-text("Download")').click();
    return fs.readFileSync(await (await got).path());
  };
  let largest = '';
  let size = 0;
  for (const name of names) {
    const want = await readLog(dev, name);
    if (want.length > size) [largest, size] = [name, want.length];
    await dev.get('/_mock/reset_log');
    const have = await get(name);
    const asked = (await dev.get('/_mock/log')).counts.logGet;
    check('download: ' + name + ' (' + want.length + ' bytes)', have.equals(want), have.length);
    check('download: ' + name + ': 4 KB a piece', asked === Math.max(1, Math.ceil(want.length / 4096)), asked);
  }
  check('download: there was one of many pieces', size > 100000, size);
  const want = await readLog(dev, largest);
  await dev.set('corrupt=3');
  check('download: with three pieces damaged on the way', (await get(largest)).equals(want));
  await dev.set('pack=0&corrupt=2');
  check('download: not packed, two pieces damaged', (await get(largest)).equals(want));
  await dev.set('pack=1');
  await dev.set('slowlog=40');
  const late = get(largest);
  await sleep(500);
  await dev.get('/_mock/drop');
  check('download: with the connection lost in the middle', (await late).equals(want));
  await rows.filter({ hasText: largest }).locator('button:has-text("Download")').click();
  await sleep(300);
  await page.click('#p-recordings button:has-text("Cancel")');
  check('download: cancelled', await until(async () => /Cancelled/.test(await card.innerText())));
  await dev.set('slowlog=0');
  await rows.filter({ hasText: largest }).locator('button:has-text("Chart")').click();
  check('download: the chart reads it too', await until(async () => /Read .*CRC-32/.test(await card.innerText()), 10000), (await card.innerText()).slice(0, 300));
  check('download: no page errors', page.errors.length === 0, page.errors);
});

test('install: the connection lost while the device loads the plugin', async () => {
  const dev = await mockDevice();
  const page = await open(dev, { hash: '#plugins' });
  const card = page.locator('#p-plugins .card', { hasText: 'late' }).last();
  const install = async (version) => {
    await page.locator('#p-plugins input[type="file"]').setInputFiles({ name: 'late.json', mimeType: 'application/json', buffer: Buffer.from(JSON.stringify({ name: 'late', version, type: 'feature' })) });
    await page.click('#p-plugins button:has-text("Install")');
  };
  await dev.set('loadms=2500');
  await install('1.0');
  await sleep(1000);
  await dev.get('/_mock/drop');
  await sleep(300);
  let t = await card.innerText();
  check('install: a lost connection at the last piece is "not confirmed", not "not installed"', /Not confirmed/.test(t) && /may be installed/.test(t) && !/Not installed/.test(t), t);
  await until(async () => /Installed late/.test(await card.innerText()), 12000);
  t = await card.innerText();
  check('install: after the reconnect the list says that it is loaded', /Installed late: it is loaded now/.test(t) && /late/.test(await text(page, 'details.pcfg[data-plugin="late"] summary')), t);
  await install('1.1');
  await page.click('.modal button:has-text("Replace")');
  await sleep(1000);
  await dev.get('/_mock/drop');
  await until(async () => /cannot tell/.test(await card.innerText()), 12000);
  t = await card.innerText();
  check('install: replacing one: the page says that it cannot tell', /late is loaded, but the page cannot tell/.test(t), t);
  check('install: no page errors', page.errors.length === 0, page.errors);
});

// ---- small texts, dialogs, colours ----

test('texts: calibration', async () => {
  const dev = await mockDevice();
  await dev.set('cfg_cal_enabled=1&cfg_cal_ref_clench=200&calrest=1500&calopen=1');
  const page = await open(dev);
  await page.click('#cal-card > summary');
  const card = () => page.locator('#cal-card').innerText();
  const btn = page.locator('#cal-card button.primary');
  await sleep(2500);
  check('texts: Calibrate Limit just opened on the device: no wrong hint, Calibrate is on', !/without Limit Scaling/.test(await card()) && (await btn.isEnabled()), await card());
  await dev.set('calnomem=1');
  await btn.click();
  await until(async () => /stopped/.test(await card()), 4000);
  check('texts: a start that fails at once says why', /Calibration stopped: The device was short of memory/.test(await card()), await card());
  await page.click('#cal-card button:has-text("Try again")');
  await page.locator('#cal-card button', { hasText: 'Use this adjustment' }).waitFor({ timeout: 20000 });
  await page.click('#cal-card button:has-text("Use this adjustment")');
  await page.click('.modal button:has-text("Use this adjustment")');
  await until(async () => (await toasts(page)).length, 4000);
  const t = (await toasts(page)).join(' | ');
  check('texts: after "Use this adjustment" the page says what the limit works as', /^Adjustment in use: your limit works as \d+\.$/.test(t), t);
});

// ---- Calibrate Limit without Limit Scaling: suggests a limit, and only Apply sets it ----

test('calibrate limit', async () => {
  const dev = await mockDevice();
  await dev.set('cfg_cal_enabled=0&cfg_sensitivity_threshold=160&calrest=1500');
  const page = await open(dev, { vp: { width: 360, height: 760 }, hash: '#settings' });
  const card = () => page.locator('#cal-card').innerText();
  const button = (name) => page.locator('#cal-card button', { hasText: new RegExp('^' + name + '$') });
  const limit = async () => (await dev.state()).config.sensitivity_threshold;
  const sent = async (t, action) => (await dev.frames(t)).filter((f) => f.calibrate && f.calibrate.action === action).map((f) => f.calibrate);
  const result = (n) => page.locator('#cal-card .cal-step', { hasText: '3/3 Result' }).waitFor({ timeout: n || 15000 });
  const run = async () => {
    await page.locator('#cal-card button', { hasText: /^(Calibrate|Try again)$/ }).click();
    await page.locator('#cal-card .cal-step', { hasText: '1/3 Rest' }).waitFor({ timeout: 5000 });
  };
  await page.locator('#p-settings .field.link[data-row="Calibrate Limit"] button').click();
  await sleep(1000);
  check('calibrate limit: the Settings row opens the card on Live', (await page.evaluate(() => location.hash)) === '#live' && (await button('Calibrate').isEnabled()), await card());
  check('calibrate limit: the card says what it does and the limit now', /Suggests an Arousal Limit/.test(await card()) && /now 160/.test(await card()) && /8 s/.test(await card()) && !/Limit Scaling/.test(await card()), await card());

  // Stop at rest and while clenching.
  await run();
  await button('Stop').click();
  await until(async () => /Calibration stopped/.test(await card()));
  await run();
  await page.locator('#cal-card .cal-step', { hasText: '2/3 Clench' }).waitFor({ timeout: 6000 });
  check('calibrate limit: while clenching, what to do', /Clench firmly/.test(await card()) && /then let go/.test(await card()), await card());
  await button('Stop').click();
  await until(async () => /Calibration stopped/.test(await card()));
  check('calibrate limit: stopped at each step, the limit is as it was', (await limit()) === 160, await limit());

  // To the result; the limit is changed at the device meanwhile.
  let t = await dev.now();
  await run();
  const starts = await sent(t, 'start');
  check('calibrate limit: a start says which run it means', starts.length === 1 && starts[0].plain === true, starts);
  await result();
  const early = await button('Apply').isDisabled();
  check('calibrate limit: Apply is not there for a click meant for Stop', early, early);
  const n = Number((await card()).match(/Suggested limit (\d+)/)[1]);
  check('calibrate limit: the suggestion and the limit now', n > 160 && /\(now 160\)/.test(await card()), await card());
  check('calibrate limit: the result alone changes nothing', (await limit()) === 160, await limit());
  check('calibrate limit: 360 px: no sideways scroll', await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth));
  await dev.set('cfg_sensitivity_threshold=200');
  await until(async () => /now 200/.test(await card()), 4000);
  check('calibrate limit: a limit changed since is the one shown', /now 200/.test(await card()), await card());
  await sleep(900);
  t = await dev.now();
  await button('Apply').click();
  await until(async () => (await toasts(page)).length, 5000);
  check('calibrate limit: Apply sets the suggestion shown', (await limit()) === n && (await sent(t, 'apply')).length === 1 && (await sent(t, 'apply'))[0].limit === n, [await limit(), n, await sent(t, 'apply')]);
  check('calibrate limit: and says so', (await toasts(page)).join('|').includes('Arousal Limit set to ' + n + '.'), await toasts(page));
  check('calibrate limit: the motor never ran', (await dev.state()).motor === 0);

  // The same limit again: nothing to apply. A warning of the device's result.
  await dev.set('calwarn=not_counted,noise_high');
  await run();
  await result();
  const m = Number((await card()).match(/Suggested limit (\d+)/)[1]);
  check('calibrate limit: a clench that does not count is said', /would never stop/.test(await card()) && /unsteady/.test(await card()), await card());
  await dev.set('cfg_sensitivity_threshold=' + m);
  await until(async () => /the same as now/.test(await card()), 4000);
  check('calibrate limit: the same as now: nothing to apply', (await button('Apply').count()) === 0 && (await button('Close').count()) === 1, await card());

  // Two pages: the other one started again, this one still shows the old suggestion.
  await dev.set('cfg_sensitivity_threshold=160');
  await button('Apply').waitFor({ timeout: 4000 });
  const refused = await page.evaluate(async (v) => {
    const ws = new WebSocket('ws://' + location.host + '/');
    await new Promise((ok) => (ws.onopen = ok));
    const out = [];
    for (const a of [{ action: 'apply', limit: v + 1 }, { action: 'apply' }, { action: 'start' }]) {
      const reply = new Promise((ok) => (ws.onmessage = (e) => 'calibrate' in JSON.parse(e.data) && ok(JSON.parse(e.data).calibrate.code)));
      ws.send(JSON.stringify({ calibrate: a }));
      out.push(await reply);
    }
    ws.close();
    return out;
  }, m);
  check('calibrate limit: another suggestion, and the commands of Limit Scaling, are refused', refused.join() === 'no_result,cal_disabled,cal_disabled' && (await limit()) === 160, refused);

  // Limit Scaling turned on since: the result is of no use, and can be closed.
  await dev.set('cfg_cal_enabled=1');
  await until(async () => /turned on since/.test(await card()), 5000);
  check('calibrate limit: Limit Scaling turned on: no Apply', (await button('Apply').count()) === 0, await card());
  await button('Close').click();
  await button('Calibrate').waitFor({ timeout: 5000 });
  check('calibrate limit: closed: Limit Scaling\'s own view', /Limit Scaling not calibrated/.test(await card()) && /20 s/.test(await card()), await card());
  await dev.set('cfg_cal_enabled=0');
  await until(async () => /8 s/.test(await card()), 5000);

  // What ends a run, and what keeps one from starting.
  for (const [hook, back, why] of [['mode=auto', 'mode=manual&motor=0', /left manual mode/], ['lock=1', 'lock=0', /buttons were locked/], ['sensorfault=1', 'sensorfault=0', /no pressure readings/]]) {
    await run();
    await dev.set(hook);
    await until(async () => why.test(await card()), 4000);
    check('calibrate limit: ended by ' + hook, why.test(await card()), await card());
    await dev.set(back);
    await sleep(1500);
  }
  await dev.set('calclench=0');
  await dev.set('sensorfault=1&calopen=0');
  await until(async () => /check the sensor/.test(await card()), 8000);
  check('calibrate limit: not started during a sensor fault', (await button('Calibrate').isDisabled()), await card());
  await dev.set('sensorfault=0');
  await until(async () => button('Calibrate').isEnabled(), 8000);

  // A run started on the device: its motor check is answered there; Stop works from here.
  await dev.set('calmotor=ask');
  await until(async () => /3\/3 Motor check/.test(await card()), 4000);
  check('calibrate limit: the device\'s motor check: no button here but Stop', (await page.locator('#cal-card button').allInnerTexts()).join() === 'Stop', await page.locator('#cal-card button').allInnerTexts());
  await button('Stop').click();
  await until(async () => /Calibration stopped/.test(await card()));
  check('calibrate limit: Stop ends it', /Calibration stopped/.test(await card()), await card());
  check('calibrate limit: no page errors', page.errors.length === 0, page.errors);

  // Set Reference belongs to Limit Scaling.
  await page.evaluate(() => (location.hash = 'settings'));
  await page.click('#p-settings .levels button:has-text("Advanced")');
  await page.evaluate(() => document.querySelector('#p-settings .field.link[data-row="Set Reference"] button').click());
  await sleep(200);
  check('calibrate limit: Set Reference says that Limit Scaling is off', (await toasts(page)).join('|').includes('Limit Scaling, which is off'), await toasts(page));
});

test('calibrate limit: firmware that has it only with Limit Scaling', async () => {
  const dev = await mockDevice();
  await dev.set('nocalplain=1&cfg_cal_enabled=0');
  const page = await open(dev);
  await page.click('#cal-card > summary');
  await sleep(2500);
  const t = await page.locator('#cal-card').innerText();
  check('calibrate limit, old firmware: where to turn Limit Scaling on, or to go to the device', /Limit Scaling on: in Settings, Advanced/.test(t) && /calibrate on the device/.test(t), t);
  check('calibrate limit, old firmware: no start', await page.locator('#cal-card button.primary').isDisabled());
});

test('texts: a mark, sizes, choices, new firmware', async () => {
  const dev = await mockDevice();
  const page = await open(dev, { hash: '#recordings' });
  await page.click('button:has-text("Start recording")');
  await page.locator('.marks button').first().waitFor({ timeout: 5000 });
  await page.evaluate(() => document.querySelectorAll('.toast').forEach((e) => e.remove()));
  await page.locator('.marks button').first().click();
  await sleep(700);
  check('texts: one notice for one mark', JSON.stringify(await toasts(page)) === '["Mark 1 written."]', await toasts(page));
  await page.evaluate(() => (location.hash = '#device'));
  await sleep(900);
  check('texts: the card\'s size in GB', /7\.4 GB/.test(await page.locator('#p-device').innerText()));
  await page.evaluate(() => (location.hash = '#settings'));
  await sleep(400);
  const names = (k) => page.locator('#p-settings [data-key="' + k + '"] select').first().evaluate((s) => Array.from(s.options).map((o) => o.text));
  check('texts: Global Sync says what it runs as', (await names('vibration_mode'))[0] === 'Global Sync (runs as Depletion)', await names('vibration_mode'));
  check('texts: Detection Mode: its help names Series', /Series/.test(await page.locator('#p-settings [data-key="od_mode"] [hidden]').first().textContent()));
  check('texts: no banner about firmware', (await text(page, '#banners')) === '');
  await dev.set('fw=2.1.4');
  await dev.get('/_mock/drop');
  await until(async () => /another firmware/.test(await text(page, '#banners')), 8000);
  check('texts: after a firmware update the page offers to reload', /another firmware/.test(await text(page, '#banners')), await text(page, '#banners'));
  await Promise.all([page.waitForNavigation({ timeout: 5000 }), page.click('#banners button:has-text("Reload")')]);
  await sleep(1500);
  check('texts: reloaded: no banner', (await text(page, '#banners')) === '', await text(page, '#banners'));
});

test('settings: the descriptions are read once per firmware, in every tab', async () => {
  const dev = await mockDevice();
  const ctx = await browser.newContext({ viewport: { width: 1100, height: 900 } });
  // Opens the page in a new tab; how often it asked for the descriptions with their help texts.
  const tab = async (init) => {
    const page = await ctx.newPage();
    let asked = 0;
    page.on('websocket', (ws) => ws.on('framesent', (f) => {
      if (/"configSchema"/.test(f.payload) && /"help":true/.test(f.payload)) asked++;
    }));
    if (init) await page.addInitScript(init);
    await page.goto(dev.base + '/#settings');
    await page.waitForFunction(() => document.querySelector('#stop').dataset.state === 'ready', null, { timeout: 10000 });
    await sleep(1500);
    const n = asked;
    const helps = await page.evaluate(() => Array.from(document.querySelectorAll('#p-settings [data-key] [hidden]')).filter((e) => e.textContent.trim().length > 10).length);
    await page.close();
    return { n, helps };
  };
  const first = await tab();
  check('schema: the first tab reads the descriptions', first.n > 1 && first.helps > 20, first);
  const second = await tab();
  check('schema: a new tab has them already, help texts too', second.n === 0 && second.helps === first.helps, second);
  const torn = await tab(() => localStorage.setItem('eom.schema', '{"fw":'));
  check('schema: a damaged copy is read again', torn.n === first.n && torn.helps === first.helps, torn);
  await dev.set('fw=2.1.4');
  const other = await tab();
  check('schema: another firmware: read again', other.n === first.n, other);
  check('schema: and then kept', (await tab()).n === 0);
  await ctx.close();
});

test('device: how busy the processor is', async () => {
  const dev = await mockDevice();
  const page = await open(dev, { hash: '#device' });
  await sleep(900);
  const rows = () => page.evaluate(() => Array.from(document.querySelectorAll('#p-device dl.kv dt')).filter((e) => /^Processor, /.test(e.textContent))
    .map((e) => [e.textContent, e.nextElementSibling.textContent, e.nextElementSibling.className]));
  const after = async (hook) => {
    await dev.set(hook);
    await page.evaluate(() => (location.hash = '#live'));
    await page.evaluate(() => (location.hash = '#device'));
    await sleep(900);
    return rows();
  };
  check('cpu: both cores, now and most', JSON.stringify(await rows()) === JSON.stringify([
    ['Processor, control core', '34 % (control 28 %, plugins 4 %), most 41 %', ''], ['Processor, network core', '12 %, most 20 %', '']]), await rows());
  let r = await after('cpu=12,20,60,93,50,80,10,13');
  check('cpu: a control core that was nearly full is a warning', r[0][2] === 'warn-text' && r[1][2] === '', r);
  r = await after('cpu=n');
  check('cpu: not known yet: no rows', r.length === 0, r);
  r = await after('cpu=none');
  check('cpu: firmware without the value: no rows', r.length === 0, r);
});

test('device: the processor cores', async () => {
  const dev = await mockDevice();
  const page = await open(dev, { hash: '#device' });
  await page.click('#p-device summary:has-text("Diagnostics")');
  const row = () => page.evaluate(() => {
    const dt = Array.from(document.querySelectorAll('#p-device dl.kv dt')).find((e) => e.textContent === 'Processor cores');
    return dt ? [dt.nextElementSibling.textContent, dt.nextElementSibling.className] : null;
  });
  const after = async (q) => {
    await dev.set(q);
    await page.evaluate(() => (location.hash = '#live'));
    await page.evaluate(() => (location.hash = '#device'));
    await sleep(900);
    return row();
  };
  await sleep(600);
  check('cores: control and plugins on 1, web on 0: said, no warning', JSON.stringify(await row()) === '["control 1, plugins 1, web 0",""]', await row());
  let r = await after('cores=1,n,0');
  check('cores: the plugin task not started is not a fault', JSON.stringify(r) === '["control 1, plugins not started, web 0",""]', r);
  r = await after('cores=0,-1,0');
  check('cores: the control loop on core 0 is a warning that says what is right', JSON.stringify(r) === '["control 0, plugins either, web 0 (should be 1, 1 and 0)","warn-text"]', r);
  r = await after('cores=1,1,1');
  check('cores: the web server on core 1 is a warning', r && /web 1 \(should be/.test(r[0]) && r[1] === 'warn-text', r);
  r = await after('cores=none');
  check('cores: firmware without the value: no row', r === null, r);
});

test('device: the plugin task\'s longest wait', async () => {
  const dev = await mockDevice();
  const page = await open(dev, { hash: '#device' });
  await page.click('#p-device summary:has-text("Diagnostics")');
  const row = () => page.evaluate(() => {
    const dt = Array.from(document.querySelectorAll('#p-device dl.kv dt')).find((e) => e.textContent === 'Longest wait of the plugin task');
    return dt ? [dt.nextElementSibling.textContent, dt.nextElementSibling.className] : null;
  });
  const after = async (q) => {
    await dev.set(q);
    await page.evaluate(() => (location.hash = '#live'));
    await page.evaluate(() => (location.hash = '#device'));
    await sleep(900);
    return row();
  };
  await sleep(600);
  check('plugin wait: shown with its time, no warning', JSON.stringify(await row()) === '["30 ms (at 0:04)",""]', await row());
  let r = await after('plugingap=260');
  check('plugin wait: over 200 ms is a warning', r && r[0].startsWith('260 ms') && r[1] === 'warn-text', r);
  await page.locator('#p-device button', { hasText: 'Reset control gap' }).click();
  await sleep(900);
  r = await row();
  check('plugin wait: "Reset control gap" starts it afresh too', JSON.stringify(r) === '["0 ms",""]', r);
  r = await after('plugingap=none');
  check('plugin wait: firmware without the value: no row', r === null, r);
});

test('dialog: the keyboard', async () => {
  const dev = await mockDevice();
  const page = await open(dev, { hash: '#device' });
  await page.locator('#device-lock button', { hasText: 'Lock' }).focus();
  await page.keyboard.press('Enter');
  await page.locator('.modal').waitFor({ timeout: 3000 });
  const seen = [];
  for (let i = 0; i < 4; i++) {
    seen.push(await focused(page));
    await page.keyboard.press('Tab');
  }
  check('dialog: Tab goes round its buttons and STOP, not the page behind', seen.join() === 'Lock,STOP,Cancel,Lock', seen);
  await page.keyboard.press('Escape');
  await sleep(300);
  check('dialog: closed, the focus is back on the button that opened it', (await focused(page)) === 'Lock' && !(await page.locator('.modal').count()), await focused(page));
});

test('layout: notices leave STOP free on a very low screen', async () => {
  const dev = await mockDevice();
  const page = await open(dev, { vp: { width: 568, height: 232 }, hash: '#device' });
  for (let i = 0; i < 4; i++) await page.evaluate(() => document.querySelector('#toasts').appendChild(Object.assign(document.createElement('div'), { className: 'toast error', textContent: 'A long notice. '.repeat(14) })));
  const r = await page.evaluate(() => {
    const s = document.querySelector('#stop').getBoundingClientRect();
    const hit = [];
    for (const x of [0.05, 0.5, 0.95]) for (const y of [0.1, 0.5, 0.9]) hit.push(document.elementFromPoint(s.left + s.width * x, s.top + s.height * y).id);
    const box = document.querySelector('#toasts').getBoundingClientRect();
    const last = document.querySelector('#toasts').lastChild.getBoundingClientRect();
    return { hit, top: document.documentElement.dataset.stop, lastWhole: last.bottom <= box.bottom + 1 };
  });
  check('layout: no notice covers STOP, and the newest is at the bottom', r.top === 'top' && r.hit.every((id) => id === 'stop') && r.lastWhole, r);
});

test('colours: red words in light and dark', async () => {
  const dev = await mockDevice();
  for (const scheme of ['light', 'dark']) {
    const page = await open(dev, { scheme, hash: '#device' });
    const c = await page.evaluate(() => {
      const rgb = (s) => s.match(/[\d.]+/g).slice(0, 3).map((v) => {
        v /= 255;
        return v <= 0.03928 ? v / 12.92 : ((v + 0.055) / 1.055) ** 2.4;
      });
      const lum = (s) => rgb(s).reduce((a, v, i) => a + v * [0.2126, 0.7152, 0.0722][i], 0);
      const b = Array.from(document.querySelectorAll('#p-device button')).find((e) => /Restart/.test(e.textContent));
      const st = getComputedStyle(b);
      const [hi, lo] = [lum(st.color), lum(st.backgroundColor)].sort((x, y) => y - x);
      return (hi + 0.05) / (lo + 0.05);
    });
    check('colours: a red label is readable, ' + scheme + ' (4.5 to 1 or more): ' + c.toFixed(1), c >= 4.5, c);
  }
});

// ---- the connection ----

// A TCP relay in front of the mock. freeze(): its connections go silent without a close, as when
// Wi-Fi is lost; new ones work.
async function relay(dev) {
  const conns = new Set();
  const srv = net.createServer((c) => {
    const o = { c, u: net.connect(dev.port, '127.0.0.1'), frozen: false };
    conns.add(o);
    for (const [from, to] of [[o.c, o.u], [o.u, o.c]]) {
      from.on('data', (x) => o.frozen || to.write(x));
      from.on('error', () => undefined);
      from.on('close', () => o.frozen || to.destroy());
    }
  });
  await new Promise((r) => srv.listen(0, '127.0.0.1', r));
  return {
    dev: Object.assign({}, dev, { base: 'http://127.0.0.1:' + srv.address().port }),
    freeze: () => conns.forEach((o) => (o.frozen = true)),
    close: () => {
      srv.close();
      conns.forEach((o) => (o.c.destroy(), o.u.destroy()));
    },
  };
}
const isState = (page, st, ms) => page.waitForFunction((x) => document.querySelector('#stop').dataset.state === x, st, { timeout: ms || 15000 });
const pressStop = (page) => page.locator('#stop').dispatchEvent('pointerdown', { button: 0, pointerType: 'touch' });
const stopped = async (dev) => {
  const s = await dev.state();
  return s.mode === 'MANUAL_CONTROL' && s.motor === 0;
};

test('stop: on a connection that died silently', async () => {
  const dev = await mockDevice();
  await dev.set('cfg_sensitivity_threshold=6000');
  const link = await relay(dev);
  const page = await open(link.dev);
  await dev.set('mode=auto');
  await sleep(1500);
  link.freeze();
  const t0 = Date.now();
  await pressStop(page);
  await until(() => stopped(dev), 8000);
  const took = (Date.now() - t0) / 1000;
  check('stop: lost with its connection, it is sent on a new one: stopped within 3 s', (await stopped(dev)) && took < 3, took);
  await until(async () => /sent again/.test((await toasts(page)).join()), 3000);
  check('stop: the page says that it was sent again', /not confirmed before the connection was lost: sent again/.test((await toasts(page)).join(' | ')), await toasts(page));
  // Answered: a later loss of the connection sends nothing.
  await sleep(4000);
  await dev.set('mode=auto');
  let t = await dev.now();
  await dev.get('/_mock/drop');
  await isState(page, 'offline', 5000);
  await isState(page, 'ready');
  await sleep(1500);
  check('stop: one that was answered is not sent again after a reconnect', !(await dev.frames(t)).some((f) => 'stop' in f) && !(await stopped(dev)));
  // Pressed while not connected, and connected within the minute.
  await dev.get('/_mock/down?s=3');
  await isState(page, 'offline', 5000);
  await pressStop(page);
  await until(() => stopped(dev), 15000);
  check('stop: pressed while not connected, it is sent on connecting', await stopped(dev));
  await sleep(3000);
  // The same, but more than a minute old by then: something new may run.
  await dev.set('mode=auto');
  await sleep(500);
  await dev.get('/_mock/down?s=3');
  await isState(page, 'offline', 5000);
  await pressStop(page);
  t = await dev.now();
  await page.evaluate(() => {
    const now = Date.now.bind(Date);
    Date.now = () => now() + 70000;
  });
  await until(async () => /too old to send/.test((await toasts(page)).join()), 25000);
  await sleep(1000);
  check('stop: more than a minute old it is not sent, and the page says so', /too old to send/.test((await toasts(page)).join()) && !(await dev.frames(t)).some((f) => 'stop' in f) && !(await stopped(dev)), await toasts(page));
  check('stop: no page errors', page.errors.length === 0, page.errors);
  link.close();
});

test('stop: never sent again after something new', async () => {
  const dev = await mockDevice();
  await dev.set('cfg_sensitivity_threshold=6000');
  const page = await open(dev);
  // A stop the device was too busy to answer in time; then it answers, and Automatic is chosen.
  await dev.set('mode=auto');
  await dev.set('busy=3000');
  await pressStop(page);
  await until(() => stopped(dev), 8000);
  await sleep(7000);
  await page.click('.seg.modes button:has-text("Automatic")');
  await sleep(1000);
  const t = await dev.now();
  await dev.get('/_mock/drop');
  await isState(page, 'offline', 5000);
  await isState(page, 'ready');
  await sleep(2000);
  check('stop: after a new start a reconnect does not send the old stop', !(await dev.frames(t)).some((f) => 'stop' in f) && !(await stopped(dev)), await dev.frames(t));
});

test('clock: the time zone comes from the browser', async () => {
  const dev = await mockDevice();
  const zone = async () => (await dev.state()).config.time_zone;
  const card = (page) => page.locator('#p-device .card', { has: page.locator('h2', { hasText: /^Clock$/ }) });
  const wait = async (fn) => { for (let i = 0; i < 80 && !(await fn()); i++) await sleep(60); return fn(); };
  // Without a time server: one tap sets both.
  let page = await open(dev, { hash: '#device', zone: 'America/New_York' });
  await card(page).locator('button').waitFor({ timeout: 8000 });
  check('clock: not set: one button', (await card(page).locator('button').allInnerTexts()).join() === 'Set from this browser', await card(page).innerText());
  await card(page).locator('button').click();
  check('clock: the device has the zone as it writes one', await wait(async () => (await zone()) === '<-05>5<-04>4,M3.2.0,M11.1.0'), await zone());
  check('clock: said', await wait(async () => /Clock set\. Time zone set to America\/New_York\./.test((await toasts(page)).join())), await toasts(page));
  check('clock: the card names it', await wait(async () => /America\/New_York/.test(await card(page).innerText())), await card(page).innerText());
  // The time comes from a server: only the zone is offered, and only while it is another one.
  await dev.set('synced=1');
  await page.reload();
  await sleep(1500);
  check('clock: set by a server, the same zone: nothing to press', (await card(page).locator('button').count()) === 0, await card(page).innerText());
  check('clock: no page errors', !page.errors.length, page.errors);
  page = await open(dev, { hash: '#device', zone: 'Asia/Kolkata', vp: { width: 360, height: 740 } });
  await card(page).locator('button', { hasText: /^Use my time zone: Asia\/(Kolkata|Calcutta)$/ }).waitFor({ timeout: 8000 });
  if (process.env.SHOTS) { await card(page).scrollIntoViewIfNeeded(); await page.screenshot({ path: path.join(process.env.SHOTS, 'clock-zone.png') }); }
  check('clock: another zone in words, not as the device writes it', /UTC\u22125, summer UTC\u22124/.test(await card(page).innerText()) && !/[<>]|T\d\d:/.test(await card(page).innerText()), await card(page).innerText());
  check('clock: phone: no sideways scrolling', (await page.evaluate(() => document.documentElement.scrollWidth - innerWidth)) <= 0);
  const t = await dev.now();
  await card(page).locator('button').click();
  check('clock: another zone is taken over', await wait(async () => (await zone()) === '<+0530>-5:30'), await zone());
  const sent = (await dev.frames(t)).filter((f) => f.setTime);
  check('clock: the time itself is left to the server', sent.length === 1 && sent[0].setTime.time === undefined, sent);
  // UTC, the device's own default, is no other zone.
  await dev.set('cfg_time_zone=UTC0');
  page = await open(dev, { hash: '#device', zone: 'UTC' });
  await sleep(1200);
  check('clock: UTC here and there: nothing to press', (await card(page).locator('button').count()) === 0, await card(page).innerText());
});

test('stop: said to a screen reader', async () => {
  const dev = await mockDevice();
  const page = await open(dev);
  await page.evaluate(() => {
    window.said = [];
    const el = document.querySelector('#stop-said');
    new MutationObserver(() => window.said.push(el.textContent)).observe(el, { childList: true, characterData: true, subtree: true });
  });
  await dev.set('mode=auto');
  await sleep(500);
  await pressStop(page);
  await sleep(4000);
  const r = await page.evaluate(() => [window.said, document.querySelector('#stop-said').getAttribute('aria-live')]);
  check('stop: "Stopping", then "Stopped", once each', JSON.stringify(r) === '[["Stopping","Stopped",""],"assertive"]', r);
});

test('reads: what failed after a connect is read again', async () => {
  const dev = await mockDevice();
  await dev.set('cfg_sensitivity_threshold=6000&failreads=5');
  const ctx = await browser.newContext({ viewport: { width: 1100, height: 900 } });
  const page = await ctx.newPage();
  await page.goto(dev.base + '/');
  await sleep(1500);
  check('reads: said once, with "trying again"', (await toasts(page)).filter((x) => /^Reading the device, trying again: /.test(x)).length === 1, await toasts(page));
  await until(async () => /^\d+$/.test(await text(page, '.ring .big')), 25000);
  await sleep(1000);
  check('reads: a first load gets there without a reload', /^\d+$/.test(await text(page, '.ring .big')) && (await page.locator('#p-settings .field').count()) > 60, await page.locator('#p-settings .field').count());
  await dev.set('failreads=2');
  await dev.get('/_mock/drop');
  await isState(page, 'offline', 5000);
  await dev.set('mode=auto');
  await until(async () => /Automatic/.test(await text(page, '.seg.modes button[aria-pressed="true"]')), 15000);
  check('reads: after a reconnect too', /Automatic/.test(await text(page, '.seg.modes button[aria-pressed="true"]')));
});

test('reads: old figures look old', async () => {
  const dev = await mockDevice();
  const page = await open(dev);
  const old = () => page.evaluate(() => [Number(getComputedStyle(document.querySelector('.ring-w')).opacity) < 0.5, document.querySelector('.hero').innerText.includes('No readings are coming')]);
  check('reads: fresh at first', (await old()).join() === 'false,false', await old());
  await dev.set('endreadings=1');
  const t0 = Date.now();
  await until(async () => (await old())[0], 6000);
  const took = (Date.now() - t0) / 1000;
  check('reads: greyed out about 3 s after the last reading, with a line that says so', took > 2 && took < 4.5 && (await old()).join() === 'true,true', [took, await old()]);
  await until(async () => !(await old())[0], 8000);
  check('reads: asked for again, and fresh once they come', (await old()).join() === 'false,false', await old());
});

test('clients: five pages', async () => {
  const dev = await mockDevice();
  const pages = [];
  const opens = [0, 0, 0, 0, 0];
  for (let i = 0; i < 5; i++) {
    const page = await (await browser.newContext()).newPage(); // a context each: not "another tab"
    page.on('websocket', () => opens[i]++);
    await page.goto(dev.base + '/');
    pages.push(page);
    await sleep(1200);
  }
  let said = 0;
  const from = opens.slice();
  for (let k = 0; k < 30; k++) {
    for (const p of pages) if (/room for four/.test(await p.locator('#banners').innerText())) said++;
    await sleep(1000);
  }
  const n = opens.map((x, i) => x - from[i]);
  check('clients: with five pages none connects more than 7 times in 30 s (it was 12)', Math.max(...n) <= 7, n);
  check('clients: they say why', said > 10, said);
  await pages[4].close();
  await until(async () => (await Promise.all(pages.slice(0, 4).map(async (p) => (await p.locator('#stop').getAttribute('data-state')) === 'ready' && (await p.locator('#banners').innerText()) === ''))).every(Boolean), 45000);
  const end = await Promise.all(pages.slice(0, 4).map((p) => p.locator('#banners').innerText()));
  check('clients: one closed: the others stay connected and the banner goes', end.every((x) => x === ''), end);
});

test('errors: one notice for one answer', async () => {
  const dev = await mockDevice();
  const page = await open(dev);
  await sleep(1500);
  await dev.set('toperror=resetDenials');
  await page.click('.hs-btn');
  await page.click('.modal button:has-text("Reset to 0")');
  await sleep(800);
  const t = await toasts(page);
  check('errors: a bare no_memory gives one notice', t.filter((x) => /short of memory/.test(x)).length === 1, t);
});

// ---- accessories (Device page) ----

const ACC = '#device-acc';
const accText = async (page) => (await page.locator(ACC).innerText()).replace(/\s*\n\s*/g, ' | ');
const accBtn = (page, name) => page.getByRole('button', { name, exact: true });
// The card follows the state, which comes every 2 s.
const accWait = async (page, re, ms) => {
  for (let i = 0; i < (ms || 6000) / 100; i++) {
    if (re.test(await accText(page))) return true;
    await sleep(100);
  }
  return false;
};
async function accOpen(set) {
  const dev = await mockDevice();
  await dev.set('cfg_bt_on=1' + (set ? '&' + set : ''));
  const page = await open(dev, { hash: '#device' });
  await page.locator(ACC).waitFor({ state: 'visible', timeout: 5000 });
  return { dev, page };
}
const TOY = 'LVS-Hush';

test('accessories: a toy, from Search to Disconnect', async () => {
  const { dev, page } = await accOpen('accwait=2500');
  check('accessories: nothing yet', /Bluetooth toys \| Search \| Nothing connected\. \| Accessory port \| Search \| Nothing connected\./.test(await accText(page)), await accText(page));
  const since = await dev.now();
  await accBtn(page, 'Search: Bluetooth toys').focus();
  await page.keyboard.press('Enter');
  check('accessories: Search becomes Stop, and says so', await accWait(page, /Stop \| Searching\.\.\./) && (await accBtn(page, 'Stop: Bluetooth toys').isEnabled()), await accText(page));
  check('accessories: the button keeps the keyboard', (await page.evaluate(() => document.activeElement.getAttribute('aria-label'))) === 'Stop: Bluetooth toys');
  check('accessories: what was found, each with Connect', await accWait(page, /LVS-Hush \| Connect \| 47L121000 \| Connect/), await accText(page));

  await accBtn(page, 'Connect ' + TOY).click();
  check('accessories: connecting: the row and the line say so', await accWait(page, /Connecting to LVS-Hush\..*STOP on this page works\. \| LVS-Hush \| Connecting\.\.\./, 1500), await accText(page));
  check('accessories: connecting: the other buttons wait', (await page.locator(ACC + ' button:not([disabled])').count()) === 0);
  const t0 = Date.now();
  await page.click('#stop');
  let stopped = false;
  while (!stopped && Date.now() - t0 < 2000) stopped = (await dev.frames(since)).some((f) => 'stop' in f);
  check('accessories: STOP goes out while the device connects', stopped && Date.now() - t0 < 1500, Date.now() - t0);
  check('accessories: connected, with Disconnect', await accWait(page, /Bluetooth toys \| Search \| LVS-Hush \| Connected \| Disconnect \| 47L121000 \| Connect/), await accText(page));

  await dev.set('mode=auto');
  check('accessories: a session: off, with the reason', await accWait(page, /need manual mode with the motor off/) && !(await accBtn(page, 'Connect 47L121000').isEnabled()) && !(await accBtn(page, 'Search: Accessory port').isEnabled()), await accText(page));
  check('accessories: a session: Disconnect works', await accBtn(page, 'Disconnect ' + TOY).isEnabled());
  await accBtn(page, 'Disconnect ' + TOY).click();
  check('accessories: disconnected', await accWait(page, /Bluetooth toys \| Search \| LVS-Hush \| Connect \| 47L121000/), await accText(page));
  const sent = await dev.frames(since);
  check('accessories: the page stopped and started nothing by itself', sent.filter((f) => 'stop' in f).length >= 1 && !sent.some((f) => 'setMotor' in f || 'setMode' in f) && (await dev.state()).mode !== 'MANUAL_CONTROL', (await dev.state()).mode);
  check('accessories: no script errors', !page.errors.length, page.errors);
});

test('accessories: how a connection ends', async () => {
  const { dev, page } = await accOpen('accwait=200');
  await accBtn(page, 'Search: Bluetooth toys').click();
  await accWait(page, /47L121000/);
  for (const [code, words] of [['no_driver', 'No plugin for this device'], ['already_connected', 'Already connected'], ['still_disconnecting', 'Still disconnecting. Try again'], ['phone_slot', 'Bluetooth Remote keeps a connection free: two toys at most'], ['failed', 'Not connected']]) {
    await dev.set('accresult=' + code);
    await accBtn(page, 'Connect ' + TOY).click();
    const ok = await accWait(page, new RegExp(TOY + ' \\| ' + words + ' \\| Connect'));
    check('accessories: ' + code + ' in words', ok && (await page.locator(ACC + ' .warn-text').count()) === 1, await accText(page));
  }
});

test('accessories: the accessory port', async () => {
  const { page } = await accOpen('accwait=1500');
  await accBtn(page, 'Search: Accessory port').click();
  check('accessories: port: searching, and everything waits', await accWait(page, /Accessory port .*Searching\.\.\./) && (await page.locator(ACC + ' button:not([disabled])').count()) === 0, await accText(page));
  await accWait(page, /Mercury 1000/);
  check('accessories: port: a chip nobody knows, in words', /\| Unknown device \(0x3C\) \| Connect/.test(await accText(page)) && (await accBtn(page, 'Connect Unknown device (0x3C)').isEnabled()), await accText(page));
  await accBtn(page, 'Connect Mercury 1000').click();
  check('accessories: port: connected, no Disconnect, how to do it', await accWait(page, /Accessory port \| Search \| Mercury 1000 \| Connected\. To disconnect, press STOP, then unplug it\./) && !(await page.locator(ACC + ' button:has-text("Disconnect")').count()), await accText(page));
});

test('accessories: on a phone the button is beside the name', async () => {
  const dev = await mockDevice();
  await dev.set('cfg_bt_on=1');
  for (const width of [320, 390]) {
    const page = await open(dev, { hash: '#device', vp: { width, height: 800 } });
    await page.locator(ACC).waitFor({ timeout: 5000 });
    if (width === 320) await accBtn(page, 'Search: Bluetooth toys').click();
    await accWait(page, /47L121000/);
    const m = await page.evaluate(() => {
      const li = document.querySelector('#device-acc li');
      li.querySelector('.fname').textContent = 'A very long name of a toy that does not fit on one line';
      const n = li.querySelector('.fname').getBoundingClientRect();
      const b = li.querySelector('button').getBoundingClientRect();
      const s = document.querySelector('#device-acc .row button').getBoundingClientRect();
      return { beside: n.right <= b.left && b.top < n.bottom && b.bottom > n.top, wraps: n.height > 30, right: Math.abs(b.right - s.right) < 2, fits: document.documentElement.scrollWidth <= innerWidth };
    });
    check('accessories: ' + width + ' px: a long name wraps, the button stays at the right', m.beside && m.wraps && m.right && m.fits, m);
  }
});

test('accessories: when they are off', async () => {
  const { dev, page } = await accOpen();
  await dev.set('lock=1');
  check('accessories: locked', await accWait(page, /Locked . unlock on the Device page/) && !(await accBtn(page, 'Search: Bluetooth toys').isEnabled()), await accText(page));
  await dev.set('lock=0');
  await dev.set('cfg_bt_on=0');
  check('accessories: Bluetooth off, and where to turn it on', await accWait(page, /Bluetooth is off\. Turn it on at the device: Networking > Enable Bluetooth\./) && !(await accBtn(page, 'Search: Bluetooth toys').isEnabled()) && (await accBtn(page, 'Search: Accessory port').isEnabled()), await accText(page));
  await dev.set('cfg_bt_on=1');
  await dev.set('btfail=1');
  check('accessories: set on, not running', await accWait(page, /not running\. Restart the device\./), await accText(page));
  await dev.set('btfail=0');
  await dev.set('motor=60');
  check('accessories: the motor on', await accWait(page, /need manual mode with the motor off/), await accText(page));
});

test('accessories: two pages, a reload, a lost connection', async () => {
  const { dev, page } = await accOpen('accwait=6000');
  const other = await open(dev, { hash: '#device' });
  await accBtn(page, 'Search: Bluetooth toys').click();
  check('accessories: the other page shows the search', await accWait(other, /Stop \| Searching/) && await accWait(other, /47L121000/), await accText(other));
  await accBtn(other, 'Stop: Bluetooth toys').click();
  check('accessories: and can end it for both', await accWait(page, /Search \| LVS-Hush/), await accText(page));
  await accBtn(page, 'Connect ' + TOY).click();
  await sleep(300);
  await page.reload();
  check('accessories: reloaded while it connects', await page.locator(ACC).waitFor({ timeout: 5000 }).then(() => accWait(page, /Connecting to LVS-Hush/)), await page.locator(ACC).innerText().catch(() => ''));
  await dev.get('/_mock/down?s=3');
  await sleep(700);
  check('accessories: nothing remembered without a connection', !(await page.locator(ACC).isVisible()));
  check('accessories: back, with what is so now', await page.locator(ACC).waitFor({ timeout: 15000 }).then(() => accWait(page, /LVS-Hush \| Connected \| Disconnect/, 9000)), await page.locator(ACC).innerText().catch(() => ''));
});

// ---- loading ----

test('loading: a page cut off part way', async () => {
  const dev = await mockDevice();
  const html = await fetch(dev.base + '/').then((r) => r.text());
  // As the device's page load that is given up after 2 s: less arrives than was announced.
  const srv = http.createServer((req, res) => {
    res.writeHead(200, { 'content-type': 'text/html; charset=utf-8', 'content-length': Buffer.byteLength(html), connection: 'close' });
    res.write(html.slice(0, Math.round(html.length * 0.7)));
    setTimeout(() => req.socket.end(), 500);
  });
  await new Promise((r) => srv.listen(0, '127.0.0.1', r));
  const page = await (await browser.newContext({ viewport: { width: 390, height: 844 } })).newPage();
  await page.goto('http://127.0.0.1:' + srv.address().port + '/', { waitUntil: 'commit', timeout: 6000 }).catch(() => undefined);
  await sleep(1500);
  const t = await page.evaluate(() => (document.querySelector('#stop') || document.body).textContent);
  check('loading: until the script runs, the STOP button sends you to the device\'s', t === 'Loading: use the STOP button on the device', t);
  srv.close();
});

run(async () => {
  browser = await launch();
  // Words: only the tests with one of them in their name. --part 2/3: every third test, from the second (build.yml).
  let words = process.argv.slice(2);
  let part = 1, parts = 1;
  if (words[0] === '--part') {
    [part, parts] = (words[1] || '').split('/').map(Number);
    if (!(part >= 1 && part <= parts)) throw new Error('--part 1/3, 2/3 or 3/3');
    words = words.slice(2);
  }
  for (const [i, [name, fn]] of tests.entries()) {
    if (i % parts !== part - 1) continue;
    if (words.length && !words.some((w) => name.includes(w))) continue;
    try {
      await fn();
    } catch (e) {
      check(name + ': ran to its end', false, String(e).slice(0, 600));
    }
    for (const c of browser.contexts()) await c.close();
  }
  await browser.close();
});
