// live_test.js: the page on a phone and on wide screens, against the mock device: mostly Live (mode,
// motor, Orgasm, STOP, the lock, sessions), then Settings and the theme.
//
//   node web/ui/tests/live_test.js        (lib.js: what it needs)
'use strict';

const { sleep, check, mockDevice, launch, run } = require('./lib');
const mock = (p) => fetch(BASE + p).then((r) => r.json());
// The frames the mock got since `mark` (a count of frames), as [{cmd: arg}].
async function frames(since) {
  const log = await mock('/_mock/log');
  return (log.last || log.frames || []).filter((f) => f._t > since);
}
const has = (fr, cmd, arg) => fr.some((f) => cmd in f && (arg === undefined || JSON.stringify(f[cmd]) === JSON.stringify(arg)));
const count = (fr, cmd) => fr.filter((f) => cmd in f).length;
const now = async () => (await mock('/_mock/state')).now;

async function open(browser, vp, touch) {
  const ctx = await browser.newContext({ viewport: vp, deviceScaleFactor: 1, isMobile: !!touch, hasTouch: !!touch });
  const page = await ctx.newPage();
  page.errors = [];
  page.on('pageerror', (e) => page.errors.push(String(e)));
  page.on('console', (m) => m.type() === 'error' && page.errors.push(m.text()));
  await page.goto(BASE + '/');
  await page.waitForFunction(() => document.querySelector('#stop').dataset.state === 'ready', null, { timeout: 10000 });
  await sleep(1500);
  return page;
}
const dialogOpen = (page) => page.locator('.modal').count().then((c) => c > 0);
const toasts = (page) => page.locator('.toast').allTextContents();

let BASE = '';

run(async () => {
  BASE = (await mockDevice()).base;
  const browser = await launch();
  await mock('/_mock/set?mode=manual&motor=0&denials=0&lock=0&race=0&retake=0&nostateplugins=0&cfg_motor_max_speed=128&button=1');
  const page = await open(browser, { width: 390, height: 844 });
  const st = async () => mock('/_mock/state');

  // ---- structure ----
  const tabs = await page.locator('#nav a').evaluateAll((a) => a.map((x) => x.dataset.page));
  check('five tabs, no Control', JSON.stringify(tabs) === JSON.stringify(['live', 'settings', 'recordings', 'plugins', 'device']), tabs);
  check('tab labels all shown on a phone', await page.locator('#nav a').evaluateAll((a) => a.every((x) => Array.from(x.querySelectorAll('span:not(.tbadge)')).some((s) => s.offsetWidth > 0))));
  const small = await page.evaluate(() => {
    const bad = [];
    for (const el of document.querySelectorAll('#p-live button, #p-live input, #p-live select, #p-live summary, #nav a, #stop')) {
      const r = el.getBoundingClientRect();
      if (!r.width || !r.height) continue;
      if (el.type === 'checkbox' && !el.classList.contains('switch')) continue;
      if (r.width < 43.5 || r.height < 43.5) bad.push(el.tagName + '.' + el.className + ' ' + Math.round(r.width) + 'x' + Math.round(r.height) + ' ' + (el.textContent || '').slice(0, 20));
    }
    return bad;
  });
  check('every control on Live is at least 44 px', small.length === 0, small);
  // The mock loads two plugins since 2.1.3 (smart-lock and sensitivity-per-denial): 2, both named.
  check('plugins tab badge shows 2', (await page.locator('#nav a[data-page="plugins"] .tbadge').textContent()) === '2');
  check('plugins tab names them', (await page.locator('#nav a[data-page="plugins"]').getAttribute('aria-label')) === 'Plugins: smart-lock, sensitivity-per-denial');

  // ---- the card at rest (manual, no session) ----
  const txt = (sel) => page.locator(sel).innerText();
  const box = (sel) => page.locator(sel).boundingBox();
  const cell = async (label) => (await page.locator('.hero-s .hs', { hasText: label }).innerText()).split('\n').map((x) => x.trim()).filter(Boolean);
  check('no mode tag in the card', (await page.locator('.hero .tag').count()) === 0);
  check('Manual pressed, nothing under it', (await txt('.seg.modes button[aria-pressed="true"]')) === 'Manual');
  check('no session: Round is "-" alone', JSON.stringify(await cell('Round')) === '["Round","-"]', await cell('Round'));
  check('no denial yet: Last denial is "-" alone', JSON.stringify(await cell('Last denial')) === '["Last denial","-"]', await cell('Last denial'));
  check('no session time shown', (await txt('.hero .sess')) === '');
  check('peak: no tick without a session', await page.locator('.ring-p').evaluate((e) => e.style.display === 'none'));
  check('no help line at the chart', !/Tap or hover/.test(await txt('#p-live')) && !(await page.locator('#p-live .readout').isVisible()));
  check('the knob light says what it is', (await txt('#knob-light')).trim() === 'Knob' && /light of the knob/.test(await page.locator('#knob-light').getAttribute('title')));
  // the ring's texts stay inside the stroke, with room.
  const ringClear = (pg) => pg.evaluate(() => {
    const ring = document.querySelector('.ring').getBoundingClientRect();
    const cx = ring.left + ring.width / 2;
    const cy = ring.top + ring.height / 2;
    const sw = parseFloat(getComputedStyle(document.querySelector('.ring-t')).strokeWidth);
    const inner = ((50 - sw / 2) / 120) * ring.width;
    let worst = 1e9;
    for (const sel of ['.ring .big span', '.ring .of']) {
      const el = document.querySelector(sel);
      const range = document.createRange();
      range.selectNodeContents(el);
      const r = range.getBoundingClientRect();
      // The glyphs, not the line: digits and "limit" are about 0.75 of the font size tall,
      // in the middle of the line's box.
      const gh = parseFloat(getComputedStyle(el).fontSize) * 0.75;
      const top = (r.top + r.bottom) / 2 - gh / 2;
      for (const [x, y] of [[r.left, top], [r.right, top], [r.left, top + gh], [r.right, top + gh]]) worst = Math.min(worst, inner - Math.hypot(x - cx, y - cy));
    }
    return Math.round(worst * 10) / 10;
  });
  let clear = await ringClear(page);
  check('ring texts at least 4 px inside the stroke (phone)', clear >= 4, clear);

  // ---- mode and motor ----
  let t = await now();
  const atManual = await box('.orgasm');
  check('speed row shown in manual', await page.locator('.lc-motor').isVisible());
  await page.click('.seg.modes button:has-text("Automatic")');
  await sleep(1200);
  check('Automatic sends setMode automatic', has(await frames(t), 'setMode', 'automatic'));
  check('no speed row in automatic', !(await page.locator('.lc-motor').isVisible()) && !(await page.locator('.lc-row input').isVisible()));
  check('the switch says what Automatic is doing', /^Automatic\n(running|resuming)$/.test(await txt('.seg.modes button[aria-pressed="true"]')), await txt('.seg.modes button[aria-pressed="true"]'));
  const atAuto = await box('.orgasm');
  const seg = await box('.seg.modes');
  check('Orgasm does not move with the mode (phone)', atAuto.y === atManual.y && atAuto.x === atManual.x, [atManual.y, atAuto.y]);
  check('Orgasm as wide as the switch (phone)', Math.abs(atAuto.x - seg.x) < 1 && Math.abs(atAuto.width - seg.width) < 1, [atAuto, seg]);
  // the round and the session on one clock; one stops figure, no caveat.
  await sleep(2200);
  {
    const secs = (x) => { const m = /(\d+):(\d\d)/.exec(x); return m ? Number(m[1]) * 60 + Number(m[2]) : -1; };
    let bad = null;
    let seen = 0;
    for (let i = 0; i < 25; i++) {
      const [a, b] = await page.evaluate(() => [document.querySelector('.hero .sess').textContent, document.querySelector('.hero-s .hs:nth-child(2) .stat-s').textContent]);
      if (secs(b) >= 0) seen++;
      if (secs(b) > secs(a)) bad = [a, b];
      await sleep(97);
    }
    check('the round is never longer than the session (25 looks)', !bad && seen > 0, bad);
    check('session seen from its start: no "+"', /^Session \d+:\d\d$/.test(await txt('.hero .sess')), await txt('.hero .sess'));
    const live = await txt('#p-live .hero');
    check('one denials figure, no caveat line', !/Session denials|Counted since|Highest arousal/.test(live) && (live.match(/Denials/g) || []).length === 1, live);
    check('named as on the device: Denials, Last denial; no "Stops" or "Last stop"', !/Stops|Last stop/.test(live) && /Last denial/.test(live) && (await page.locator('.hs-btn').getAttribute('aria-label')) === 'Denials: reset the count', live);
    check('peak: a tick on the ring, its figure in the tooltip', (await page.locator('.ring-p').evaluate((e) => e.style.display !== 'none' && /^rotate\(/.test(e.getAttribute('transform')))) && /^Highest this session: \d+$/.test(await page.locator('.ring').getAttribute('title')), await page.locator('.ring').getAttribute('title'));
    check('Round is the device count + 1', JSON.stringify((await cell('Round')).slice(0, 2)) === JSON.stringify(['Round', String((await st()).denials + 1)]), await cell('Round'));
  }
  // A stop: the cooldown is said in the switch, the last stop is timed.
  await mock('/_mock/set?cfg_cooldown_delay_ms=9000&cfg_sensitivity_threshold=40');
  await page.waitForFunction(() => /cooldown/.test(document.querySelector('.seg.modes').textContent), null, { timeout: 15000 }).catch(() => undefined);
  await sleep(400);
  check('cooldown and its time left in the switch', /^Automatic\ncooldown \d+ s$/.test(await txt('.seg.modes button[aria-pressed="true"]')), await txt('.seg.modes button[aria-pressed="true"]'));
  check('the mode in cooldown is marked', (await page.locator('.seg.modes button[aria-pressed="true"]').getAttribute('data-st')) === 'cool');
  check('Last denial timed, "ago"', /^\["Last denial","\d+:\d\d","ago"\]$/.test(JSON.stringify(await cell('Last denial'))), await cell('Last denial'));
  check('Round says cooldown', (await cell('Round'))[2] === 'cooldown', await cell('Round'));
  await mock('/_mock/set?cfg_cooldown_delay_ms=1000&cfg_sensitivity_threshold=600&denials=0');
  // a moment chosen on the chart is read out under it.
  {
    const c = await box('canvas.live');
    await page.mouse.move(c.x + c.width - 30, c.y + 60);
    await sleep(300);
    const r = await box('#p-live .readout');
    check('a chosen moment is read out, under the chart', !!r && r.y >= c.y + c.height - 1 && /Arousal/.test(await txt('#p-live .readout')), r);
    await page.mouse.move(5, 5);
  }
  await page.click('.seg.modes button:has-text("Manual")');
  await sleep(600);
  check('Manual: mode manual', (await st()).mode === 'MANUAL_CONTROL');
  check('speed row back in manual', await page.locator('.lc-row input').isEnabled() && await page.locator('.lc-motor').isVisible());
  await mock('/_mock/set?motor=0');
  await sleep(1800);
  t = await now();
  await page.click('.lc-row .step:has-text("+")');
  await page.click('.lc-row .step:has-text("+")');
  await sleep(600);
  check('+ twice: motor 10', (await st()).motor === 10, (await st()).motor);
  await page.click('.lc-row .step >> nth=0');
  await sleep(500);
  check('- once: motor 5', (await st()).motor === 5, (await st()).motor);

  // ---- Orgasm: one click ----
  check('Orgasm: a short label and its target, no "hold"', (await txt('.orgasm')) === 'Orgasm\nmotor to 128 (50%)', await txt('.orgasm'));
  check('Orgasm: its label for a screen reader', (await page.locator('.orgasm').getAttribute('aria-label')) === 'Orgasm: Manual, motor to 128 (50%)', await page.locator('.orgasm').getAttribute('aria-label'));
  check('no hold code left (no .holding fill rule)', await page.evaluate(() => !Array.from(document.styleSheets).some((sh) => Array.from(sh.cssRules).some((r) => /holding/.test(r.cssText)))));
  await mock('/_mock/set?mode=auto');
  await sleep(1200);
  t = await now();
  await page.click('.orgasm');
  await sleep(1500);
  let fr = await frames(t);
  check('one click sends setMotor 128, once', count(fr, 'setMotor') === 1 && has(fr, 'setMotor', 128), fr.filter((f) => 'setMotor' in f));
  check('no setMode, no dialog', !has(fr, 'setMode') && !(await dialogOpen(page)));
  let s = await st();
  check('device: manual at 128', s.mode === 'MANUAL_CONTROL' && s.motor === 128, [s.mode, s.motor]);
  check('page: Manual pressed, slider at 128', (await txt('.seg.modes button[aria-pressed="true"]')) === 'Manual' && (await page.locator('.lc-row input').inputValue()) === '128');
  // A double click is one press.
  await mock('/_mock/set?mode=auto');
  await sleep(1500);
  t = await now();
  await page.dblclick('.orgasm');
  await sleep(1500);
  fr = await frames(t);
  check('a double click sends setMotor once', count(fr, 'setMotor') === 1 && has(fr, 'setMotor', 128), fr.filter((f) => 'setMotor' in f));
  // Two clicks 0.4 s apart: still one press.
  await mock('/_mock/set?motor=0');
  await sleep(1500);
  t = await now();
  await page.click('.orgasm');
  await sleep(400);
  await page.click('.orgasm');
  await sleep(1200);
  check('two clicks 0.4 s apart send once', count(await frames(t), 'setMotor') === 1, count(await frames(t), 'setMotor'));
  // Enter, and Enter held down (key repeat): once.
  await mock('/_mock/set?motor=0');
  await sleep(1500);
  t = await now();
  await page.locator('.orgasm').focus();
  await page.keyboard.press('Enter');
  await sleep(700);
  check('Enter sends setMotor 128 at once, no dialog', count(await frames(t), 'setMotor') === 1 && (await st()).motor === 128 && !(await dialogOpen(page)), count(await frames(t), 'setMotor'));
  await mock('/_mock/set?motor=0');
  await sleep(1500);
  t = await now();
  await page.locator('.orgasm').focus();
  for (let i = 0; i < 40; i++) {
    await page.keyboard.down('Enter');
    await sleep(40);
  }
  await page.keyboard.up('Enter');
  await sleep(800);
  check('Enter held down for 1.6 s (repeats) sends once', count(await frames(t), 'setMotor') === 1, count(await frames(t), 'setMotor'));
  await mock('/_mock/set?motor=0');
  await sleep(1500);
  // Space too.
  t = await now();
  await page.locator('.orgasm').focus();
  await page.keyboard.press('Space');
  await sleep(700);
  check('Space sends setMotor 128 once', count(await frames(t), 'setMotor') === 1 && has(await frames(t), 'setMotor', 128), count(await frames(t), 'setMotor'));
  await page.locator('.orgasm').blur();

  // Motor Max Speed 0 means 255; a changed limit is followed.
  await mock('/_mock/set?cfg_motor_max_speed=200&motor=0');
  // getState every 5 s, checked on a 1 s tick: up to 6 s.
  await sleep(6800);
  check('follows Motor Max Speed changed on the device (getState)', /motor to 200 \(78%\)/.test(await page.locator('.orgasm').textContent()), await page.locator('.orgasm').textContent());
  await mock('/_mock/set?cfg_motor_max_speed=0');
  await sleep(5500);
  check('Motor Max Speed 0: 255', /motor to 255 \(100%\)/.test(await page.locator('.orgasm').textContent()), await page.locator('.orgasm').textContent());
  await mock('/_mock/set?cfg_motor_max_speed=128');
  await sleep(5500);

  // The device's own STOP button after Orgasm (manual, motor 0, no hold): the check after Orgasm
  // never sends the speed again; three of them in a row, none undone.
  for (const at of [[300], [300, 1000, 1800]]) {
    await mock('/_mock/set?mode=auto&motor=0');
    await sleep(1500);
    await page.click('.orgasm');
    let t0 = 0;
    let done = 0;
    for (const ms of at) {
      await sleep(ms - done);
      done = ms;
      await mock('/_mock/set?mode=manual&motor=0');
      if (!t0) t0 = await now();
    }
    await sleep(3000);
    fr = await frames(t0);
    s = await st();
    check('device STOP ' + at.join(', ') + ' ms after Orgasm: motor stays 0, no setMotor after it', s.motor === 0 && count(fr, 'setMotor') === 0, [s.motor, fr.map((f) => Object.keys(f)[0])]);
    await sleep(1200);
  }
  // STOP just after Orgasm: STOP wins, and the check after Orgasm sends nothing more.
  await mock('/_mock/set?mode=auto&motor=0');
  await sleep(1500);
  t = await now();
  await page.click('.orgasm');
  await sleep(150);
  await page.evaluate(() => document.querySelector('#stop').dispatchEvent(new PointerEvent('pointerdown', { button: 0, pointerType: 'touch', bubbles: true })));
  await sleep(1500);
  fr = await frames(t);
  s = await st();
  check('STOP just after Orgasm: stop sent, one setMotor, no resend', has(fr, 'stop') && count(fr, 'setMotor') === 1, fr.map((f) => Object.keys(f)[0]));
  check('device stopped and held', s.mode === 'MANUAL_CONTROL' && s.motor === 0 && s.stopLatched === true, [s.mode, s.motor, s.stopLatched]);
  if (await dialogOpen(page)) await page.keyboard.press('Escape');
  check('the note says the stop holds', /Stopped, and held/.test(await page.locator('.lc-note').textContent()));
  check('the switch says so too', (await txt('.seg.modes button[aria-pressed="true"]')) === 'Manual\nstopped, held', await txt('.seg.modes button[aria-pressed="true"]'));
  await sleep(3000);
  // Orgasm after STOP ends the hold (a deliberate action).
  t = await now();
  await page.click('.orgasm');
  await sleep(1200);
  s = await st();
  check('Orgasm after STOP: runs at 128, hold ended', s.motor === 128 && s.stopLatched === false, [s.motor, s.stopLatched]);
  check('no stop resent after Orgasm', !has(await frames(t), 'stop'));
  await sleep(1500);
  check('STOP button back to ready', (await page.locator('#stop').getAttribute('data-state')) === 'ready', await page.locator('#stop').getAttribute('data-state'));
  // A speed set from the page within 0.9 s of a STOP ends the hold: the label says so, then
  // returns to STOP by itself (it used to stay).
  {
    await page.evaluate(() => document.querySelector('#stop').dispatchEvent(new PointerEvent('pointerdown', { button: 0, pointerType: 'touch', bubbles: true })));
    await sleep(350);
    const t0 = await now();
    await page.click('.lc-row .step:has-text("+")');
    let ended = false;
    for (let i = 0; i < 20 && !ended; i++) {
      await sleep(100);
      ended = (await page.locator('#stop').getAttribute('data-state')) === 'ended';
    }
    check('STOP label: "hold ended" shown after a speed set just after STOP', ended, await page.locator('#stop').getAttribute('data-state'));
    await sleep(4600);
    check('STOP label: back to STOP within 5 s', (await page.locator('#stop').getAttribute('data-state')) === 'ready', await page.locator('#stop').getAttribute('data-state'));
    check('STOP label: nothing more was sent for it', !has(await frames(t0), 'stop') && count(await frames(t0), 'setMotor') === 1, (await frames(t0)).map((f) => Object.keys(f)[0]));
    await mock('/_mock/set?motor=0');
    await sleep(1800);
  }
  // A speed of 0 just after STOP does not end the hold: the label still goes back to STOP (it
  // used to stay on STOPPED until the next STOP).
  {
    await page.evaluate(() => document.querySelector('#stop').dispatchEvent(new PointerEvent('pointerdown', { button: 0, pointerType: 'touch', bubbles: true })));
    await sleep(300);
    const t0 = await now();
    await page.click('.lc-row .step:has-text("−")');
    await sleep(900);
    const mid = await page.locator('#stop').getAttribute('data-state');
    check('STOP label: STOPPED after STOP then speed 0', mid === 'stopped', mid);
    await sleep(3200);
    check('STOP label: back to STOP within 4.5 s after speed 0', (await page.locator('#stop').getAttribute('data-state')) === 'ready', await page.locator('#stop').getAttribute('data-state'));
    const f0 = await frames(t0);
    check('STOP label (speed 0): hold kept, nothing more sent for the stop', (await st()).stopLatched === true && !has(f0, 'stop') && count(f0, 'setMotor') === 1 && has(f0, 'setMotor', 0), f0.map((f) => JSON.stringify(f)));
    await mock('/_mock/set?button=1');
    await sleep(1500);
  }

  // The automatic step that writes its speed just after: sent once more.
  await mock('/_mock/set?mode=auto&race=1');
  await sleep(2500);
  t = await now();
  await page.click('.orgasm');
  await sleep(2500);
  fr = await frames(t);
  s = await st();
  check('race: setMotor sent twice, motor ends at 128', count(fr, 'setMotor') === 2 && s.motor === 128 && s.mode === 'MANUAL_CONTROL', [count(fr, 'setMotor'), s.motor]);
  await mock('/_mock/set?race=0');

  // A plugin that takes the motor back: said, not fought.
  await mock('/_mock/set?mode=plugin&retake=1');
  await sleep(1200);
  await sleep(4200);
  check('the switch shows Plugin and names it', (await txt('.seg-on')) === 'Plugin\nsmart-lock', await txt('.seg-on'));
  check('no speed row while a plugin has the motor', !(await page.locator('.lc-motor').isVisible()));
  check('badge marks plugin control', (await page.locator('.tbadge').getAttribute('data-on')) === 'true');
  check('note: a plugin has control', /A plugin has control/.test(await page.locator('.lc-note').textContent()));
  t = await now();
  await page.click('.orgasm');
  await sleep(2600);
  fr = await frames(t);
  check('retake: one setMotor only', count(fr, 'setMotor') === 1, count(fr, 'setMotor'));
  check('retake: the page says so', (await toasts(page)).some((x) => /plugin took the motor back/.test(x)), await toasts(page));
  await mock('/_mock/set?retake=0&mode=manual&motor=0');
  await sleep(600);
  check('Plugin segment hidden again', !(await page.locator('.seg-on').isVisible()));

  // A refusal (firmware update running).
  await mock('/_mock/set?fail_next=busy');
  await sleep(1100);
  await page.click('.orgasm');
  await sleep(700);
  check('update running: refusal shown', (await toasts(page)).some((x) => /Orgasm: A firmware update is running/.test(x)), await toasts(page));
  check('motor still off', (await st()).motor === 0);

  // ---- denials ----
  await mock('/_mock/set?denials=7');
  await sleep(400);
  check('Denials shows the device count', (await page.locator('.hs-btn .hs-v').textContent()) === '7');
  t = await now();
  await page.click('.hs-btn');
  await sleep(200);
  check('reset asks first, with the count', /Reset the denial count\?/.test(await page.locator('.modal').textContent()) && /now 7, goes to 0/.test(await page.locator('.modal').textContent()), await page.locator('.modal').textContent());
  check('nothing sent yet', !has(await frames(t), 'resetDenials'));
  await page.click('.modal button:has-text("Reset to 0")');
  await sleep(500);
  check('resetDenials sent, count 0', has(await frames(t), 'resetDenials') && (await page.locator('.hs-btn .hs-v').textContent()) === '0');
  check('reset toast says denials', (await toasts(page)).some((x) => /Denial count reset/.test(x)), await toasts(page));
  // The last session (stored by the page; one needs a minute): its count is Denials too.
  {
    const ctx = await browser.newContext({ viewport: { width: 390, height: 844 } });
    await ctx.addInitScript(() => localStorage.setItem('eom.lastSession', JSON.stringify({ ms: 300000, denials: 3, motorMs: 200000, watchedMs: 300000, peak: 400, joined: false, mode: 'AUTOMATIC', sinceDenialMs: 60000, endedAt: Date.now() })));
    const lp = await ctx.newPage();
    await lp.goto(BASE + '/');
    await lp.waitForFunction(() => document.querySelector('#stop').dataset.state === 'ready', null, { timeout: 10000 });
    await sleep(1000);
    const dts = await lp.evaluate(() => Array.from(document.querySelectorAll('#p-live dl.facts dt')).filter((e) => e.offsetWidth > 0).map((e) => e.textContent));
    check('Last session: "Denials", no "Stops"', dts.includes('Denials') && !dts.includes('Stops'), dts);
    await ctx.close();
  }

  // ---- lock ----
  await mock('/_mock/set?mode=manual&motor=0');
  await page.click('#p-live details.group >> nth=0 >> summary >> nth=0');
  await page.click('#cal-card > summary');
  await sleep(2600);
  const offOnLive = () => page.evaluate(() => {
    const off = (sel) => Array.from(document.querySelectorAll(sel)).filter((e) => e.offsetWidth > 0).map((e) => e.matches(':disabled'));
    return { modes: off('.seg.modes button'), speed: off('.lc-row input, .lc-row .step'), orgasm: off('.orgasm'), reset: off('.hs-btn'),
      quick: off('#p-live details.group:not(#cal-card) input, #p-live details.group:not(#cal-card) select, #p-live details.group:not(#cal-card) button'),
      cal: off('#cal-card button, #cal-card input, #cal-card select'), stop: off('#stop'), view: off('.seg.win button') };
  });
  let o = await offOnLive();
  check('unlocked: Live controls are on', [o.modes, o.speed, o.orgasm, o.reset, o.quick].every((a) => a.length > 0 && a.every((x) => !x)) && o.cal.length > 0, o);
  const hints = () => page.evaluate(() => Array.from(document.querySelectorAll('.lockhint')).filter((e) => e.offsetWidth > 0).map((e) => e.closest('section').id + ':' + e.textContent));
  check('unlocked: no lock hint, no lock pill', (await hints()).length === 0 && !(await page.locator('#lock-pill').isVisible()), await hints());
  await mock('/_mock/set?lock=1&reason=Session%20running');
  await sleep(700);
  check('locked: no banner', (await page.locator('#banners').innerText()).trim() === '' && (await page.locator('.banner.lockb').count()) === 0, await page.locator('#banners').innerText());
  check('locked: the yellow lock pill shows, a button, with the reason', (await page.locator('#lock-pill').isVisible()) && (await page.locator('#lock-pill').evaluate((e) => e.tagName)) === 'BUTTON' && /Session running/.test(await page.locator('#lock-pill').getAttribute('title')));
  o = await offOnLive();
  check('locked: mode, speed, Orgasm, reset, quick settings and calibration are off', [o.modes, o.speed, o.orgasm, o.reset, o.quick, o.cal].every((a) => a.length > 0 && a.every((x) => x)), o);
  check('locked: STOP is live, the chart span buttons too', o.stop.every((x) => !x) && o.view.every((x) => !x), o);
  {
    const hs = await hints();
    check('locked: one hint per group on Live (Now card, quick settings, Limit Scaling), with its text', hs.length === 3 && hs.every((x) => x === 'p-live: Locked · unlock on the Device page'), hs);
  }
  t = await now();
  // Clicks forced through the disabled state (the page's own guards must hold them): Orgasm, the
  // slider's input, the - and + buttons, the mode buttons, the stops reset; then keys.
  await page.evaluate(() => {
    const force = (el) => { el.disabled = false; el.click(); el.disabled = true; };
    force(document.querySelector('.orgasm'));
    const r = document.querySelector('.lc-row input');
    r.disabled = false;
    r.value = 99;
    r.dispatchEvent(new Event('input', { bubbles: true }));
    r.disabled = true;
    for (const s of document.querySelectorAll('.lc-row .step')) force(s);
    for (const m of document.querySelectorAll('.seg.modes button')) force(m);
    force(document.querySelector('.hs-btn'));
  });
  // Keys: a disabled button takes no focus, so Enter cannot reach it.
  check('locked: Orgasm cannot take the focus', await page.evaluate(() => { const b = document.querySelector('.orgasm'); b.focus(); return document.activeElement !== b; }));
  await sleep(700);
  {
    const fr = await frames(t);
    check('locked: no setMotor, setMode, resetDenials (even forced past disabled)', !has(fr, 'setMotor') && !has(fr, 'setMode') && !has(fr, 'resetDenials') && !(await dialogOpen(page)), fr.map((f) => Object.keys(f)[0]));
  }
  // A quick setting changed while locked (its fieldset forced open): not sent.
  {
    t = await now();
    await page.evaluate(() => {
      const fs = document.querySelector('#p-live details.group:not(#cal-card) fieldset');
      fs.disabled = false;
      const i = fs.querySelector('input[type="number"], input:not([type])');
      i.value = String(Number(i.value || 0) + 10);
      i.dispatchEvent(new Event('input', { bubbles: true }));
      i.dispatchEvent(new Event('change', { bubbles: true }));
      fs.disabled = true;
    });
    await sleep(600);
    check('locked: a quick setting forced through sends no configSet', !has(await frames(t), 'configSet'), (await frames(t)).map((f) => Object.keys(f)[0]));
  }
  // The lock arriving while the reset question is open: Reset then sends nothing.
  await mock('/_mock/set?lock=0');
  await sleep(700);
  await page.click('.hs-btn');
  await sleep(200);
  await mock('/_mock/set?lock=1&reason=Session%20running');
  await sleep(700);
  t = await now();
  await page.click('.modal button:has-text("Reset to 0")');
  await sleep(500);
  check('locked while the reset question was open: nothing sent', !has(await frames(t), 'resetDenials'));
  await page.evaluate(() => { location.hash = 'settings'; });
  await sleep(500);
  check('locked: Settings is off, with one hint at its top', (await page.evaluate(() => document.querySelector('#p-settings > fieldset').disabled)) && JSON.stringify(await hints()) === JSON.stringify(['p-settings: Locked · unlock on the Device page']), await hints());
  await page.evaluate(() => { location.hash = 'plugins'; });
  await sleep(300);
  check('locked: Plugins is off, with one hint', (await page.evaluate(() => document.querySelector('#p-plugins > fieldset').disabled)) && (await hints()).length === 1, await hints());
  // What is installed stands before the fieldset (a plugin can be turned off under the lock): its Refresh and Remove are off by themselves.
  const off = await page.evaluate(() => Array.from(document.querySelectorAll('#p-plugins > .card button')).filter((b) => /^(Refresh|Remove)$/.test(b.textContent)).map((b) => b.disabled));
  check('locked: Plugins: Refresh and every Remove are off', off.length === 3 && off.every(Boolean), off);
  await page.evaluate(() => { location.hash = 'recordings'; });
  await sleep(300);
  check('locked: Recordings stays usable, no hint', !(await page.evaluate(() => document.querySelector('#p-recordings > fieldset').disabled)) && (await hints()).length === 0);
  await page.evaluate(() => { location.hash = 'live'; });
  await sleep(300);
  t = (await now()) - 1; // a frame logged in the same ms counts
  await page.evaluate(() => document.querySelector('#stop').dispatchEvent(new PointerEvent('pointerdown', { button: 0, pointerType: 'touch', bubbles: true })));
  await sleep(600);
  check('locked: STOP still sends stop', has(await frames(t), 'stop'), [await page.locator('#stop').getAttribute('data-state'), (await mock('/_mock/log')).last.map((f) => Object.keys(f)[0] + '@' + (f._t - t))]);
  await sleep(3200);
  // The firmware side is not changed: the device still takes setMotor while locked (another client).
  // Another client (a second WebSocket, as an app) can still set the motor: the page does not
  // make the device refuse it.
  await page.evaluate(() => new Promise((ok) => {
    const ws = new WebSocket('ws://' + location.host + '/');
    ws.onopen = () => ws.send(JSON.stringify({ setMotor: 3 }));
    ws.onmessage = (m) => { if (/setMotor/.test(m.data)) { ws.close(); ok(); } };
    setTimeout(ok, 2000);
  }));
  await sleep(300);
  check('locked: another client still sets the motor (page-side lock only)', (await st()).motor === 3, (await st()).motor);
  await mock('/_mock/set?motor=0');
  // The hint's link and the pill open the Device page; its card unlocks.
  await page.click('#p-live .lockhint >> nth=0 >> a');
  await sleep(500);
  check('the hint\'s link opens the Device page', (await page.evaluate(() => location.hash)) === '#device' && (await page.locator('#p-device').isVisible()));
  await page.evaluate(() => { location.hash = 'live'; });
  await sleep(300);
  await page.click('#lock-pill');
  await sleep(500);
  check('the lock pill opens the Device page', (await page.evaluate(() => location.hash)) === '#device' && (await page.locator('#p-device').isVisible()));
  check('Device page usable while locked, its card says Locked with the reason', !(await page.evaluate(() => document.querySelector('#p-device > fieldset').disabled)) && /Locked: Session running/.test(await page.locator('#device-lock').innerText()) && (await page.locator('#device-lock button:has-text("Unlock")').isEnabled()));
  t = await now();
  await page.click('#device-lock button:has-text("Unlock")');
  await sleep(900);
  check('Unlock on the Device page sends setLock false', (await frames(t)).some((f) => f.setLock && f.setLock.locked === false) && (await st()).lock.locked === false, (await frames(t)).map((f) => JSON.stringify(f)));
  check('unlocked: the card offers Lock, the pill is gone', (await page.locator('#device-lock button:has-text("Lock")').isVisible()) && !(await page.locator('#lock-pill').isVisible()));
  // Lock asks first; Cancel sends nothing; Lock locks.
  t = await now();
  await page.click('#device-lock button:has-text("Lock")');
  await sleep(200);
  check('Lock asks first, and says the device STOP button stops working', (await dialogOpen(page)) && /STOP button included/.test(await page.locator('.modal').innerText()));
  await page.click('.modal button:has-text("Cancel")');
  await sleep(300);
  check('Lock cancelled: nothing sent', !has(await frames(t), 'setLock'));
  await page.click('#device-lock button:has-text("Lock")');
  await sleep(200);
  await page.click('.modal button:has-text("Lock")');
  await sleep(900);
  check('Lock sends setLock true, the device is locked', (await frames(t)).some((f) => f.setLock && f.setLock.locked === true) && (await st()).lock.locked === true, (await frames(t)).map((f) => JSON.stringify(f)));
  check('locked from the page: pill shows', await page.locator('#lock-pill').isVisible());
  await page.click('#device-lock button:has-text("Unlock")');
  await sleep(900);
  await page.evaluate(() => { location.hash = 'live'; });
  await sleep(500);
  o = await offOnLive();
  check('Unlock works: hints gone, controls back on', (await st()).lock.locked === false && (await hints()).length === 0 && [o.modes, o.speed, o.orgasm, o.reset, o.quick].every((a) => a.every((x) => !x)), o);
  // The lock arriving while Make this my reference's question is open: Make this my reference then sends nothing.
  {
    const cfg0 = (await st()).config;
    await mock('/_mock/set?cfg_cal_enabled=1&cfg_cal_clench=300&cfg_cal_ref_clench=250');
    const wasOpen = await page.evaluate(() => document.querySelector('#cal-card').open);
    if (!wasOpen) await page.click('#cal-card > summary');
    await page.waitForSelector('#cal-card button:has-text("Make this my reference") >> visible=true', { timeout: 6000 }).catch(() => undefined);
    const shown = await page.locator('#cal-card button:has-text("Make this my reference") >> visible=true').isVisible().catch(() => false);
    if (!shown) console.log('DBG cal', wasOpen, await page.locator('#cal-card').innerText());
    if (shown) await page.click('#cal-card button:has-text("Make this my reference") >> visible=true');
    await sleep(200);
    await mock('/_mock/set?lock=1&reason=Session%20running');
    await sleep(700);
    t = await now();
    if (shown) await page.click('.modal button:has-text("Make this my reference")');
    await sleep(600);
    check('locked while Make this my reference\'s question was open: no calibrate setReference sent', shown && !(await frames(t)).some((f) => f.calibrate && f.calibrate.action === 'setReference') && (await st()).config.cal_ref_clench === 250, [shown, (await frames(t)).map((f) => JSON.stringify(f))]);
    await mock('/_mock/set?lock=0&cfg_cal_enabled=' + (cfg0.cal_enabled ? 1 : 0) + '&cfg_cal_clench=' + cfg0.cal_clench + '&cfg_cal_ref_clench=' + cfg0.cal_ref_clench);
    await sleep(700);
    if (!wasOpen) await page.click('#cal-card > summary');
  }
  // The lock reaches the page at once (no wait for a poll).
  {
    await mock('/_mock/set?lock=1&reason=Session%20running');
    await sleep(250);
    check('lock: controls off within 0.25 s of lock_changed', await page.evaluate(() => document.querySelector('.orgasm').disabled));
    await mock('/_mock/set?lock=0');
    await sleep(700);
  }
  await page.click('#p-live details.group >> nth=0 >> summary >> nth=0');
  await page.click('#cal-card > summary');
  await mock('/_mock/set?button=1');
  await sleep(300);

  // ---- quick settings ----
  check('quick settings closed at first', !(await page.locator('#p-live details.group >> nth=0').getAttribute('open')));
  await page.click('#p-live details.group >> nth=0 >> summary >> nth=0');
  await sleep(200);
  t = await now();
  await page.click('button[aria-label="Arousal Limit up"]');
  await sleep(600);
  check('Arousal Limit + applies', has(await frames(t), 'configSet') && (await st()).config.sensitivity_threshold === 610, (await st()).config.sensitivity_threshold);
  await page.click('button[aria-label="Arousal Limit down"]');
  await sleep(600);

  // ---- Limit Scaling: asked for only while open ----
  t = await now();
  await sleep(2600);
  check('calibrate not polled while closed', !has(await frames(t), 'calibrate'), [await page.locator('#cal-card').getAttribute('open'), await page.evaluate(() => location.hash), (await frames(t)).map((f) => JSON.stringify(f))]);
  await page.click('#cal-card > summary');
  await sleep(2600);
  check('calibrate polled while open', has(await frames(t), 'calibrate'));
  check('checks shown', /Manual mode/.test(await page.locator('#cal-card').textContent()));
  await page.click('#cal-card > summary');
  t = await now();
  await sleep(2600);
  check('polling stops when closed', !has(await frames(t), 'calibrate'));

  // ---- older firmware: no plugins in getState ----
  await mock('/_mock/set?nostateplugins=1&mode=plugin');
  await page.reload();
  await page.waitForFunction(() => document.querySelector('#stop').dataset.state === 'ready');
  await sleep(1500);
  check('older firmware: the switch says Plugin, no badge, plain tab label', (await txt('.seg-on')) === 'Plugin' && !(await page.locator('.tbadge').isVisible().catch(() => false)) && (await page.locator('#nav a[data-page="plugins"]').getAttribute('aria-label')) === 'Plugins');
  await mock('/_mock/set?nostateplugins=0&mode=manual&motor=0');

  // ---- a session already under way when the page opens: marked "+", no prose ----
  await mock('/_mock/set?mode=auto');
  await page.reload();
  await page.waitForFunction(() => document.querySelector('#stop').dataset.state === 'ready');
  await sleep(2500);
  check('a joined session: times marked "+"', /^Session \d+:\d\d\+$/.test(await txt('.hero .sess')) && /^\d+:\d\d\+$/.test((await cell('Round'))[2]), [await txt('.hero .sess'), await cell('Round')]);
  check('and no caveat line on the card', !/Counted since|already begun/.test(await txt('#p-live .hero')));
  await mock('/_mock/set?mode=manual&motor=0');
  await sleep(500);

  // ---- the wide layout ----
  for (const [name, vp] of [['desktop', { width: 1440, height: 900 }], ['tablet', { width: 820, height: 1180 }], ['phone on its side', { width: 844, height: 390 }], ['small phone', { width: 320, height: 568 }]]) {
    const wp = await open(browser, vp);
    const g = await wp.evaluate(() => {
      const r = (s) => { const e = document.querySelector(s); const b = e.getBoundingClientRect(); return { x: b.left, y: b.top, w: b.width, h: b.height, r: b.right, b: b.bottom }; };
      const cs = Array.from(document.querySelectorAll('.hero-s > *')).map((e) => e.getBoundingClientRect().width);
      const brand = document.querySelector('.brand .b-long').offsetWidth ? '.brand .b-long' : '.brand .b-short';
      return { card: r('.hero'), brand: r(brand), knob: r('#knob-light'), last: r('.status > *:not([hidden]):last-child'), orgasm: r('.orgasm'), seg: r('.seg.modes'), motor: r('.lc-motor'), lc: r('.lc'), ring: r('.ring'), cs, stop: r('#stop'),
        pad: parseFloat(getComputedStyle(document.querySelector('.hero')).paddingLeft), layout: document.documentElement.dataset.layout + '/' + document.documentElement.dataset.stop, over: document.documentElement.scrollWidth - innerWidth };
    });
    const c2 = await ringClear(wp);
    check('ring texts clear of the stroke (' + name + ')', c2 >= 4, c2);
    check('no sideways scroll (' + name + ')', g.over <= 0, g.over);
    if (name === 'desktop') {
      check('the brand starts where the cards do (desktop)', Math.abs(g.brand.x - g.card.x) < 1.5, [g.brand.x, g.card.x]);
      check('the top bar\'s last button (the theme) ends where the cards do (desktop)', Math.abs(g.last.r - g.card.r) < 1.5, [g.last.r, g.card.r]);
      check('the controls sit beside the ring, under the figures (desktop)', g.lc.x > g.ring.r && g.lc.y < g.ring.b, [g.lc, g.ring]);
    }
    if (vp.width >= 700) {
      check('the Motor figure has the room of two (' + name + ')', g.cs[0] > g.cs[1] * 1.8, g.cs);
      check('Orgasm ends the row, in line with the card (' + name + ')', Math.abs(g.orgasm.r - (g.card.r - g.pad)) < 2 && Math.abs(g.orgasm.b - g.seg.b) < 1, [g.orgasm, g.card.r - g.pad]);
      const sl = await wp.locator('.lc-row input').boundingBox();
      check('the speed has its own row under them, a slider of 300 px or more (' + name + '): ' + Math.round(sl.width), g.motor.y >= g.orgasm.b && sl.width >= 300, [g.motor, sl.width]);
      const f1 = g.orgasm;
      await mock('/_mock/set?mode=auto');
      await sleep(1000);
      const f2 = await wp.locator('.orgasm').boundingBox();
      check('Orgasm does not move with the mode (' + name + ')', Math.abs(f2.x - f1.x) < 1 && Math.abs(f2.y - f1.y) < 1, [f1, f2]);
      await mock('/_mock/set?mode=manual&motor=0');
    }
    // STOP and Orgasm never side by side: no overlap, and a clear gap.
    const gap = Math.max(g.stop.y - g.orgasm.b, g.orgasm.y - g.stop.b, g.stop.x - g.orgasm.r, g.orgasm.x - g.stop.r);
    check('Orgasm and STOP apart, ' + g.layout + ' (' + name + '): ' + Math.round(gap) + ' px', gap >= 40, gap);
    check('no page errors (' + name + ')', wp.errors.length === 0, wp.errors);
    await wp.context().close();
  }

  // ---- touch: a scroll that starts on Orgasm is not a click; a tap is one ----
  const tp = await open(browser, { width: 390, height: 844 }, true);
  t = await now();
  {
    const b = await tp.locator('.orgasm').boundingBox();
    const cdp = await tp.context().newCDPSession(tp);
    const x = b.x + b.width / 2;
    let y = b.y + b.height / 2;
    await cdp.send('Input.dispatchTouchEvent', { type: 'touchStart', touchPoints: [{ x, y }] });
    for (let i = 0; i < 10; i++) {
      y -= 12;
      await cdp.send('Input.dispatchTouchEvent', { type: 'touchMove', touchPoints: [{ x, y }] });
      await sleep(30);
    }
    await sleep(900);
    await cdp.send('Input.dispatchTouchEvent', { type: 'touchEnd', touchPoints: [] });
    await sleep(500);
    check('touch scroll from Orgasm: nothing sent, no dialog', !has(await frames(t), 'setMotor') && !(await dialogOpen(tp)));
    // A tap fires, once (touch events then the click: not twice).
    await sleep(1200);
    const b2 = await tp.locator('.orgasm').boundingBox();
    await cdp.send('Input.dispatchTouchEvent', { type: 'touchStart', touchPoints: [{ x: b2.x + b2.width / 2, y: b2.y + b2.height / 2 }] });
    await sleep(80);
    await cdp.send('Input.dispatchTouchEvent', { type: 'touchEnd', touchPoints: [] });
    await sleep(1200);
    check('touch tap fires once', count(await frames(t), 'setMotor') === 1 && has(await frames(t), 'setMotor', 128) && !(await dialogOpen(tp)), (await frames(t)).map((f) => Object.keys(f)[0]));
  }
  check('no page errors (touch)', tp.errors.length === 0, tp.errors);
  await tp.context().close();

  // ---- the other pages still open; an old #control link lands on Live ----
  for (const id of ['settings', 'recordings', 'plugins', 'device', 'control']) {
    await page.evaluate((x) => { location.hash = x; }, id);
    await sleep(700);
  }
  check('#control (an old link) shows Live', await page.locator('#p-live').isVisible());
  await page.evaluate(() => { location.hash = 'settings'; });
  await sleep(500);
  await page.click('#p-settings .levels button:has-text("Basic")');
  await sleep(300);
  {
    // Basic: every menu's own rows (the Edging Menu first), no submenus, nothing only the page has.
    const b = await page.evaluate(() => {
      const vis = (e) => !!e && e.getClientRects().length > 0;
      const gs = [...document.querySelectorAll('#p-settings details.group')];
      return {
        titles: gs.filter(vis).map((g) => g.querySelector('summary').textContent),
        first: vis(gs[0]) && gs[0].open && /Auto CSV Record/.test(gs[0].innerText),
        subs: [...document.querySelectorAll('#p-settings details.sub')].filter(vis).length,
        web: [...document.querySelectorAll('#p-settings .webonly, #p-settings .webhead')].filter(vis).length,
      };
    });
    check('Settings, Basic: the Edging Menu first and open, with Auto CSV Record', b.first, b);
    check('Settings, Basic: the device\'s sections with rows of their own (not Update)', JSON.stringify(b.titles) === JSON.stringify(['Edging Menu', 'Edging Settings', 'Orgasm Detection', 'UI Settings', 'Networking', 'System Info']), b.titles);
    check('Settings, Basic: no submenus and nothing "Only on this page"', b.subs === 0 && b.web === 0, b);
  }
  await page.click('#p-settings .levels button:has-text("Advanced")');
  await sleep(400);
  {
    const all = await page.locator('#p-settings').evaluate((e) => e.textContent);
    // The menus' opening paragraphs went to doc/WebUI.md; what Clench Boost does to the stop is in its help (a press on its name).
    check('Settings, detection: says how its settings can bring the stop sooner', /A clench adds arousal, so it brings the stop sooner/.test(all) && !/it does not stop the motor/.test(all));
    check('Settings, Advanced: no jump pills (no group index, no .chip)', (await page.locator('#p-settings .gindex, #p-settings .chip').count()) === 0);
    // The group headers open and close from the keyboard.
    const sum = page.locator('#p-settings details.group > summary').nth(1);
    const was = await sum.evaluate((e) => e.parentNode.open);
    await sum.focus();
    await page.keyboard.press('Enter');
    await sleep(200);
    const now1 = await sum.evaluate((e) => e.parentNode.open);
    await page.keyboard.press('Space');
    await sleep(200);
    const now2 = await sum.evaluate((e) => e.parentNode.open);
    check('Settings, Advanced: a group header toggles with Enter and Space', now1 === !was && now2 === was, [was, now1, now2]);
  }
  {
    // Advanced: the submenus and the page-only settings show.
    const adv = await page.evaluate(() => ({
      subs: [...document.querySelectorAll('#p-settings details.sub > summary')].map((e) => e.textContent),
      web: [...document.querySelectorAll('#p-settings .webhead')].filter((e) => !e.hidden).length,
    }));
    check('Settings, Advanced: the device\'s submenus are there', ['Motor & Cooldown', 'Arousal Tuning', 'Sensor & Scaling', 'Rhythm Rule', 'Long Clench Rule', 'Extras'].every((t) => adv.subs.includes(t)) && adv.web > 0, adv);
    // The Edging Menu's Arousal Limit is the one in Edging Settings: a change shows in both, counts
    // once and is saved once.
    for (const t of ['Edging Menu', 'Edging Settings']) {
      const g = page.locator('#p-settings details.group', { has: page.locator(':scope > summary', { hasText: new RegExp('^' + t + '$') }) });
      if (!(await g.evaluate((e) => e.open))) await g.locator(':scope > summary').click();
    }
    const lim = page.locator('#p-settings .field[data-key="sensitivity_threshold"] input');
    check('Settings: Arousal Limit is in the Edging Menu and in Edging Settings', (await lim.count()) === 2);
    const before = Number(await lim.nth(1).inputValue());
    await lim.nth(0).fill(String(before + 7));
    await page.waitForTimeout(200);
    const second = Number(await lim.nth(1).inputValue());
    const bar = await page.locator('#savebar').innerText();
    check('Settings: a change in the Edging Menu shows in Edging Settings, one unsaved change', second === before + 7 && /^1 unsaved change/.test(bar), [before, second, bar]);
    const dots = await page.locator('#p-settings .field.dirty[data-key="sensitivity_threshold"]').count();
    check('Settings: both copies are marked changed', dots === 2, dots);
    const t0 = await now();
    await page.click('#savebar button.primary');
    await page.waitForTimeout(1200);
    const fr = (await frames(t0)).filter((f) => 'configSet' in f);
    check('Settings: Save sends it once', fr.length === 1 && fr[0].configSet.sensitivity_threshold === before + 7 && Object.keys(fr[0].configSet).filter((k) => k !== "nonce").length === 1, fr);
    // and back from Edging Settings, then Discard puts both back
    await lim.nth(1).fill(String(before));
    await page.waitForTimeout(200);
    check('Settings: and the other way', Number(await lim.nth(0).inputValue()) === before);
    await page.click('#savebar button:has-text("Discard")');
    await page.waitForTimeout(200);
    check('Settings: Discard puts both back', Number(await lim.nth(0).inputValue()) === before + 7 && Number(await lim.nth(1).inputValue()) === before + 7 && (await page.locator('#savebar').isHidden()));
    await lim.nth(1).fill(String(before));
    await page.click('#savebar button.primary');
    await page.waitForTimeout(1200);
    check('Settings: saved back', (await mock('/_mock/state')).config.sensitivity_threshold === before, (await mock('/_mock/state')).config);
    // Reset Denial Count asks first, as on Live.
    await page.click('#p-settings .field.link[data-row="Reset Denial Count"] button');
    await page.waitForTimeout(300);
    const q = await page.locator('.modal').innerText().catch(() => '');
    check('Settings: Reset Denial Count asks, as on Live', /Reset the denial count\?/.test(q), q);
    await page.keyboard.press('Escape');
    await page.waitForTimeout(300);
    check('Settings: Reset Denial Count: the question closes', !(await dialogOpen(page)));
  }
  await page.click('#p-settings .levels button:has-text("Basic")');
  await sleep(300);
  await page.click('#p-settings .calrow button');
  await sleep(700);
  check('Settings, Basic: the Limit Scaling row opens it on Live', (await page.evaluate(() => location.hash)) === '#live' && (await page.locator('#cal-card').getAttribute('open')) !== null && (await page.locator('#cal-card').isVisible()));
  await page.click('#cal-card > summary');

  // ---- theme: Auto, Light, Dark ----
  {
    const ctx = await browser.newContext({ viewport: { width: 390, height: 844 }, colorScheme: 'dark' });
    // The theme and the page's background at the first sight of <body>, before any paint.
    await ctx.addInitScript(() => {
      const seen = () => {
        if (window.__first || !document.body) return false;
        window.__first = { theme: document.documentElement.getAttribute('data-theme'), bg: getComputedStyle(document.body).backgroundColor };
        return true;
      };
      if (!seen()) {
        const mo = new MutationObserver(() => { if (seen()) mo.disconnect(); });
        mo.observe(document, { childList: true, subtree: true });
      }
    });
    const tp = await ctx.newPage();
    tp.errors = [];
    tp.on('pageerror', (e) => tp.errors.push(String(e)));
    await tp.goto(BASE + '/');
    await tp.waitForFunction(() => document.querySelector('#stop').dataset.state === 'ready', null, { timeout: 10000 });
    const bg = () => tp.evaluate(() => getComputedStyle(document.body).backgroundColor);
    const DARK = 'rgb(16, 17, 18)', LIGHT = 'rgb(255, 255, 255)';
    const btn = tp.locator('#theme-btn');
    const state = () => tp.evaluate(() => ({ attr: document.documentElement.getAttribute('data-theme'), kept: localStorage.getItem('eom.theme'), label: document.querySelector('#theme-btn').getAttribute('aria-label'), icon: document.querySelector('#theme-btn use').getAttribute('href') }));
    let s0 = await state();
    check('theme: Auto by default (no attribute, nothing kept, half-circle icon)', s0.attr === null && s0.kept === null && s0.icon === '#i-auto', s0);
    check('theme: its label says the mode and the next', s0.label === 'Theme: Auto (follows the system). Tap for Light.', s0.label);
    check('theme: Auto follows a dark system', (await bg()) === DARK);
    await tp.emulateMedia({ colorScheme: 'light' });
    await sleep(100);
    check('theme: Auto follows the system changing to light, live', (await bg()) === LIGHT);
    await tp.emulateMedia({ colorScheme: 'dark' });
    await btn.click();
    await sleep(100);
    let s1 = await state();
    check('theme: a tap gives Light (sun), kept, light on a dark system', s1.attr === 'light' && s1.kept === '"light"' && s1.icon === '#i-sun' && (await bg()) === LIGHT && s1.label === 'Theme: Light. Tap for Dark.', s1);
    await btn.click();
    await sleep(100);
    await tp.emulateMedia({ colorScheme: 'light' });
    await sleep(100);
    let s2 = await state();
    check('theme: a second tap gives Dark (moon), dark on a light system', s2.attr === 'dark' && s2.kept === '"dark"' && s2.icon === '#i-moon' && (await bg()) === DARK && s2.label === 'Theme: Dark. Tap for Auto.', s2);
    check('theme: the browser bar colour follows Dark', (await tp.evaluate(() => [...document.querySelectorAll('meta[name="theme-color"]')].map((m) => m.content).join())) === '#101112,#101112');
    // Reload on a light system with Dark kept: dark from the first sight of the body.
    await tp.reload();
    await tp.waitForFunction(() => document.querySelector('#stop').dataset.state === 'ready', null, { timeout: 10000 });
    const f1 = await tp.evaluate(() => window.__first);
    check('theme: Dark kept across a reload, applied before the first paint (no flash)', f1 && f1.theme === 'dark' && f1.bg === DARK && (await state()).icon === '#i-moon', f1);
    await btn.click();
    await sleep(100);
    let s3 = await state();
    check('theme: a third tap is back to Auto (light system: light)', s3.attr === null && s3.kept === '"auto"' && s3.icon === '#i-auto' && (await bg()) === LIGHT, s3);
    // Light kept, dark system: light at the first sight of the body.
    await btn.click();
    await tp.emulateMedia({ colorScheme: 'dark' });
    await tp.reload();
    await tp.waitForFunction(() => document.querySelector('#stop').dataset.state === 'ready', null, { timeout: 10000 });
    const f2 = await tp.evaluate(() => window.__first);
    check('theme: Light kept across a reload, no flash of dark', f2 && f2.theme === 'light' && f2.bg === LIGHT, f2);
    // The charts are drawn again with the new colours.
    check('theme: the live chart can be repainted', await tp.evaluate(() => typeof document.querySelector('canvas.lanes.live').repaint === 'function'));
    // 320 px: the button beside the brand and every pill, on one row, with the lock and the
    // connection pill showing. On a phone the knob light is
    // not shown while the connection pill is (a dot without its word read as a status light, and
    // its colour is not known while not connected), so four things are on the row, not five.
    await mock('/_mock/set?lock=1');
    await tp.setViewportSize({ width: 320, height: 640 });
    await sleep(1200);
    const fit = await tp.evaluate(() => {
      const c = document.querySelector('#conn-pill');
      c.hidden = false;
      c.dataset.state = 'waiting';
      c.firstChild.textContent = 'Offline';
      const k = document.querySelector('#knob-light');
      k.hidden = false;
      const top = document.querySelector('header.top').getBoundingClientRect();
      const items = [document.querySelector('.brand'), ...Array.from(document.querySelectorAll('.status > *:not([hidden])')).filter((e) => e.offsetWidth > 0)];
      const rs = items.map((e) => { const r = e.getBoundingClientRect(); return { id: e.id || e.className, l: r.left, r: r.right, t: r.top, b: r.bottom, w: r.width, h: r.height }; });
      const over = rs.some((a, i) => i && a.l < rs[i - 1].r - 0.5);
      const row = rs.every((a) => Math.abs((a.t + a.b) / 2 - (top.top + top.bottom) / 2) < 3);
      return { rs, over, row, h: top.height, sw: document.documentElement.scrollWidth, tb: document.querySelector('#theme-btn').getBoundingClientRect(), knobShown: k.offsetWidth > 0 };
    });
    check('theme: at 320 px the button fits beside the brand, lock and connection pills on one row (the knob light gives way)', !fit.over && fit.row && fit.sw <= 320 && fit.rs.length === 4 && !fit.knobShown && fit.tb.right <= 320, fit);
    // The same row at 360 px, the narrowest phone in scope: the connection keeps its word, and
    // with it gone again (connected) the knob light is back with its word.
    await tp.setViewportSize({ width: 360, height: 640 });
    await sleep(400);
    const fit360 = await tp.evaluate(() => {
      const vis = (e) => e.offsetWidth > 0;
      const c = document.querySelector('#conn-pill');
      const k = document.querySelector('#knob-light');
      const out = { word: vis(c.querySelector('.c-text')), knobOff: !vis(k), sw: document.documentElement.scrollWidth };
      c.hidden = true;
      out.knobBack = vis(k) && vis(k.querySelector('.k-text'));
      return out;
    });
    check('top bar at 360 px: "Offline" in words, no bare dot; connected: the knob light with its word', fit360.word && fit360.knobOff && fit360.knobBack && fit360.sw <= 360, fit360);
    check('theme: the button is a 44 px tap target', fit.tb.width >= 44 && fit.tb.height >= 44, fit.tb);
    await mock('/_mock/set?lock=0');
    await tp.evaluate(() => localStorage.removeItem('eom.theme'));
    check('theme: no page errors', tp.errors.length === 0, tp.errors);
    await ctx.close();
  }

  check('serialCmd never sent', !((await mock('/_mock/log')).counts || {}).serialCmd);
  check('no page errors', page.errors.length === 0, page.errors);
  await mock('/_mock/set?mode=manual&motor=0&denials=0');
  await browser.close();
});
