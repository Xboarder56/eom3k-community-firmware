// page_test.js: single behaviours of the page, each with a mock device and a browser page of its own.
//
//   node web/ui/tests/page_test.js [word]...   (only the tests whose name has one of the words;
//                                               lib.js: what it needs)
'use strict';

const fs = require('fs');
const path = require('path');
const { UI, sleep, check, mockDevice, launch, run } = require('./lib');

const tests = [];
const test = (name, fn) => tests.push([name, fn]);
let browser = null;

// The page of a mock device, connected. o: vp, scheme, hash, init (a script that runs before it).
async function open(dev, o) {
  o = o || {};
  const ctx = await browser.newContext({ viewport: o.vp || { width: 1100, height: 900 }, colorScheme: o.scheme || 'dark' });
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

run(async () => {
  browser = await launch();
  const words = process.argv.slice(2);
  for (const [name, fn] of tests) {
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
