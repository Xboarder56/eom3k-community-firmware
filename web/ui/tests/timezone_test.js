// The browser's time zone as a POSIX TZ string (web/ui/src/js/timezone.js): every zone this Node.js knows,
// checked against its own offsets with a reader of such strings written here for the purpose.
//   node web/ui/tests/timezone_test.js
'use strict';
const fs = require('fs');
const path = require('path');
const js = (f) => fs.readFileSync(path.join(__dirname, '..', 'src', 'js', f), 'utf8');
const pad = /^const pad2 = .*$/m.exec(js('util.js'))[0];
const { posixTz, tzOffset, tzChanges, tzWords } = new Function(pad + js('timezone.js') + ';return { posixTz, tzOffset, tzChanges, tzWords };')();

let bad = 0;
let count = 0;
function check(what, ok, got) {
  count++;
  if (!ok) bad++;
  console.log((ok ? 'ok   ' : 'FAIL ') + what + (ok ? '' : '  -> ' + JSON.stringify(got)));
}

function parseTz(s) {
  let i = 0;
  const nm = () => {
    if (s[i] === '<') { const j = s.indexOf('>', i); const n = s.slice(i + 1, j); i = j + 1; return n; }
    const m = /^[A-Za-z]+/.exec(s.slice(i)); if (!m) throw new Error('name'); i += m[0].length; return m[0];
  };
  const offs = () => {
    const m = /^([+-]?)(\d+)(?::(\d+))?(?::(\d+))?/.exec(s.slice(i)); if (!m) throw new Error('offset at ' + i);
    i += m[0].length;
    const v = Number(m[2]) * 60 + Number(m[3] || 0);
    return -(m[1] === '-' ? -v : v); // minutes east
  };
  const rl = () => {
    const m = /^M(\d+)\.(\d)\.(\d)(?:\/(\d+)(?::(\d+))?)?/.exec(s.slice(i)); if (!m) throw new Error('rule at ' + i);
    i += m[0].length;
    return { month: Number(m[1]), week: Number(m[2]), wd: Number(m[3]), mins: m[4] === undefined ? 120 : Number(m[4]) * 60 + Number(m[5] || 0) };
  };
  const out = { std: 0, dst: null };
  nm(); out.std = offs();
  if (i >= s.length) return out;
  nm(); out.dst = s[i] === ',' ? out.std + 60 : offs();
  if (s[i] !== ',') throw new Error('rules'); i++;
  out.start = rl();
  if (s[i] !== ',') throw new Error('rules'); i++;
  out.end = rl();
  if (i !== s.length) throw new Error('tail');
  return out;
}
// The UTC instant of a rule in a year, its wall time read in `east` minutes.
function ruleAt(r, year, east) {
  const first = new Date(Date.UTC(year, r.month - 1, 1)).getUTCDay();
  let day = 1 + ((r.wd - first + 7) % 7) + (r.week - 1) * 7;
  const dim = new Date(Date.UTC(year, r.month, 0)).getUTCDate();
  while (day > dim) day -= 7;
  return Date.UTC(year, r.month - 1, day) + r.mins * 60000 - east * 60000;
}
function posixOffset(z, ms) {
  if (z.dst == null) return z.std;
  const year = new Date(ms + z.std * 60000).getUTCFullYear();
  const s = ruleAt(z.start, year, z.std);
  const e = ruleAt(z.end, year, z.dst);
  const inDst = s < e ? ms >= s && ms < e : ms >= s || ms < e;
  return inDst ? z.dst : z.std;
}

const NOW = Date.UTC(2027, 1, 14, 12);
const wrong = [];
const notExact = [];
let longest = 0;
const zones = Intl.supportedValuesOf('timeZone');
for (const zone of zones) {
  const r = posixTz(zone, NOW);
  longest = Math.max(longest, r.tz.length);
  let z;
  try {
    z = parseTz(r.tz);
  } catch (e) {
    wrong.push([zone, r.tz, String(e)]);
    continue;
  }
  if (!r.exact) {
    notExact.push(zone);
    if (posixOffset(z, NOW) !== tzOffset(zone, NOW)) wrong.push([zone, r.tz, 'the offset now']);
    continue;
  }
  // Four times a day for six years, and every minute for an hour and a half around each change.
  const times = [];
  for (let t = Date.UTC(2027, 0, 1); t < Date.UTC(2033, 0, 1); t += 6 * 3600000) times.push(t);
  for (let y = 2027; y < 2033; y++) for (const c of tzChanges(zone, y)) for (let m = -90; m <= 90; m++) times.push(c.at + m * 60000);
  const first = times.find((t) => posixOffset(z, t) !== tzOffset(zone, t));
  if (first !== undefined) wrong.push([zone, r.tz, new Date(first).toISOString()]);
}
check('all ' + zones.length + ' zones: the string gives the zone\'s own time for six years', zones.length > 300 && !wrong.length, wrong.slice(0, 5));
check('nearly all have a fixed rule', notExact.length < zones.length / 20, notExact);
check('none is longer than the device takes (63)', longest <= 63, longest);
for (const [zone, tz] of [['Europe/Berlin', '<+01>-1<+02>-2,M3.5.0,M10.5.0/3'], ['America/New_York', '<-05>5<-04>4,M3.2.0,M11.1.0'], ['Australia/Sydney', '<+10>-10<+11>-11,M10.1.0,M4.1.0/3'],
  ['Asia/Kolkata', '<+0530>-5:30'], ['UTC', '<+00>0']]) check(zone, posixTz(zone, NOW).tz === tz, posixTz(zone, NOW).tz);
for (const [tz, words] of [['UTC0', 'UTC'], ['<+00>0', 'UTC'], ['<-05>5<-04>4,M3.2.0,M11.1.0', 'UTC\u22125, summer UTC\u22124'], ['CET-1CEST,M3.5.0,M10.5.0/3', 'UTC+1, summer UTC+2'],
  ['<+0530>-5:30', 'UTC+5:30'], ['NST3:30NDT,M3.2.0,M11.1.0', 'UTC\u22123:30, summer UTC\u22122:30'], ['<+1030>-10:30<+11>-11,M10.1.0,M4.1.0', 'UTC+10:30, summer UTC+11'], ['?', '?']]) check('in words: ' + tz, tzWords(tz) === words, tzWords(tz));
console.log(count - bad + '/' + count + ' passed');
process.exit(bad ? 1 : 0);
