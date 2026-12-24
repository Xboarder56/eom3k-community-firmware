// shots.js: play every case of the WiFi Setup preview in a browser, with an Android phone and with
// an iPhone, and keep a picture of every step: the phone (360 wide) with the device's screen
// beside it; and overview.png, the good way in one picture. Also the preview's own check: a case
// that gets stuck, an error in the page, or any request to a network fails the run.
//
//   node tools/wifi-setup/preview/shots.js PREVIEW.html OUTDIR
//
// Writes OUTDIR/shots/NN-case-NN-step.png (Android), OUTDIR/shots/iphone-... (only the cases where
// an iPhone differs) and OUTDIR/overview.png. Needs Playwright (PLAYWRIGHT: where the package is;
// CHROMIUM: a Chromium to use), as the page tests do.
'use strict';

const fs = require('fs');
const path = require('path');
const { chromium } = require(process.env.PLAYWRIGHT || 'playwright');

const [file, outDir] = process.argv.slice(2);
if (!file || !outDir) {
  console.error('usage: shots.js PREVIEW.html OUTDIR');
  process.exit(2);
}
const SPEED = Number(process.env.SPEED || 3);
// The good way's steps that make the overview, in order; and what an iPhone does differently.
const OVERVIEW = ['offer', 'code', 'ask', 'note', 'list', 'password', 'joining', 'joined', 'done', 'control'];
const IPHONE_KEEPS = ['good', 'nopage', 'dropfail'];

const esc = (s) => String(s).replace(/[&<>"]/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' }[c]));
const uri = (buf) => 'data:image/png;base64,' + buf.toString('base64');

const CSS = `
  body { margin: 0; background: #101112; color: #eeeeef; font: 16px/1.4 system-ui, -apple-system, "Segoe UI", Roboto, sans-serif; }
  .step { display: inline-flex; gap: 28px; padding: 24px; background: #101112; align-items: flex-start; }
  .phone { width: 360px; height: 640px; border-radius: 14px; border: 1px solid #303236; display: block; }
  .dev { width: 384px; height: 192px; image-rendering: pixelated; border: 8px solid #000; border-radius: 8px; outline: 1px solid #303236; display: block; background: #000; }
  .side { width: 400px; }
  .case { color: #9c9ea3; font-size: 14px; margin: 0 0 10px; }
  .cap { font-size: 20px; margin: 18px 0 0; }
  .over { display: inline-block; padding: 36px 40px 40px; }
  .over h1 { font-size: 30px; margin: 0 0 4px; }
  .over h2 { font-size: 22px; margin: 44px 0 4px; }
  .over .sub { color: #9c9ea3; font-size: 17px; margin: 0 0 26px; max-width: 1900px; }
  .grid { display: grid; grid-template-columns: repeat(5, 362px); gap: 40px 34px; }
  .cell .num { font-size: 19px; font-weight: 600; min-height: 108px; margin: 0 0 10px; }
  .cell .num span { display: inline-block; width: 30px; height: 30px; line-height: 30px; border-radius: 50%; background: #eeeeef; color: #101112; text-align: center; margin-right: 8px; }
  .cell .dev { width: 256px; height: 128px; margin: 0 auto 14px; }
`;

(async () => {
  const browser = await chromium.launch({ executablePath: process.env.CHROMIUM || undefined });
  const ctx = await browser.newContext({ viewport: { width: 1360, height: 900 }, deviceScaleFactor: 2, colorScheme: 'dark' });
  const page = await ctx.newPage();
  const problems = [];
  page.on('request', (r) => {
    if (!/^(file|data|about|blob):/.test(r.url())) problems.push('request to ' + r.url());
  });
  page.on('pageerror', (e) => problems.push('page error: ' + String(e).slice(0, 300)));
  await page.addInitScript(() => {
    window.__noAutoplay = true;
  });
  await page.goto('file://' + path.resolve(file));

  let taken = [];
  await page.exposeFunction('__shot', async (name, caption) => {
    const phone = await page.locator('#screen').screenshot();
    const dev = await page.evaluate(() => document.querySelector('#oled').toDataURL('image/png'));
    taken.push({ name, caption, phone, dev, shows: await page.evaluate(() => window.preview.device()) });
  });

  const cases = await page.evaluate(() => window.preview.cases());
  const all = [];
  for (const os of ['android', 'iphone']) {
    for (const [i, c] of cases.entries()) {
      taken = [];
      let err = '';
      try {
        await page.evaluate(([id, o, sp]) => window.preview.play(id, o, sp), [c.id, os, SPEED]);
      } catch (e) {
        err = String(e.message || e).split('\n')[0].slice(0, 200);
        problems.push(os + ' ' + c.id + ': ' + err);
      }
      console.log((err ? 'FAIL ' : 'ok   ') + os.padEnd(8) + c.id.padEnd(9) + taken.map((t) => t.name + ':' + t.shows).join(' ') + (err ? ' -> ' + err : ''));
      if (os === 'iphone' && !IPHONE_KEEPS.includes(c.id)) continue;
      const pre = (os === 'iphone' ? 'iphone-' : '') + String(i + 1).padStart(2, '0') + '-' + c.id + '-';
      taken.forEach((t, n) => all.push(Object.assign(t, { c, os, file: pre + String(n + 1).padStart(2, '0') + '-' + t.name + '.png' })));
    }
  }

  // The pictures: each step alone, then the good way in one.
  const shots = path.join(outDir, 'shots');
  fs.mkdirSync(shots, { recursive: true });
  const sheet = await ctx.newPage();
  const steps = all.map((t, n) => '<div class="step" id="s' + n + '"><img class="phone" src="' + uri(t.phone) + '"><div class="side">' +
    '<p class="case">' + esc(t.c.name) + ' · ' + (t.os === 'iphone' ? 'iPhone' : 'Android') + '</p><img class="dev" src="' + t.dev + '"><p class="cap">' + esc(t.caption) + '</p></div></div>').join('<br>');
  await sheet.setContent('<!DOCTYPE html><meta charset="utf-8"><style>' + CSS + '</style>' + steps);
  for (const [n, t] of all.entries()) await sheet.locator('#s' + n).screenshot({ path: path.join(shots, t.file) });

  const pick = (os, names) => names.map((name) => all.find((t) => t.os === os && t.c.id === 'good' && t.name === name));
  const good = pick('android', OVERVIEW);
  const apple = pick('iphone', ['ask', 'list']);
  if (good.concat(apple).some((t) => !t)) problems.push('the overview misses a step of the good way');
  else {
    const cell = (t, n) => '<div class="cell"><p class="num"><span>' + n + '</span>' + esc(t.caption) + '</p>' +
      '<img class="dev" src="' + t.dev + '"><img class="phone" src="' + uri(t.phone) + '"></div>';
    await sheet.setContent('<!DOCTYPE html><meta charset="utf-8"><style>' + CSS + '</style><div class="over" id="over">' +
      '<h1>Edge-o-Matic 3000: a new device onto Wi-Fi, from any phone</h1>' +
      '<p class="sub">Preview of the design. Above: the device’s screen, drawn by the firmware’s screen code. Below: the phone; what is marked “drawn” belongs to the phone itself and will look different. Every name, password and address is made up.</p>' +
      '<div class="grid">' + good.map((t, n) => cell(t, n + 1)).join('') + '</div>' +
      '<h2>On an iPhone</h2><p class="sub">The same, without step 4: its sign-in window opens by itself. From Apple’s documentation; nobody here has tried one.</p>' +
      '<div class="grid">' + cell(apple[0], 3) + cell(apple[1], 5) + '</div></div>');
    await sheet.locator('#over').screenshot({ path: path.join(outDir, 'overview.png') });
  }
  await browser.close();
  console.log(all.length + ' pictures in ' + shots + (problems.length ? '' : '; overview.png; no problems'));
  for (const p of problems) console.log('PROBLEM ' + p);
  process.exit(problems.length ? 1 : 0);
})();
