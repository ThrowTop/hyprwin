"""Draws the README's animations: mock windows, with the border computed as src/shaders/outline.hlsl does.

python demo.py hero ../../screenshots/demo.gif
python demo.py previews ../../screenshots/previews.gif
Needs numpy, Pillow and ffmpeg. The border uses HyprWin's default settings.
"""
import math, os, subprocess, sys, tempfile
import numpy as np
from PIL import Image, ImageDraw, ImageFont

FPS = 25
SS = 4  # Supersampling of the mock windows
FONTS = 'C:/Windows/Fonts/'

# Defaults of config/settings.hpp
BORDER, RADIUS, OUTER_ALPHA, FALLOFF, ANGLE, SPEED = 3.0, 8.0, 0.5, 0.15, 45.0, 120.0
BLUE, MAGENTA = np.array([0, 162, 255.0]), np.array([255, 0, 247.0])


def font(name, size):
    return ImageFont.truetype(FONTS + name, round(size * SS))


UI, UISEMI, MONO = (lambda s: font('segoeui.ttf', s)), (lambda s: font('seguisb.ttf', s)), (lambda s: font('consola.ttf', s))


def smoothstep(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def border(frame, rect, angle):
    """outline.hlsl: a border that overlaps the window by one pixel, fades outward and glows."""
    x0, y0, x1, y1 = rect
    pad = 48
    left, top = max(0, int(x0) - pad), max(0, int(y0) - pad)
    right, bottom = min(frame.shape[1], int(x1) + pad), min(frame.shape[0], int(y1) + pad)
    hw, hh = (x1 - x0) / 2, (y1 - y0) / 2
    px = np.arange(left, right) + 0.5 - (x0 + hw)
    py = (np.arange(top, bottom) + 0.5 - (y0 + hh))[:, None]
    qx, qy = np.abs(px) - hw + RADIUS, np.abs(py) - hh + RADIUS
    d = np.hypot(np.maximum(qx, 0), np.maximum(qy, 0)) + np.minimum(np.maximum(qx, qy), 0) - RADIUS

    a = math.radians(angle)
    t = np.clip((px * math.cos(a) + py * math.sin(a)) / (2 * math.hypot(hw, hh)) + 0.5, 0, 1)[..., None]
    color = BLUE + (MAGENTA - BLUE) * t

    bd, aa = d + 1, 1.0
    mask = smoothstep(-aa, 0, bd) * (1 - smoothstep(BORDER - aa, BORDER + aa, bd))
    fade = np.clip((bd - 1) / (BORDER - 1), 0, 1)
    glow = np.exp(-np.maximum(bd - BORDER, 0) * FALLOFF) * smoothstep(BORDER - aa, BORDER + aa, bd) * OUTER_ALPHA
    alpha = np.clip(mask * (1 + (OUTER_ALPHA - 1) * fade) + glow, 0, 1)
    alpha = np.where(alpha < 0.012, 0, alpha)[..., None]
    part = frame[top:bottom, left:right]
    part[:] = part * (1 - alpha) + color * alpha


# Mock windows

PALETTE = {'k': (198, 146, 255), 't': (208, 214, 226), 'g': (98, 208, 140), 'b': (110, 170, 255)}
SHELL = [
    [('~/hyprwin ', 'b'), ('> ', 'g'), ('git log --oneline', 't')], [('a2b497c ', 'k'), ('Package in the build step', 't')],
    [('0f1b0ce ', 'k'), ('Add auto updates', 't')], [('edee783 ', 'k'), ('Add register_hotkey', 't')],
    [('da11852 ', 'k'), ('Release SUPER on desktop switch', 't')], [], [('~/hyprwin ', 'b'), ('> ', 'g'), ('_', 't')],
]
cache = {}


def window(kind, w, h):
    w, h = round(w), round(h)
    if (kind, w, h) in cache:
        return cache[kind, w, h]
    W, H = w * SS, h * SS
    img = Image.new('RGB', (W, H), (13, 15, 20))
    d = ImageDraw.Draw(img)
    s = lambda v: round(v * SS)
    d.rectangle((0, 0, W, s(32)), fill=(35, 38, 48))
    d.text((s(14), s(16)), {'shell': 'Terminal', 'files': 'Pictures'}[kind], font=UI(12), fill=(214, 219, 230), anchor='lm')
    for i in range(3):  # minimize, maximize, close
        x, y, r = W - s(22 + 40 * (2 - i)), s(16), s(4.5)
        line = dict(fill=(170, 176, 190), width=SS)
        if i == 0:
            d.line((x - r, y, x + r, y), **line)
        elif i == 1:
            d.rounded_rectangle((x - r, y - r, x + r, y + r), s(1.5), outline=(170, 176, 190), width=SS)
        else:
            d.line((x - r, y - r, x + r, y + r), **line)
            d.line((x - r, y + r, x + r, y - r), **line)
    if kind == 'files':
        inner, tile, gap = w - 32, 84, 12
        columns = max(1, (inner + gap) // (tile + gap))
        tw = (inner - gap * (columns - 1)) / columns
        colors = [(74, 98, 138), (120, 84, 122), (70, 118, 112), (146, 104, 80), (92, 88, 146), (84, 122, 84), (138, 82, 92), (76, 110, 146)]
        for i in range(24):
            x, y = 16 + (i % columns) * (tw + gap), 48 + (i // columns) * (66 + gap)
            c = colors[i * 5 % 8]
            d.rounded_rectangle((s(x), s(y), s(x + tw), s(y + 66)), s(6), fill=c)
            hill = tuple(int(v * 0.68) for v in c)
            d.polygon([(s(x + 6), s(y + 58)), (s(x + tw * 0.38), s(y + 28)), (s(x + tw * 0.6), s(y + 48)), (s(x + tw * 0.74), s(y + 38)), (s(x + tw - 6), s(y + 58))], fill=hill)
            d.ellipse((s(x + tw - 24), s(y + 10), s(x + tw - 14), s(y + 20)), fill=tuple(min(255, int(v * 1.5)) for v in c))
    else:
        f, step = MONO(13), 19
        advance = f.getlength('0')
        for i, line in enumerate(SHELL):
            y = 48 + i * step
            if y > h:
                break
            x = s(16)
            for text, c in line:
                d.text((x, s(y)), text, font=f, fill=PALETTE[c])
                x += advance * len(text)
    mask = Image.new('L', (W, H))
    ImageDraw.Draw(mask).rounded_rectangle((0, 0, W - 1, H - 1), s(RADIUS), fill=255)
    ring = Image.new('L', (W, H))
    ImageDraw.Draw(ring).rounded_rectangle((0, 0, W - 1, H - 1), s(RADIUS), outline=255, width=SS)
    img.paste((62, 67, 82), (0, 0), ring)
    img.putalpha(mask)
    cache[kind, w, h] = out = img.resize((w, h), Image.LANCZOS)
    return out


def place(img, kind, rect):
    x0, y0, x1, y1 = (round(v) for v in rect)
    w = window(kind, x1 - x0, y1 - y0)
    img.paste(w, (x0, y0), w)


# Pointers, drawn once and pasted at whole pixels

def pointer(kind):
    n = 36
    img = Image.new('RGBA', (n * 8, n * 8))
    d = ImageDraw.Draw(img)
    if kind == 'arrow':
        shapes = [[(0, 0), (0, 17), (4, 13.2), (6.8, 19.4), (9.8, 18.1), (7.1, 12), (12.6, 12)]]
    else:
        def double(angle):
            pts = [(-11, 0), (-6, -5), (-6, -1.3), (6, -1.3), (6, -5), (11, 0), (6, 5), (6, 1.3), (-6, 1.3), (-6, 5)]
            c, s = math.cos(math.radians(angle)), math.sin(math.radians(angle))
            return [(x * c - y * s, x * s + y * c) for x, y in pts]
        shapes = {'move': [double(0), double(90)], 'nwse': [double(45)], 'nesw': [double(-45)]}[kind]
    shapes = [[((x + n / 2) * 8, (y + n / 2) * 8) for x, y in p] for p in shapes]
    for p in shapes:
        d.line(p + p[:2], fill=(16, 18, 24, 255), width=22, joint='curve')
    for p in shapes:
        d.polygon(p, fill=(255, 255, 255, 255))
    return img.resize((n, n), Image.LANCZOS)


POINTERS = {k: pointer(k) for k in ('arrow', 'move', 'nwse', 'nesw')}


def draw_pointer(img, kind, at):
    p = POINTERS[kind]
    img.paste(p, (round(at[0]) - 18, round(at[1]) - 18), p)


def keys(super_down, button):
    """The Windows key and the mouse button that are held."""
    key = ('keys', super_down, button)
    if key in cache:
        return cache[key]
    w, h = 226, 52
    img = Image.new('RGBA', (w * SS, h * SS))
    d = ImageDraw.Draw(img)
    s = lambda v: round(v * SS)
    on, off, dark = (238, 241, 248), (56, 61, 75), (18, 20, 27)
    d.rounded_rectangle((0, 0, w * SS - 1, h * SS - 1), s(14), fill=(20, 22, 30), outline=(48, 53, 66), width=SS)
    d.rounded_rectangle((s(12), s(10), s(80), s(42)), s(7), fill=on if super_down else off)
    ink = dark if super_down else (176, 182, 196)
    for i in range(2):
        for j in range(2):
            d.rectangle((s(22 + 7 * i), s(20 + 7 * j), s(22 + 7 * i + 6) - 1, s(20 + 7 * j + 6) - 1), fill=ink)
    d.text((s(43), s(26)), 'Win', font=UISEMI(13), fill=ink, anchor='lm')
    d.text((s(94), s(25)), '+', font=UI(16), fill=(130, 137, 153), anchor='mm')
    box = (s(108), s(9), s(131), s(43))
    body = Image.new('L', img.size)
    ImageDraw.Draw(body).rounded_rectangle(box, s(11.5), fill=255)
    mouse = Image.new('RGBA', img.size, off + (255,))
    m = ImageDraw.Draw(mouse)
    if button == 'left':
        m.rectangle((s(108), s(9), s(119.5), s(23)), fill=on + (255,))
    if button == 'right':
        m.rectangle((s(119.5), s(9), s(131), s(23)), fill=on + (255,))
    m.line((s(108), s(23), s(131), s(23)), fill=(20, 22, 30, 255), width=s(1.5))
    m.line((s(119.5), s(9), s(119.5), s(23)), fill=(20, 22, 30, 255), width=s(1.5))
    img.paste(mouse, (0, 0), body)
    label = {'left': 'move', 'right': 'resize', None: ''}[button]
    d.text((s(148), s(25)), label, font=UISEMI(16), fill=on, anchor='lm')
    cache[key] = out = img.resize((w, h), Image.LANCZOS)
    return out


def desktop(w, h):
    y, x = np.mgrid[0:h, 0:w].astype(float)
    a = np.empty((h, w, 3))
    a[:] = (15, 17, 24)
    # Flat bands, which compress well and do not dither
    for i, c in enumerate([(18, 21, 30), (21, 25, 36), (25, 29, 42)]):
        a[np.hypot(x - w * 0.86, y - h * 1.25) < h * (1.12 - 0.26 * i)] = c
    return a


def ease(t):
    t = min(1, max(0, t))
    return t * t * t * (t * (6 * t - 15) + 10)


def travel(a, b, t, bend):
    """From a to b along a slightly bent line, as a hand moves."""
    e = ease(t)
    dx, dy = b[0] - a[0], b[1] - a[1]
    k = math.sin(math.pi * e) * bend
    return a[0] + dx * e - dy * k, a[1] + dy * e + dx * k


def resize(rect, corner, dx, dy):
    x0, y0, x1, y1 = rect
    return (x0 + dx * ('l' in corner), y0 + dy * ('t' in corner), x1 + dx * ('r' in corner), y1 + dy * ('b' in corner))


class Hero:
    size = (1000, 562)
    steps = [  # window, action, pointer at the start, pointer at the end, seconds
        ('shell', 'move', (250, 210), (420, 332), 1.5), ('files', 'bl', (700, 270), (610, 382), 1.4),
        ('files', 'bl', (690, 310), (780, 198), 1.3), ('shell', 'move', (420, 332), (250, 210), 1.4),
    ]
    rects = {'files': (590, 60, 950, 340), 'shell': (60, 90, 480, 330)}

    def frames(self):
        back = desktop(*self.size)
        rects, angle, at = dict(self.rects), ANGLE, self.steps[-1][3]
        order = ['files', 'shell']

        def show(pointer_kind, active=None, held=(False, None)):
            img = Image.fromarray(back.astype('uint8'))
            for k in order:
                place(img, k, rects[k])
            if active:
                a = np.array(img).astype(float)
                border(a, [round(v) for v in active], angle)
                img = Image.fromarray(a.round().astype('uint8'))
            panel = keys(*held)
            img.paste(panel, (self.size[0] // 2 - 113, self.size[1] - 74), panel)
            draw_pointer(img, pointer_kind, at)
            return img

        for name, action, start, end, seconds in self.steps:
            origin, n = at, max(4, round(FPS * (0.3 + math.dist(at, start) / 900)))
            for i in range(n):
                at = travel(origin, start, (i + 1) / n, -0.06)
                yield show('arrow', held=(i > n - 5, None))
            order.sort(key=lambda k: k == name)  # A grab brings the window to the front
            button = 'left' if action == 'move' else 'right'
            shape = 'move' if action == 'move' else 'nesw' if action in ('bl', 'tr') else 'nwse'
            n = round(FPS * seconds)
            for i in range(n + 9):
                at = travel(start, end, (i - 3) / n, 0.10)
                dx, dy = at[0] - start[0], at[1] - start[1]
                r = rects[name]
                r = (r[0] + dx, r[1] + dy, r[2] + dx, r[3] + dy) if action == 'move' else resize(r, action, dx, dy)
                angle += SPEED / FPS
                yield show(shape, r, (True, button))
            rects[name] = r
            for _ in range(9):
                yield show('arrow')


class Previews:
    size = (1000, 330)
    modes = [('overlay', 'the border moves,\nthe window follows on release'), ('live', 'the window itself moves\nand draws again'),
             ('thumbnail', 'a frozen picture\nof the window moves')]

    def frames(self):
        back = desktop(*self.size)
        back[:] = (13, 17, 23)
        start_rect, w = (24, 24, 214, 158), 320
        base = Image.fromarray(back.astype('uint8')).resize((self.size[0] * SS, self.size[1] * SS), 0)
        d = ImageDraw.Draw(base)
        for i, (mode, text) in enumerate(self.modes):
            x = 10 + i * 330
            d.rounded_rectangle((x * SS, 10 * SS, (x + w) * SS, 238 * SS), 10 * SS, fill=(21, 25, 36))
            d.text(((x + w / 2) * SS, 262 * SS), f'"{mode}"', font=MONO(16), fill=(150, 214, 140), anchor='mm')
            d.multiline_text(((x + w / 2) * SS, 298 * SS), text, font=UI(13), fill=(150, 158, 174), anchor='mm', align='center', spacing=3 * SS)
        base = base.resize(self.size, Image.LANCZOS)
        angle, rect = ANGLE, start_rect
        grab, far = (176, 128), (266, 188)

        def show(at, shape, active, shown):
            img = base.copy()
            for i, (mode, _) in enumerate(self.modes):
                x, y = 10 + i * 330, 10
                move = lambda r: tuple(round(v) for v in (r[0] + x, r[1] + y, r[2] + x, r[3] + y))
                if active and mode == 'live':
                    place(img, 'files', move(active))
                elif active and mode == 'thumbnail':
                    r = move(active)
                    t = window('files', shown[2] - shown[0], shown[3] - shown[1]).convert('RGB').resize((r[2] - r[0], r[3] - r[1]), Image.BILINEAR)
                    m = window('files', r[2] - r[0], r[3] - r[1]).getchannel('A')
                    img.paste(t, r[:2], m)
                else:
                    place(img, 'files', move(shown))
                if active:
                    a = np.array(img).astype(float)
                    border(a[:238, x:x + w], [v - o for v, o in zip(move(active), (x, 0, x, 0))], angle)
                    img = Image.fromarray(a.round().astype('uint8'))
                draw_pointer(img, shape, (at[0] + x, at[1] + y))
            return img

        for a, b in ((grab, far), (far, grab)):
            for _ in range(14):
                yield show(a, 'arrow', None, rect)
            for i in range(50):
                at = travel(a, b, (i - 3) / 40, 0.10)
                r = resize(rect, 'br', at[0] - a[0], at[1] - a[1])
                angle += SPEED / FPS
                yield show(at, 'nwse', r, rect)
            rect = tuple(round(v) for v in r)
            for _ in range(16):
                yield show(b, 'arrow', None, rect)


def main():
    scene = {'hero': Hero, 'previews': Previews}[sys.argv[1]]()
    raw = tempfile.NamedTemporaryFile(suffix='.rgb', delete=False)
    n = 0
    with raw:
        for f in scene.frames():
            raw.write(f.tobytes())
            n += 1
    size = '%dx%d' % scene.size
    subprocess.run(['ffmpeg', '-v', 'error', '-y', '-f', 'rawvideo', '-pix_fmt', 'rgb24', '-s', size, '-r', str(FPS), '-i', raw.name, '-filter_complex',
                    '[0]split[a][b];[a]palettegen=max_colors=255:stats_mode=full[p];[b][p]paletteuse=dither=none:diff_mode=rectangle',
                    '-loop', '0', sys.argv[2]], check=True)
    os.unlink(raw.name)
    print(n, 'frames', n / FPS, 's', os.path.getsize(sys.argv[2]) // 1024, 'KB')


main()
