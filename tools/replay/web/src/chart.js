/*
 * chart.js: the charts of the page, on one canvas with one time axis: a lane of events, the
 * pressure, arousal with the limit, and the motor. The replay is drawn over the recording.
 *
 * Mouse: drag across to zoom in, double-click for the whole recording. Touch: one finger reads
 * values, two fingers zoom and move. Keyboard (with the chart focused): arrows, + and -, 0.
 * The row last pointed at stays marked when the pointer leaves, so its values can be watched
 * while a setting is changed.
 */
var ReplayChart = (function () {
    "use strict";

    var LEFT = 46, RIGHT = 10;
    var MIN_SPAN_MS = 2000;

    function Chart(canvas, onHover) {
        this.canvas = canvas;
        this.ctx = canvas.getContext("2d");
        this.onHover = onHover || function () {};
        this.data = null; // {rec, res, outcome}
        this.t0 = 0;
        this.t1 = 1;
        this.hover = -1; // row under the pointer
        this.band = null; // [x0, x1] while dragging a range
        this.pending = false;
        this.touches = {};
        this.listen();
    }

    Chart.prototype.setData = function (data, keepView) {
        var had = this.data;
        this.data = data;
        if (!data) return this.request();
        var ms = data.rec.ms;
        if (!keepView || !had) {
            this.t0 = ms[0];
            this.t1 = ms[ms.length - 1];
        }
        // Stretches the replay is not in automatic mode: nothing stops the motor there.
        var idle = [], from = -1, ctl = data.res.ctl;
        for (var i = 0; i < ctl.length; i++) {
            if (ctl[i] < 0 && from < 0) from = i;
            if (ctl[i] >= 0 && from >= 0) {
                idle.push([from, i]);
                from = -1;
            }
        }
        if (from >= 0) idle.push([from, ctl.length - 1]);
        this.idle = idle;
        // A file read in segments (restarts, long gaps): no line across a break.
        var segments = data.rec.segments || [];
        this.breaks = segments.slice(1);
        this.firsts = null;
        if (this.breaks.length) {
            this.firsts = new Uint8Array(ms.length);
            this.breaks.forEach(function (seg) {
                this.firsts[seg.first] = 1;
            }, this);
        }
        if (this.hover >= ms.length) this.hover = -1;
        this.request();
        if (this.hover >= 0) this.onHover(this.hover);
    };

    Chart.prototype.whole = function () {
        var ms = this.data.rec.ms;
        return [ms[0], ms[ms.length - 1]];
    };

    Chart.prototype.setView = function (t0, t1) {
        if (!this.data) return;
        var whole = this.whole();
        var span = Math.min(Math.max(t1 - t0, MIN_SPAN_MS), whole[1] - whole[0]);
        if (whole[1] - whole[0] < MIN_SPAN_MS) span = whole[1] - whole[0];
        var middle = (t0 + t1) / 2;
        t0 = middle - span / 2;
        if (t0 < whole[0]) t0 = whole[0];
        if (t0 + span > whole[1]) t0 = whole[1] - span;
        this.t0 = t0;
        this.t1 = t0 + span;
        this.request();
    };

    Chart.prototype.reset = function () {
        if (this.data) this.setView.apply(this, this.whole());
    };

    /** factor < 1 zooms in. around: a time to keep in place (default: the middle). */
    Chart.prototype.zoom = function (factor, around) {
        if (around === undefined) around = (this.t0 + this.t1) / 2;
        var t0 = around - (around - this.t0) * factor;
        this.setView(t0, t0 + (this.t1 - this.t0) * factor);
    };

    /** By a share of what is shown: -0.5 is half a screen to the left. */
    Chart.prototype.pan = function (share) {
        var by = (this.t1 - this.t0) * share;
        this.setView(this.t0 + by, this.t1 + by);
    };

    /** Centre on the next (+1) or previous (-1) stop of the replay, a minute wide at most. */
    Chart.prototype.jump = function (direction) {
        if (!this.data) return false;
        var ms = this.data.rec.ms, stops = this.data.outcome.stops;
        var middle = (this.t0 + this.t1) / 2, found = -1;
        for (var k = 0; k < stops.length; k++) {
            var t = ms[stops[direction > 0 ? k : stops.length - 1 - k]];
            if (direction > 0 ? t > middle + 50 : t < middle - 50) {
                found = t;
                break;
            }
        }
        if (found < 0) return false;
        var span = Math.min(this.t1 - this.t0, 60000);
        this.setView(found - span / 2, found + span / 2);
        return true;
    };

    Chart.prototype.request = function () {
        if (this.pending) return;
        this.pending = true;
        var self = this;
        requestAnimationFrame(function () {
            self.pending = false;
            self.draw();
        });
    };

    // ---- geometry ----

    Chart.prototype.layout = function () {
        var width = this.canvas.clientWidth || 600;
        var small = width < 560;
        var y = 2;
        var panel = function (height) {
            var box = { top: y, height: height };
            y += height + 14;
            return box;
        };
        var out = {
            width: width, small: small, plot: width - LEFT - RIGHT,
            lanes: panel(34),
            pressure: panel(small ? 92 : 140),
            arousal: panel(small ? 128 : 190),
            motor: panel(small ? 54 : 80),
        };
        out.axis = y - 10;
        out.height = y + 10;
        return out;
    };

    Chart.prototype.xOf = function (t, lay) {
        return LEFT + (t - this.t0) / (this.t1 - this.t0) * lay.plot;
    };

    Chart.prototype.tOf = function (x, lay) {
        return this.t0 + (x - LEFT) / lay.plot * (this.t1 - this.t0);
    };

    /** The first row at or after time t. */
    function rowAt(ms, t) {
        var low = 0, high = ms.length;
        while (low < high) {
            var middle = (low + high) >> 1;
            if (ms[middle] < t) low = middle + 1;
            else high = middle;
        }
        return low;
    }

    function nearestRow(ms, t) {
        var i = rowAt(ms, t);
        if (i >= ms.length) return ms.length - 1;
        if (i > 0 && t - ms[i - 1] < ms[i] - t) return i - 1;
        return i;
    }

    function niceStep(span, most) {
        var raw = span / Math.max(most, 1);
        var power = Math.pow(10, Math.floor(Math.log(raw) / Math.LN10));
        var steps = [1, 2, 5, 10];
        for (var k = 0; k < steps.length; k++) if (steps[k] * power >= raw) return steps[k] * power;
        return 10 * power;
    }

    var TIME_STEPS = [1, 2, 5, 10, 15, 30, 60, 120, 300, 600, 900, 1800, 3600];

    function timeLabel(ms, step) {
        var sign = ms < 0 ? "-" : "";
        var seconds = Math.round(Math.abs(ms) / 1000);
        var text = Math.floor(seconds / 60) + ":" + ("0" + seconds % 60).slice(-2);
        return sign + text;
    }

    // ---- drawing ----

    Chart.prototype.colours = function () {
        var style = getComputedStyle(this.canvas);
        var get = function (name) {
            return style.getPropertyValue(name).trim();
        };
        return {
            text: get("--text"), muted: get("--muted"), grid: get("--c-grid"), surface: get("--surface"),
            pressure: get("--c-pressure"), baseline: get("--c-baseline"), arousal: get("--c-arousal"),
            limit: get("--c-limit"), motor: get("--c-motor"), recorded: get("--c-recorded"),
            stop: get("--c-stop"), stopInk: get("--c-stop-ink"), orgasm: get("--c-orgasm"), mark: get("--c-mark"), idle: get("--c-idle"),
            font: style.fontFamily,
        };
    };

    /**
     * One series between rows i0 and i1, as the lowest and highest value of each pixel column.
     * `gap`: a value that means "no value" (the line is broken there). `firsts`: rows where a
     * segment starts (the line is broken before them), or null.
     */
    function trace(ctx, ms, ys, i0, i1, xOf, yOf, gap, firsts) {
        var column = -1, first = 0, low = 0, high = 0, last = 0, drawing = false, any = false;
        var flush = function () {
            if (!any) return;
            if (!drawing) ctx.moveTo(column, yOf(first));
            else ctx.lineTo(column, yOf(first));
            if (low !== high) {
                ctx.lineTo(column, yOf(low));
                ctx.lineTo(column, yOf(high));
            }
            ctx.lineTo(column, yOf(last));
            drawing = true;
            any = false;
        };
        ctx.beginPath();
        for (var i = i0; i <= i1; i++) {
            var value = ys[i];
            if (firsts && firsts[i] && i > i0) {
                flush();
                drawing = false;
                column = -1;
            }
            if (value === gap) {
                flush();
                drawing = false;
                column = -1;
                continue;
            }
            var x = Math.round(xOf(ms[i]) * 2) / 2;
            if (x !== column || !any) {
                flush();
                column = x;
                first = low = high = last = value;
                any = true;
            } else {
                if (value < low) low = value;
                if (value > high) high = value;
                last = value;
            }
        }
        flush();
        ctx.stroke();
    }

    function range(arrays, i0, i1, gap) {
        var low = Infinity, high = -Infinity;
        arrays.forEach(function (ys) {
            for (var i = i0; i <= i1; i++) {
                var value = ys[i];
                if (value === gap) continue;
                if (value < low) low = value;
                if (value > high) high = value;
            }
        });
        return low <= high ? [low, high] : [0, 1];
    }

    Chart.prototype.draw = function () {
        var canvas = this.canvas, ctx = this.ctx, self = this;
        var lay = this.layout();
        var ratio = window.devicePixelRatio || 1;
        if (canvas.width !== Math.round(lay.width * ratio) || canvas.height !== Math.round(lay.height * ratio)) {
            canvas.style.height = lay.height + "px";
            canvas.width = Math.round(lay.width * ratio);
            canvas.height = Math.round(lay.height * ratio);
        }
        ctx.setTransform(ratio, 0, 0, ratio, 0, 0);
        ctx.clearRect(0, 0, lay.width, lay.height);
        if (!this.data) return;
        var c = this.colours();
        var rec = this.data.rec, res = this.data.res, outcome = this.data.outcome;
        var ms = rec.ms;
        var i0 = Math.max(rowAt(ms, this.t0) - 1, 0);
        var i1 = Math.min(rowAt(ms, this.t1), ms.length - 1);
        var xOf = function (t) {
            return self.xOf(t, lay);
        };
        ctx.font = "11px " + c.font;
        ctx.textBaseline = "middle";
        ctx.lineJoin = "round";

        // Time axis.
        var seconds = (this.t1 - this.t0) / 1000;
        var step = TIME_STEPS[TIME_STEPS.length - 1];
        for (var k = 0; k < TIME_STEPS.length; k++) {
            if (seconds / TIME_STEPS[k] <= Math.max(lay.plot / 80, 2)) {
                step = TIME_STEPS[k];
                break;
            }
        }
        var ticks = [];
        for (var t = Math.ceil(this.t0 / (step * 1000)) * step * 1000; t <= this.t1; t += step * 1000) ticks.push(t);

        var frame = function (box, title, low, high, yTicks) {
            var yOf = function (value) {
                return box.top + box.height - (value - low) / (high - low || 1) * box.height;
            };
            ctx.strokeStyle = c.grid;
            ctx.lineWidth = 1;
            ctx.beginPath();
            ticks.forEach(function (tick) {
                var x = Math.round(xOf(tick)) + 0.5;
                ctx.moveTo(x, box.top);
                ctx.lineTo(x, box.top + box.height);
            });
            (yTicks || []).forEach(function (value) {
                var y = Math.round(yOf(value)) + 0.5;
                ctx.moveTo(LEFT, y);
                ctx.lineTo(LEFT + lay.plot, y);
            });
            ctx.stroke();
            ctx.fillStyle = c.muted;
            ctx.textAlign = "right";
            (yTicks || []).forEach(function (value) {
                ctx.fillText(String(value), LEFT - 6, yOf(value));
            });
            ctx.textAlign = "left";
            ctx.fillStyle = c.text;
            ctx.fillText(title, LEFT + 6, box.top + 9);
            return yOf;
        };
        var yTicksFor = function (low, high, most) {
            var by = niceStep(high - low, most);
            var out = [];
            for (var value = Math.ceil(low / by) * by; value <= high; value += by) out.push(Math.round(value));
            return out;
        };
        var clip = function (box, draw) {
            ctx.save();
            ctx.beginPath();
            ctx.rect(LEFT, box.top - 1, lay.plot, box.height + 2);
            ctx.clip();
            draw();
            ctx.restore();
        };

        // Not in automatic mode: shaded in the arousal and motor panels.
        var shade = function (box) {
            ctx.fillStyle = c.idle;
            self.idle.forEach(function (stretch) {
                if (ms[stretch[1]] < self.t0 || ms[stretch[0]] > self.t1) return;
                var x0 = Math.max(xOf(ms[stretch[0]]), LEFT);
                var x1 = Math.min(xOf(ms[stretch[1]]), LEFT + lay.plot);
                ctx.fillRect(x0, box.top, x1 - x0, box.height);
            });
        };

        // Breaks between segments (a restart, a long gap): hatched, the replay starts afresh after.
        var hatch = function (box, label) {
            self.breaks.forEach(function (seg) {
                var ta = ms[seg.first - 1], tb = ms[seg.first];
                if (tb < self.t0 || ta > self.t1) return;
                var x0 = Math.max(xOf(ta), LEFT), x1 = Math.min(xOf(tb), LEFT + lay.plot);
                if (x1 - x0 < 4) {
                    x0 = (x0 + x1) / 2 - 2;
                    x1 = x0 + 4;
                }
                ctx.save();
                ctx.beginPath();
                ctx.rect(x0, box.top, x1 - x0, box.height);
                ctx.clip();
                ctx.fillStyle = c.surface;
                ctx.fillRect(x0, box.top, x1 - x0, box.height);
                ctx.strokeStyle = c.muted;
                ctx.globalAlpha = 0.6;
                ctx.lineWidth = 1;
                ctx.beginPath();
                for (var d = x0 - box.height; d < x1; d += 6) {
                    ctx.moveTo(d, box.top + box.height);
                    ctx.lineTo(d + box.height, box.top);
                }
                ctx.stroke();
                ctx.restore();
                if (label) {
                    ctx.fillStyle = c.text;
                    ctx.textAlign = x1 + 120 < LEFT + lay.plot ? "left" : "right";
                    ctx.fillText(seg.label(), ctx.textAlign === "left" ? x1 + 4 : x0 - 4, box.top + 22);
                    ctx.textAlign = "left";
                }
            });
        };

        // Vertical lines for stops and orgasm reports, through all three panels.
        var guides = function (box) {
            var line = function (rows, colour, dashed) {
                ctx.strokeStyle = colour;
                ctx.lineWidth = 1;
                ctx.setLineDash(dashed ? [3, 3] : []);
                ctx.beginPath();
                rows.forEach(function (row) {
                    var time = ms[row];
                    if (time < self.t0 || time > self.t1) return;
                    var x = Math.round(xOf(time)) + 0.5;
                    ctx.moveTo(x, box.top);
                    ctx.lineTo(x, box.top + box.height);
                });
                ctx.stroke();
                ctx.setLineDash([]);
            };
            var rowsOf = function (items) {
                return items.map(function (item) {
                    return item[0];
                });
            };
            line(rowsOf(outcome.recordedStops), c.recorded, true);
            line(rowsOf(outcome.recordedReports), c.recorded, true);
            line(outcome.stops, c.stop, false);
            line(outcome.reports, c.orgasm, false);
        };

        // Pressure, with the detector's resting baseline.
        var span = range([rec.pressure], i0, i1);
        var pad = Math.max((span[1] - span[0]) * 0.08, 4);
        var low = span[0] - pad, high = span[1] + pad;
        var yOf = frame(lay.pressure, "Pressure", low, high, yTicksFor(low, high, lay.small ? 3 : 4));
        clip(lay.pressure, function () {
            hatch(lay.pressure, true);
            guides(lay.pressure);
            ctx.lineWidth = 1;
            ctx.strokeStyle = c.baseline;
            trace(ctx, ms, res.baseline, i0, i1, xOf, yOf, -1, self.firsts);
            ctx.lineWidth = 1.25;
            ctx.strokeStyle = c.pressure;
            trace(ctx, ms, rec.pressure, i0, i1, xOf, yOf, undefined, self.firsts);
        });

        // Arousal and the limit.
        span = range([rec.arousal, res.arousal, res.threshold], i0, i1);
        high = Math.max(span[1] * 1.08, 10);
        yOf = frame(lay.arousal, "Arousal and the limit", 0, high, yTicksFor(0, high, lay.small ? 3 : 5));
        clip(lay.arousal, function () {
            shade(lay.arousal);
            hatch(lay.arousal, false);
            guides(lay.arousal);
            ctx.lineWidth = 1;
            ctx.strokeStyle = c.recorded;
            trace(ctx, ms, rec.arousal, i0, i1, xOf, yOf, undefined, self.firsts);
            ctx.lineWidth = 1.5;
            ctx.strokeStyle = c.limit;
            trace(ctx, ms, res.threshold, i0, i1, xOf, yOf, undefined, self.firsts);
            ctx.lineWidth = 1.75;
            ctx.strokeStyle = c.arousal;
            trace(ctx, ms, res.arousal, i0, i1, xOf, yOf, undefined, self.firsts);
        });

        // Motor.
        yOf = frame(lay.motor, "Motor", 0, 265, lay.small ? [0, 255] : [0, 128, 255]);
        clip(lay.motor, function () {
            shade(lay.motor);
            hatch(lay.motor, false);
            guides(lay.motor);
            ctx.lineWidth = 1;
            ctx.strokeStyle = c.recorded;
            trace(ctx, ms, rec.motor, i0, i1, xOf, yOf, undefined, self.firsts);
            ctx.lineWidth = 1.75;
            ctx.strokeStyle = c.motor;
            trace(ctx, ms, res.motor, i0, i1, xOf, yOf, undefined, self.firsts);
        });

        // Time labels.
        ctx.fillStyle = c.muted;
        ctx.textAlign = "center";
        ticks.forEach(function (tick) {
            var x = xOf(tick);
            if (x > LEFT + 8 && x < lay.width - RIGHT - 8) ctx.fillText(timeLabel(tick), x, lay.axis + 8);
        });

        // The lane of events: the replay's above, the recording's below.
        var lane = function (row, label, items, solid) {
            var y = lay.lanes.top + 8 + row * 17;
            ctx.textAlign = "right";
            ctx.fillStyle = c.muted;
            ctx.fillText(label, LEFT - 6, y);
            ctx.strokeStyle = c.grid;
            ctx.lineWidth = 1;
            ctx.beginPath();
            ctx.moveTo(LEFT, y + 0.5);
            ctx.lineTo(LEFT + lay.plot, y + 0.5);
            ctx.stroke();
            ctx.textAlign = "center";
            items.forEach(function (item) {
                var time = ms[item[0]];
                if (time < self.t0 || time > self.t1) return;
                var x = xOf(time);
                var name = item[1];
                if (name === "edge") {
                    ctx.fillStyle = c.muted;
                    ctx.fillRect(Math.round(x) - 1, y - 4, 2, 8);
                    return;
                }
                var letter = name === "denial" ? "S" : name === "orgasm" ? "O" : name === "permit" ? "P"
                    : name === "calibration" ? "C" : name.slice(4);
                var colour = name === "denial" ? c.stop : name === "orgasm" ? c.orgasm : name === "permit" ? c.muted : c.mark;
                ctx.beginPath();
                ctx.arc(x, y, 7, 0, 2 * Math.PI);
                ctx.fillStyle = solid ? colour : c.surface;
                ctx.fill();
                ctx.strokeStyle = colour;
                ctx.lineWidth = 1.5;
                ctx.stroke();
                ctx.fillStyle = !solid ? c.text : name === "denial" ? c.stopInk : c.surface;
                ctx.font = "bold 10px " + c.font;
                ctx.fillText(letter, x, y + 0.5);
                ctx.font = "11px " + c.font;
            });
        };
        ctx.save();
        ctx.beginPath();
        ctx.rect(0, lay.lanes.top - 2, lay.width, lay.lanes.height + 2);
        ctx.clip();
        // Clench starts and orgasm reports only where the detector's state is known (Outcome).
        var known = {};
        outcome.reports.concat(outcome.edges).forEach(function (row) {
            known[row] = true;
        });
        lane(0, "replay", res.eventRows(["edge", "orgasm", "denial", "permit"]).filter(function (item) {
            return known[item[0]] || item[1] === "denial" || item[1] === "permit";
        }), true);
        lane(1, "card", rec.eventRows(["edge", "orgasm", "denial", "permit"]).concat(rec.marks()), false);
        ctx.restore();

        // The range being dragged, and the row under the pointer.
        if (this.band) {
            ctx.fillStyle = c.idle;
            var bx0 = Math.max(Math.min(this.band[0], this.band[1]), LEFT);
            var bx1 = Math.min(Math.max(this.band[0], this.band[1]), LEFT + lay.plot);
            ctx.fillRect(bx0, lay.pressure.top, bx1 - bx0, lay.motor.top + lay.motor.height - lay.pressure.top);
        }
        if (this.hover >= 0 && ms[this.hover] >= this.t0 && ms[this.hover] <= this.t1) {
            var hx = Math.round(xOf(ms[this.hover])) + 0.5;
            ctx.strokeStyle = c.text;
            ctx.lineWidth = 1;
            ctx.globalAlpha = 0.55;
            ctx.beginPath();
            ctx.moveTo(hx, lay.lanes.top);
            ctx.lineTo(hx, lay.motor.top + lay.motor.height);
            ctx.stroke();
            ctx.globalAlpha = 1;
        }
    };

    // ---- pointer, wheel and keys ----

    Chart.prototype.listen = function () {
        var self = this, canvas = this.canvas;
        var position = function (event) {
            return event.clientX - canvas.getBoundingClientRect().left;
        };
        var point = function (x) {
            if (!self.data) return;
            var lay = self.layout();
            var t = Math.min(Math.max(self.tOf(x, lay), self.t0), self.t1);
            var row = nearestRow(self.data.rec.ms, t);
            if (row !== self.hover) {
                self.hover = row;
                self.onHover(row);
                self.request();
            }
        };
        var dragFrom = null;

        canvas.addEventListener("pointerdown", function (event) {
            if (!self.data) return;
            canvas.focus({ preventScroll: true });
            if (event.pointerType === "touch") {
                self.touches[event.pointerId] = position(event);
                var ids = Object.keys(self.touches);
                if (ids.length === 2) {
                    self.pinch = { a: self.touches[ids[0]], b: self.touches[ids[1]], t0: self.t0, t1: self.t1 };
                }
                point(position(event));
                return;
            }
            if (event.button !== 0) return;
            dragFrom = position(event);
            canvas.setPointerCapture(event.pointerId);
        });
        canvas.addEventListener("pointermove", function (event) {
            if (!self.data) return;
            var x = position(event);
            if (event.pointerType === "touch") {
                if (!(event.pointerId in self.touches)) return;
                self.touches[event.pointerId] = x;
                var ids = Object.keys(self.touches);
                if (ids.length === 2 && self.pinch) {
                    // Two fingers: the two times under them at the start stay under them.
                    var lay = self.layout(), p = self.pinch;
                    var a = self.touches[ids[0]], b = self.touches[ids[1]];
                    if (Math.abs(a - b) < 12 || Math.abs(p.a - p.b) < 12) return;
                    var ta = p.t0 + (p.a - LEFT) / lay.plot * (p.t1 - p.t0);
                    var tb = p.t0 + (p.b - LEFT) / lay.plot * (p.t1 - p.t0);
                    var perPixel = (tb - ta) / (b - a);
                    var t0 = ta - (a - LEFT) * perPixel;
                    self.setView(t0, t0 + lay.plot * perPixel);
                } else if (ids.length === 1) point(x);
                return;
            }
            point(x);
            if (dragFrom !== null && Math.abs(x - dragFrom) > 4) {
                self.band = [dragFrom, x];
                self.request();
            }
        });
        var release = function (event) {
            if (event.pointerType === "touch") {
                delete self.touches[event.pointerId];
                self.pinch = null;
                return;
            }
            if (dragFrom === null) return;
            var x = position(event);
            if (self.band && Math.abs(x - dragFrom) > 8 && event.type === "pointerup") {
                var lay = self.layout();
                self.setView(self.tOf(Math.min(x, dragFrom), lay), self.tOf(Math.max(x, dragFrom), lay));
                point(x);
            }
            dragFrom = null;
            self.band = null;
            self.request();
        };
        canvas.addEventListener("pointerup", release);
        canvas.addEventListener("pointercancel", release);
        canvas.addEventListener("dblclick", function (event) {
            self.reset();
            point(position(event));
        });
        canvas.addEventListener("wheel", function (event) {
            if (!self.data) return;
            var lay = self.layout();
            if (event.ctrlKey || event.metaKey) {
                // Pinch on a trackpad, or the wheel with Ctrl: zoom around the pointer.
                event.preventDefault();
                self.zoom(Math.exp(event.deltaY * 0.01), self.tOf(position(event), lay));
            } else if (Math.abs(event.deltaX) > Math.abs(event.deltaY)) {
                event.preventDefault();
                self.pan(event.deltaX / lay.plot);
            }
        }, { passive: false });
        canvas.addEventListener("keydown", function (event) {
            if (!self.data) return;
            var handled = true;
            if (event.key === "ArrowLeft") self.pan(-0.25);
            else if (event.key === "ArrowRight") self.pan(0.25);
            else if (event.key === "+" || event.key === "=") self.zoom(0.5);
            else if (event.key === "-") self.zoom(2);
            else if (event.key === "0" || event.key === "Home") self.reset();
            else handled = false;
            if (handled) event.preventDefault();
        });
        var redraw = function () {
            self.request();
        };
        window.addEventListener("resize", redraw);
        if (window.matchMedia) {
            var scheme = window.matchMedia("(prefers-color-scheme: light)");
            if (scheme.addEventListener) scheme.addEventListener("change", redraw);
        }
    };

    return Chart;
})();
