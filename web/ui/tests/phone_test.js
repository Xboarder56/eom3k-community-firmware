// phone_test.js: the page's layout at phone widths (and that a wide screen keeps its own), against
// the mock device.
//
//   node web/ui/tests/phone_test.js        (lib.js: what it needs)
'use strict';

const { sleep, check, mockDevice, launch, run } = require('./lib');
const mock = (p) => fetch(BASE + p).then((r) => r.json());

let BASE = '';

run(async () => {
  BASE = (await mockDevice()).base;
  const browser = await launch();
  const errors = [];
  async function open(width, height, hash) {
    const phone = width < 600;
    const ctx = await browser.newContext({ viewport: { width, height: height || 844 }, isMobile: phone, hasTouch: phone, deviceScaleFactor: 1 });
    const page = await ctx.newPage();
    page.on('pageerror', (e) => errors.push(String(e)));
    page.go = async (h) => {
      await page.goto(BASE + '/#' + h);
      await page.reload();
      await page.waitForFunction(() => document.querySelector('#stop').dataset.state === 'ready', null, { timeout: 10000 });
      await sleep(1200);
    };
    await page.go(hash || 'live');
    return page;
  }
  const box = (page, sel) => page.locator(sel).first().boundingBox();
  const vis = (page, sel) => page.locator(sel).first().isVisible().catch(() => false);
  const frames = async () => (await mock('/_mock/log')).last || [];

  await mock('/_mock/set?mode=manual&motor=0&denials=0&lock=0&cfg_cal_enabled=1&calrest=3000&fixture=rounds&knobcolor=ff0000&rest=1000');
  for (const w of [360, 390]) {
    const page = await open(w);
    const T = '(' + w + ') ';

    // ---- Live ----
    const infl = await page.locator('.infl').innerText().catch(() => '');
    check(T + 'the inflation line has no caveat', !/no target/.test(infl), infl);

    // ---- the top bar while offline ----
    await mock('/_mock/down?s=6');
    await page.waitForFunction(() => document.querySelector('#stop').dataset.state === 'offline', null, { timeout: 8000 });
    await sleep(300);
    const bar = await page.evaluate(() => {
      const v = (s) => { const e = document.querySelector(s); return !!e && e.offsetWidth > 0; };
      return { conn: v('#conn-pill'), word: v('#conn-pill .c-text'), knob: v('#knob-light'), banner: document.querySelector('#banners').innerText, stop: document.querySelector('#stop').innerText, sw: document.documentElement.scrollWidth };
    });
    check(T + 'offline: the connection says "Offline" in words, the knob dot is not shown', bar.conn && bar.word && !bar.knob, bar);
    check(T + 'offline: the banner does not repeat STOP; the STOP button says it', /Not connected/.test(bar.banner) && !/STOP/.test(bar.banner) && /STOP button on the device/.test(bar.stop), bar);
    const bb = await box(page, '.banner.danger');
    check(T + 'the offline banner is at most 3 lines high', bb && bb.height <= 96, bb);
    check(T + 'no sideways scroll while offline', bar.sw <= w, bar.sw);
    await page.waitForFunction(() => document.querySelector('#stop').dataset.state === 'ready', null, { timeout: 20000 });
    await sleep(1500);
    check(T + 'connected again: the knob light is back, with its word', (await vis(page, '#knob-light')) && (await vis(page, '#knob-light .k-text')));

    // ---- a dialog is a sheet above the dock ----
    await page.click('.hs-btn');
    await sleep(300);
    const m = await box(page, '.modal');
    const dock = await box(page, 'footer.bottom');
    const btns = await page.locator('.modal .actions button').evaluateAll((b) => b.map((x) => { const r = x.getBoundingClientRect(); return [Math.round(r.width), Math.round(r.height)]; }));
    check(T + 'the dialog sits just above the dock, as wide as the screen allows', m && dock && Math.abs(m.y + m.height + 8 - dock.y) <= 2 && m.width >= w - 20, [m, dock && dock.y]);
    check(T + 'its buttons are 48 px high and share the row', btns.length === 2 && btns.every((b) => b[1] >= 48) && btns[0][0] + btns[1][0] >= m.width - 60, btns);
    const stopZ = await page.evaluate(() => { const s = document.querySelector('#stop').getBoundingClientRect(); return document.elementFromPoint(s.left + s.width / 2, s.top + s.height / 2).id; });
    check(T + 'STOP is not covered by the dialog', stopZ === 'stop', stopZ);
    await page.click('.modal .actions button:first-child');

    // ---- Limit Scaling ----
    await page.click('#cal-card > summary');
    await sleep(2600);
    check(T + 'idle: one sentence under the tag', /until you calibrate|works as/.test(await page.locator('#cal-card .body > p').first().innerText()));
    await page.click('#cal-card button.primary');
    await page.waitForFunction(() => /1\/3/.test(document.querySelector('#cal-card').textContent), null, { timeout: 5000 });
    check(T + 'measuring: the summary sentence is not shown', !(await page.locator('#cal-card .body > p').first().isVisible()));
    const heights = new Set();
    const texts = new Set();
    await page.waitForFunction(() => /2\/3/.test(document.querySelector('#cal-card').textContent), null, { timeout: 10000 });
    for (let i = 0; i < 40; i++) {
      const r = await page.evaluate(() => { const p = document.querySelector('.cal-prompt'); return p ? [Math.round(p.getBoundingClientRect().height), p.dataset.prompt] : null; });
      if (r) { heights.add(r[0]); texts.add(r[1]); }
      if (await page.evaluate(() => /3\/3/.test(document.querySelector('#cal-card').textContent))) break;
      await sleep(250);
    }
    check(T + 'the prompt keeps one height through ' + [...texts].join(', '), heights.size === 1 && texts.size >= 2, [[...heights], [...texts]]);
    await page.waitForFunction(() => /3\/3/.test(document.querySelector('#cal-card').textContent), null, { timeout: 30000 });
    await sleep(300);
    const cols = await page.locator('#cal-card .cal-result').evaluateAll((d) => d.map((x) => Math.round(x.querySelector('dd').getBoundingClientRect().left)));
    check(T + 'the result lists share one label column', cols.length === 2 && cols[0] === cols[1], cols);
    check(T + 'result: the summary sentence is not shown', !(await page.locator('#cal-card .body > p').first().isVisible()));
    await page.click('#cal-card button:has-text("Discard")');
    await sleep(600);

    // ---- Settings ----
    await page.go('settings');
    await page.click('.levels .seg button:has-text("Basic")');
    const num = page.locator('#p-settings [data-key="motor_max_speed"] input[type="number"]').first();
    const old = await num.inputValue();
    await num.fill(String(Number(old) + 1));
    await num.dispatchEvent('change');
    await sleep(200);
    const dot = await page.locator('#p-settings .field.dirty .name').first().evaluate((e) => { const s = getComputedStyle(e, '::before'); return [parseFloat(s.width), parseFloat(s.marginRight), s.content]; });
    check(T + 'the changed-setting dot is drawn, with a gap before the name', dot[0] >= 6 && dot[1] >= 5, dot);
    await page.click('#savebar button:has-text("Discard")');
    // The help is behind a "?" after the setting's name: a popover, not a line on the page.
    const f0 = page.locator('#p-settings details.group[open] .field').first();
    const q = f0.locator('.info-btn');
    const hit = await q.evaluate((e) => { const r = e.getBoundingClientRect(); const g = getComputedStyle(e, '::before'); return [r.width, r.height, r.width - parseFloat(g.left) - parseFloat(g.right), r.height - parseFloat(g.top) - parseFloat(g.bottom)]; });
    check(T + 'the "?" is 22 px under a finger, its target 44 px', hit[0] === 22 && hit[1] === 22 && hit[2] >= 44 && hit[3] >= 44, hit);
    check(T + 'no help on the page before it is asked for', (await page.locator('.tip').count()) === 0 && (await q.getAttribute('aria-expanded')) === 'false');
    // Every "?" of the open menus: its popover whole on the screen, clear of the top bar and the dock.
    const tips = await page.evaluate(async () => {
      const out = { n: 0, off: [], text: '' };
      const top = document.querySelector('.top').getBoundingClientRect().bottom;
      for (const b of document.querySelectorAll('#p-settings details.group[open] > .body > .part .info-btn')) {
        b.scrollIntoView({ block: 'center' });
        b.click();
        const t = document.querySelector('.tip');
        if (!t) { out.off.push('none'); continue; }
        const r = t.getBoundingClientRect();
        const dock = document.querySelector('.bottom').getBoundingClientRect().top;
        out.n++;
        if (!out.text) out.text = t.textContent;
        if (r.left < 0 || r.right > document.documentElement.clientWidth || r.top < top || r.bottom > dock) out.off.push([b.getAttribute('aria-label'), Math.round(r.left), Math.round(r.right), Math.round(r.top), Math.round(r.bottom)]);
        b.click();
      }
      out.sw = document.documentElement.scrollWidth;
      out.left = document.querySelectorAll('.tip').length;
      return out;
    });
    check(T + 'every popover is whole on the screen, clear of the top bar and the dock', tips.n >= 8 && tips.off.length === 0 && tips.sw <= w && tips.left === 0, tips);
    check(T + 'the popover has the help, the key and the default', /default/.test(tips.text) && /_/.test(tips.text) && tips.text.length > 40, tips.text);
    // At the foot of the screen it opens above its button.
    const flip = await page.evaluate(() => {
      const bs = Array.from(document.querySelectorAll('#p-settings details.group[open] > .body > .part .info-btn'));
      const b = bs[bs.length - 1];
      const dock = document.querySelector('.bottom').getBoundingClientRect().top;
      scrollBy(0, b.getBoundingClientRect().bottom - dock + 12);
      b.click();
      const r = document.querySelector('.tip').getBoundingClientRect();
      const br = b.getBoundingClientRect();
      const res = [Math.round(r.bottom), Math.round(br.top), Math.round(dock)];
      document.body.click();
      return res.concat(document.querySelectorAll('.tip').length);
    });
    check(T + 'no room under it: the popover opens above, and a tap elsewhere shuts it', flip[0] <= flip[1] && flip[0] <= flip[2] && flip[3] === 0, flip);
    await page.evaluate(() => scrollTo(0, 0));
    await f0.locator('label.name').click();
    check(T + 'a tap on a setting\'s name goes to its field', await f0.evaluate((f) => document.activeElement === f.querySelector('input, select')));

    // ---- Plugins ----
    await page.go('plugins');
    await page.click('#p-plugins details.pcfg:last-of-type summary');
    const pl = await page.evaluate(() => {
      const d = document.querySelector('#p-plugins details.pcfg:last-of-type');
      const r = (e) => e.getBoundingClientRect();
      const [name, ver] = d.querySelector('summary').children;
      return { tables: document.querySelectorAll('#p-plugins table').length, row: r(d.querySelector('summary')).height, oneLine: Math.abs(r(name).bottom - r(ver).bottom) < 6 && r(ver).left > r(name).right, btn: [r(d.querySelector('button.danger')).width, r(d.querySelector('button.danger')).height] };
    });
    check(T + 'plugins as folds: no table, the version after the name, the row and Remove 44 px', pl.tables === 0 && pl.oneLine && pl.row >= 44 && pl.btn[1] >= 44, pl);
    await page.click('#p-plugins details.pcfg:last-of-type summary');
    // Two folds now (Install's, and the settings' at their end): each one short line.
    const intro = await page.locator('#p-plugins details.fhelp').evaluateAll((d) => d.map((x) => x.getBoundingClientRect().height));
    check(T + 'the notes on Plugins are short folds, not paragraphs', intro.length === 2 && intro.every((x) => x > 0 && x <= 60), intro);
    await page.click('#p-plugins details.pcfg summary');
    await sleep(900);
    const wide = await page.locator('#p-plugins .field.wide').first().evaluate((f) => { const a = f.querySelector('.name').getBoundingClientRect(); const b = f.querySelector('input').getBoundingClientRect(); return { name: [a.left, a.right, a.top, a.bottom], input: [b.left, b.right, b.top, b.bottom], clip: f.querySelector('.name').scrollWidth > f.querySelector('.name').clientWidth + 1 }; });
    check(T + 'a text setting: the name is whole and clear of its box', !wide.clip && (wide.name[1] <= wide.input[0] || wide.name[3] <= wide.input[2]), wide);

    // ---- Recordings ----
    await page.go('recordings');
    check(T + 'not recording: no Marks', !(await vis(page, '.marks')) && !/Marks/.test(await page.locator('#p-recordings .card').first().innerText()));
    const names = await page.locator('#p-recordings ul.files li').evaluateAll((li) => li.map((x) => { const f = x.querySelector('.fname'); const b = x.querySelector('button'); return [Math.round(f.getBoundingClientRect().height), Math.round(x.getBoundingClientRect().height), b ? Math.round(b.getBoundingClientRect().top - f.getBoundingClientRect().bottom) : 0]; }));
    check(T + 'every recording name on one line, its buttons under it', names.length >= 3 && names.every((h) => h[0] <= 26 && h[2] >= 0) && names.every((h) => h[1] <= 90), names);
    await page.click('button:has-text("Start recording")');
    await sleep(1800);
    const marks = await page.locator('.marks button').evaluateAll((b) => b.map((x) => { const r = x.getBoundingClientRect(); return [Math.round(r.left), Math.round(r.top), Math.round(r.width), Math.round(r.height), x.disabled]; }));
    const rows = new Set(marks.map((m2) => m2[1]));
    check(T + 'recording: nine marks in a 3 x 3 pad, each 44 px or more, enabled', marks.length === 9 && rows.size === 3 && marks.every((m2) => m2[2] >= 44 && m2[3] >= 44 && !m2[4]), marks);
    await mock('/_mock/reset_log');
    await page.click('.marks button:nth-child(4)');
    await sleep(500);
    check(T + 'marks: a tap still sends mark 4', (await frames()).some((f) => f.mark && f.mark.id === 4), await frames());
    await page.click('button:has-text("Stop recording")');
    await sleep(2500);
    check(T + 'stopped: Marks gone again', !(await vis(page, '.marks')));
    await page.locator('#p-recordings ul.files li', { hasText: 'fixture-rounds' }).locator('button:has-text("Chart")').click();
    await page.waitForSelector('#p-recordings canvas.lanes', { timeout: 20000 });
    await sleep(1200);
    const card = page.locator('#p-recordings canvas.lanes').locator('xpath=ancestor::div[contains(@class,"card")]');
    const above = await card.evaluate((c) => {
      const cv = c.querySelector('canvas').getBoundingClientRect();
      const out = [];
      for (const el of c.querySelectorAll('p, summary, details')) {
        const r = el.getBoundingClientRect();
        if (r.height && r.bottom <= cv.top + 1) out.push(el.textContent.slice(0, 40));
      }
      return out;
    });
    check(T + 'no prose above the recording chart', above.length === 0, above);
    check(T + 'no readout line before a moment is chosen', !(await vis(page, '#p-recordings .readout')) && !/Tap or hover/.test(await card.evaluate((c) => Array.from(c.children).filter((x) => x.tagName !== 'DETAILS').map((x) => x.innerText).join(' '))));
    const how = await card.locator('details.howto').evaluate((d) => ({ open: d.open, top: d.getBoundingClientRect().top, cv: d.parentNode.querySelector('canvas').getBoundingClientRect().bottom, text: d.textContent }));
    check(T + '"How to read this chart" is folded, under the chart, and says how to read a moment', !how.open && how.top > how.cv && /red limit/.test(how.text) && /Tap or hover/.test(how.text), how);
    await card.locator('canvas').scrollIntoViewIfNeeded();
    const cv = await card.locator('canvas').boundingBox();
    await page.touchscreen.tap(cv.x + cv.width * 0.5, cv.y + cv.height * 0.3);
    await sleep(400);
    const ro = await card.locator('.readout').boundingBox();
    const cv2 = await card.locator('canvas').boundingBox();
    check(T + 'a tapped moment is read out under the chart', ro && ro.y >= cv2.y + cv2.height - 1 && /Arousal/.test(await card.locator('.readout').innerText()), [ro, cv2]);
    const lab = await card.locator('canvas').evaluate((c) => c.clientWidth);
    check(T + 'chart canvas is the compact one here (12 px text)', lab < 520, lab);

    // ---- Device ----
    await page.go('device');
    await sleep(600);
    // Diagnostics is a fold now (shut by default): opened to measure its list.
    const dg = await page.evaluate(() => { const d = Array.from(document.querySelectorAll('#p-device details.group')).find((c) => /^Diagnostics/.test(c.textContent)); const was = d.open; d.open = true; return was; });
    check(T + 'Device: Diagnostics is folded until asked for', dg === false, dg);
    const dev = await page.evaluate(() => {
      const dds = Array.from(document.querySelectorAll('#p-device dl.kv dd'));
      const clock = Array.from(document.querySelectorAll('#p-device .card')).find((c) => /^Clock/.test(c.textContent));
      const diag = Array.from(document.querySelectorAll('#p-device details.group')).find((c) => /^Diagnostics/.test(c.textContent)).querySelector('dl');
      return { dash: dds.filter((d) => d.textContent.trim() === '-').length, clock: clock.innerText, dtw: diag.querySelector('dt').getBoundingClientRect().width / diag.getBoundingClientRect().width, sw: document.documentElement.scrollWidth };
    });
    check(T + 'clock not set: "not set", no "Set by", no "-"', /Device time\s+not set\n/.test(dev.clock) && !/Set by/.test(dev.clock) && dev.dash === 0, dev);
    check(T + 'the label column is at most 55% of a list', dev.dtw <= 0.56, dev.dtw);
    check(T + 'no sideways scroll on Device', dev.sw <= w, dev.sw);
    await page.context().close();
  }

  // ---- wide screens: the phone rules do not reach them ----
  for (const w of [768, 1200]) {
    const page = await open(w, w === 768 ? 1024 : 820, 'plugins');
    const T = '(' + w + ') ';
    const pl = await page.evaluate(() => ({ folds: document.querySelectorAll('#p-plugins details.pcfg').length, first: document.querySelector('#p-plugins').firstElementChild.nextElementSibling.querySelector('h2').textContent, line: getComputedStyle(document.querySelector('#store')).borderTopWidth }));
    check(T + 'plugins: a fold each, first on the page, a line between them and Browse plugins', pl.folds === 2 && pl.first === 'Installed' && pl.line === '1px', pl);
    await page.go('live');
    await page.click('.hs-btn');
    await sleep(300);
    const m = await box(page, '.modal');
    const vp = page.viewportSize();
    check(T + 'a dialog is still a centred box, 460 px at most', m && m.width <= 460 && Math.abs(m.x + m.width / 2 - (vp.width + (w >= 900 ? 84 : 0) * 0) / 2) < 60 && m.y > 100, m);
    await page.click('.modal .actions button:first-child');
    check(T + 'the knob light keeps its word', await vis(page, '#knob-light .k-text'));
    await page.go('recordings');
    const li = await page.locator('#p-recordings ul.files li').first().evaluate((x) => [Math.round(x.getBoundingClientRect().height), getComputedStyle(x).flexWrap]);
    check(T + 'recordings are still one line each', li[0] <= 64 && li[1] === 'nowrap', li);
    await page.locator('#p-recordings ul.files li', { hasText: 'fixture-rounds' }).locator('button:has-text("Chart")').click();
    await page.waitForSelector('#p-recordings canvas.lanes', { timeout: 20000 });
    await sleep(800);
    const sw = await page.evaluate(() => [document.documentElement.scrollWidth, innerWidth]);
    check(T + 'no sideways scroll with a chart open', sw[0] <= sw[1], sw);
    await page.context().close();
  }
  check('no page errors', errors.length === 0, errors);
  await mock('/_mock/set?mode=manual&motor=0&denials=0&lock=0&cfg_cal_enabled=0');
  await browser.close();
});
