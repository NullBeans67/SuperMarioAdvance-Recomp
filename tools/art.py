"""Draws every picture of the public launcher from scratch (Pillow only).

    py -B tools/art.py OUTPUT_DIR

Nothing here is traced, sampled or converted from game art, box art or a
photograph: it is plain geometry. The pictures are part of this project and
follow its licence.
"""
import math, random, sys
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont, ImageFilter

K = 4                                  # drawn 4x larger, then reduced
OUT = Path(sys.argv[1] if len(sys.argv) > 1 else 'art')
FONTS = [Path(__file__).resolve().parent.parent / 'recomp-ui/assets/common/fonts',
         Path(__file__).resolve().parents[2] / 'SuperMarioAdvance1Recomp/recomp-ui/assets/common/fonts']


def font(size, bold=True):
    name = 'LatoLatin-Bold.ttf' if bold else 'LatoLatin-Regular.ttf'
    for d in FONTS:
        if (d / name).exists():
            return ImageFont.truetype(str(d / name), size)
    raise SystemExit('font not found: ' + name)


def gradient(w, h, stops):
    im = Image.new('RGBA', (1, h))
    for y in range(h):
        t = y / max(1, h - 1)
        for (a, ca), (b, cb) in zip(stops, stops[1:]):
            if a <= t <= b:
                k = (t - a) / (b - a)
                im.putpixel((0, y), tuple(round(x + (z - x) * k) for x, z in zip(ca, cb)) + (255,))
                break
    return im.resize((w, h))


def hexa(s):
    return tuple(int(s[i:i + 2], 16) for i in (0, 2, 4))


def hill(im, base, amp, period, phase, top, bottom):
    """A rolling hill with its own vertical gradient."""
    w, h = im.size
    pts = [(x, base + amp * math.sin(2 * math.pi * x / period + phase) + amp * 0.35 * math.sin(2 * math.pi * x / period * 2.3 + phase * 1.7))
           for x in range(0, w + 8, 8)]
    mask = Image.new('L', im.size, 0)
    ImageDraw.Draw(mask).polygon(pts + [(w, h), (0, h)], fill=255)
    y0 = int(min(y for _, y in pts))
    g = Image.new('RGBA', im.size)
    g.paste(gradient(w, h - y0, [(0, hexa(top)), (1, hexa(bottom))]), (0, y0))
    im.paste(g, (0, 0), mask)


def sky(w, h, seed, stars=90):
    im = gradient(w, h, [(0, hexa('1B1240')), (0.45, hexa('4A2F96')), (0.75, hexa('B0609A')), (1, hexa('FFB37A'))])
    over = Image.new('RGBA', im.size); d = ImageDraw.Draw(over); r = random.Random(seed)
    for _ in range(stars):
        x, y, s = r.uniform(0, w), r.uniform(0, h * 0.5), r.uniform(0.0009, 0.0022) * w
        d.ellipse((x - s, y - s, x + s, y + s), fill=(255, 246, 214, r.randint(90, 230)))
    im.alpha_composite(over)
    return im


def scene(w, h, seed=7, stars=90, moon=(0.78, 0.22)):
    im = sky(w, h, seed, stars)
    x, y, s = w * moon[0], h * moon[1], min(w, h) * 0.085
    for i in range(6, 0, -1):
        halo = Image.new('RGBA', im.size)
        ImageDraw.Draw(halo).ellipse((x - s - i * s * .12, y - s - i * s * .12, x + s + i * s * .12, y + s + i * s * .12), fill=(255, 236, 190, 18))
        im.alpha_composite(halo)
    d = ImageDraw.Draw(im)
    d.ellipse((x - s, y - s, x + s, y + s), fill=(255, 240, 205, 255))
    hill(im, h * 0.66, h * 0.05, w * 0.62, 0.6, '6A4FB5', '3B2A7C')
    hill(im, h * 0.76, h * 0.045, w * 0.47, 2.4, '2F9C7C', '14533F')
    hill(im, h * 0.88, h * 0.030, w * 0.75, 4.1, '1E7A5E', '0B3428')
    return im


def leaf(d, x, y, length, angle, width, fill, line):
    a = math.radians(angle); pts = []
    for side in (1, -1):
        for i in range(0, 21) if side == 1 else range(20, -1, -1):
            t = i / 20; b = math.sin(math.pi * t ** 0.8) * width * side
            pts.append((x + math.cos(a) * length * t - math.sin(a) * b, y + math.sin(a) * length * t + math.cos(a) * b))
    d.polygon(pts, fill=fill)
    d.line([(x, y), (x + math.cos(a) * length * .8, y + math.sin(a) * length * .8)], fill=line, width=max(2, int(width * .16)))


def turnip(size):
    """A plain garden turnip, no face."""
    n = size * K; im = Image.new('RGBA', (n, n)); d = ImageDraw.Draw(im)
    c, top, r = n / 2, n * 0.43, n * 0.235
    for ang, ln in ((-140, .30), (-40, .30), (-112, .37), (-68, .37), (-90, .39)):
        leaf(d, c, top - r * .35, n * ln * .84, ang, n * .055, hexa('2F9C5C') + (255,), hexa('1B6B3C') + (255,))
    pts = []
    for i in range(361):
        a = math.radians(i - 90); x = math.cos(a) * r * 1.12; y = math.sin(a) * r
        if y > 0: x *= 1 - 0.42 * (y / r) ** 2; y *= 1.35
        pts.append((c + x, top + r * .55 + y))
    body = Image.new('L', im.size, 0); bd = ImageDraw.Draw(body); bd.polygon(pts, fill=255)
    bd.polygon([(c - r * .13, top + r * 1.8), (c + r * .13, top + r * 1.8), (c + r * .02, top + r * 2.35)], fill=255)
    g = gradient(n, n, [(0, hexa('C65BB0')), (0.42, hexa('C65BB0')), (0.62, hexa('F3D8EE')), (1, hexa('FFF9EF'))])
    edge = body.filter(ImageFilter.MaxFilter(2 * (n // 90) + 1))
    im.paste(Image.new('RGBA', im.size, hexa('3A1F55') + (255,)), (0, 0), edge); im.paste(g, (0, 0), body)
    shine = Image.new('RGBA', im.size); ImageDraw.Draw(shine).ellipse((c - r * .72, top + r * .02, c - r * .30, top + r * .34), fill=(255, 255, 255, 120))
    im.alpha_composite(shine)
    return im


def fit(im, w, h):
    return im.resize((w, h), Image.LANCZOS)


def handheld():
    """A generic two-button handheld seen from the front."""
    w, h = 320 * K, 209 * K; im = Image.new('RGBA', (w, h)); d = ImageDraw.Draw(im)
    p = lambda *v: tuple(x * K for x in v)
    for x0, x1 in ((22, 92), (228, 298)): d.rounded_rectangle(p(x0, 24, x1, 70), 14 * K, fill=hexa('B9B0E0'), outline=hexa('2C2161'), width=2 * K)
    body = Image.new('L', im.size, 0); ImageDraw.Draw(body).rounded_rectangle(p(8, 34, 312, 186), 52 * K, fill=255)
    edge = body.filter(ImageFilter.MaxFilter(4 * K + 1)); im.paste(Image.new('RGBA', im.size, hexa('2C2161') + (255,)), (0, 0), edge)
    im.paste(gradient(w, h, [(0, hexa('A493EA')), (0.5, hexa('7455C4')), (1, hexa('4A2F96'))]), (0, 0), body)
    d.rounded_rectangle(p(84, 46, 236, 172), 12 * K, fill=hexa('17102F'))
    shot = fit(scene(152 * 6, 101 * 6, 3, 40), 132 * K, 88 * K); im.paste(shot, p(94, 60))
    d.rounded_rectangle(p(37, 84, 53, 128), 4 * K, fill=hexa('231A45')); d.rounded_rectangle(p(23, 98, 67, 114), 4 * K, fill=hexa('231A45'))
    for x, y in ((284, 92), (260, 110)): d.ellipse(p(x - 11, y - 11, x + 11, y + 11), fill=hexa('FFB347'), outline=hexa('8A4A10'), width=2 * K)
    for y in (142, 156): d.rounded_rectangle(p(44, y, 66, y + 7), 3 * K, fill=hexa('D9D2FF'))
    for i in range(4): d.line(p(252 + i * 9, 158, 262 + i * 9, 142), fill=hexa('35206F'), width=3 * K)
    return fit(im, 320, 209)


def centered(d, y, text, f, fill, w, shadow=None):
    x = (w - d.textlength(text, font=f)) / 2
    if shadow: d.text((x + shadow, y + shadow), text, font=f, fill=(20, 10, 48, 220))
    d.text((x, y), text, font=f, fill=fill)


def cover():
    n = 1024; big = scene(n * 2, n * 2, 11, 150, (0.85, 0.44)); im = fit(big, n, n); d = ImageDraw.Draw(im, 'RGBA')
    t = fit(turnip(560), 560, 560); s = Image.new('RGBA', t.size, (20, 10, 48, 90)); s.putalpha(t.getchannel('A').point(lambda v: v * 90 // 255))
    im.alpha_composite(s.filter(ImageFilter.GaussianBlur(10)), (246, 306)); im.alpha_composite(t, (232, 286))
    centered(d, 70, 'SUPER MARIO', font(116), (255, 255, 255), n, 5)
    centered(d, 184, 'ADVANCE', font(116), hexa('FFD257'), n, 5)
    d.rounded_rectangle((212, 868, 812, 962), 47, fill=hexa('35206F') + (235,), outline=hexa('FFB347'), width=5)
    centered(d, 884, 'NATIVE PC PORT', font(50), (255, 255, 255), n)
    d.rectangle((0, 0, n - 1, n - 1), outline=hexa('2C2161'), width=10)
    return im


def badge():
    n = 176 * K; im = Image.new('RGBA', (n, n)); m = Image.new('L', (n, n), 0)
    ImageDraw.Draw(m).rounded_rectangle((8 * K, 8 * K, n - 8 * K, n - 8 * K), 34 * K, fill=255)
    im.paste(scene(n, n, 5, 30, (0.8, 0.26)), (0, 0), m); t = fit(turnip(140), 140 * K, 140 * K); im.alpha_composite(t, (18 * K, 14 * K))
    return fit(im, 176, 176)


def mark():
    """Launcher mark: four rounded tiles in the project's own colours."""
    w, h = 176, 132; im = Image.new('RGBA', (w * K, h * K)); d = ImageDraw.Draw(im)
    for i, c in enumerate(('7455C4', '2F9C7C', 'FFB347', 'E4678F')):
        x, y = 36 + (i % 2) * 54, 14 + (i // 2) * 54
        d.rounded_rectangle((x * K, y * K, (x + 48) * K, (y + 48) * K), 12 * K, fill=hexa(c))
    return fit(im, w, h)


def program_icon():
    """Icon of the program: the same drawing as the badge, with rounded corners."""
    n = 256 * K; im = Image.new('RGBA', (n, n)); m = Image.new('L', (n, n), 0)
    ImageDraw.Draw(m).rounded_rectangle((4 * K, 4 * K, n - 4 * K, n - 4 * K), 52 * K, fill=255)
    im.paste(scene(n, n, 5, 30, (0.8, 0.24)), (0, 0), m); t = fit(turnip(216), 216 * K, 216 * K); im.alpha_composite(t, (20 * K, 12 * K))
    return fit(im, 256, 256)


def discord_badge(players):
    """Small round badge for the Discord status: one person, or a group."""
    n = 512 * 2; im = gradient(n, n, [(0, hexa('5A3BB0')), (1, hexa('35206F'))]); d = ImageDraw.Draw(im)
    def person(x, y, s, fill):
        d.ellipse((x - s * .5, y - s * 1.12, x + s * .5, y - s * .12), fill=fill); d.rounded_rectangle((x - s * .85, y, x + s * .85, n * 1.3), s * .8, fill=fill)
    if players == 1: person(n / 2, n * .46, n * .19, hexa('FFB347'))
    else:
        person(n * .30, n * .45, n * .13, hexa('45D3A0')); person(n * .70, n * .45, n * .13, hexa('E4678F')); person(n / 2, n * .52, n * .16, hexa('FFB347'))
    return fit(im.convert('RGB'), 512, 512)


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    if '--discord' in sys.argv:            # to upload by hand to the Discord application
        for name, im in {'logo.png': cover().convert('RGB'), 'solo.png': discord_badge(1), 'multiplayer.png': discord_badge(2)}.items():
            im.save(OUT / name); print(name, im.size)
        return
    if '--icon' in sys.argv:
        program_icon().save(OUT / 'programa.ico', sizes=[(s, s) for s in (16, 24, 32, 48, 64, 128, 256)]); return
    pictures = {'boxart.tga': cover().convert('RGB'), 'launcher_bg.tga': fit(scene(1366 * 2, 768 * 2, 7, 160), 1366, 768).convert('RGB'),
                'logo_nabo.tga': fit(turnip(208), 208, 208), 'brand_game.tga': badge(), 'pad_gba.tga': handheld(), 'brand_mark.tga': mark()}
    for name, im in pictures.items():
        im.save(OUT / name, compression='tga_rle')
        print(name, im.size, im.mode, (OUT / name).stat().st_size)


if __name__ == '__main__':
    main()
