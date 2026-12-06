#!/usr/bin/env python3
"""Damaged copies of a synthetic recording, for the tests of the tolerant reading (tolerant.py).

    python3 tools/replay/make_damaged.py RECORDING.csv OUTDIR

writes one file per kind of damage into OUTDIR, made from a recording of make_fixture.py (never
from a person's card). cases() gives the same as {name: (bytes, expected)} for the tests, where
expected says what a tolerant reading must make of the file:
    rows       the rows read
    segments   why each segment begins ("start", "restart", "gap", "appended")
    repairs    {reason: count} (tolerant.py's SKIPS and REPAIRS)
    error      instead of the three above: a piece of the message of a refusal
    assume     the mode to give (an older format)
Line numbers here count from 1, the header being line 1.
"""
import os
import random
import sys

NUL_RUN = b"\x00" * 4096


def _shift(line, by):
    fields = line.split(",")
    fields[0] = str(int(fields[0]) + by)
    return ",".join(fields)


def _ms(line):
    return int(line.split(",")[0])


def _join(lines, end=b"\n", final=True):
    data = end.join(line if isinstance(line, bytes) else line.encode("latin-1") for line in lines)
    return data + end if final else data


def cases(text):
    """text: a full-format recording of make_fixture.py (automatic mode from the first row)."""
    lines = text.splitlines()
    head, rows = lines[0], lines[1:]
    n = len(rows)
    out = {}

    def case(name, data, rows_read, segments=("start",), repairs=None, **more):
        expected = {"rows": rows_read, "segments": list(segments), "repairs": dict(repairs or {})}
        expected.update(more)
        out[name] = (data, expected)

    # ---- one kind of damage each ----
    r = list(rows)
    r[100:100] = [""]
    r[2000:2000] = ["", "   "]
    case("empty", _join([head] + r), n, repairs={"empty": 3})

    case("cut", _join([head] + rows[:-1] + [rows[-1][:20]], final=False), n - 1, repairs={"cut": 1})

    r = list(rows)
    r[50] = "12,13"
    r[60] = r[60] + ",1,2"
    case("fields", _join([head] + r), n - 2, repairs={"fields": 2})

    r = list(rows)
    r[70] = r[70].replace(",", ",x", 1)
    r[80] = "12a" + r[80][r[80].index(","):]
    case("number", _join([head] + r), n - 2, repairs={"number": 2})

    r = [line.encode() for line in rows]
    r[300] = NUL_RUN + r[300]  # a row after FAT pre-allocation: kept
    r[400] = r[400][:10] + b"\xff" * 512 + r[400][10:]  # broken in the middle: skipped
    r[600:600] = [NUL_RUN]  # a line of NULs
    r[700:700] = [b"\xff" * 300]
    case("nul", _join([head.encode()] + r), n - 1, repairs={"garbage": 3, "trimmed": 1})

    second = rows[:400]
    case("appended", _join([head] + rows + [head] + second), n + 400,
         segments=("start", "appended"), repairs={"header": 1})

    r = [line + "," if k % 97 == 5 else line for k, line in enumerate(rows)]
    r = [line.replace(",", " , ", 3) if k % 101 == 7 else line for k, line in enumerate(r)]
    trailing = sum(1 for k in range(n) if k % 97 == 5)
    case("crlf_bom", b"\xef\xbb\xbf" + _join([head] + r, b"\r\n"), n, repairs={"trailing": trailing})

    r = list(rows)
    fields = r[90].split(",")
    fields[7] = "Q"
    r[90] = ",".join(fields)
    case("mode_letter", _join([head] + r), n - 1, repairs={"mode_letter": 1})

    r = list(rows)
    r[95] = r[95].replace(",", ",9", 1)  # pressure above 4095
    case("range", _join([head] + r), n - 1, repairs={"range": 1})

    r = list(rows)
    r[500:500] = [rows[499], rows[499]]
    block = rows[1000:1050]
    r[1052:1052] = block  # a block written twice
    case("duplicate", _join([head] + r), n, repairs={"duplicate": 52})

    cut_at = 5000
    by = 20 - _ms(rows[cut_at])
    r = rows[:cut_at] + [_shift(line, by) for line in rows[cut_at:]]
    case("restart", _join([head] + r), n, segments=("start", "restart"))

    gap_at = 6000
    r = rows[:gap_at] + [_shift(line, 20000) for line in rows[gap_at:]]
    case("gap", _join([head] + r), n, segments=("start", "gap"))

    r = list(rows)
    r[7000] = _shift(r[7000], 900000)
    case("bad_time", _join([head] + r), n - 1, repairs={"time": 1})

    r = list(rows)
    r[30:30] = [head]  # the header written again (no new recording behind it)
    case("header_only", _join([head] + r), n, repairs={"header": 1})

    # ---- all of it in one file ----
    r = [line.encode() for line in rows[:cut_at]]
    r += [_shift(line, by).encode() for line in rows[cut_at:gap_at]]
    r += [_shift(line, by + 20000).encode() for line in rows[gap_at:]]
    r[60] = r[60] + b",1,2"
    r[70] = r[70].replace(b",", b",x", 1)
    r[300] = NUL_RUN + r[300]
    r[1052:1052] = r[1000:1050]
    r[2000:2000] = [b"", NUL_RUN]
    r[3000] = r[3000] + b","
    combined = _join([head.encode()] + r + [head.encode()] + [line.encode() for line in rows[:300]], b"\r\n")
    combined = combined[:-30]  # the end cut off
    case("combined", combined, n - 2 + 299, segments=("start", "restart", "gap", "appended"),
         repairs={"fields": 1, "number": 1, "trimmed": 1, "duplicate": 50, "empty": 1, "garbage": 1,
                  "trailing": 1, "header": 1, "cut": 1})

    # ---- other formats ----
    end = next(k for k, line in enumerate(rows) if "mode_manual" in line)
    columns = head.split(",")
    case("stock21", _join([",".join(columns[:12])] + [",".join(line.split(",")[:12]) for line in rows[:end]]),
         end, assume="auto")
    case("readings", _join([",".join(columns[:6])] + [",".join(line.split(",")[:6]) for line in rows[:end]]),
         end, assume="auto")
    case("no_header", _join(rows), n, note="no header line")
    case("no_header12", _join([",".join(line.split(",")[:12]) for line in rows[:end]]), end, assume="auto",
         note="no header line")
    case("no_header6", _join([",".join(line.split(",")[:6]) for line in rows[:end]]), end, assume="auto",
         note="no header line")
    order = [12, 3, 0, 5, 4, 2, 1, 6, 7, 11, 10, 9, 8]
    shuffled = [columns[k].upper() if k % 2 else columns[k] for k in order] + ["Battery_mV"]
    r = []
    for line in rows:
        fields = line.split(",")
        r.append(",".join([fields[k] for k in order] + ["3900"]))
    case("reordered", _join([",".join(shuffled)] + r), n, note="another order")
    case("monitor", _join([
        "host_s,wall,millis,pressure,pavg,motor,arousal,denials,runMode,detectState",
        "0.18,10:41:45,6826852,3221,3220,0,0,0,MANUAL_CONTROL,IDLE",
        "0.21,10:41:45,6826881,3221,3220,0,0,0,MANUAL_CONTROL,IDLE",
    ]), 0, error="the columns avg_pressure, motor_speed, sensitivity_threshold are missing")
    six = [",".join(line.split(",")[:6]) for line in rows[:200]]
    case("other_format_mid", _join([head] + rows[:3000] + [",".join(columns[:6])] + six), 3000,
         repairs={"other_format": 201})

    # ---- hostile ----
    noise = random.Random(7)
    case("binary", bytes(noise.randrange(256) for _ in range(200000)), 0, error="the file is not text")
    case("commas", b",,,,,,,,,,,,\n" * 20000, 0, error="no header line")
    case("one_line", b"1," * 1000000, 0, error="the file is not text")
    case("header_then_line", _join([head]) + b"1," * 1000000, 0, error="fewer than two rows that can be read")
    case("nul_only", b"\x00" * 100000, 0, error="no line of it can be read")
    case("nul_lines", _join([head]) + b"\x00\n" * 10 + b"\n" * 30, 0, error="fewer than two rows that can be read")
    case("empty_file", b"", 0, error="The file is empty")
    case("json", b'{\n  "sensitivity_threshold": 500\n}\n', 0, error="JSON file")
    return out


def main(argv):
    if len(argv) != 3:
        print(__doc__.strip().splitlines()[2].strip())
        return 2
    with open(argv[1]) as handle:
        made = cases(handle.read())
    os.makedirs(argv[2], exist_ok=True)
    for name, (data, _) in sorted(made.items()):
        with open(os.path.join(argv[2], name + ".csv"), "wb") as handle:
            handle.write(data)
    print("%d files written to %s" % (len(made), argv[2]))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
