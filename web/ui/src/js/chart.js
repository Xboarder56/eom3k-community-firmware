// chart.js: the lanes chart, for the Live page and for a recording. Lanes share one time axis:
// arousal against the limit (a step line, a faint tint above it, a dot at each denial), the motor in
// percent (a guide at 80 %), and pressure above rest on its own scale (can be hidden). Cooldowns
// are grey bands across every lane; denials, marks, a calibration, an orgasm and changes of the
// limit are flags along the top. A tap or hover puts a line through all lanes for the readout.

function cssVar(name) {
  return getComputedStyle(document.documentElement).getPropertyValue(name).trim();
}

function chartColors() {
  const c = {};
  for (const k of ['arousal', 'limit', 'pressure', 'motor', 'grid', 'orgasm', 'cool', 'stop']) c[k] = cssVar('--c-' + k);
  for (const k of ['bg', 'text', 'muted', 'border']) c[k] = cssVar('--' + k);
  return c;
}

// The legend under a chart: only what the lanes and the flags do not name themselves.
// counted: what the denials' numbers count.
function chartLegend(counted) {
  const key = (c, t, cls) => h('span', null, h('i' + (cls || ''), { style: 'background:var(' + c + ')' }), t);
  return h('div.legend', null, key('--c-limit', 'Limit'), key('--c-limit', 'Denial (' + counted + ')', '.dot'), key('--c-cool', 'Cooldown', '.blk'),
    key('--c-orgasm', 'Orgasm', '.dot'), key('--c-stop', 'STOP'), h('span', { text: 'M1 knob mark' }));
}

function niceStep(x) {
  const p = Math.pow(10, Math.floor(Math.log10(Math.max(x, 1e-9))));
  const f = x / p;
  return (f < 1.5 ? 1 : f < 3 ? 2 : f < 7 ? 5 : 10) * p;
}

// The top of a scale: the next round number at or above x, so that x is never cut off.
function niceTop(x) {
  const p = Math.pow(10, Math.floor(Math.log10(x)));
  return [1, 1.5, 2, 3, 4, 6, 8, 10].find((s) => s * p >= x) * p;
}

const clamp = (v, a, b) => Math.max(a, Math.min(b, v));

// The state of each sample (d.st): what the readout and the bands say.
const ST_MANUAL = 0;
const ST_RUN = 1;
const ST_COOL = 2;
const ST_PLUGIN = 3;
const ST_NAMES = ['Manual', 'Running', 'Cooldown', 'Plugin'];

// Samples by time: t (ms), a arousal, lim the limit in use, m motor 0-255, p pressure above rest,
// st the state. Plain arrays, so the live chart can add to them.
function newSeries() {
  return { t: [], a: [], lim: [], m: [], p: [], st: [] };
}

// The last sample at or before t (0 if none).
function sampleAt(d, t) {
  let lo = 0;
  let hi = d.t.length - 1;
  if (hi < 0 || t <= d.t[0]) return 0;
  while (lo < hi) {
    const mid = (lo + hi + 1) >> 1;
    if (d.t[mid] <= t) lo = mid;
    else hi = mid - 1;
  }
  return lo;
}

// Readings further apart than this are not joined: what happened between them is not known (a
// hidden tab, a lost connection).
const GAP_MS = 2000;
const gapBefore = (d, i) => i > 0 && d.t[i] - d.t[i - 1] > GAP_MS;
// No reading near t; i is sampleAt(d, t).
const inGap = (d, i, t) => Math.abs(t - d.t[i]) > GAP_MS;

function prepCanvas(cv) {
  const dpr = window.devicePixelRatio || 1;
  const w = cv.clientWidth;
  const h = cv.clientHeight;
  if (!w || !h) return null;
  const bw = Math.round(w * dpr);
  const bh = Math.round(h * dpr);
  if (cv.width !== bw || cv.height !== bh) {
    cv.width = bw;
    cv.height = bh;
  }
  const x = cv.getContext('2d');
  x.setTransform(dpr, 0, 0, dpr, 0, 0);
  x.clearRect(0, 0, w, h);
  x.textBaseline = 'middle';
  x.lineJoin = 'round';
  x.lineCap = 'round';
  return { x, w, h };
}

function rrect(x, l, t, w, h, r) {
  x.beginPath();
  if (x.roundRect) x.roundRect(l, t, w, h, r);
  else x.rect(l, t, w, h);
}

// One point per 2 px: the mean, or the highest value (so a short clench still shows). A list of
// lines, one per stretch of readings without a gap.
function laneLines(arr, d, i0, i1, X, Y, useMax) {
  const out = [];
  let line = null;
  let bx = null;
  let s = 0;
  let c = 0;
  let mx = -Infinity;
  let sx = 0;
  const flush = () => {
    if (c) line.push([sx / c, Y(useMax ? mx : s / c)]);
    s = c = sx = 0;
    mx = -Infinity;
  };
  for (let i = i0; i < i1; i++) {
    const px = X(d.t[i]);
    const b = Math.floor(px / 2);
    const gap = i === i0 || gapBefore(d, i);
    if (b !== bx || gap) {
      flush();
      if (gap) out.push((line = []));
      bx = b;
    }
    const v = arr[i];
    s += v;
    c++;
    if (v > mx) mx = v;
    sx += px;
  }
  flush();
  for (const l of out) if (l.length === 1) l.push([l[0][0] + 1, l[0][1]]); // a reading on its own
  return out;
}

function pathTo(x, pts) {
  pts.forEach((p, k) => (k ? x.lineTo(p[0], p[1]) : x.moveTo(p[0], p[1])));
}

// The area under the lines (down to base), then the lines.
function drawLines(x, lines, base, color, alpha, width) {
  x.fillStyle = x.strokeStyle = color;
  x.lineWidth = width;
  for (const l of lines) {
    x.beginPath();
    pathTo(x, l);
    x.lineTo(l[l.length - 1][0], base);
    x.lineTo(l[0][0], base);
    x.closePath();
    x.globalAlpha = alpha;
    x.fill();
    x.globalAlpha = 1;
    x.beginPath();
    pathTo(x, l);
    x.stroke();
  }
}

/*
 * Draws d over [o.t0, o.t1] with the events ev ([{t, k, n, label}], k: denial, mark, orgasm, cal,
 * limit). o: showP (the pressure lane), cross (a time for the readout line), live (time labels
 * count back from o.t1), yMax (the arousal scale; default from the data), timeText(t) for a
 * recording's axis. Returns the geometry for pointer handling, or null when not drawn.
 */
function drawLanes(cv, d, ev, o) {
  const g = prepCanvas(cv);
  if (!g) return null;
  const { x, w, h } = g;
  const C = chartColors();
  const font = cssVar('--font');
  // 12 px text on a phone too (11 px was hard to read there): the gutter still holds "+200" and
  // a four-digit limit in its pill.
  const cmp = w < 520;
  const fs = 12;
  const G = cmp ? 40 : 46;
  const Rt = w - 6;
  const pw = Rt - G;
  const span = Math.max(1, o.t1 - o.t0);
  const X = (t) => G + ((t - o.t0) / span) * pw;
  const n = d.t.length;
  let i0 = sampleAt(d, o.t0);
  let i1 = Math.min(n, sampleAt(d, o.t1) + 2);
  const evs = ev.filter((e) => e.t >= o.t0 && e.t <= o.t1);
  x.font = fs + 'px ' + font;
  const fl = layoutFlags(x, evs, X, G, Rt, cmp, fs, C, font);
  const axis = 20;
  const hd = 17;
  const gap = 8;
  const top = fl.rows === 2 ? 44 : 26;
  const spec = o.showP ? [['a', 0.56], ['m', 0.2], ['p', 0.24]] : [['a', 0.7], ['m', 0.3]];
  const avail = h - top - axis - spec.length * hd - (spec.length - 1) * gap;
  const lane = {};
  let y = top;
  for (const [k, f] of spec) {
    lane[k] = { hy: y + hd / 2 + 1, y: y + hd, h: avail * f };
    y += hd + avail * f + gap;
  }
  const bottom = y - gap;
  const lanes = Object.values(lane);
  let amax = 0;
  let lmax = 0;
  let pmax = 0;
  for (let i = i0; i < i1; i++) {
    if (d.a[i] > amax) amax = d.a[i];
    if (d.lim[i] > lmax) lmax = d.lim[i];
    if (d.p[i] > pmax) pmax = d.p[i];
  }
  const ymax = o.yMax || Math.max(100, lmax * 1.25, amax * 1.1);
  const A = lane.a;
  const M = lane.m;
  const P = lane.p;
  const Ya = (v) => A.y + A.h - clamp(v / ymax, 0, 1) * A.h;
  const Ym = (v) => M.y + M.h - clamp(v / 255, 0, 1) * M.h;
  const pTop = niceTop(Math.max(100, pmax * 1.08));
  const Yp = P ? (v) => P.y + P.h - clamp(v / pTop, 0, 1) * P.h : null;
  const vline = (px, color, dash, width) => {
    x.save();
    x.strokeStyle = color;
    x.lineWidth = width || 1.25;
    x.setLineDash(dash);
    for (const l of lanes) {
      x.beginPath();
      x.moveTo(px, l.y);
      x.lineTo(px, l.y + l.h);
      x.stroke();
    }
    x.restore();
  };

  // Lane backgrounds, then the cooldowns as bands across every lane.
  x.fillStyle = C.grid;
  x.globalAlpha = 0.35;
  for (const l of lanes) x.fillRect(G, l.y, pw, l.h);
  x.fillStyle = C.cool;
  x.globalAlpha = 0.2;
  for (let i = i0; i < i1; i++) {
    if (d.st[i] !== ST_COOL) continue;
    let j = i;
    while (j + 1 < i1 && d.st[j + 1] === ST_COOL && !gapBefore(d, j + 1)) j++;
    const a = Math.max(X(d.t[i]), G);
    const b = Math.min(X(j + 1 < n && !gapBefore(d, j + 1) ? d.t[j + 1] : d.t[j]), Rt);
    if (b > a) for (const l of lanes) x.fillRect(a, l.y, b - a, l.h);
    i = j;
  }
  x.globalAlpha = 1;

  // Arousal: grid, the limit (steps) with the tint above it, the line.
  const at = niceStep(ymax / (A.h < 150 ? 2.5 : 3.5));
  x.strokeStyle = C.grid;
  x.lineWidth = 1;
  for (let v = at; v < ymax; v += at) {
    x.beginPath();
    x.moveTo(G, Ya(v));
    x.lineTo(Rt, Ya(v));
    x.stroke();
  }
  x.save();
  x.beginPath();
  x.rect(G, 0, pw, h);
  x.clip();
  // The limit in use: [from, to, limit, joined to the one before]. None where there are no readings.
  const segs = [];
  for (let i = i0; i < i1; i++) {
    const gap = i === i0 || gapBefore(d, i);
    const last = segs[segs.length - 1];
    if (last && !gap) last[1] = Math.min(o.t1, d.t[i]);
    if (gap || d.lim[i] !== last[2]) segs.push([d.t[i], d.t[i], d.lim[i], !gap]);
  }
  x.fillStyle = C.limit;
  x.globalAlpha = 0.09;
  for (const [a, b, v] of segs) x.fillRect(X(a), A.y, X(b) - X(a), Ya(v) - A.y);
  x.globalAlpha = 1;
  const al = laneLines(d.a, d, i0, i1, X, Ya, false);
  x.strokeStyle = C.limit;
  x.lineWidth = 1.75;
  x.beginPath();
  for (const [a, b, v, joined] of segs) {
    if (joined) x.lineTo(X(a), Ya(v));
    else x.moveTo(X(a), Ya(v));
    x.lineTo(X(b), Ya(v));
  }
  x.stroke();
  drawLines(x, al, A.y + A.h, C.arousal, 0.1, 2.25);

  // Motor, and pressure above rest.
  drawLines(x, laneLines(d.m, d, i0, i1, X, Ym, false), M.y + M.h, C.motor, 0.3, 1.75);
  x.save();
  x.setLineDash([5, 4]);
  x.strokeStyle = C.muted;
  x.lineWidth = 1;
  x.beginPath();
  x.moveTo(G, Ym(204));
  x.lineTo(Rt, Ym(204));
  x.stroke();
  x.restore();
  if (P) drawLines(x, laneLines(d.p, d, i0, i1, X, Yp, true), P.y + P.h, C.pressure, 0.22, 1.5);
  x.restore();

  // Marks, orgasms and STOPs as lines; a dot where each denial and orgasm met the arousal line.
  for (const e of evs) {
    if (e.k === 'mark' || e.k === 'cal') vline(X(e.t), C.muted, [2, 4]);
    if (e.k === 'orgasm') vline(X(e.t), C.orgasm, [3, 3]);
    if (e.k === 'stop' || e.k === 'fault') vline(X(e.t), C.stop, []);
  }
  for (const e of evs) {
    if (e.k !== 'denial' && e.k !== 'orgasm') continue;
    x.beginPath();
    const si = sampleAt(d, e.t);
    // A denial on the limit it reached; one before the limit (Early Stop) where arousal was.
    const a = d.a[si] || 0;
    const lim = d.lim[si] || 0;
    x.arc(X(e.t), Ya(e.k !== 'denial' ? a : inGap(d, si, e.t) ? lim : Math.min(a, lim)), 5, 0, 7);
    x.fillStyle = e.k === 'denial' ? C.limit : C.orgasm;
    x.fill();
    x.lineWidth = 2;
    x.strokeStyle = C.bg;
    x.stroke();
  }

  // The gutter: arousal ticks, the limit in a pill, the 80 % guide, the pressure scale.
  x.font = fs + 'px ' + font;
  x.textAlign = 'right';
  x.fillStyle = C.muted;
  const limNow = segs.length ? segs[segs.length - 1][2] : 0;
  const ly = Ya(limNow);
  for (let v = 0; v < ymax; v += at) {
    const yy = Ya(v);
    if (Math.abs(yy - ly) > 16 && yy > A.y + 6) x.fillText(String(v), G - 6, Math.min(yy, A.y + A.h - 5));
  }
  if (segs.length) {
    const lt = String(limNow);
    const lw = x.measureText(lt).width + 10;
    x.fillStyle = C.limit;
    rrect(x, Math.max(1, G - 4 - lw), ly - 8, lw, 16, 8);
    x.fill();
    x.fillStyle = C.bg;
    x.textAlign = 'center';
    x.font = '600 ' + fs + 'px ' + font;
    x.fillText(lt, Math.max(1, G - 4 - lw) + lw / 2, ly + 0.5);
  }
  x.font = fs + 'px ' + font;
  x.textAlign = 'right';
  x.fillStyle = C.muted;
  x.fillText('80%', G - 6, Ym(204));
  if (Ym(0) - Ym(204) > 22) x.fillText('0', G - 6, Ym(0) - 5);
  if (P) {
    x.fillText('+' + pTop, G - 6, P.y + 6);
    x.fillText('0', G - 6, P.y + P.h - 5);
  }

  // Lane titles, each in its own row above the lane: the name alone (the legend and the docs
  // say the rest).
  const title = (l, main, color) => {
    x.textAlign = 'left';
    x.fillStyle = color;
    x.fillRect(G, l.hy - 1, 10, 2);
    x.font = '600 ' + fs + 'px ' + font;
    x.fillStyle = C.text;
    x.fillText(main, G + 15, l.hy);
  };
  title(A, 'Arousal', C.arousal);
  title(M, 'Motor', C.motor);
  if (P) title(P, 'Pressure above rest', C.pressure);

  drawFlags(x, fl, X, fs, C, font);

  // Time axis.
  x.textAlign = 'center';
  x.fillStyle = C.muted;
  x.strokeStyle = C.muted;
  x.lineWidth = 1;
  const ay = bottom + axis / 2 + 2;
  const minPx = cmp ? 62 : 74;
  const stepS = [1, 2, 5, 10, 15, 30, 60, 120, 300, 600, 900, 1800, 3600].find((s) => (s * 1000 * pw) / span >= minPx) || 3600;
  const step = stepS * 1000;
  const label = (t) => (o.live ? (t >= o.t1 - 1 ? 'now' : '−' + fmtAgo(o.t1 - t)) : o.timeText(t));
  const ref = o.live ? o.t1 : o.origin || 0;
  for (let k = Math.ceil((o.t0 - ref) / step); ref + k * step <= o.t1 + 1; k++) {
    const t = ref + k * step;
    const s = label(t);
    const tw = x.measureText(s).width;
    x.beginPath();
    x.moveTo(X(t), bottom + 1);
    x.lineTo(X(t), bottom + 5);
    x.stroke();
    x.fillText(s, clamp(X(t), G + tw / 2, Rt - tw / 2), ay + 2);
  }

  // The readout line, with a dot on each lane.
  if (o.cross != null && o.cross >= o.t0 && o.cross <= o.t1 && n) {
    const cx = X(o.cross);
    const i = sampleAt(d, o.cross);
    vline(cx, C.text, [], 1);
    const dot = (yy, c) => {
      x.beginPath();
      x.arc(cx, yy, 4, 0, 7);
      x.fillStyle = c;
      x.fill();
      x.lineWidth = 2;
      x.strokeStyle = C.bg;
      x.stroke();
    };
    if (!inGap(d, i, o.cross)) {
      dot(Ya(d.a[i]), C.arousal);
      dot(Ym(d.m[i]), C.motor);
      if (P) dot(Yp(d.p[i]), C.pressure);
    }
  }
  return { G, pw, t0: o.t0, t1: o.t1, tAt: (px) => clamp(o.t0 + ((px - G) / pw) * span, o.t0, o.t1) };
}

// "10 s", "2 min", "1:30".
function fmtAgo(ms) {
  const s = Math.round(ms / 1000);
  return s < 60 ? s + ' s' : s % 60 ? fmtDur(s * 1000) : s / 60 + ' min';
}

/*
 * Flags along the top. Denials close together merge ("D4-5"); marks, a calibration, a change of the
 * limit, an orgasm and a STOP never merge. When the denials cannot share one row with them, they get a
 * row of their own. A small triangle under the strip points at each event.
 */
function layoutFlags(x, evs, X, G, Rt, cmp, fs, C, font) {
  x.font = '600 ' + (fs - 1) + 'px ' + font;
  const W = (s) => x.measureText(s).width + 12;
  const lab = (g) => (g.a === g.b ? (cmp ? 'D' : 'Denial ') + g.a : (cmp ? 'D' : 'Denials ') + g.a + '–' + g.b);
  const box = (cx, wd) => {
    const l = clamp(cx - wd / 2, G, Rt - wd);
    return { l, r: l + wd };
  };
  const fixed = [];
  for (const e of evs) {
    if (e.k === 'denial') continue;
    const text = e.k === 'limit' ? (cmp ? '→' : 'Limit ') + e.n : e.k === 'cal' ? (cmp ? 'Cal' : 'Calibration') : e.k === 'stop' ? 'STOP' : e.k === 'fault' ? (cmp ? 'Fault' : 'Sensor fault') : e.label;
    const color = e.k === 'orgasm' ? C.orgasm : e.k === 'limit' ? C.limit : e.k === 'stop' || e.k === 'fault' ? C.stop : C.text;
    const f = Object.assign({ text, cx: X(e.t), color }, box(X(e.t), W(text)));
    const prev = fixed[fixed.length - 1];
    if (prev && f.l < prev.r + 4) {
      if (prev.r + 4 + (f.r - f.l) > Rt) continue; // no room: its line and triangle stay
      const wd = f.r - f.l;
      f.l = prev.r + 4;
      f.r = f.l + wd;
    }
    fixed.push(f);
  }
  const stops = evs.filter((e) => e.k === 'denial');
  const run = (obst) => {
    const place = (g) => {
      let b = box((g.x0 + g.x1) / 2, W(lab(g)));
      const wd = b.r - b.l;
      for (const f of obst) {
        if (b.r + 4 > f.l && b.l < f.r + 4) b = (b.l + b.r) / 2 < (f.l + f.r) / 2 ? { l: f.l - 4 - wd, r: f.l - 4 } : { l: f.r + 4, r: f.r + 4 + wd };
      }
      return b;
    };
    const fits = (b, list) => b.l >= G && b.r <= Rt && !list.some((s) => b.r + 4 > s.l && b.l < s.r + 4);
    const out = [];
    let lost = false;
    for (const e of stops) {
      let g = { a: e.n, b: e.n, x0: X(e.t), x1: X(e.t) };
      let b = place(g);
      while (!fits(b, obst.concat(out)) && out.length) {
        const prev = out.pop();
        g = { a: prev.g.a, b: g.b, x0: prev.g.x0, x1: g.x1 };
        b = place(g);
      }
      if (fits(b, obst.concat(out))) out.push(Object.assign({ g, text: lab(g), color: C.limit }, b));
      else lost = true;
    }
    return { out, lost };
  };
  const row = (list, k) => list.map((f) => Object.assign(f, { row: k }));
  const r = run(fixed);
  const merged = r.out.some((s) => s.g.a !== s.g.b);
  if (!fixed.length || (!r.lost && !merged)) return { rows: 1, stops, items: row(fixed, 0).concat(row(r.out, 0)) };
  const r2 = run([]);
  if (r.lost === r2.lost && r.out.length >= r2.out.length) return { rows: 1, stops, items: row(fixed, 0).concat(row(r.out, 0)) };
  return { rows: 2, stops, items: row(r2.out, 0).concat(row(fixed, 1)) };
}

function drawFlags(x, fl, X, fs, C, font) {
  const H = 16;
  const rowY = (k) => 3 + k * 18;
  const base = rowY(fl.rows - 1) + H;
  x.font = '600 ' + (fs - 1) + 'px ' + font;
  x.textAlign = 'center';
  const tri = (cx) => {
    x.beginPath();
    x.moveTo(cx - 4, base + 1);
    x.lineTo(cx + 4, base + 1);
    x.lineTo(cx, base + 5);
    x.closePath();
    x.fill();
  };
  x.fillStyle = C.limit;
  for (const e of fl.stops) tri(X(e.t));
  for (const f of fl.items) {
    const y = rowY(f.row);
    rrect(x, f.l, y, f.r - f.l, H, 8);
    x.fillStyle = f.color;
    x.globalAlpha = 0.16;
    x.fill();
    x.globalAlpha = 0.7;
    x.strokeStyle = f.color;
    x.lineWidth = 1;
    x.stroke();
    x.globalAlpha = 1;
    x.fillText(f.text, (f.l + f.r) / 2, y + H / 2 + 0.5);
    if (f.cx != null) tri(f.cx);
  }
}

/*
 * Pointer handling on a chart canvas. geo() gives drawLanes' last result. A tap, or a hover with a
 * mouse, calls read(t). With pan (a recording): a drag moves the view, two fingers pinch, and
 * ctrl or cmd with the wheel zooms: view(t0, span).
 */
function chartPointer(cv, geo, read, pan) {
  const ptrs = new Map();
  let drag = null;
  let pinch = null;
  const px = (e) => e.clientX - cv.getBoundingClientRect().left;
  const tAt = (p) => geo() && geo().tAt(p);
  cv.addEventListener('pointerdown', (e) => {
    try {
      cv.setPointerCapture(e.pointerId);
    } catch (err) {
      // not capturable (a synthetic event): fine
    }
    ptrs.set(e.pointerId, px(e));
    const g = geo();
    if (!g) return;
    if (ptrs.size === 1) drag = { x0: px(e), t0: g.t0, span: g.t1 - g.t0, moved: false };
    if (ptrs.size === 2 && pan) {
      const [a, b] = [...ptrs.values()];
      pinch = { d0: Math.max(20, Math.abs(a - b)), c: (a + b) / 2, t0: g.t0, span: g.t1 - g.t0 };
      drag = null;
    }
  });
  cv.addEventListener('pointermove', (e) => {
    if (ptrs.has(e.pointerId)) ptrs.set(e.pointerId, px(e));
    const g = geo();
    if (!g) return;
    if (pinch && ptrs.size === 2) {
      const [a, b] = [...ptrs.values()];
      const ns = (pinch.span * pinch.d0) / Math.max(20, Math.abs(a - b));
      const f = (pinch.c - g.G) / g.pw;
      pan(pinch.t0 + f * pinch.span - f * ns, ns);
    } else if (drag && pan) {
      const dx = px(e) - drag.x0;
      if (Math.abs(dx) > 6) drag.moved = true;
      if (drag.moved) pan(drag.t0 - (dx / g.pw) * drag.span, drag.span);
    } else if (e.pointerType === 'mouse' && !ptrs.size) read(tAt(px(e)));
  });
  const up = (e) => {
    if (drag && !drag.moved && e.type === 'pointerup') read(tAt(px(e)));
    ptrs.delete(e.pointerId);
    if (ptrs.size < 2) pinch = null;
    if (!ptrs.size) drag = null;
  };
  cv.addEventListener('pointerup', up);
  cv.addEventListener('pointercancel', up);
  if (pan) {
    cv.addEventListener('wheel', (e) => {
      const g = geo();
      if (!(e.ctrlKey || e.metaKey) || !g) return;
      e.preventDefault();
      const f = Math.exp(clamp(e.deltaY, -60, 60) * 0.01);
      const tc = g.tAt(px(e));
      const span = g.t1 - g.t0;
      pan(tc - ((tc - g.t0) * span * f) / span, span * f);
    }, { passive: false });
  }
}

// The readout under a chart: the time, the state, the round, and each lane's value. Empty while
// no moment is chosen (no line of help at a chart).
function chartReadout(el, d, t, timeText, roundAt) {
  if (t == null || !d.t.length) {
    clear(el);
    return;
  }
  const i = sampleAt(d, t);
  if (inGap(d, i, t)) {
    clear(el, h('b', { text: timeText(t) }), h('span.muted', { text: 'no readings' }));
    return;
  }
  const key = (c, label, v, rest) => h('span', null, h('i', { style: 'background:var(' + c + ')' }), label + ' ', h('b', { text: v }), rest ? h('span.muted', { text: rest }) : null);
  const r = roundAt ? roundAt(d.t[i]) : '';
  clear(el, h('b', { text: timeText(d.t[i]) }), h('span.st', { 'data-st': d.st[i], text: ST_NAMES[d.st[i]] }), r ? h('span.muted', { text: r }) : null,
    key('--c-arousal', 'Arousal', String(Math.round(d.a[i])), ' / limit ' + d.lim[i]),
    key('--c-motor', 'Motor', Math.round((d.m[i] / 255) * 100) + '%'),
    key('--c-pressure', 'Pressure', '+' + Math.round(d.p[i])));
}

/*
 * The live chart: the readings of the last window (30 s, 2 or 5 min), redrawn at most once a
 * frame while the Live page shows. The cooldowns come from the readings' ctl, the denials from the
 * orgasm_denial events, pressure above rest from detectBaseline.
 */
class LiveChart {
  constructor(canvas, readout) {
    this.canvas = canvas;
    this.readoutEl = readout;
    this.windowMs = store_get('chartWindow2', 120000);
    this.showP = store_get('chartPressure', true);
    this.visible = false;
    this.raf = 0;
    this.cross = null;
    this.scale = 0;
    this.geo = null;
    this.reset();
    chartPointer(canvas, () => this.geo, (t) => {
      this.cross = t;
      this.readout();
      this.redraw();
    }, null);
    if (window.ResizeObserver) new ResizeObserver(() => this.redraw()).observe(canvas);
    canvas.repaint = () => this.redraw(); // ui.js repaintCharts
  }

  reset() {
    this.d = newSeries();
    this.ev = [];
    this.lastT = null;
    this.count = null; // the device's count of denials, and its time
    this.countT = -1;
    this.lastLim = null;
  }

  push(r) {
    const t = r.sampleMs != null ? r.sampleMs : r.millis;
    if (typeof t !== 'number') return;
    if (this.lastT != null && t < this.lastT - 2000) this.reset(); // the device restarted
    if (this.lastT != null && t <= this.lastT) return; // the same sample again
    const d = this.d;
    const lim = r.threshold != null ? r.threshold : (store.config && store.config.sensitivity_threshold) || 0;
    d.t.push(t);
    d.a.push(r.arousal || 0);
    d.lim.push(lim);
    d.m.push(r.motor || 0);
    d.p.push(typeof r.detectBaseline === 'number' ? Math.max(0, (r.pressure || 0) - r.detectBaseline) : 0);
    const auto = r.runMode === 'AUTOMAITC_CONTROL';
    d.st.push(r.runMode === 'PLUGIN_CONTROL' ? ST_PLUGIN : !auto ? ST_MANUAL : r.ctl === 'cooldown' ? ST_COOL : ST_RUN);
    if (this.lastLim != null && lim !== this.lastLim && auto) this.ev.push({ t, k: 'limit', n: lim });
    this.lastLim = lim;
    this.lastT = t;
    this.count = r.denials || 0;
    this.countT = r.millis;
    // Keep the longest window (5 min, page_live.js LIVE_WINDOWS) and a little more; trim in blocks.
    if (d.t.length > 500 && t - d.t[500] > 340000) {
      for (const k in d) d[k].splice(0, 500);
      const first = d.t[0];
      this.ev = this.ev.filter((e) => e.t >= first);
    }
    this.redraw();
  }

  // An event from the device: a denial (numbered by the device's count, as on its
  // screen and in the Live page's Denials), an orgasm, a mark, a STOP that
  // ended a running session (user_stop: the device's STOP button, this or another page or app), a
  // pressure sensor fault.
  event(e) {
    if (typeof e.millis !== 'number') return;
    let ev = null;
    if (e.name === 'orgasm_denial') {
      // A reading made after it has it in its count already.
      if (this.count == null) this.count = store.state ? store.state.denials || 0 : 0;
      if (this.countT < e.millis) {
        this.count++;
        this.countT = e.millis;
      }
      ev = { k: 'denial', n: this.count };
    } else if (e.name === 'orgasm_start') ev = { k: 'orgasm', label: 'Orgasm' };
    else if (e.name === 'mark') ev = { k: 'mark', label: 'M' + e.value };
    else if (e.name === 'user_stop') ev = { k: 'stop' };
    else if (e.name === 'sensor_fault' && e.value) ev = { k: 'fault' };
    if (!ev) return;
    ev.t = e.millis;
    this.ev.push(ev);
    this.redraw();
  }

  // Under the chart, and no line of help: nothing at all until a moment is first chosen, then
  // its place is kept (empty between moments), so what is below moves once and not again.
  readout() {
    if (this.cross == null) {
      if (!this.used) this.readoutEl.hidden = true;
      clear(this.readoutEl);
      return;
    }
    this.used = true;
    this.readoutEl.hidden = false;
    chartReadout(this.readoutEl, this.d, this.cross, (t) => (this.lastT - t < 500 ? 'now' : '−' + fmtDur(this.lastT - t)));
  }

  redraw() {
    if (!this.visible || this.raf) return;
    this.raf = requestAnimationFrame(() => {
      this.raf = 0;
      const t1 = this.lastT || 0;
      const t0 = t1 - this.windowMs;
      // The arousal scale follows slowly, so the line does not jump with every reading.
      let amax = 0;
      let lmax = 0;
      for (let i = sampleAt(this.d, t0); i < this.d.t.length; i++) {
        amax = Math.max(amax, this.d.a[i]);
        lmax = Math.max(lmax, this.d.lim[i]);
      }
      const want = Math.max(100, lmax * 1.25, amax * 1.1);
      this.scale = this.scale && Math.abs(want - this.scale) / want < 0.5 ? this.scale + (want - this.scale) * 0.08 : want;
      if (this.cross != null && this.cross < t0) this.cross = null;
      this.geo = drawLanes(this.canvas, this.d, this.ev, { t0, t1, showP: this.showP, cross: this.cross, live: true, yMax: this.scale });
    });
  }
}
