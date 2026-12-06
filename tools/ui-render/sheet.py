"""PNG images from the renderer's output. Pure Python, no Pillow.

  sheet.py <out>
      shots/<name>.png   each 128x64 frame at 4x, nearest neighbour, white on black, caption below
      sheets/<slug>.png  every shot of one menu (one renderer sheet), two per row, about 1100 px wide
  sheet.py --compare <out A> <out B> <file.png> [--labels A B] [--pair "title in B=title in A"]...
      each menu's first screen in B beside the same menu in A (by title, or as --pair says);
      default state only; pairs whose screens are identical are left out
The captions use the firmware's own 5x7 font, which the renderer writes to font.pbm.
"""
import os, struct, sys, zlib
COMPARE = sys.argv[1] == '--compare'
OUT = sys.argv[2] if COMPARE else sys.argv[1]
S = 4                      # frame scale
CAP_S = 3                  # caption font scale
BG, FRAME_EDGE, CAP_BG, CAP_FG, HEAD_FG = 40, 110, 40, 235, 255

def load_pbm(p):
    lines = open(p).read().split('\n')
    w, h = map(int, lines[1].split())
    return [[c == '1' for c in lines[2 + y][:w]] for y in range(h)]

font = load_pbm(os.path.join(OUT, 'font.pbm'))
def glyph(c):
    i = ord(c) - 32 if 32 <= ord(c) < 127 else ord('?') - 32
    ox, oy = (i % 16) * 8, (i // 16) * 8
    return [[font[oy + y][ox + x] for x in range(6)] for y in range(8)]
GLYPHS = {}
def text_width(s, k): return len(s) * 6 * k
def draw_text(img, x0, y0, s, k, fg, maxw=None):
    for n, c in enumerate(s):
        x = x0 + n * 6 * k
        if maxw is not None and x + 6 * k > x0 + maxw: break
        g = GLYPHS.setdefault(c, glyph(c))
        for y in range(8):
            for x1 in range(6):
                if g[y][x1]:
                    for dy in range(k):
                        row = img[y0 + y * k + dy]
                        for dx in range(k): row[x + x1 * k + dx] = fg

def png(path, rows):
    h, w = len(rows), len(rows[0])
    raw = b''.join(b'\x00' + bytes(r) for r in rows)
    def chunk(t, d): return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 0, 0, 0, 0)) +
                chunk(b'IDAT', zlib.compress(raw, 6)) + chunk(b'IEND', b''))

def wrap(s, width_chars):
    words, lines, cur = s.split(' '), [], ''
    for wd in words:
        if cur and len(cur) + 1 + len(wd) > width_chars: lines.append(cur); cur = wd
        else: cur = (cur + ' ' + wd) if cur else wd
    if cur: lines.append(cur)
    return lines

FW, FH = 128 * S, 64 * S
CAP_LINE = 8 * CAP_S + 4
def framed(px, caption):
    """The frame at 4x with a 2 px edge, then the caption (wrapped) below it."""
    lines = wrap(caption, (FW + 4 - 8) // (6 * CAP_S))
    w, h = FW + 4, FH + 4 + 6 + CAP_LINE * len(lines)
    img = [bytearray([CAP_BG]) * w for _ in range(h)]
    for y in range(FH + 4):
        img[y][:] = bytes([FRAME_EDGE]) * w
    for y in range(64):
        row = bytearray()
        for x in range(128):
            row += bytes([255 if px[y][x] else 0]) * S
        for dy in range(S): img[2 + y * S + dy][2:2 + FW] = row
    for i, l in enumerate(lines):
        draw_text(img, 4, FH + 4 + 4 + i * CAP_LINE, l, CAP_S, CAP_FG)
    return img

def compare(a, b, dest, la, lb, pairs):
    def firsts(out):
        state = {}
        for l in open(os.path.join(out, 'rows.tsv')).read().split('\n')[1:]:
            if l: f = l.split('\t'); state.setdefault(f[1], f[0])
        got = {}
        for l in open(os.path.join(out, 'shots', 'index.tsv')):
            f, slug, title, cap = l.rstrip('\n').split('\t')
            if state.get(slug, 'default') == 'default' and title not in got:
                got[title] = (load_pbm(os.path.join(out, 'shots', f)), cap)
        return got
    A, B = firsts(a), firsts(b)
    rows, used, same = [], set(), 0
    for t in B:
        at = pairs.get(t, t)
        pa = A.get(at)
        used.add(at)
        if pa and pa[0] == B[t][0]:
            same += 1
            continue
        rows.append((framed(*pa) if pa else None, framed(*B[t]), t))
    for t in A:
        if t not in used:
            rows.append((framed(*A[t]), None, t))
    cw, PAD = FW + 4, 24
    W = 2 * cw + 3 * PAD
    note = '%d menus with the same first screen in both are not shown' % same
    head_h = 8 * 3 + 8 * 2 + 3 * PAD
    H = head_h + 8 * 2 + PAD + sum(max(len(x) for x in r[:2] if x) + PAD for r in rows)
    sheet = [bytearray([BG]) * W for _ in range(H)]
    draw_text(sheet, PAD, PAD, 'First screen of each menu', 3, HEAD_FG, W - 2 * PAD)
    draw_text(sheet, PAD, PAD + 8 * 3 + PAD // 2, note, 2, CAP_FG, W - 2 * PAD)
    draw_text(sheet, PAD, head_h, la, 2, HEAD_FG, cw); draw_text(sheet, 2 * PAD + cw, head_h, lb, 2, HEAD_FG, cw)
    y = head_h + 8 * 2 + PAD // 2
    for ia, ib, t in rows:
        for ci, img in enumerate((ia, ib)):
            x = PAD + ci * (cw + PAD)
            if img is None:
                draw_text(sheet, x + 8, y + 8, '(not here)', 2, CAP_FG, cw - 16)
                continue
            for dy, row in enumerate(img): sheet[y + dy][x:x + len(row)] = row
        y += max(len(x) for x in (ia, ib) if x) + PAD
    png(dest, sheet)
    print('%s  %dx%d  %d pairs, %d unchanged left out' % (dest, W, H, len(rows), same))

if COMPARE:
    args, la, lb, pairs = sys.argv[5:], 'before', 'after', {}
    while args:
        if args[0] == '--labels': la, lb, args = args[1], args[2], args[3:]
        elif args[0] == '--pair': k, v = args[1].split('=', 1); pairs[k] = v; args = args[2:]
        else: sys.exit('sheet.py: unknown argument ' + args[0])
    compare(sys.argv[2], sys.argv[3], sys.argv[4], la, lb, pairs)
    sys.exit(0)
idx = [l.rstrip('\n').split('\t') for l in open(os.path.join(OUT, 'shots', 'index.tsv')) if l.strip()]
groups = {}
for f, slug, title, caption in idx:
    px = load_pbm(os.path.join(OUT, 'shots', f))
    img = framed(px, caption)
    png(os.path.join(OUT, 'shots', f[:-4] + '.png'), img)
    groups.setdefault(slug, (title, []))[1].append((f, img))

os.makedirs(os.path.join(OUT, 'sheets'), exist_ok=True)
COLS, PAD = 2, 24
for slug, (title, shots) in groups.items():
    cw = max(len(i[0]) for _, i in shots)
    W = COLS * cw + (COLS + 1) * PAD
    head = '%s  (%s, %d screens)' % (title, slug, len(shots))
    hk = 3 if text_width(head, 3) <= W - 2 * PAD else 2
    head_h = 8 * hk + 2 * PAD
    rows_h = []
    for r in range(0, len(shots), COLS):
        rows_h.append(max(len(i) for _, i in shots[r:r + COLS]))
    H = head_h + sum(rows_h) + PAD * len(rows_h)
    sheet = [bytearray([BG]) * W for _ in range(H)]
    draw_text(sheet, PAD, PAD, head, hk, HEAD_FG, W - 2 * PAD)
    y = head_h
    for ri, r in enumerate(range(0, len(shots), COLS)):
        for ci, (_, img) in enumerate(shots[r:r + COLS]):
            x = PAD + ci * (cw + PAD)
            for dy, row in enumerate(img): sheet[y + dy][x:x + len(row)] = row
        y += rows_h[ri] + PAD
    png(os.path.join(OUT, 'sheets', slug + '.png'), sheet)
    print('sheets/%s.png  %dx%d  %d screens' % (slug, W, H, len(shots)))
