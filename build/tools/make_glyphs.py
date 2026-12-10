# CoCFix - generates the controller glyph atlas (assets/glyphs.png + src/generated/glyph_atlas.inc).
# Original artwork drawn in the style of the game's own menu buttons (glossy gem face buttons,
# rendered grey metal for everything else). Run:  python tools/make_glyphs.py
# Requires Pillow. Layout must match kGlyphCells in src/features/ui/glyphs.cpp.
import os, math
from PIL import Image, ImageDraw, ImageFilter, ImageFont, ImageChops

SS = 4                     # supersampling
CELL = 64
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
FONT = 'C:/Windows/Fonts/arialbd.ttf'

def font(px): return ImageFont.truetype(FONT, int(px))

def lerp(a, b, t): return tuple(int(a[i] + (b[i] - a[i]) * t) for i in range(len(a)))

def radial(size, cx, cy, r, inner, outer):
    """RGBA image with a radial gradient (inner at cx,cy -> outer at distance r)."""
    w, h = size
    img = Image.new('RGBA', size)
    px = img.load()
    for y in range(h):
        for x in range(w):
            t = min(1.0, math.hypot(x - cx, y - cy) / r)
            px[x, y] = lerp(inner, outer, t ** 1.4)
    return img

def linear(size, top, bottom, angle=90):
    w, h = size
    img = Image.new('RGBA', size)
    px = img.load()
    ca, sa = math.cos(math.radians(angle)), math.sin(math.radians(angle))
    span = abs(w * ca) + abs(h * sa)
    for y in range(h):
        for x in range(w):
            t = ((x - w / 2) * ca + (y - h / 2) * sa) / span + 0.5
            px[x, y] = lerp(top, bottom, max(0.0, min(1.0, t)))
    return img

def masked(fill, mask):
    out = Image.new('RGBA', fill.size, (0, 0, 0, 0))
    out.paste(fill, (0, 0), mask)
    return out

def shadow(mask, off=(2, 3), blur=3, alpha=150):
    sh = Image.new('RGBA', mask.size, (0, 0, 0, 0))
    m = mask.point(lambda v: v * alpha // 255).filter(ImageFilter.GaussianBlur(blur * SS))
    sh.paste((0, 0, 0, 255), (off[0] * SS, off[1] * SS), m)
    return sh

def text_mask(size, s, px, center, stretch=1.0):
    m = Image.new('L', size, 0)
    d = ImageDraw.Draw(m)
    f = font(px)
    bb = d.textbbox((0, 0), s, font=f)
    tw, th = bb[2] - bb[0], bb[3] - bb[1]
    d.text((center[0] - tw / 2 - bb[0], center[1] - th / 2 - bb[1]), s, font=f, fill=255)
    return m

def emboss_text(img, s, px, center, face=(255, 255, 255, 235), dark=(0, 0, 0, 170)):
    """White letter with a dark offset shadow and a thin dark outline, like the game's A/B."""
    size = img.size
    m = text_mask(size, s, px, center)
    out = img.copy()
    sh = Image.new('RGBA', size, (0, 0, 0, 0))
    sh.paste(dark, (int(1.5 * SS), int(2 * SS)), m.filter(ImageFilter.GaussianBlur(0.6 * SS)))
    out.alpha_composite(sh)
    ol = m.filter(ImageFilter.MaxFilter(3 if SS < 3 else 5))
    edge = Image.new('RGBA', size, (0, 0, 0, 0)); edge.paste((dark[0], dark[1], dark[2], 120), (0, 0), ol)
    out.alpha_composite(edge)
    fill = linear(size, face, lerp(face, (200, 200, 200, face[3]), 1.0), 90)
    out.alpha_composite(masked(fill, m))
    return out

def sheen(size, box, alpha=110):
    """Glossy highlight: soft white ellipse in the upper-left part of box."""
    x0, y0, x1, y1 = box
    m = Image.new('L', size, 0)
    d = ImageDraw.Draw(m)
    w, h = x1 - x0, y1 - y0
    d.ellipse((x0 + w * 0.12, y0 + h * 0.06, x0 + w * 0.80, y0 + h * 0.52), fill=alpha)
    m = m.filter(ImageFilter.GaussianBlur(w * 0.06))
    out = Image.new('RGBA', size, (255, 255, 255, 0))
    out.putalpha(m)
    return out

# ---- face buttons --------------------------------------------------------------------------
def gem(letter, base):
    S = CELL * SS
    img = Image.new('RGBA', (S, S), (0, 0, 0, 0))
    r = S * 0.43
    cx = cy = S / 2
    box = (cx - r, cy - r, cx + r, cy + r)
    disc = Image.new('L', (S, S), 0); ImageDraw.Draw(disc).ellipse(box, fill=255)
    img.alpha_composite(shadow(disc, (1, 2), 2, 140))
    light = lerp(base, (255, 255, 255), 0.30) + (255,)
    dark = lerp(base, (0, 0, 0), 0.50) + (255,)
    body = radial((S, S), cx - r * 0.3, cy - r * 0.35, r * 1.5, light, dark)
    img.alpha_composite(masked(body, disc))
    # pale rim (the game's buttons have a lighter, translucent edge)
    rim = Image.new('L', (S, S), 0)
    ImageDraw.Draw(rim).ellipse(box, outline=255, width=int(r * 0.13))
    rim = ImageChops.multiply(rim, disc)
    img.alpha_composite(masked(Image.new('RGBA', (S, S), lerp(base, (255, 255, 255), 0.55) + (150,)), rim))
    # inner bevel shading
    inner = Image.new('L', (S, S), 0)
    ImageDraw.Draw(inner).ellipse((cx - r * 0.84, cy - r * 0.84, cx + r * 0.84, cy + r * 0.84), outline=255, width=int(r * 0.06))
    img.alpha_composite(masked(Image.new('RGBA', (S, S), dark[:3] + (110,)), inner.filter(ImageFilter.GaussianBlur(SS))))
    img = emboss_text(img, letter, r * 1.25, (cx, cy + r * 0.02), dark=dark[:3] + (200,))
    img.alpha_composite(sheen((S, S), box, 140))
    ImageDraw.Draw(img).ellipse(box, outline=dark[:3] + (220,), width=max(1, SS // 2))
    return img.resize((CELL, CELL), Image.LANCZOS)

# ---- grey metal parts ----------------------------------------------------------------------
METAL_HI, METAL_LO = (232, 232, 228, 255), (92, 92, 96, 255)
DARK_HI, DARK_LO = (96, 96, 100, 255), (18, 18, 20, 255)

def metal(mask, hi=METAL_HI, lo=METAL_LO, outline=(20, 20, 22, 220)):
    S = mask.size[0]
    out = Image.new('RGBA', mask.size, (0, 0, 0, 0))
    out.alpha_composite(shadow(mask, (1, 2), 2, 130))
    out.alpha_composite(masked(linear(mask.size, hi, lo, 75), mask))
    edge = ImageChops.subtract(mask, mask.filter(ImageFilter.MinFilter(5)))
    out.alpha_composite(masked(Image.new('RGBA', mask.size, outline), edge))
    return out

def label(img, s, px, center, light=False):
    face = (255, 255, 255, 240) if light else (35, 35, 38, 240)
    dark = (0, 0, 0, 170) if light else (255, 255, 255, 90)
    m = text_mask(img.size, s, px, center)
    sh = Image.new('RGBA', img.size, (0, 0, 0, 0))
    sh.paste(dark, (int(SS), int(SS)), m)
    img.alpha_composite(sh)
    img.alpha_composite(masked(Image.new('RGBA', img.size, face), m))
    return img

def bumper(text):
    S = CELL * SS
    m = Image.new('L', (S, S), 0)
    d = ImageDraw.Draw(m)
    d.rounded_rectangle((S * 0.06, S * 0.26, S * 0.94, S * 0.74), radius=S * 0.2, fill=255)
    img = metal(m, DARK_HI, DARK_LO, (0, 0, 0, 230))
    img.alpha_composite(sheen((S, S), (S * 0.06, S * 0.26, S * 0.94, S * 0.74), 70))
    label(img, text, S * 0.30, (S / 2, S / 2), light=True)
    return img.resize((CELL, CELL), Image.LANCZOS)

def trigger(text):
    S = CELL * SS
    m = Image.new('L', (S, S), 0)
    d = ImageDraw.Draw(m)
    # trigger: tall rounded shape, wider at the top
    d.polygon([(S * 0.24, S * 0.12), (S * 0.76, S * 0.12), (S * 0.70, S * 0.88), (S * 0.30, S * 0.88)], fill=255)
    m = m.filter(ImageFilter.GaussianBlur(S * 0.05)).point(lambda v: 255 if v > 110 else 0)
    img = metal(m, DARK_HI, DARK_LO, (0, 0, 0, 230))
    img.alpha_composite(sheen((S, S), (S * 0.24, S * 0.12, S * 0.76, S * 0.88), 70))
    label(img, text, S * 0.30, (S / 2, S * 0.52), light=True)
    return img.resize((CELL, CELL), Image.LANCZOS)

def pill(text):
    S = CELL * SS
    m = Image.new('L', (S, S), 0)
    ImageDraw.Draw(m).rounded_rectangle((S * 0.03, S * 0.32, S * 0.97, S * 0.68), radius=S * 0.18, fill=255)
    img = metal(m)
    img.alpha_composite(sheen((S, S), (S * 0.03, S * 0.32, S * 0.97, S * 0.68), 80))
    label(img, text, S * 0.20, (S / 2, S / 2))
    return img.resize((CELL, CELL), Image.LANCZOS)

def stick(text, click=False):
    S = CELL * SS
    cx = cy = S / 2
    m = Image.new('L', (S, S), 0)
    ImageDraw.Draw(m).ellipse((S * 0.08, S * 0.08, S * 0.92, S * 0.92), fill=255)
    img = metal(m, DARK_HI, DARK_LO, (0, 0, 0, 230))
    # concave thumb pad
    pad = Image.new('L', (S, S), 0)
    ImageDraw.Draw(pad).ellipse((S * 0.24, S * 0.24, S * 0.76, S * 0.76), fill=255)
    img.alpha_composite(masked(radial((S, S), cx + S * 0.08, cy + S * 0.1, S * 0.34, (90, 90, 96, 255), (25, 25, 28, 255)), pad))
    img.alpha_composite(sheen((S, S), (S * 0.08, S * 0.08, S * 0.92, S * 0.92), 60))
    label(img, text, S * 0.30, (cx, cy), light=True)
    if click:   # small arrow pointing down onto the stick
        d = ImageDraw.Draw(img)
        d.polygon([(S * 0.80, S * 0.04), (S * 0.98, S * 0.04), (S * 0.89, S * 0.18)], fill=(255, 255, 255, 230), outline=(0, 0, 0, 200))
    return img.resize((CELL, CELL), Image.LANCZOS)

def dpad(direction):
    S = CELL * SS
    m = Image.new('L', (S, S), 0)
    d = ImageDraw.Draw(m)
    a, b = S * 0.36, S * 0.64
    d.rounded_rectangle((a, S * 0.06, b, S * 0.94), radius=S * 0.05, fill=255)
    d.rounded_rectangle((S * 0.06, a, S * 0.94, b), radius=S * 0.05, fill=255)
    img = metal(m, DARK_HI, DARK_LO, (0, 0, 0, 230))
    arms = {'up': (a, S * 0.06, b, a), 'down': (a, b, b, S * 0.94), 'left': (S * 0.06, a, a, b), 'right': (b, a, S * 0.94, b)}
    if direction in arms:
        hm = Image.new('L', (S, S), 0)
        ImageDraw.Draw(hm).rectangle(arms[direction], fill=255)
        hm = ImageChops.multiply(hm, m.filter(ImageFilter.MinFilter(9)))
        img.alpha_composite(masked(linear((S, S), METAL_HI, (150, 150, 150, 255), 75), hm))
    # small arrow on each arm
    d2 = ImageDraw.Draw(img)
    c, t = S / 2, S * 0.07
    for k, pts in {'up': [(c - t, S * 0.24), (c + t, S * 0.24), (c, S * 0.14)],
                   'down': [(c - t, S * 0.76), (c + t, S * 0.76), (c, S * 0.86)],
                   'left': [(S * 0.24, c - t), (S * 0.24, c + t), (S * 0.14, c)],
                   'right': [(S * 0.76, c - t), (S * 0.76, c + t), (S * 0.86, c)]}.items():
        d2.polygon(pts, fill=(20, 20, 22, 230) if k == direction else (150, 150, 155, 200))
    img.alpha_composite(sheen((S, S), (0, 0, S, S), 50))
    return img.resize((CELL, CELL), Image.LANCZOS)

# ---- mode icons (128 x 128) ----------------------------------------------------------------
def controller_icon():
    S = 128 * SS
    m = Image.new('L', (S, S), 0)
    d = ImageDraw.Draw(m)
    # body: two handles and a broad centre, in the spirit of the original Xbox pad
    d.ellipse((S * 0.05, S * 0.22, S * 0.45, S * 0.60), fill=255)
    d.ellipse((S * 0.55, S * 0.22, S * 0.95, S * 0.60), fill=255)
    d.rounded_rectangle((S * 0.22, S * 0.22, S * 0.78, S * 0.56), radius=S * 0.12, fill=255)
    d.polygon([(S * 0.06, S * 0.42), (S * 0.36, S * 0.52), (S * 0.27, S * 0.74), (S * 0.09, S * 0.70)], fill=255)
    d.polygon([(S * 0.94, S * 0.42), (S * 0.64, S * 0.52), (S * 0.73, S * 0.74), (S * 0.91, S * 0.70)], fill=255)
    d.ellipse((S * 0.06, S * 0.60, S * 0.28, S * 0.80), fill=255)
    d.ellipse((S * 0.72, S * 0.60, S * 0.94, S * 0.80), fill=255)
    m = m.filter(ImageFilter.GaussianBlur(S * 0.015)).point(lambda v: 255 if v > 120 else 0)
    img = Image.new('RGBA', (S, S), (0, 0, 0, 0))
    img.alpha_composite(shadow(m, (2, 4), 4, 160))
    img.alpha_composite(masked(radial((S, S), S * 0.42, S * 0.28, S * 0.75, (88, 88, 92, 255), (10, 10, 12, 255)), m))
    edge = ImageChops.subtract(m, m.filter(ImageFilter.MinFilter(7)))
    img.alpha_composite(masked(Image.new('RGBA', (S, S), (150, 150, 155, 120)), edge))
    def disc(box, hi, lo):
        mm = Image.new('L', (S, S), 0); ImageDraw.Draw(mm).ellipse(box, fill=255)
        img.alpha_composite(masked(radial((S, S), box[0] + (box[2] - box[0]) * 0.35, box[1] + (box[3] - box[1]) * 0.3,
                                          (box[2] - box[0]) * 0.8, hi, lo), mm))
        ImageDraw.Draw(img).ellipse(box, outline=(0, 0, 0, 200), width=SS)
    # sticks, centre emblem
    disc((S * 0.14, S * 0.30, S * 0.34, S * 0.50), (110, 110, 115, 255), (20, 20, 22, 255))
    disc((S * 0.56, S * 0.48, S * 0.72, S * 0.64), (110, 110, 115, 255), (20, 20, 22, 255))
    disc((S * 0.43, S * 0.27, S * 0.57, S * 0.41), (70, 70, 74, 255), (8, 8, 10, 255))
    # d-pad
    dp = Image.new('L', (S, S), 0); dd = ImageDraw.Draw(dp)
    cx, cy, a, b = S * 0.36, S * 0.56, S * 0.025, S * 0.075
    dd.rectangle((cx - a, cy - b, cx + a, cy + b), fill=255); dd.rectangle((cx - b, cy - a, cx + b, cy + a), fill=255)
    img.alpha_composite(masked(linear((S, S), (120, 120, 125, 255), (40, 40, 44, 255), 75), dp))
    # face buttons
    for (x, y, col) in [(0.76, 0.27, (235, 200, 40)), (0.70, 0.34, (40, 110, 220)),
                        (0.82, 0.34, (220, 40, 40)), (0.76, 0.41, (90, 180, 40))]:
        r = S * 0.033
        disc((S * x - r, S * y - r, S * x + r, S * y + r), lerp(col, (255, 255, 255), 0.45) + (255,), lerp(col, (0, 0, 0), 0.35) + (255,))
    img.alpha_composite(sheen((S, S), (S * 0.1, S * 0.2, S * 0.9, S * 0.6), 45))
    img = img.transform(img.size, Image.AFFINE, (1, 0, 0, 0, 1, -S * 0.08))
    return img.resize((128, 128), Image.LANCZOS)

def keyboard_icon():
    S = 128 * SS
    img = Image.new('RGBA', (S, S), (0, 0, 0, 0))
    kb = Image.new('L', (S, S), 0)
    ImageDraw.Draw(kb).rounded_rectangle((S * 0.03, S * 0.34, S * 0.72, S * 0.74), radius=S * 0.04, fill=255)
    img.alpha_composite(shadow(kb, (2, 4), 4, 160))
    img.alpha_composite(masked(radial((S, S), S * 0.3, S * 0.3, S * 0.6, (80, 80, 84, 255), (12, 12, 14, 255)), kb))
    edge = ImageChops.subtract(kb, kb.filter(ImageFilter.MinFilter(7)))
    img.alpha_composite(masked(Image.new('RGBA', (S, S), (150, 150, 155, 120)), edge))
    keys = Image.new('L', (S, S), 0); kd = ImageDraw.Draw(keys)
    x0, y0, kw, gap = S * 0.065, S * 0.385, S * 0.052, S * 0.012
    for row in range(4):
        n = 11 if row < 3 else 0
        off = [0, 0.3, 0.6][row] * kw if row < 3 else 0
        for i in range(n):
            x = x0 + off + i * (kw + gap)
            if x + kw > S * 0.69: break
            kd.rounded_rectangle((x, y0 + row * (kw + gap), x + kw, y0 + row * (kw + gap) + kw), radius=S * 0.008, fill=255)
    kd.rounded_rectangle((S * 0.20, y0 + 3 * (kw + gap), S * 0.52, y0 + 3 * (kw + gap) + kw), radius=S * 0.008, fill=255)
    img.alpha_composite(masked(linear((S, S), (215, 215, 212, 255), (120, 120, 124, 255), 80), keys))
    # mouse
    ms = Image.new('L', (S, S), 0)
    ImageDraw.Draw(ms).rounded_rectangle((S * 0.77, S * 0.36, S * 0.97, S * 0.72), radius=S * 0.10, fill=255)
    img.alpha_composite(shadow(ms, (2, 4), 4, 160))
    img.alpha_composite(masked(radial((S, S), S * 0.83, S * 0.42, S * 0.3, (110, 110, 115, 255), (14, 14, 16, 255)), ms))
    d = ImageDraw.Draw(img)
    d.line((S * 0.87, S * 0.36, S * 0.87, S * 0.50), fill=(0, 0, 0, 220), width=SS * 2)
    d.line((S * 0.77, S * 0.50, S * 0.97, S * 0.50), fill=(0, 0, 0, 160), width=SS)
    img.alpha_composite(sheen((S, S), (S * 0.03, S * 0.3, S * 0.97, S * 0.74), 40))
    return img.resize((128, 128), Image.LANCZOS)

# ---- atlas ---------------------------------------------------------------------------------
# Row 0: A B X Y LB RB LT RT       Row 1: START BACK LS RS LSc RSc DPAD DUP
# Row 2: DDOWN DLEFT DRIGHT (rest free)   Row 2-3 right half: controller, keyboard (128 x 128)
def build():
    cells = [
        gem('A', (110, 190, 50)), gem('B', (215, 45, 45)), gem('X', (45, 110, 215)), gem('Y', (235, 195, 35)),
        bumper('LB'), bumper('RB'), trigger('LT'), trigger('RT'),
        pill('START'), pill('BACK'), stick('L'), stick('R'), stick('L', True), stick('R', True), dpad(''), dpad('up'),
        dpad('down'), dpad('left'), dpad('right'),
    ]
    atlas = Image.new('RGBA', (512, 256), (0, 0, 0, 0))
    for i, c in enumerate(cells):
        atlas.alpha_composite(c, ((i % 8) * CELL, (i // 8) * CELL))
    atlas.alpha_composite(controller_icon(), (256, 128))
    atlas.alpha_composite(keyboard_icon(), (384, 128))
    os.makedirs(os.path.join(ROOT, 'assets'), exist_ok=True)
    png = os.path.join(ROOT, 'assets', 'glyphs.png')
    atlas.save(png, optimize=True)
    data = open(png, 'rb').read()
    with open(os.path.join(ROOT, 'src', 'generated', 'glyph_atlas.inc'), 'w') as f:
        f.write('// generated by tools/make_glyphs.py - do not edit\n')
        f.write('static const unsigned char kGlyphAtlasPng[%d] = {\n' % len(data))
        for i in range(0, len(data), 24):
            f.write('    ' + ','.join(str(b) for b in data[i:i + 24]) + ',\n')
        f.write('};\n')
    print('atlas %s (%d bytes)' % (png, len(data)))

if __name__ == '__main__':
    build()
