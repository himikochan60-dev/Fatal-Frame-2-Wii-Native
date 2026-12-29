# The lettering of our two entries of the game's menu, in the manner of its own (our drawing, font Fondamento, OFL). python3 make.py Fondamento-Regular.ttf
import sys
from PIL import Image, ImageDraw, ImageFont, ImageFilter, ImageChops
S = 4; font = sys.argv[1]
def text(word, height, squeeze, space, slant=.17):
    f = ImageFont.truetype(font, height * 4); x = 40; m = Image.new('L', (height * 4 * len(word), height * 8), 0); d = ImageDraw.Draw(m)
    for c in word: d.text((x, height), c, font=f, fill=255); x += d.textlength(c, font=f) + space * 4 / squeeze
    m = m.transform(m.size, Image.AFFINE, (1, slant, -slant * height * 4, 0, 1, 0), Image.BICUBIC); b = m.getbbox(); base = height + f.getmetrics()[0]; m = m.crop((b[0], 0, b[2], m.height))
    return m.resize((max(1, int(m.width * squeeze / 4)), m.height // 4), Image.LANCZOS), base / 4
def line(w, x0, x1, y, thick, colour):
    o = Image.new('RGBA', (w, 1)); p = o.load()
    for x in range(w):
        t = (x - x0) / (x1 - x0); a = 0 if t < 0 or t > 1 else min(1, t / .25, (1 - t) / .2); p[x, 0] = (*colour, int(255 * a))
    return o.resize((w, thick))
def make(name, word, w, h, lit, x, base, size, squeeze, space, y, x0, x1):
    W, H = w * S, h * S; o = Image.new('RGBA', (W, H)); m, b = text(word, size * S, squeeze, space * S); mask = Image.new('L', (W, H)); mask.paste(m, (int(x * S), int(base * S - b)))
    def put(blur, colour, k):
        g = mask.filter(ImageFilter.GaussianBlur(blur * S)) if blur else mask; g = g.point(lambda v: min(255, int(v * k))); c = Image.new('RGBA', (W, H), (*colour, 0)); c.putalpha(g); o.alpha_composite(c)
    if lit: put(4.5, (70, 34, 10), 1.5); put(2.2, (214, 120, 36), 1.3); put(.9, (255, 196, 104), 1.4); put(0, (255, 248, 232), 1)
    else: put(5, (18, 12, 8), 1.5); put(2.2, (60, 26, 10), 1.3); put(1.3, (120, 58, 22), 1.4); put(0, (196, 146, 98), 1)
    if not lit:   # lighter below, as if a lamp stood there
        g = Image.new('L', (1, H)); [g.putpixel((0, i), max(0, min(110, int((i / H - .35) * 330)))) for i in range(H)]; c = Image.new('RGBA', (W, H), (255, 214, 160, 0)); c.putalpha(ImageChops.multiply(mask, g.resize((W, H)))); o.alpha_composite(c)
    sh = line(W, x0 * S, x1 * S, 0, S * 2, (20, 8, 4)); o.alpha_composite(sh, (0, int((y + .6) * S))); o.alpha_composite(line(W, x0 * S, x1 * S, 0, max(1, int(S * 1.1)), (255, 226, 164) if lit else (238, 200, 134)), (0, int(y * S)))
    o.save(f'{name}.png')
for n, word, q, s in (('collectibles', 'Collectibles', .70, .5), ('nobk', 'NOBK.Online', .62, .2)):
    make(n + '_idle', word, 160, 48, False, 66, 30.5, 22, q, s, 36.2, 24, 134)
    make(n + '_lit', word, 184, 56, True, 70, 36.5, 25, q, s + .15, 43.5, 20, 172)
