# Draws the PlayStation button symbols and the controller pictures for the game's menus and packs them into ps5/ui.bin,
# which ondevice/ui_files.cpp lays over the game's own. Nothing from the disc is in it.
#   u32 count; for each: char name[32], u32 width, u32 height, u32 mips, u32 format (3 or 5), u32 size; then the DXT data
import io, math, os, struct, sys
from multiprocessing import Pool
from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont
P = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FONT = '/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf'
S = 4                                     # drawn this much larger
GREEN = (190, 255, 170)

def blank(w, h): return Image.new('RGBA', (w * S, h * S), (0, 0, 0, 0))
def sc(p): return [tuple(v * S for v in q) for q in p] if isinstance(p[0], (tuple, list)) else [v * S for v in p]
def down(im, w, h):
    # colour weighted by alpha, or dark edges show up
    r, g, b, a = im.split()
    pre = Image.merge('RGBA', [ImageChops.multiply(c, a) for c in (r, g, b)] + [a]).resize((w, h), Image.LANCZOS)
    out = []
    for r, g, b, a in pre.getdata(): out.append((min(255, r * 255 // a), min(255, g * 255 // a), min(255, b * 255 // a), a) if a else (0, 0, 0, 0))
    im = Image.new('RGBA', (w, h)); im.putdata(out); return im
def shade(mask, top, bottom):             # a shape filled with a vertical gradient over its height
    box = mask.getbbox(); im = Image.new('RGBA', mask.size)
    if not box: return im
    d = ImageDraw.Draw(im); n = max(1, box[3] - box[1])
    for y in range(box[1], box[3]):
        t = (y - box[1]) / n; d.line([(0, y), (mask.size[0], y)], fill=tuple(int(a + (b - a) * t) for a, b in zip(top, bottom)) + (255,))
    im.putalpha(mask); return im
def flat(mask, colour, alpha=255):
    im = Image.new('RGBA', mask.size, colour + (255,)); im.putalpha(mask.point(lambda v: v * alpha // 255)); return im
def mask(size, draw):
    m = Image.new('L', size, 0); draw(ImageDraw.Draw(m)); return m
def glow(m, radius, strength): return m.filter(ImageFilter.GaussianBlur(radius * S)).point(lambda v: min(255, int(v * strength)))

def symbol(d, kind, x, y, r, w, fill=255):  # the four signs, centred, r their radius; numbers are final pixels times S
    if kind == 'cross':
        q = r * .78
        for a in (1, -1): d.line([(x - q, y - a * q), (x + q, y + a * q)], fill=fill, width=int(w))
        for a in (1, -1):
            for b in (1, -1): d.ellipse([x + a * q - w / 2, y + b * q - w / 2, x + a * q + w / 2, y + b * q + w / 2], fill=fill)
    elif kind == 'circle': d.ellipse([x - r, y - r, x + r, y + r], outline=fill, width=int(w))
    elif kind == 'square':
        q = r * .84; d.rounded_rectangle([x - q, y - q, x + q, y + q], radius=w * .5, outline=fill, width=int(w))
    else:
        p = [(x + r * 1.12 * math.cos(math.radians(a)), y + r * .16 + r * 1.12 * math.sin(math.radians(a))) for a in (-90, 30, 150)]
        d.line(p + [p[0], p[1]], fill=fill, width=int(w), joint='curve')
COLOUR = {'cross': (120, 175, 255), 'circle': (255, 95, 105), 'square': (255, 140, 215), 'triangle': (90, 230, 185)}

# ---- the sheet of symbols: a grid of 8 cells of 64, as the original's 32, twice as sharp
def sheet():
    C = 64; im = blank(512, 512)
    def cell(i, j): return i * C, j * C
    def put(layer): im.alpha_composite(layer)
    def m(f): return mask(im.size, f)
    for i, k in enumerate(('cross', 'circle', 'square', 'triangle')):
        x, y = cell(i, 0); cx, cy = (x + 31) * S, (y + 31) * S; R = 26 * S
        disc = m(lambda d: d.ellipse([cx - R, cy - R, cx + R, cy + R], fill=255))
        put(shade(disc, (92, 96, 112), (16, 17, 24)))
        put(flat(m(lambda d: d.ellipse([cx - R, cy - R, cx + R, cy + R], outline=255, width=3 * S)), (205, 210, 225)))
        put(flat(m(lambda d: symbol(d, k, cx, cy, 13.5 * S, 5 * S)), COLOUR[k]))
    big = ImageFont.truetype(FONT, 27 * S)
    for i, t in enumerate(('L1', 'R1', 'L2', 'R2')):
        x, y = cell(4 + i, 0); h = 9 if i < 2 else 5
        box = [(x + 4) * S, (y + h) * S, (x + 58) * S, (y + 54) * S]
        if i < 2: put(shade(m(lambda d: d.rounded_rectangle(box, radius=9 * S, fill=255)), (70, 73, 86), (20, 21, 28)))
        else: put(shade(m(lambda d: d.rounded_rectangle(box, radius=16 * S, corners=(True, True, False, False), fill=255)), (70, 73, 86), (20, 21, 28)))
        put(flat(m(lambda d: d.rounded_rectangle(box, radius=(9 if i < 2 else 16) * S, corners=(True,) * 4 if i < 2 else (True, True, False, False), outline=255, width=3 * S)), (235, 238, 245)))
        put(flat(m(lambda d: d.text(((x + 31) * S, (y + (h + 54) / 2) * S), t, font=big, fill=255, anchor='mm', stroke_width=S // 3)), (255, 255, 255)))
    def tri(cx, cy, r, a):                # a triangle that points to angle a
        p = [((cx + r * math.cos(math.radians(a + b))) * S, (cy + r * math.sin(math.radians(a + b))) * S) for b in (0, 125, -125)]
        put(flat(m(lambda d: d.polygon(p, fill=255)).filter(ImageFilter.MaxFilter(2 * S + 1)), (30, 30, 36)))
        put(shade(m(lambda d: d.polygon(p, fill=255)), (255, 255, 255), (175, 178, 188)))
    for i, a in enumerate((-90, 90, 180, 0)):
        x, y = cell(i, 1); tri(x + 32, y + 32, 19, a)
    x, y = cell(4, 1); tri(x + 32, y + 18, 13, -90); tri(x + 32, y + 46, 13, 90)
    x, y = cell(5, 1); tri(x + 18, y + 32, 13, 180); tri(x + 46, y + 32, 13, 0)
    for i in (0, 1):                       # Create and Options: a pill with its mark above, as on the controller
        x, y = cell(6 + i, 1); box = [(x + 22) * S, (y + 24) * S, (x + 41) * S, (y + 59) * S]
        put(shade(m(lambda d: d.rounded_rectangle(box, radius=9 * S, fill=255)), (92, 96, 112), (22, 23, 30)))
        put(flat(m(lambda d: d.rounded_rectangle(box, radius=9 * S, outline=255, width=3 * S)), (235, 238, 245)))
        def mark(d):
            cx = x + 31.5
            if i: [d.rounded_rectangle(sc([cx - 11, y + 5 + 5 * k, cx + 11, y + 7.6 + 5 * k]), radius=S, fill=255) for k in range(3)]
            else: [d.line(sc([(cx + 5 * k, y + 18), (cx + 9.5 * k, y + 6 + abs(k) * 2)]), fill=255, width=3 * S) for k in (-1, 0, 1)]
        put(flat(m(mark), (255, 255, 255)))
    x, y = cell(0, 2)                      # R3 pressed: the letters, then a stick with an arrow
    put(flat(m(lambda d: d.text(((x + 38) * S, (y + 33) * S), 'R3', font=ImageFont.truetype(FONT, 35 * S), fill=255, anchor='mm')), (255, 255, 255)))
    def stick(cx, cy):
        put(shade(m(lambda d: d.ellipse(sc([cx - 23, cy - 5, cx + 23, cy + 19]), fill=255)), (120, 124, 138), (24, 25, 32)))
        put(flat(m(lambda d: d.ellipse(sc([cx - 23, cy - 5, cx + 23, cy + 19]), outline=255, width=2 * S)), (225, 228, 236)))
    stick(x + 97, y + 36); put(shade(m(lambda d: d.polygon(sc([(x + 91, y + 7), (x + 103, y + 7), (x + 103, y + 24), (x + 113, y + 24), (x + 97, y + 42), (x + 81, y + 24), (x + 91, y + 24)]), fill=255)), (255, 255, 255), (190, 193, 203)))
    x, y = cell(2, 2)                      # the controller by itself
    small = body_mask((512, 512)).crop((40 * S, 78 * S, 452 * S, 330 * S)).resize((100 * S, 61 * S), Image.LANCZOS)
    m1 = Image.new('L', im.size, 0); m1.paste(small, ((x + 10) * S, (y + 3) * S)); put(shade(m1, (245, 246, 250), (95, 98, 112)))
    x, y = cell(4, 2); stick(x + 32, y + 36)   # the right stick, turned
    put(flat(m(lambda d: (d.arc(sc([x + 9, y + 6, x + 55, y + 36]), 200, 520, fill=255, width=4 * S), d.polygon(sc([(x + 6, y + 24), (x + 24, y + 22), (x + 12, y + 9)]), fill=255))), (255, 255, 255)))
    return down(im, 512, 512)

# ---- the controller, in the box the Xbox one had: x 62 to 430, y 80 to 303
def curve(points, n=14):                   # Catmull-Rom through the points, closed
    out = []; k = len(points)
    for i in range(k):
        a, b, c, d = (points[(i + j - 1) % k] for j in range(4))
        for s in range(n):
            t = s / n
            out.append(tuple(.5 * (2 * b[z] + (c[z] - a[z]) * t + (2 * a[z] - 5 * b[z] + 4 * c[z] - d[z]) * t * t + (3 * b[z] - a[z] - 3 * c[z] + d[z]) * t ** 3) for z in (0, 1)))
    return out
HALF = [(246, 108), (190, 106), (160, 106), (130, 110), (104, 124), (90, 152), (78, 192), (66, 240), (63, 276), (74, 300), (96, 305), (116, 292), (134, 268), (152, 252), (172, 248)]
def mirror(p): return [(492 - x, y) for x, y in p]
BODY = curve(HALF + [(246, 250)] + mirror(HALF[1:])[::-1])
def body_mask(size): return mask((size[0] * S, size[1] * S), lambda d: d.polygon(sc(BODY), fill=255))
SIGNS = {'triangle': (364, 143), 'square': (340, 167), 'circle': (388, 167), 'cross': (364, 191)}
STICKS = {'left': (190, 218), 'right': (302, 218)}
def trigger(side, low):                    # L2/R2 behind, L1/R1 in front, on the shoulders
    q = curve([(110, 98), (112, 82), (122, 74), (142, 74), (154, 82), (157, 98), (134, 95)], 8) if low else curve([(98, 120), (104, 101), (128, 94), (154, 93), (165, 99), (162, 112), (132, 114)], 8)
    return q if side == 'left' else mirror(q)

def pad(size, lit, lines):
    w, h = size; im = blank(w, h)
    def m(f): return mask(im.size, f)
    body = m(lambda d: d.polygon(sc(BODY), fill=255))
    parts = {(s, low): m(lambda d: d.polygon(sc(trigger(s, low)), fill=255)) for s in ('left', 'right') for low in (True, False)}
    whole = body
    for p in parts.values(): whole = ImageChops.lighter(whole, p)
    im.alpha_composite(flat(glow(whole, 7, 1.1), (110, 200, 100), 150))
    for low in (True, False):
        for s in ('left', 'right'):
            q = parts[s, low]; im.alpha_composite(shade(q, (96, 104, 104), (34, 38, 40)))
            on = ('L' if s == 'left' else 'R') + ('2' if low else '1') in lit
            edge = m(lambda d: d.line(sc(trigger(s, low)) + sc(trigger(s, low))[:2], fill=255, width=int((2.2 if on else 1) * S), joint='curve'))
            if on: im.alpha_composite(flat(glow(edge, 3, 1.6), (120, 255, 120)))
            im.alpha_composite(flat(edge, GREEN if on else (125, 160, 125)))
    im.alpha_composite(shade(body, (112, 122, 122), (30, 34, 36)))
    # the darker middle part, around the sticks and down between the grips
    dark = m(lambda d: d.polygon(sc(curve([(246, 186), (180, 184), (152, 206), (146, 236), (164, 250), (246, 252)] + mirror([(180, 184), (152, 206), (146, 236), (164, 250)])[::-1], 10)), fill=255))
    im.alpha_composite(shade(ImageChops.multiply(dark, body), (22, 24, 28), (12, 13, 16)))
    im.alpha_composite(flat(m(lambda d: d.line(sc(BODY + BODY[:2]), fill=255, width=int(1.6 * S), joint='curve')), (150, 225, 130)))
    touch = curve([(188, 108), (304, 108), (300, 150), (290, 172), (202, 172), (192, 150)], 1)
    im.alpha_composite(shade(m(lambda d: d.polygon(sc(touch), fill=255)), (136, 146, 146), (72, 79, 81)))
    im.alpha_composite(flat(m(lambda d: d.line(sc(touch + touch[:2]), fill=255, width=S, joint='curve')), (24, 27, 30)))
    for s, (cx, cy) in STICKS.items():
        on = s in lit
        im.alpha_composite(shade(m(lambda d: d.ellipse(sc([cx - 27, cy - 27, cx + 27, cy + 27]), fill=255)), (58, 62, 66), (18, 20, 23)))
        im.alpha_composite(shade(m(lambda d: d.ellipse(sc([cx - 19, cy - 19, cx + 19, cy + 19]), fill=255)), (30, 32, 36), (74, 79, 83)))
        ring = m(lambda d: d.ellipse(sc([cx - 23, cy - 23, cx + 23, cy + 23]), outline=255, width=int(2.4 * S)))
        if on: im.alpha_composite(flat(glow(ring, 4, 1.8), (110, 255, 130)))
        im.alpha_composite(flat(ring, GREEN if on else (70, 78, 78)))
        if on: im.alpha_composite(flat(m(lambda d: [d.ellipse(sc([cx + 13 * a - 1.8, cy + 13 * b - 1.8, cx + 13 * a + 1.8, cy + 13 * b + 1.8]), fill=255) for a, b in ((0, 1), (0, -1), (1, 0), (-1, 0))]), (240, 255, 235)))
    for a in range(4):                    # the direction buttons
        c, s = (1, 0, -1, 0)[a], (0, 1, 0, -1)[a]; cx, cy = 128, 167
        q = [(cx + c * u - s * v, cy + s * u + c * v) for u, v in ((8, 0), (15, -7), (29, -7), (29, 7), (15, 7))]
        im.alpha_composite(shade(m(lambda d: d.polygon(sc(q), fill=255)), (40, 44, 47), (18, 20, 22)))
        im.alpha_composite(flat(m(lambda d: d.line(sc(q + q[:2]), fill=255, width=S, joint='curve')), (120, 132, 130)))
    for k, (cx, cy) in SIGNS.items():
        on = k in lit
        im.alpha_composite(shade(m(lambda d: d.ellipse(sc([cx - 11, cy - 11, cx + 11, cy + 11]), fill=255)), (44, 48, 52), (14, 15, 18)))
        ring = m(lambda d: d.ellipse(sc([cx - 11, cy - 11, cx + 11, cy + 11]), outline=255, width=int((2 if on else 1) * S)))
        if on: im.alpha_composite(flat(glow(ring, 3, 1.8), (110, 255, 130)))
        im.alpha_composite(flat(ring, GREEN if on else (92, 100, 100)))
        im.alpha_composite(flat(m(lambda d: symbol(d, k, cx * S, cy * S, 5.4 * S, 2 * S)), COLOUR[k] if on else tuple(v * 2 // 3 for v in COLOUR[k])))
    for k, cx in (('create', 174), ('options', 318)):
        on = k in lit; box = sc([cx - 4, 118, cx + 4, 134]); pill = m(lambda d: d.rounded_rectangle(box, radius=4 * S, fill=255))
        im.alpha_composite(flat(pill, (30, 33, 36))); ring = m(lambda d: d.rounded_rectangle(box, radius=4 * S, outline=255, width=int((2 if on else 1) * S)))
        if on: im.alpha_composite(flat(glow(ring, 3, 1.8), (110, 255, 130)))
        im.alpha_composite(flat(ring, GREEN if on else (120, 130, 130)))
    f = ImageFont.truetype(FONT, 9 * S)
    for t, (cx, cy) in {'L1': (134, 101), 'R1': (358, 101), 'L2': (134, 84), 'R2': (358, 84)}.items():
        im.alpha_composite(flat(m(lambda d: d.text((cx * S, cy * S), t, font=f, fill=255, anchor='mm', stroke_width=S // 4)), (225, 255, 215) if t in lit else (120, 135, 125)))
    line = m(lambda d: [d.line(sc(q), fill=255, width=2 * S, joint='curve') for q in lines])
    im.alpha_composite(flat(line, (205, 255, 185)))
    return down(im, w, h)

def controls():                            # Options, Controller: R2, Square, Circle, Cross and the left stick
    return pad((512, 512), {'R2', 'square', 'circle', 'cross', 'left'},
               [[(477, 78), (381, 78), (373, 86)], [(477, 110), (353, 110), (340, 126), (340, 156)], [(477, 213), (414, 213), (396, 175)],
                [(477, 245), (414, 245), (371, 200)], [(269, 336), (222, 336), (190, 242)]])
def garden():                              # Lumi's Garden: everything
    x0, y0, x1, y1 = 433, 237, 970, 425   # behind the text on the right, drawn at its real size to stay smooth
    back = Image.new('RGBA', (1024, 1024), (185, 225, 205, 0)); q = back.load()
    for x in range(x0, x1):
        t = 1 - (x - x0) / (x1 - x0)
        for y in range(y0, y1): q[x, y] = (185, 225, 205, int(96 * t ** 1.2))
        for y in (y0, y1 - 1): q[x, y] = (215, 255, 205, int(230 * t * t))
    for y in range(y0, y1): q[x0, y] = q[x0 + 1, y] = (215, 255, 205, 235)
    im = pad((1024, 1024), {'L1', 'R1', 'L2', 'R2', 'triangle', 'circle', 'cross', 'square', 'left', 'right'},
               [[(0, 56), (112, 56), (124, 82)], [(488, 56), (380, 56), (368, 82)], [(0, 129), (84, 129), (106, 112)],
                [(0, 211), (150, 211), (167, 215)], [(0, 350), (0, 334), (252, 334), (290, 238)],
                [(488, 129), (386, 129), (373, 137)], [(488, 162), (399, 162)], [(488, 195), (376, 195)], [(488, 221), (346, 221), (338, 200), (338, 178)]])
    back.alpha_composite(im); return back

def icon():                                # the small one at the switch of controllers: dark with a glow
    im = blank(128, 128); b = body_mask((512, 512)).crop((40 * S, 78 * S, 452 * S, 330 * S)).resize((76 * S, 47 * S), Image.LANCZOS); m = Image.new('L', im.size, 0); m.paste(b, (26 * S, 40 * S))
    im.alpha_composite(flat(glow(m, 3, 2.4), (150, 235, 150))); im.alpha_composite(flat(m, (22, 28, 24))); return down(im, 128, 128)
def vibration():                           # two round buttons in one picture: off with the controller, on without
    im = blank(512, 512); full = body_mask((512, 512)).crop((40 * S, 78 * S, 452 * S, 330 * S))
    for cy, top, low in ((128, (92, 92, 92), (28, 28, 28)), (384, (150, 240, 130), (20, 60, 20))):
        im.alpha_composite(shade(mask(im.size, lambda d: d.ellipse(sc([150, cy - 106, 362, cy + 106]), fill=255)), top, low))
    m = Image.new('L', im.size, 0); m.paste(full.resize((150 * S, 92 * S), Image.LANCZOS), (181 * S, 82 * S)); im.alpha_composite(flat(m, (18, 18, 18)))
    return down(im, 512, 512)

def small(w, h):                           # the controller's outline at this size
    return body_mask((512, 512)).crop((56 * S, 98 * S, 436 * S, 310 * S)).resize((w * S, h * S), Image.LANCZOS)
def option(green, shakes):                 # the icons of Options: the controller, or a small one with waves around it
    im = blank(128, 128); m = Image.new('L', im.size, 0)
    if shakes:
        m.paste(small(44, 26), (42 * S, 50 * S)); d = ImageDraw.Draw(m)
        for r in (34, 52):
            for a in (215, 280, 35, 100): d.arc(sc([64 - r, 62 - r, 64 + r, 62 + r]), a, a + 45, fill=255, width=9 * S)
    else: m.paste(small(118, 70), (5 * S, 29 * S))
    im.alpha_composite(flat(ImageChops.offset(glow(m, 2, .9), 2 * S, 4 * S), (0, 0, 0), 170))
    im.alpha_composite(shade(m, *(((190, 255, 165), (85, 140, 80)) if green else ((235, 238, 240), (110, 113, 116))))); return down(im, 128, 128)
def controller_1(): return option(False, False)
def controller_2(): return option(True, False)
def vibration_1(): return option(False, True)
def vibration_2(): return option(True, True)

def dxt(im, form, mips):
    out = b''
    for i in range(mips):
        w, h = max(1, im.size[0] >> i), max(1, im.size[1] >> i); a = im if i == 0 else im.resize((w, h), Image.BOX)
        if w < 4 or h < 4: b = Image.new('RGBA', (max(4, w), max(4, h))); b.paste(a.resize((max(4, w), max(4, h)))); a = b
        f = io.BytesIO(); a.save(f, 'DDS', pixel_format='DXT%d' % form); d = f.getvalue()[128:]
        assert len(d) == ((w + 3) // 4) * ((h + 3) // 4) * 16; out += d
    return out
def make(k): im = k[1](); return k[0], im, k[2], k[3], dxt(im, k[2], k[3])
def main():
    # name, picture, DXT format, sizes: as the originals, but for the sheet, which is twice as large
    kinds = [('sign', sheet, 3, 10), ('pad_360', controls, 5, 10), ('help_01', garden, 5, 11), ('gui_icon_360', icon, 5, 8), ('viberation_pad_01', vibration, 5, 10),
             ('ic_controller_01', controller_1, 5, 8), ('ic_controller_02', controller_2, 5, 8), ('ic_vibration_01', vibration_1, 5, 8), ('ic_vibration_02', vibration_2, 5, 8)]
    with Pool(9) as pool: pictures = pool.map(make, kinds)
    if len(sys.argv) > 1:
        for n, im, *_ in pictures: im.save(f'{sys.argv[1]}/{n}.png')
    head, body = struct.pack('<I', len(pictures)), b''
    for n, im, form, mips, d in pictures:
        head += struct.pack('<32s5I', n.encode(), *im.size, mips, form, len(d)); body += d
    open(P + '/ps5/ui.bin', 'wb').write(head + body); print(len(head + body), 'bytes')
if __name__ == '__main__': main()
