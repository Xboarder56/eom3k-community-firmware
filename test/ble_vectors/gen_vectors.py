#!/usr/bin/env python3
"""Reference codec for the Bluetooth LE phone link (doc/BLE.md) and generator of vectors.json.

    python3 test/ble_vectors/gen_vectors.py            write test/ble_vectors/vectors.json
    python3 test/ble_vectors/gen_vectors.py --check    exit 1 if vectors.json differs

This file is the reference implementation of the byte formats of doc/BLE.md, protocol 1.0. The
firmware (C) and the web page (JS) are tested against the JSON it writes, never against this
script directly. Change the spec first, then this script, then regenerate.
"""
import json
import math
import os
import sys

PROTO_MAJOR, PROTO_MINOR = 1, 0
MAX_IN = 2048          # largest message phone -> device, bytes
MAX_OUT = 4096         # largest message device -> phone, bytes
CAP_IN = 512           # largest frame phone -> device (ATT value limit)
CAP_OUT = 244          # largest frame device -> phone
FRAME_TIMEOUT_MS = 5000

UUID_BASE = 'e9f9{:04x}-8f0e-417a-b652-5e3dd62d6f63'
UUIDS = {'service': 1, 'info': 2, 'rx': 3, 'tx': 4, 'stop': 5, 'live': 6}

ERRORS = {
    'ble_frame_error': '{"error":"Bluetooth frame error","code":"ble_frame_error"}',
    'frame_too_large': '{"error":"Frame too large","code":"frame_too_large"}',
    'ble_busy': '{"error":"Busy","code":"ble_busy"}',
    'reply_too_large': '{"error":"Reply too large for Bluetooth","code":"reply_too_large"}',
    'no_memory': '{"error":"Out of memory","code":"no_memory"}',
    'stopped': '{"error":"Stopped before it ran","code":"stopped"}',
}


def hx(b):
    return bytes(b).hex()


# ---------------------------------------------------------------------------------------------
# Framing (doc/BLE.md section 6)

def frame_size(mtu, direction):
    cap = CAP_IN if direction == 'in' else CAP_OUT
    return min(mtu - 3, cap)


def encode(message, mtu, direction, counter=0):
    """Frames of one message. Returns (frames, next counter)."""
    data = message.encode('utf-8')
    limit = MAX_IN if direction == 'in' else MAX_OUT
    assert 1 <= len(data) <= limit
    size = frame_size(mtu, direction)
    frames = []
    pos = 0
    first = True
    while pos < len(data) or first:
        room = size - (3 if first else 1)
        chunk = data[pos:pos + room]
        pos += len(chunk)
        last = pos >= len(data)
        head = (0x80 if first else 0) | (0x40 if last else 0) | (counter & 0x3F)
        f = bytes([head]) + (len(data).to_bytes(2, 'little') if first else b'') + chunk
        frames.append(f)
        counter = (counter + 1) & 0x3F
        first = False
    return frames, counter


class Decoder:
    """Receiver of doc/BLE.md section 6.3. Outputs: ('message', text), ('error', code),
    ('keepalive',)."""

    def __init__(self, limit=MAX_IN):
        self.limit = limit
        self.active = False
        self.expected = 0
        self.length = 0
        self.buf = b''
        self.last_ms = 0

    def _drop(self, out):
        self.active = False
        self.buf = b''
        out.append(('error', 'ble_frame_error'))

    def write(self, data, now_ms=0):
        out = []
        self.tick(now_ms, out)
        n = len(data)
        if n == 0:
            return out
        if n == 1:
            out.append(('keepalive',))
            return out
        head = data[0]
        s, e, c = head >> 7 & 1, head >> 6 & 1, head & 0x3F
        if s:
            if self.active:
                self._drop(out)
            if n < 4:
                out.append(('error', 'ble_frame_error'))
                return out
            length = data[1] | data[2] << 8
            if length == 0:
                out.append(('error', 'ble_frame_error'))
                return out
            if length > self.limit:
                out.append(('error', 'frame_too_large'))
                return out
            payload = data[3:]
            if len(payload) > length:
                out.append(('error', 'ble_frame_error'))
                return out
            if e:
                if len(payload) == length:
                    out.append(('message', payload.decode('utf-8')))
                else:
                    out.append(('error', 'ble_frame_error'))
                return out
            self.active, self.length, self.buf = True, length, payload
            self.expected = (c + 1) & 0x3F
            self.last_ms = now_ms
            return out
        if not self.active:
            return out
        if c != self.expected:
            self._drop(out)
            return out
        self.buf += data[1:]
        if len(self.buf) > self.length:
            self._drop(out)
            return out
        self.expected = (c + 1) & 0x3F
        self.last_ms = now_ms
        if e:
            if len(self.buf) == self.length:
                out.append(('message', self.buf.decode('utf-8')))
                self.active, self.buf = False, b''
            else:
                self._drop(out)
        return out

    def tick(self, now_ms, out=None):
        out = [] if out is None else out
        if self.active and now_ms - self.last_ms >= FRAME_TIMEOUT_MS:
            self._drop(out)
        return out


def out_json(outs):
    res = []
    for o in outs:
        if o[0] == 'message':
            res.append({'message': o[1]})
        elif o[0] == 'error':
            res.append({'error': o[1]})
        else:
            res.append({'keepalive': True})
    return res


# ---------------------------------------------------------------------------------------------
# Live (section 9), Info (section 5), advertising (section 3)

RUN_MODES = {'manual': 0, 'automatic': 1, 'plugin': 2}
CTL = {'running': 0, 'cooldown': 1, 'resuming': 2}
FLAG_BITS = ['stopLatched', 'phoneDrives', 'recording', 'locked', 'rhythmic', 'broadcastDropped',
             'linkStop', 'sensorFault']


def sat16(v):
    return max(0, min(65535, int(v)))


def live_packet(r):
    flags = 0
    for i, name in enumerate(FLAG_BITS):
        if r['flags'].get(name):
            flags |= 1 << i
    state = RUN_MODES[r['runMode']] | CTL[r['ctl']] << 2
    p = bytes([1, flags])
    p += (r['seq'] & 0xFFFF).to_bytes(2, 'little')
    p += (r['sampleMs'] & 0xFFFFFFFF).to_bytes(4, 'little')
    p += sat16(r['pressure']).to_bytes(2, 'little')
    p += sat16(r['arousal']).to_bytes(2, 'little')
    p += sat16(r['threshold']).to_bytes(2, 'little')
    p += bytes([max(0, min(255, r['motor'])), state])
    p += sat16(r['denials']).to_bytes(2, 'little')
    p += sat16(math.ceil(r['ctlLeftMs'] / 100)).to_bytes(2, 'little')
    assert len(p) == 20
    return p


def info_value(i):
    v = bytes([PROTO_MAJOR, PROTO_MINOR])
    v += i['mtu'].to_bytes(2, 'little')
    v += MAX_IN.to_bytes(2, 'little') + MAX_OUT.to_bytes(2, 'little')
    v += bytes([0x01, i['leaseMs'] // 100, 20, 0x01, i['linkState'], 0, 0, 0])
    assert len(v) == 16
    return v


def uuid_le(n):
    return bytes.fromhex(UUID_BASE.format(n).replace('-', ''))[::-1]


def adv_data():
    return bytes([2, 0x01, 0x06, 17, 0x07]) + uuid_le(1)


def scan_rsp(name):
    data = name.encode('utf-8')
    if len(data) <= 29:
        return bytes([len(data) + 1, 0x09]) + data
    # 29 bytes, less a character cut in two at the end
    cut = data[:29].decode('utf-8', 'ignore').encode('utf-8')
    return bytes([len(cut) + 1, 0x08]) + cut


# ---------------------------------------------------------------------------------------------

def framing_vectors():
    enc = []

    def add(name, msg, mtu, direction, counter=0, note=None):
        frames, nxt = encode(msg, mtu, direction, counter)
        v = {'name': name, 'direction': direction, 'mtu': mtu, 'counterStart': counter,
             'message': msg, 'frames': [hx(f) for f in frames], 'counterNext': nxt}
        if note:
            v['note'] = note
        enc.append(v)
        return frames

    stop = '{"stop":{"nonce":7}}'
    add('single frame', stop, 247, 'in')
    add('two frames at the smallest MTU', stop, 23, 'in')
    add('fills one frame exactly (17 bytes at MTU 23)', '{"info":{"n":12}}', 23, 'in')
    add('one byte more than a frame (18 bytes at MTU 23)', '{"info":{"n":123}}', 23, 'in')
    add('counter wraps 62, 63, 0, 1', '{"getState":{"nonce":40000000}}', 23, 'in', 62)
    big = '{"configSet":{"x":"' + 'a' * (MAX_IN - 22) + '"}}'
    assert len(big) == MAX_IN
    add('largest inbound message (2048 bytes) at MTU 256', big, 256, 'in')
    add('phone to device frames are capped at 512 bytes (MTU 517)', big, 517, 'in')
    reply = '{"getState":{"nonce":9,"x":"' + 'b' * (1025 - 31) + '"}}'
    assert len(reply) == 1025
    add('1025-byte reply at MTU 247: 5 frames of 241 + 3 x 243 + 55 bytes', reply, 247, 'out')
    add('device to phone frames are capped at 244 bytes (MTU 256)', reply, 256, 'out')
    for code, text in ERRORS.items():
        add('error ' + code + ' at MTU 23', text, 23, 'out')

    # Decoder cases: each step is one write to RX (hex) or a pause; "out" is what the receiver
    # produces for that step, in order.
    dec = []

    def case(name, steps, note=None):
        d = Decoder()
        now = 0
        rows = []
        for st in steps:
            if 'waitMs' in st:
                now += st['waitMs']
                rows.append({'waitMs': st['waitMs'], 'out': out_json(d.tick(now))})
            else:
                b = bytes.fromhex(st)
                rows.append({'write': st, 'out': out_json(d.write(b, now))})
        v = {'name': name, 'maxMessage': MAX_IN, 'steps': rows}
        if note:
            v['note'] = note
        dec.append(v)

    f1 = [hx(f) for f in encode(stop, 247, 'in')[0]]
    f2 = [hx(f) for f in encode(stop, 23, 'in')[0]]
    fw = [hx(f) for f in encode('{"getState":{"nonce":40000000}}', 23, 'in', 62)[0]]
    fb = [hx(f) for f in encode(big, 256, 'in')[0]]
    info = '{"info":{}}'
    fi = hx(encode(info, 247, 'in')[0][0])
    case('single frame', f1)
    case('two frames', f2)
    case('counter wrap inside a message', fw)
    case('largest message', fb)
    case('keepalive between the frames of a message', [f2[0], '00', f2[1]])
    case('any one-byte write is a keepalive', ['01', 'ff'],
         'Phones send 00; other values are reserved and also count as keepalive.')
    case('empty write: no effect on framing', ['', fi])
    case('first frame shorter than 4 bytes', ['8005', '800500', fi])
    case('first frame with message length 0', ['c000007b', fi])
    case('sequence gap', [f2[0], '427d7d', '437d', fi],
         'The frame after the gap and the rest of that message are ignored; the next first '
         'frame starts clean.')
    case('continuation frame with no message in progress is ignored silently', ['417d7d', fi])
    case('message longer than the inbound limit',
         ['80' + (MAX_IN + 1).to_bytes(2, 'little').hex() + '7b', '417d', fi],
         'Refused at the first frame; its continuation frames are then ignored.')
    case('more bytes than announced (single frame)', ['c002007b7d7d', fi])
    case('more bytes than announced (continuation)', ['8002007b', '417d7d', fi])
    case('last frame with fewer bytes than announced', ['800a007b2273', '417d', fi])
    case('a first frame while a message is in progress', [f2[0], fi])
    case('5 s without a frame drops the message in progress',
         [f2[0], {'waitMs': 4999}, {'waitMs': 1}, f2[1], fi])
    case('keepalives do not keep a message in progress alive',
         [f2[0], {'waitMs': 2500}, '00', {'waitMs': 2500}, f2[1]])
    return enc, dec


LIVE = [
    ('manual, idle', {'seq': 7012, 'sampleMs': 198452, 'pressure': 1029, 'arousal': 612,
                      'threshold': 600, 'motor': 0, 'runMode': 'manual', 'ctl': 'running',
                      'denials': 12, 'ctlLeftMs': 0, 'flags': {}}),
    ('phone drives the motor', {'seq': 7013, 'sampleMs': 198481, 'pressure': 1100,
                                'arousal': 640, 'threshold': 600, 'motor': 128,
                                'runMode': 'manual', 'ctl': 'running', 'denials': 12,
                                'ctlLeftMs': 0, 'flags': {'phoneDrives': True}}),
    ('automatic cooldown, recording, rhythmic; ctlLeftMs rounds up', {
        'seq': 9000, 'sampleMs': 260001, 'pressure': 2047, 'arousal': 655, 'threshold': 650,
        'motor': 0, 'runMode': 'automatic', 'ctl': 'cooldown', 'denials': 3, 'ctlLeftMs': 1201,
        'flags': {'recording': True, 'rhythmic': True}}),
    ('stopped by the lease, locked', {
        'seq': 65535, 'sampleMs': 4294967295, 'pressure': 900, 'arousal': 0, 'threshold': 10,
        'motor': 0, 'runMode': 'manual', 'ctl': 'running', 'denials': 0, 'ctlLeftMs': 0,
        'flags': {'stopLatched': True, 'linkStop': True, 'locked': True}}),
    ('plugin mode resuming, sensor fault, broadcast dropped', {
        'seq': 1, 'sampleMs': 1, 'pressure': 0, 'arousal': 1, 'threshold': 65535, 'motor': 255,
        'runMode': 'plugin', 'ctl': 'resuming', 'denials': 65535, 'ctlLeftMs': 100,
        'flags': {'sensorFault': True, 'broadcastDropped': True, 'stopLatched': True}}),
    ('wrapping and saturation', {
        'seq': 70000, 'sampleMs': 4294967296 + 5, 'pressure': 65535, 'arousal': 70000,
        'threshold': 70000, 'motor': 255, 'runMode': 'automatic', 'ctl': 'running',
        'denials': 70000, 'ctlLeftMs': 7000000, 'flags': {}}),
]

LEASE = [
    {'name': 'keepalives stop: stopped one lease time after the last write',
     'leaseMs': 3000,
     'events': [{'t': 0, 'ev': 'phoneSetMotor', 'speed': 128},
                {'t': 1000, 'ev': 'write'}, {'t': 2000, 'ev': 'write'},
                {'t': 3000, 'ev': 'write'}],
     'expect': {'stop': True, 'source': 'link', 'notBeforeMs': 6000, 'notAfterMs': 6250}},
    {'name': 'writes just inside the lease time keep it',
     'leaseMs': 3000,
     'events': [{'t': 0, 'ev': 'phoneSetMotor', 'speed': 50},
                {'t': 2900, 'ev': 'write'}, {'t': 5800, 'ev': 'write'},
                {'t': 8700, 'ev': 'write'}, {'t': 9000, 'ev': 'phoneSetMotor', 'speed': 0}],
     'expect': {'stop': False}},
    {'name': 'link lost while the phone drives: stop at once',
     'leaseMs': 3000,
     'events': [{'t': 0, 'ev': 'phoneSetMotor', 'speed': 200},
                {'t': 1500, 'ev': 'linkLost'}],
     'expect': {'stop': True, 'source': 'link', 'notBeforeMs': 1500, 'notAfterMs': 1500}},
    {'name': 'automatic mode: link loss changes nothing',
     'leaseMs': 3000,
     'events': [{'t': 0, 'ev': 'phoneSetMode', 'mode': 'automatic'},
                {'t': 1000, 'ev': 'linkLost'}],
     'expect': {'stop': False}},
    {'name': 'a speed set with the knob ends "the phone drives"',
     'leaseMs': 3000,
     'events': [{'t': 0, 'ev': 'phoneSetMotor', 'speed': 128},
                {'t': 500, 'ev': 'deviceSetMotor', 'speed': 129}, {'t': 10000, 'ev': 'linkLost'}],
     'expect': {'stop': False}},
    {'name': 'AUTO on the device ends "the phone drives", also after MANUAL again',
     'leaseMs': 3000,
     'events': [{'t': 0, 'ev': 'phoneSetMotor', 'speed': 128},
                {'t': 500, 'ev': 'deviceSetMode', 'mode': 'automatic'},
                {'t': 900, 'ev': 'deviceSetMode', 'mode': 'manual'}, {'t': 10000, 'ev': 'linkLost'}],
     'expect': {'stop': False}},
    {'name': 'a button or knob turn that changes neither motor nor mode ends nothing',
     'leaseMs': 3000,
     'events': [{'t': 0, 'ev': 'phoneSetMotor', 'speed': 128},
                {'t': 500, 'ev': 'deviceInput'}, {'t': 1000, 'ev': 'write'},
                {'t': 1500, 'ev': 'linkLost'}],
     'expect': {'stop': True, 'source': 'link', 'notBeforeMs': 1500, 'notAfterMs': 1500}},
    {'name': 'a WebSocket setMotor ends "the phone drives"',
     'leaseMs': 3000,
     'events': [{'t': 0, 'ev': 'phoneSetMotor', 'speed': 128},
                {'t': 500, 'ev': 'otherSetMotor', 'speed': 90}, {'t': 10000, 'ev': 'linkLost'}],
     'expect': {'stop': False}},
    {'name': 'setMode manual from the phone keeps "the phone drives"',
     'leaseMs': 2000,
     'events': [{'t': 0, 'ev': 'phoneSetMotor', 'speed': 128},
                {'t': 500, 'ev': 'phoneSetMode', 'mode': 'manual'}],
     'expect': {'stop': True, 'source': 'link', 'notBeforeMs': 2500, 'notAfterMs': 2750}},
    {'name': 'phone sets 0: no longer driving',
     'leaseMs': 3000,
     'events': [{'t': 0, 'ev': 'phoneSetMotor', 'speed': 128},
                {'t': 500, 'ev': 'phoneSetMotor', 'speed': 0}, {'t': 600, 'ev': 'linkLost'}],
     'expect': {'stop': False}},
    {'name': 'any stop ends "the phone drives"',
     'leaseMs': 3000,
     'events': [{'t': 0, 'ev': 'phoneSetMotor', 'speed': 128},
                {'t': 500, 'ev': 'stop'}, {'t': 600, 'ev': 'linkLost'}],
     'expect': {'stop': False, 'note': 'the stop at 500 ms is not a lease stop'}},
    {'name': 'longest lease',
     'leaseMs': 10000,
     'events': [{'t': 0, 'ev': 'phoneSetMotor', 'speed': 1}],
     'expect': {'stop': True, 'source': 'link', 'notBeforeMs': 10000, 'notAfterMs': 10250}},
]

COMMANDS = [
    {'name': 'logGet is not offered, nonce echoed',
     'request': '{"logGet":{"nonce":5,"name":"log-20261204-101500.csv","offset":0}}',
     'reply': '{"logGet":{"nonce":5,"error":"Not available over Bluetooth","code":"not_over_ble"}}'},
    {'name': 'pluginInstall without nonce',
     'request': '{"pluginInstall":{"name":"a.lua","offset":0,"data":""}}',
     'reply': '{"pluginInstall":{"error":"Not available over Bluetooth","code":"not_over_ble"}}'},
    {'name': 'pluginRemove',
     'request': '{"pluginRemove":{"nonce":2,"name":"a.lua"}}',
     'reply': '{"pluginRemove":{"nonce":2,"error":"Not available over Bluetooth","code":"not_over_ble"}}'},
    {'name': 'unknown command: unchanged from the WebSocket',
     'request': '{"fooBar":{"nonce":1}}',
     'reply': '{"fooBar":{"nonce":1,"error":"NOT IMPLEMENTED","code":"unknown_command"}}'},
]

STOP = [
    {'name': 'recommended value', 'write': '01', 'withResponse': True, 'attError': None,
     'effect': 'stop'},
    {'name': 'empty value', 'write': '', 'withResponse': False, 'attError': None,
     'effect': 'stop'},
    {'name': 'any value', 'write': '00ff00ff', 'withResponse': True, 'attError': None,
     'effect': 'stop'},
    {'name': 'link encrypted, phone not yet allowed with the knob', 'write': '01',
     'withResponse': True, 'linkState': 1, 'attError': '0x80', 'effect': 'none'},
]

LIVE_WRITE = [
    {'write': '0a', 'result': {'rateHz': 10, 'format': 1}},
    {'write': '00', 'result': {'rateHz': 10, 'format': 1}},
    {'write': '01', 'result': {'rateHz': 1, 'format': 1}},
    {'write': '14', 'result': {'rateHz': 20, 'format': 1}},
    {'write': '32', 'result': {'rateHz': 20, 'format': 1}},
    {'write': '0501', 'result': {'rateHz': 5, 'format': 1}},
    {'write': '0502', 'attError': '0x13'},
    {'write': '', 'attError': '0x0d'},
    {'write': '050100', 'attError': '0x0d'},
]


def build():
    enc, dec = framing_vectors()
    v = {
        'spec': 'doc/BLE.md',
        'protocol': '%d.%d' % (PROTO_MAJOR, PROTO_MINOR),
        'generatedBy': 'test/ble_vectors/gen_vectors.py',
        'limits': {'maxMessageIn': MAX_IN, 'maxMessageOut': MAX_OUT, 'maxFrameIn': CAP_IN,
                   'maxFrameOut': CAP_OUT, 'frameTimeoutMs': FRAME_TIMEOUT_MS},
        'uuids': {k: UUID_BASE.format(n) for k, n in UUIDS.items()},
        'advertising': {
            'advData': hx(adv_data()),
            'scanResponse': [
                {'name': n, 'hex': hx(scan_rsp(n))}
                for n in ['Edge-o-Matic 3000', 'A' * 29, 'B' * 30, 'C' * 27 + '\u00e9',
                          'Edge-o-Matic 3000 bedroom ééé']]},
        'info': [
            {'name': n, 'fields': f, 'hex': hx(info_value(f))}
            for n, f in [('typical', {'mtu': 256, 'leaseMs': 3000, 'linkState': 0}),
                         ('smallest MTU, waiting for the knob',
                          {'mtu': 23, 'leaseMs': 3000, 'linkState': 1}),
                         ('longest lease, refused', {'mtu': 247, 'leaseMs': 10000, 'linkState': 2})]],
        'framing': {'encode': enc, 'decode': dec},
        'keepalive': {'write': '00', 'note': 'Phone to device only, on RX, every 1 s.'},
        'errors': [{'code': c, 'json': t} for c, t in ERRORS.items()],
        'live': [{'name': n, 'reading': r, 'hex': hx(live_packet(r))} for n, r in LIVE],
        'liveWrite': LIVE_WRITE,
        'stop': STOP,
        'lease': LEASE,
        'commands': COMMANDS,
    }
    return json.dumps(v, indent=1, ensure_ascii=False) + '\n'


def main():
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'vectors.json')
    text = build()
    if '--check' in sys.argv:
        with open(path, encoding='utf-8') as f:
            same = f.read() == text
        print('vectors.json is ' + ('up to date' if same else 'OUT OF DATE'))
        sys.exit(0 if same else 1)
    with open(path, 'w', encoding='utf-8') as f:
        f.write(text)
    print('wrote ' + os.path.relpath(path))


if __name__ == '__main__':
    main()
