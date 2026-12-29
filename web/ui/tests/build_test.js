// build_test.js: build_page.py's minifier changes nothing in the page's script: the syntax tree of the
// script as written and of the minified one are the same, for the firmware's page, the Bluetooth page
// and the demo page's pretend device. No browser, no packages: the parser is the one inside Node.
//
//   node web/ui/tests/build_test.js
'use strict';

const path = require('path');
const { execFileSync, spawnSync } = require('child_process');

if (!process.execArgv.includes('--expose-internals')) {
  const r = spawnSync(process.execPath, ['--expose-internals', '--no-warnings', __filename], { stdio: 'inherit' });
  process.exit(r.status == null ? 1 : r.status);
}

const { parse } = require('internal/deps/acorn/acorn/dist/acorn');
const BUILD = path.join(__dirname, '..', 'build_page.py');
const PY = process.env.PYTHON || 'python3';
let n = 0;
let fails = 0;
function check(name, ok, detail) {
  n++;
  if (!ok) fails++;
  console.log((ok ? 'ok   ' : 'FAIL ') + name + (ok || detail === undefined ? '' : '  -> ' + JSON.stringify(detail)));
}

// The tree without the places in the text; numbers and strings by value.
const tree = (js) => JSON.stringify(parse(js, { ecmaVersion: 'latest' }), (k, v) => (k === 'start' || k === 'end' || k === 'raw' ? undefined
  : typeof v === 'bigint' || v instanceof RegExp ? String(v) : v));
// (An HTML comment of the plain page names <script>.)
const scripts = (html) => Array.from(html.replace(/<!--[^]*?-->/g, '').matchAll(/<script[^>]*>([^]*?)<\/script>/g), (m) => m[1]);

// Python with build_page.py as b; what it prints.
const python = (code, ...args) => execFileSync(PY, ['-c', 'import json, sys\nsys.path.insert(0, sys.argv[1])\nimport build_page as b\n' + code, path.dirname(BUILD), ...args],
  { encoding: 'utf8', maxBuffer: 1 << 26 });
// The scripts of a page as built, and with minify off (which has no size limit here).
const page = (call, minify) => scripts(python('sys.stdout.buffer.write(' + call.replace('MINIFY', minify ? 'True' : 'False') + ')'));

for (const [kind, call] of [['device', 'b.build(MINIFY)[0]'], ['phone', 'b.build_pages(MINIFY)[0]']]) {
  const small = page(call, true);
  const plain = page(call, false);
  check(kind + ': the same scripts, smaller', small.length === plain.length && small.join('').length < plain.join('').length * 0.8, [small.length, plain.length]);
  small.forEach((js, i) => check(kind + ': script ' + (i + 1) + ' means the same minified', tree(js) === tree(plain[i])));
}
{
  // The demo page is the device's page with this script in front.
  const [plain, small] = JSON.parse(python('t = b._read(b.DEMO_JS)\nprint(json.dumps([t, b.minify_js(t)]))'));
  check('demo: its script means the same minified', tree(small) === tree(plain) && small.length < plain.length * 0.8);
}

{
  // The project site's bar and its font are in the phone page only: the device's flash and its page have no room for them.
  const has = (call) => python('sys.stdout.buffer.write(' + call + ')').match(/sitebar|siteBar|Instrument|font-face|font-src/g) || [];
  check('the site\'s bar: in the phone page, not in the device\'s, the development or the demo page', has('b.build_pages()[0]').length > 10 && ['b.build()[0]', 'b.build(dev=True)[0]', 'b.build_demo()'].every((c) => has(c).length === 0));
  const refused = python('b.site_bar().bar = lambda *a: sys.argv[2]\ntry:\n  b.build_pages()\nexcept b.BuildError as e:\n  print(e)', '<header class="sitebar"><script src="https://example.invalid/x.js"></script></header>');
  check('the site\'s bar: refused with anything that loads or runs', /links and its own button only/.test(refused), refused);
}

// Lines that a minifier gets wrong easily.
const TRICKY = [
  "const a = b / c / d; // it's a comment",
  "x = y.replace(/[/'\"]/g, ' a  b ') / 2;",
  "const s = 'http://a  b' + `c  ${ d } // e`;",
  'i = a + +b - -c + ++d;',
  "return /a b/.test(x) ? 1 .toFixed(2) : typeof /b/;",
  "f(a, /* why, */ b); // f(); g(",
  "if (a) { b(); } else c = { d: [1, 2], e };",
  'x = a /* one */ / b;',
  "f(async (x) => { g(); }, (y) => ({ y }), (z, w) => z); h(');}', '(a) => b; }');",
  'if (a) { for (;;); } else { while (b(c)); }',
  'do { a(); } while (b); { if (c) ; }',
  "const q = { r: () => { return /[)};]/; }, s: `;}` };",
];
const out = JSON.parse(python('print(json.dumps([b.minify_js(x) for x in json.loads(sys.argv[2])]))', JSON.stringify(TRICKY)));
// The same over several lines.
const LINES = 'const a = [\n  1,\n  2,\n];\nf(\n  a,\n  b,\n);\nfunction g() {\n  for (const x of a);\n}\nfunction h() {\n  return {\n    a: 1,\n  };\n}\nlet i = a\n(b);\nlet s = [1, ,\n];\nj()\n;[1].k()\nwhile (h(a,\n  b));\n{\n  while (i(a,\n    b));\n}\n';
const fn = (js) => 'function g() {' + js + '\n}';
TRICKY.forEach((js, i) => check('line: ' + js, tree(fn(js)) === tree(fn(out[i])) && out[i].length < js.length && !/why|comment/.test(out[i]), out[i]));
check('lines: brackets, commas and semicolons at their ends', tree(LINES) === tree(JSON.parse(python('print(json.dumps(b.minify_js(sys.argv[2])))', LINES))), JSON.parse(python('print(json.dumps(b.minify_js(sys.argv[2])))', LINES)));
const refused = (js) => python('try:\n  b.minify_js(sys.argv[2])\nexcept b.BuildError:\n  print("refused")', js).trim() === 'refused';
for (const js of ["a = 'b \\\nc';", 'a = `b\n c`;', 'a = `b${ c(`d`) }`;', 'f(); /* a\n b */']) check('refused, not guessed: ' + JSON.stringify(js), refused(js));

console.log(`${n - fails}/${n} passed`);
process.exit(fails ? 1 : 0);
