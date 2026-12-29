// lib.js: what the browser tests of the page share: a mock device of their own
// (web/ui/dev/mock_device.py, the firmware's build of the page), a browser, and the counting.
// Nothing but 127.0.0.1 is asked.
//
// Needs Playwright (the "playwright" package and its Chromium) and, for the mock, the Python package
// websockets. PLAYWRIGHT: where the package is if require('playwright') does not find it; CHROMIUM: a
// Chromium (headless shell) to use instead of Playwright's own; PYTHON: the Python with websockets
// (python3 if not set).
'use strict';

const net = require('net');
const path = require('path');
const { spawn } = require('child_process');

const UI = path.join(__dirname, '..');
const { chromium } = require(process.env.PLAYWRIGHT || 'playwright');
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

let n = 0;
let fails = 0;
function check(name, ok, detail) {
  n++;
  if (!ok) fails++;
  console.log((ok ? 'ok   ' : 'FAIL ') + name + (ok || detail === undefined ? '' : '  -> ' + JSON.stringify(detail)));
}

const freePort = () => new Promise((resolve, reject) => {
  const s = net.createServer();
  s.on('error', reject);
  s.listen(0, '127.0.0.1', () => {
    const { port } = s.address();
    s.close(() => resolve(port));
  });
});

const mocks = [];
// A mock device: { port, base, get(path), set(query), state(), frames(since), stop() }.
async function mockDevice() {
  const port = await freePort();
  const p = spawn(process.env.PYTHON || 'python3', [path.join(UI, 'dev', 'mock_device.py'), '--prod', '--port', String(port)], { stdio: ['ignore', 'ignore', 'inherit'] });
  mocks.push(p);
  const base = 'http://127.0.0.1:' + port;
  const get = (u) => fetch(base + u).then((r) => r.json());
  for (let i = 0; ; i++) {
    try {
      await get('/_mock/state');
      break;
    } catch (e) {
      if (i > 100 || p.exitCode != null) throw new Error('the mock device did not start (is the Python package websockets there?)');
      await sleep(150);
    }
  }
  return {
    port,
    base,
    get,
    set: async (q) => {
      const r = await get('/_mock/set?' + q);
      if (r.error) throw new Error('mock: ' + r.error);
      return r;
    },
    state: () => get('/_mock/state'),
    now: async () => (await get('/_mock/state')).now,
    // The frames it got after `since` (its clock, now()), as [{cmd: arg}].
    frames: async (since) => (await get('/_mock/log')).last.filter((f) => !since || f._t > since),
    stop: () => p.kill(),
  };
}

const launch = () => chromium.launch(process.env.CHROMIUM ? { executablePath: process.env.CHROMIUM } : {});

// Files dragged from the computer to a point of the page and dropped there, as the browser itself does it
// (so it opens them in place of the page if nothing stops it). files: paths; at: { x, y } or a locator.
async function dropFiles(page, at, files, during) {
  if (at.boundingBox) {
    await at.scrollIntoViewIfNeeded();
    const r = await at.boundingBox();
    at = { x: r.x + r.width / 2, y: r.y + r.height / 2 };
  }
  const cdp = await page.context().newCDPSession(page);
  const send = (type) => cdp.send('Input.dispatchDragEvent', { type, x: at.x, y: at.y, data: { items: [], files, dragOperationsMask: 1 } });
  await send('dragEnter');
  await send('dragOver');
  if (during) await during();
  await send('drop');
  await sleep(300);
}

// Is the page still there, and no other opened (a browser opens a dropped file in its place or in a new tab)?
const stays = (page, url) => page.url() === url && page.context().pages().length === 1;

// Runs the test; exit status 1 if a check failed or it threw.
function run(main) {
  main().catch((e) => {
    console.error(e);
    fails++;
  }).then(() => {
    for (const p of mocks) p.kill();
    console.log(`${n - fails}/${n} passed`);
    process.exit(fails ? 1 : 0);
  });
}

module.exports = { UI, sleep, check, mockDevice, launch, dropFiles, stays, run };
