"""The page `replay.py report` writes: one HTML file, no other files, nothing from the network.

Three charts over one time axis (pressure, arousal against the limit, motor), each with its own
scale, with the stops, orgasm reports and marks drawn through all three. Pressure is the
recording's; arousal and motor are the replay's, with the recording's behind them in grey.
"""
import html
import json

PX_PER_SECOND = 4
MIN_WIDTH, MAX_WIDTH = 900, 12000
LEFT, RIGHT, TOP = 58, 18, 46
PANELS = (("pressure", 150), ("arousal", 150), ("motor", 84))
GAP = 30

CSS = """
.viz-root { color-scheme: light; --surface: #ffffff; --surface-2: #f4f4f4; --text: #191919;
  --text-2: #666666; --grid: #e4e4e4; --replay: #257de0; --recorded: #9a9a9a; --stop: #f47230;
  --mark: #00b894; --report: #191919; }
@media (prefers-color-scheme: dark) { .viz-root { color-scheme: dark; --surface: #191919;
  --surface-2: #242424; --text: #efefef; --text-2: #9c9c9c; --grid: #333333; --replay: #338ced;
  --recorded: #6f6f6f; --stop: #e76624; --mark: #00a888; --report: #efefef; } }
body { margin: 0; }
.viz-root { background: var(--surface); color: var(--text); padding: 24px 28px 48px;
  font: 14px/1.5 system-ui, -apple-system, "Segoe UI", sans-serif; min-height: 100vh; }
h1 { font-size: 20px; margin: 0 0 4px; } h2 { font-size: 15px; margin: 28px 0 8px; }
p, li { max-width: 78ch; } .muted { color: var(--text-2); }
pre { background: var(--surface-2); padding: 10px 12px; white-space: pre-wrap; font-size: 12.5px; }
.scroll { overflow-x: auto; position: relative; border: 1px solid var(--grid); }
svg text { fill: var(--text-2); font: 11px system-ui, -apple-system, "Segoe UI", sans-serif; }
svg .title { fill: var(--text); font-weight: 600; font-size: 12px; }
.legend { display: flex; flex-wrap: wrap; gap: 4px 18px; margin: 8px 0; font-size: 12.5px; }
.legend svg { vertical-align: middle; margin-right: 5px; }
table { border-collapse: collapse; font-size: 13px; }
th, td { text-align: left; padding: 3px 14px 3px 0; border-bottom: 1px solid var(--grid); }
th { color: var(--text-2); font-weight: 500; }
#tip { position: fixed; pointer-events: none; display: none; background: var(--surface);
  border: 1px solid var(--grid); padding: 6px 9px; font-size: 12px; box-shadow: 0 2px 8px #0003;
  white-space: nowrap; z-index: 2; }
#tip b { font-weight: 600; } #tip i { display: inline-block; width: 12px; height: 2px;
  vertical-align: middle; margin-right: 6px; }
"""

SCRIPT = """
(function () {
  var data = JSON.parse(document.getElementById('columns').textContent);
  var svg = document.getElementById('chart'), tip = document.getElementById('tip');
  var hair = document.getElementById('hair');
  function row(color, label, value) {
    var line = document.createElement('div'), key = document.createElement('i');
    key.style.background = color; line.appendChild(key);
    var strong = document.createElement('b'); strong.textContent = value; line.appendChild(strong);
    line.appendChild(document.createTextNode(' ' + label)); return line;
  }
  svg.addEventListener('pointermove', function (event) {
    var box = svg.getBoundingClientRect(), col = Math.round(event.clientX - box.left - data.left);
    if (col < 0 || col >= data.t.length || data.t[col] === null) { tip.style.display = 'none';
      hair.style.display = 'none'; return; }
    hair.style.display = ''; hair.setAttribute('x1', data.left + col); hair.setAttribute('x2', data.left + col);
    tip.textContent = '';
    var head = document.createElement('div'); head.textContent = data.t[col]; tip.appendChild(head);
    tip.appendChild(row('var(--replay)', 'pressure', data.pressure[col]));
    tip.appendChild(row('var(--replay)', 'arousal (limit ' + data.limit[col] + ')', data.arousal[col]));
    tip.appendChild(row('var(--recorded)', 'arousal recorded', data.arousal_rec[col]));
    tip.appendChild(row('var(--replay)', 'motor', data.motor[col]));
    tip.appendChild(row('var(--recorded)', 'motor recorded', data.motor_rec[col]));
    tip.style.display = 'block';
    var x = event.clientX + 14, y = event.clientY + 14;
    if (x + tip.offsetWidth > window.innerWidth - 8) x = event.clientX - tip.offsetWidth - 14;
    tip.style.left = x + 'px'; tip.style.top = y + 'px';
  });
  svg.addEventListener('pointerleave', function () { tip.style.display = 'none'; hair.style.display = 'none'; });
})();
"""


def _columns(rec, width, first=0, end=None):
    """Row numbers per pixel column (of rows first..end-1)."""
    t0, t1 = rec.ms[0], rec.ms[-1]
    span = max(t1 - t0, 1)
    columns = [[] for _ in range(width)]
    for i in range(first, len(rec) if end is None else end):
        columns[min(width - 1, int((rec.ms[i] - t0) * (width - 1) / span))].append(i)
    return columns


def _envelope(columns, values, scale):
    """A polyline through the lowest and highest value of every pixel column."""
    points = []
    for x, rows in enumerate(columns):
        if not rows:
            continue
        low = min(rows, key=lambda i: values[i])
        high = max(rows, key=lambda i: values[i])
        first, second = (low, high) if low <= high else (high, low)
        points.append("%d,%.1f" % (LEFT + x, scale(values[first])))
        if values[second] != values[first]:
            points.append("%d,%.1f" % (LEFT + x, scale(values[second])))
    return " ".join(points)


def _ticks(low, high, count=4):
    span = max(high - low, 1)
    step = 1
    for candidate in (1, 2, 5, 10, 20, 25, 50, 100, 200, 250, 500, 1000, 2000):
        step = candidate
        if span / candidate <= count:
            break
    first = (int(low) // step + (1 if low % step else 0)) * step
    return list(range(first, int(high) + 1, step))


def render(rec, res, outcome, check, changed, summary, clock, open_loop, all_auto, near_breaks=()):
    esc = html.escape
    seconds = (rec.ms[-1] - rec.ms[0]) / 1000.0
    width = int(min(MAX_WIDTH, max(MIN_WIDTH, seconds * PX_PER_SECOND)))
    columns = _columns(rec, width)
    span = max(rec.ms[-1] - rec.ms[0], 1)

    def x_of(row):
        return LEFT + (rec.ms[row] - rec.ms[0]) * (width - 1) / span

    tops = {}
    y = TOP
    for name, height in PANELS:
        tops[name] = (y, height)
        y += height + GAP
    total_height = y - GAP + (40 if len(rec.segments) > 1 else 26)
    bottom = y - GAP

    def scaler(name, low, high):
        top, height = tops[name]
        return lambda value: top + height - (value - low) * height / max(high - low, 1)

    p_low, p_high = min(rec.pressure), max(rec.pressure)
    pad = max(10, (p_high - p_low) // 12)
    p_low, p_high = max(0, p_low - pad), p_high + pad
    a_high = max(max(res.arousal), max(rec.arousal), max(res.threshold)) * 1.08 + 1
    scale_p = scaler("pressure", p_low, p_high)
    scale_a = scaler("arousal", 0, a_high)
    scale_m = scaler("motor", 0, 255)

    out = []
    add = out.append
    add('<svg id="chart" width="%d" height="%d" role="img" aria-label="Pressure, arousal and motor '
        'over the recording">' % (LEFT + width + RIGHT, total_height))

    # Automatic mode, as a band behind the charts.
    modes = rec.mode_at() if not all_auto else ["auto"] * len(rec)
    start = None
    for i in range(len(rec) + 1):
        auto = i < len(rec) and modes[i] == "auto"
        if auto and start is None:
            start = i
        if not auto and start is not None:
            add('<rect x="%.1f" y="%d" width="%.1f" height="%d" fill="var(--surface-2)"><title>'
                'automatic mode</title></rect>' % (x_of(start), TOP, max(1, x_of(i - 1) - x_of(start)), bottom - TOP))
            start = None

    # Grid and axes: one scale per chart.
    for name, low, high, scale, label in (
        ("pressure", p_low, p_high, scale_p, "Pressure (sensor counts) and the detector's baseline"),
        ("arousal", 0, a_high, scale_a, "Arousal and the limit"),
        ("motor", 0, 255, scale_m, "Motor speed (0-255)"),
    ):
        top, height = tops[name]
        add('<text class="title" x="%d" y="%d">%s</text>' % (LEFT, top - 8, esc(label)))
        for tick in _ticks(low, high):
            ty = scale(tick)
            add('<line x1="%d" x2="%d" y1="%.1f" y2="%.1f" stroke="var(--grid)"/>' % (LEFT, LEFT + width, ty, ty))
            add('<text x="%d" y="%.1f" text-anchor="end">%d</text>' % (LEFT - 6, ty + 4, tick))
    step_s = 30 if seconds <= 1800 else 60
    tick_s = 0
    while tick_s <= seconds:
        tx = LEFT + tick_s * 1000.0 * (width - 1) / span
        add('<line x1="%.1f" x2="%.1f" y1="%d" y2="%d" stroke="var(--grid)"/>' % (tx, tx, bottom, bottom + 4))
        add('<text x="%.1f" y="%d" text-anchor="middle">%s</text>' % (tx, bottom + 16, clock(rec.ms[0] + tick_s * 1000)[:-2]))
        tick_s += step_s

    # Lines: the recording behind (grey), the replay in front.
    def line(points, color, extra=""):
        add('<polyline points="%s" fill="none" stroke="%s" stroke-width="1.5" stroke-linejoin="round" %s/>'
            % (points, color, extra))

    # A file read in segments (restarts, long gaps): no line across a break, and the break drawn
    # as a hatched band with what it was.
    segments = rec.segments
    pieces = [columns] if len(segments) <= 1 else [_columns(rec, width, seg.first, seg.end) for seg in segments]
    if len(segments) > 1:
        add('<defs><pattern id="hatch" width="6" height="6" patternUnits="userSpaceOnUse" '
            'patternTransform="rotate(45)"><line x1="0" y1="0" x2="0" y2="6" stroke="var(--text-2)" '
            'stroke-width="1.2"/></pattern></defs>')
        for seg in segments[1:]:
            x0, x1 = x_of(seg.first - 1), x_of(seg.first)
            add('<g><title>%s: the replay starts afresh here</title><rect x="%.1f" y="%d" width="%.1f" '
                'height="%d" fill="url(#hatch)" opacity="0.5"/><text x="%.1f" y="%d" text-anchor="middle" '
                'style="fill:var(--text)">%s</text></g>' % (
                    esc(seg.label()), x0, TOP, max(3.0, x1 - x0), bottom - TOP, (x0 + x1) / 2,
                    bottom + 30, esc(seg.label())))

    def lines(values, scale, color, extra=""):
        for piece in pieces:
            line(_envelope(piece, values, scale), color, extra)

    lines(res.baseline, scale_p, "var(--recorded)", 'stroke-dasharray="4 3"')
    lines(rec.pressure, scale_p, "var(--replay)")
    lines(rec.arousal, scale_a, "var(--recorded)")
    lines(res.arousal, scale_a, "var(--replay)")
    lines(res.threshold, scale_a, "var(--text)", 'stroke-dasharray="6 4" stroke-width="1"')
    add('<text x="%d" y="%.1f" text-anchor="end" style="fill:var(--text)">limit</text>'
        % (LEFT + width - 4, scale_a(res.threshold[-1]) - 5))
    lines(rec.motor, scale_m, "var(--recorded)")
    lines(res.motor, scale_m, "var(--replay)")

    # Events, through all three charts. Glyph and colour both say which is which.
    def event(row, color, glyph, title, dash="", level=0):
        ex = x_of(row)
        add('<g><title>%s at %s</title><line x1="%.1f" x2="%.1f" y1="%d" y2="%d" stroke="%s" '
            'stroke-width="1.5" %s/><text x="%.1f" y="%d" text-anchor="middle" style="fill:%s;font-size:12px">'
            '%s</text></g>' % (esc(title), clock(rec.ms[row]), ex, ex, TOP - 4, bottom, color,
                               'stroke-dasharray="%s"' % dash if dash else "", ex, 12 + level * 11, color, glyph))

    for row, _ in outcome.recorded_stops:
        event(row, "var(--recorded)", "&#9661;", "recorded stop", "3 3", 1)
    for row, _ in outcome.recorded_reports:
        event(row, "var(--recorded)", "&#9675;", "recorded orgasm report", "3 3", 1)
    for row, name in outcome.marks:
        event(row, "var(--mark)", "&#9670;", name)
    for row in outcome.stops:
        event(row, "var(--stop)", "&#9660;", "replay stop")
    for row in outcome.reports:
        event(row, "var(--report)", "&#9679;", "replay orgasm report", "8 3")
    add('<line id="hair" y1="%d" y2="%d" stroke="var(--text-2)" stroke-width="1" style="display:none"/>' % (TOP, bottom))
    add("</svg>")
    chart = "\n".join(out)

    def last(values):
        return [values[rows[-1]] if rows else None for rows in columns]

    data = {
        "left": LEFT,
        "t": [clock(rec.ms[rows[-1]]) if rows else None for rows in columns],
        "pressure": last(rec.pressure), "arousal": last(res.arousal), "arousal_rec": last(rec.arousal),
        "limit": last(res.threshold), "motor": last(res.motor), "motor_rec": last(rec.motor),
    }

    def key(color, glyph=None, dash=""):
        if glyph:
            return '<svg width="14" height="14"><text x="7" y="11" text-anchor="middle" style="fill:%s;font-size:12px">%s</text></svg>' % (color, glyph)
        return '<svg width="22" height="10"><line x1="0" x2="22" y1="5" y2="5" stroke="%s" stroke-width="2" %s/></svg>' % (
            color, 'stroke-dasharray="%s"' % dash if dash else "")

    legend = "".join("<span>%s%s</span>" % item for item in (
        (key("var(--replay)"), "pressure (recorded); arousal and motor of the replay"),
        (key("var(--recorded)"), "arousal and motor as recorded"),
        (key("var(--recorded)", dash="4 3"), "detector baseline"),
        (key("var(--text)", dash="6 4"), "limit"),
        (key("var(--stop)", "&#9660;"), "replay stop"),
        (key("var(--report)", "&#9679;"), "replay orgasm report"),
        (key("var(--mark)", "&#9670;"), "mark"),
        (key("var(--recorded)", "&#9661;"), "recorded stop"),
        (key("var(--recorded)", "&#9675;"), "recorded orgasm report"),
        ('<svg width="14" height="12"><rect width="14" height="12" fill="var(--surface-2)" stroke="var(--grid)"/></svg>', "automatic mode"),
    ))

    parts = ['<!DOCTYPE html>\n<html lang="en"><head><meta charset="utf-8">'
             '<meta name="viewport" content="width=device-width, initial-scale=1">'
             "<title>Replay report</title><style>%s</style></head><body><div class=\"viz-root\">" % CSS]
    parts.append("<h1>Replay report</h1>")
    parts.append("<pre>%s</pre>" % esc("\n".join(summary)))
    if changed or all_auto:
        what = ["%s %s -> %s" % item for item in changed]
        if all_auto:
            what.append("automatic mode for the whole recording")
        parts.append("<p><b>What if:</b> %s</p>" % esc(", ".join(what)))
    else:
        parts.append("<p>No setting changed: this is the replay that the check compares with the recording.</p>")
    if check is not None:
        parts.append("<h2>Check: %s</h2><pre>%s</pre>" % (
            "the replay reproduces this recording" if check.ok else "the replay does NOT reproduce this recording",
            esc("\n".join(check.lines))))
        if not check.ok:
            parts.append("<p>Run <code>replay.py check</code> for what to do about it. Until it passes, "
                         "do not rely on what-if results for this recording.</p>")
    parts.append("<h2>Charts</h2><div class=\"legend\">%s</div>" % legend)
    parts.append('<div class="scroll">%s</div><div id="tip"></div>' % chart)
    parts.append('<p class="muted">Move the pointer over the charts for the values. Each chart has '
                 "its own scale. Scroll sideways for the rest of the recording.</p>")
    parts.append("<h2>Stops in the replay: %d (the recording has %d)</h2>" % (
        len(outcome.stops), len(outcome.recorded_stops)))
    rows = outcome.stop_table()
    if rows:
        head = ["#", "time", "arousal / limit", "motor before", "nearest mark", "nearest recorded stop",
                "nearest recorded orgasm report"]
        parts.append("<table><tr>%s</tr>%s</table>" % (
            "".join("<th>%s</th>" % esc(h) for h in head),
            "".join("<tr>%s</tr>" % "".join("<td>%s</td>" % esc(cell) for cell in row) for row in rows)))
    parts.append("<p>Orgasm reports in the replay: %s. Clench starts: %d.</p>" % (
        esc(", ".join(clock(rec.ms[i]) for i in outcome.reports) or "none"), len(outcome.edges)))
    parts.append("<h2>What this does not tell you</h2><p>%s</p>" % esc(open_loop))
    for text in near_breaks:
        parts.append("<p>%s</p>" % esc(text))
    parts.append("<p>The motor's effect on the pressure is not simulated, and one recording of one "
                 "person on one day is not advice on what the settings should be.</p>")
    parts.append('<script type="application/json" id="columns">%s</script>' % json.dumps(data).replace("</", "<\\/"))
    parts.append("<script>%s</script></div></body></html>\n" % SCRIPT)
    return "\n".join(parts)
