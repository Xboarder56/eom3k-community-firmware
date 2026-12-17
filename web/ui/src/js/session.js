// session.js: what this page has seen of the session: time, denials, how long the motor ran.
//
// A session runs while the device is in automatic or plugin mode. The device keeps no session
// figures, so these are counted here from the readings, on the device's clock (millis): only
// while this page is open and connected. Time and denials are right across a gap in the readings
// (a hidden tab, a reconnect); the motor's share is of the time actually watched. A session that
// was already under way at this page's first reading is marked "joined". The last finished one
// of a minute or more is kept in this browser (localStorage), for the Live page.

const SESSION_KEEP_MS = 60000;

const session = {
  cur: null,
  last: store_get('lastSession', null),
  seenManual: false,

  feed(r) {
    const t = r.millis;
    if (typeof t !== 'number' || !r.runMode) return;
    const active = r.runMode !== 'MANUAL_CONTROL';
    let c = this.cur;
    // The device restarted: its clock began again.
    if (c && t < c.seenT - 2000) {
      this.end();
      c = null;
    }
    if (!c) {
      if (!active) {
        this.seenManual = true;
        return;
      }
      c = this.cur = { t0: t, joined: !this.seenManual, mode: r.runMode, endT: t, seenT: t, d: r.denials || 0, denials: 0,
        denialT: null, motorMs: 0, watchedMs: 0, peak: 0 };
    }
    const dt = t - c.seenT;
    c.seenT = t;
    if (!active) {
      this.seenManual = true;
      // Ended somewhere since the last reading: at this one if they are close together.
      if (dt >= 0 && dt < 2000) c.endT = t;
      this.end();
      return;
    }
    if (dt > 0 && dt < 2000) {
      c.watchedMs += dt;
      if (r.motor > 0) c.motorMs += dt;
    }
    c.endT = t;
    c.mode = r.runMode;
    const d = r.denials || 0;
    // The device's count only goes down when it is reset: start again from there.
    if (d > c.d) {
      c.denials += d - c.d;
      c.denialT = t;
    }
    c.d = d;
    if (r.arousal > c.peak) c.peak = r.arousal;
  },

  end() {
    const c = this.cur;
    this.cur = null;
    if (!c || c.endT - c.t0 < SESSION_KEEP_MS) return;
    this.last = this.summary(c);
    this.last.endedAt = Date.now();
    store_put('lastSession', this.last);
  },

  summary(c) {
    return { ms: c.endT - c.t0, denials: c.denials, motorMs: c.motorMs, watchedMs: c.watchedMs, peak: c.peak, joined: c.joined,
      mode: c.mode, sinceDenialMs: c.denialT == null ? null : c.endT - c.denialT };
  },

  forget() {
    this.last = null;
    store_put('lastSession', null);
  },
};

// The figures of a session summary as [label, value] pairs.
function sessionFacts(s, running) {
  const facts = [
    ['Time', fmtDur(s.ms) + (s.joined ? '+' : '')],
    ['Denials', s.denials + (s.denials > 1 && s.ms > 0 ? ', one every ' + fmtDur(s.ms / s.denials) : '')],
  ];
  if (running && s.sinceDenialMs != null) facts.push(['Last denial', fmtDur(s.sinceDenialMs) + ' ago']);
  if (s.watchedMs > 5000) facts.push(['Motor running', Math.round((s.motorMs / s.watchedMs) * 100) + '% of the time']);
  facts.push(['Highest arousal', s.peak]);
  return facts;
}
