// timezone.js: the browser's time zone as the device writes one (its setting time_zone, a POSIX TZ
// string), worked out from the browser's own calendar: no table of zones in the page.
//
//   posixTz('Europe/Berlin', Date.now()) -> { tz: '<+01>-1<+02>-2,M3.5.0,M10.5.0/3', exact: true }
//
// exact false: the zone's clock changes follow no rule that the device could keep. tz is then the offset of
// now, right until the next change. Names are written as numbers (<+01>): the device
// shows none, and browsers give none that is sure to be accepted.

// How many years, from this one on, a rule must fit to be called exact.
const TZ_YEARS = 6;

const tzFormats = {};

// Minutes east of UTC at an instant.
function tzOffset(zone, ms) {
  const f = tzFormats[zone] || (tzFormats[zone] = new Intl.DateTimeFormat('en-US', { timeZone: zone, hourCycle: 'h23', year: 'numeric', month: 'numeric', day: 'numeric',
    hour: 'numeric', minute: 'numeric', second: 'numeric' }));
  const p = {};
  for (const x of f.formatToParts(new Date(ms))) p[x.type] = Number(x.value);
  return Math.round((Date.UTC(p.year, p.month - 1, p.day, p.hour, p.minute, p.second) - Math.floor(ms / 1000) * 1000) / 60000);
}

// The changes of offset in a year: [{ at (the first instant of the new offset), from, to }].
function tzChanges(zone, year) {
  const out = [];
  const end = Date.UTC(year + 1, 0, 1);
  let t = Date.UTC(year, 0, 1);
  let prev = tzOffset(zone, t);
  while (t < end) {
    const next = Math.min(t + 864e5, end);
    const o = tzOffset(zone, next);
    if (o !== prev) {
      let lo = t;
      let hi = next;
      while (hi - lo > 60000) {
        const mid = lo + Math.floor((hi - lo) / 120000) * 60000;
        if (tzOffset(zone, mid) === prev) lo = mid;
        else hi = mid;
      }
      out.push({ at: hi, from: prev, to: o });
      prev = o;
    }
    t = next;
  }
  return out;
}

// "<+0530>-5:30" for minutes east: a name, and the hours WEST of UTC that POSIX wants.
function tzName(east) {
  const a = Math.abs(east);
  const m = a % 60;
  const hh = Math.floor(a / 60);
  return '<' + (east < 0 ? '-' : '+') + pad2(hh) + (m ? pad2(m) : '') + '>' + (east > 0 ? '-' : '') + hh + (m ? ':' + pad2(m) : '');
}

// One rule "Mm.w.d/time" that gives every one of these moments (one a year, in the wall time before the
// change), or null. The time may count on from an earlier day (up to 167 hours): "the Friday before the
// last Sunday" is "M3.4.4/26", the fourth Thursday and 26 hours.
function tzRule(walls) {
  const month = walls[0].getUTCMonth();
  for (let back = 0; back <= 6; back++) {
    const minutes = (w) => w.getUTCHours() * 60 + w.getUTCMinutes() + back * 1440;
    const day = (w) => new Date(w.getTime() - back * 864e5);
    const mins = minutes(walls[0]);
    const wd = day(walls[0]).getUTCDay();
    if (mins > 167 * 60) break;
    for (const week of [5, 1, 2, 3, 4]) {
      const fits = walls.every((w) => {
        const a = day(w);
        const date = a.getUTCDate();
        const last = new Date(Date.UTC(a.getUTCFullYear(), month + 1, 0)).getUTCDate();
        return a.getUTCMonth() === month && a.getUTCDay() === wd && minutes(w) === mins && (week === 5 ? date + 7 > last : Math.ceil(date / 7) === week);
      });
      if (fits) return 'M' + (month + 1) + '.' + week + '.' + wd + (mins === 120 ? '' : '/' + Math.floor(mins / 60) + (mins % 60 ? ':' + pad2(mins % 60) : ''));
    }
  }
  return null;
}

function posixTz(zone, now) {
  const year = new Date(now).getUTCFullYear();
  const years = [];
  for (let y = year; y < year + TZ_YEARS; y++) years.push(tzChanges(zone, y));
  const fixed = { tz: tzName(tzOffset(zone, now)), exact: years.every((c) => !c.length) };
  if (years.some((c) => c.length !== 2)) return fixed;
  // Standard time is the smaller offset east.
  const std = Math.min(years[0][0].from, years[0][0].to);
  const dst = Math.max(years[0][0].from, years[0][0].to);
  const starts = [];
  const ends = [];
  for (const c of years.flat()) {
    if (Math.min(c.from, c.to) !== std || Math.max(c.from, c.to) !== dst) return fixed;
    (c.to === dst ? starts : ends).push(new Date(c.at + c.from * 60000));
  }
  if (starts.length !== TZ_YEARS || ends.length !== TZ_YEARS) return fixed;
  const start = tzRule(starts);
  const end = tzRule(ends);
  return start && end ? { tz: tzName(std) + tzName(dst) + ',' + start + ',' + end, exact: true } : fixed;
}

// A POSIX TZ string in words: "UTC\u22125, summer UTC\u22124". One it cannot read is given back as it is.
function tzWords(tz) {
  const m = /^(?:<[^>]+>|[A-Za-z]+)([-+]?[\d:]+)(?:(<[^>]+>|[A-Za-z]+)([-+]?[\d:]+)?)?(?:,|$)/.exec(tz);
  if (!m) return tz;
  // Hours west in the string, minutes east here.
  const east = (s) => {
    const p = s.replace(/^[-+]/, '').split(':').map(Number);
    return (p[0] * 60 + (p[1] || 0)) * (s[0] === '-' ? 1 : -1);
  };
  const utc = (e) => 'UTC' + (e ? (e < 0 ? '\u2212' : '+') + Math.floor(Math.abs(e) / 60) + (e % 60 ? ':' + pad2(Math.abs(e) % 60) : '') : '');
  const std = east(m[1]);
  return utc(std) + (m[2] ? ', summer ' + utc(m[3] ? east(m[3]) : std + 60) : '');
}

// This browser's zone: { zone: 'Europe/Berlin', tz, exact }, or null if it does not say.
let tzMine;
function browserTz() {
  if (tzMine === undefined) {
    tzMine = null;
    try {
      const zone = Intl.DateTimeFormat().resolvedOptions().timeZone;
      if (zone) tzMine = Object.assign({ zone }, posixTz(zone, Date.now()));
    } catch (e) {
      // A browser without its zone, or with one it does not know itself.
    }
  }
  return tzMine;
}
