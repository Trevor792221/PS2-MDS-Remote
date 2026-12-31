# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Trevor792221
"""Prepares the background photo and renders the MiniDisc for the PS2.  Needs Pillow and numpy.
Background: 640x448, 256 colours. MiniDisc: three RGBA layers, the disc (which turns), the shell over it and the shutter (which slides)."""
import sys
import numpy as np
from PIL import Image, ImageFilter, ImageOps
W, H = 640, 448
# file, crop (fractions x0,y0,x1,y1), brightest level allowed, how fast it gets there
PHOTOS = [('artwork/photo.jpg', (0.00, 0.00, 1.00, 1.00), .54, 1.5)]

def photo(f, crop, top, rate):
    im = ImageOps.exif_transpose(Image.open(f)).convert('RGB')
    w, h = im.size
    im = im.crop((int(crop[0]*w), int(crop[1]*h), int(crop[2]*w), int(crop[3]*h)))
    im = ImageOps.fit(im, (W*2, int(W*2*3/4)), Image.LANCZOS).resize((W, H), Image.LANCZOS)
    a = np.asarray(im).astype(float) / 255
    # burnt-out white takes its colour from the glow around it
    glow = np.asarray(im.filter(ImageFilter.GaussianBlur(60))).astype(float) / 255
    glow = glow / glow.max(axis=2, keepdims=True)
    glow = 1 - (1 - glow) * 2.0
    burnt = np.clip((a.min(axis=2, keepdims=True) - .45) / .5, 0, 1)
    a = a * (1 - burnt * .75) + a * np.clip(glow, .05, 1) * burnt * .75
    # bring bright areas down to a level white text can sit on, without crushing the shadows
    lum = a.max(axis=2, keepdims=True) + 1e-4
    a = a * (top * (1 - np.exp(-lum * rate)) / (1 - np.exp(-rate)) / lum)
    mean = a.mean(axis=2, keepdims=True)
    a = np.clip(mean + (a - mean) * 1.15, 0, 1)
    a += (np.random.default_rng(1).random(a.shape[:2])[..., None] - .5) * .008
    return Image.fromarray((np.clip(a, 0, 1) * 255).astype(np.uint8))

# ---- MiniDisc, in millimetres, measured from photos of real ones: 72 x 68 cartridge, 64 disc ----
MW, MH, S = 72., 68., 16           # supersampled pixels per mm
TW, TH = 168, 148                  # finished size on screen (pixels are 1.07 times taller than wide)
CX, CY = 33.4, 34.0
R_HOLE, R_STEP, R_PLATE, R_GROOVE, R_CLEAR, R_REC = 1.45, 5.0, 7.3, 8.3, 12.2, 15.0     # hub, out to the recorded area
SX, SY, SH = 43.2, 24.6, 19.2      # shutter: left edge, top, height; it reaches round the right edge
CHAN = 62.8                        # bottom of the channel it slides down
BX0, BY0, BX1, BY1 = 40.0, 22.6, 72.0, 47.0     # piece of the picture that holds the shutter and its shadow
def grid():
    x = (np.arange(int(MW*S)) + .5) / S
    y = (np.arange(int(MH*S)) + .5) / S
    return np.meshgrid(x, y)
def rrect(x, y, x0, y0, x1, y1, r):
    """signed distance to a rounded rectangle, negative inside"""
    qx = np.abs(x - (x0+x1)/2) - (x1-x0)/2 + r
    qy = np.abs(y - (y0+y1)/2) - (y1-y0)/2 + r
    return np.hypot(np.maximum(qx, 0), np.maximum(qy, 0)) + np.minimum(np.maximum(qx, qy), 0) - r
def smooth(e0, e1, v):
    t = np.clip((v - e0) / (e1 - e0), 0, 1)
    return t*t*(3-2*t)
def inside(d, soft=.06): return 1 - smooth(-soft, soft, d)
def line(d, half, soft=.10): return 1 - smooth(half - soft, half + soft, np.abs(d))
class Layer:
    """premultiplied RGBA accumulator"""
    def __init__(s, shape): s.c = np.zeros(shape + (3,)); s.a = np.zeros(shape)
    def over(s, rgb, a):
        a = np.clip(a, 0, 1); rgb = np.asarray(rgb, float)
        s.c = rgb * a[..., None] + s.c * (1 - a[..., None]); s.a = a + s.a * (1 - a)
    def add(s, rgb, a): s.c += np.asarray(rgb, float) * np.clip(a, 0, None)[..., None]; s.a = np.maximum(s.a, np.clip(a, 0, 1) * .8)
    def image(s, size):
        a = np.clip(s.a, 1e-4, 1)
        prem = np.dstack([np.clip(s.c, 0, 1), np.clip(s.a, 0, 1)]).astype(np.float32)
        ch = [np.asarray(Image.fromarray(prem[..., i], 'F').resize(size, Image.BOX if i > 3 else Image.LANCZOS)) for i in range(4)]
        al = np.clip(ch[3], 0, 1); rgb = np.dstack(ch[:3]) / np.maximum(al, 1/255)[..., None]
        return np.dstack([np.clip(rgb, 0, 1), al])
def hsv(h, s, v):
    i = np.floor(h*6) % 6; f = h*6 - np.floor(h*6); p = v*(1-s); q = v*(1-f*s); t = v*(1-(1-f)*s)
    return np.dstack([np.choose(i.astype(int), c) for c in ([v,q,p,p,t,v],[t,v,v,q,p,p],[p,p,t,v,v,q])])

def disc():
    n = int(64.6*S); v = (np.arange(n) + .5)/S - 32.3; x, y = np.meshgrid(v, v)
    r = np.hypot(x, y); th = np.arctan2(y, x); L = Layer(r.shape)
    rec = inside(r - 31.2) * (1 - inside(r - R_REC))
    L.over([.045, .05, .10], inside(r - 32) * (1 - inside(r - R_CLEAR)) * .94)
    # diffraction: light fans out in wedges whose colour shifts with radius
    base = np.zeros(r.shape + (3,))
    for a0, width, gain, hue in ((-.95, .30, 1.0, .50), (-.35, .16, .55, .68), (2.15, .34, .95, .60), (2.80, .14, .5, .84), (.75, .12, .28, .46)):
        d = np.angle(np.exp(1j * (th - a0)))
        w = np.exp(-(d/width)**2)
        h = (hue + d/width*.13 + (r - 23)/16*.10) % 1
        base += hsv(h, np.full_like(r, .72), w * gain)
        base += (np.exp(-(d/(width*.22))**2) * gain * .55)[..., None]       # white core
    groove = .93 + .07*np.sin(r*2*np.pi*1.1)
    L.add(base * groove[..., None], rec * .80)
    L.over([.17, .20, .31], (inside(r - R_REC) * (1 - inside(r - 13.9))) * .80)      # lead-in band
    L.add([.55, .68, .95], line(r - R_REC, .12) * .6); L.add([.60, .75, 1.0], line(r - R_CLEAR, .14) * .7)
    L.add([.65, .82, 1.0], line(r - 31.6, .18) * (.45 + .55*np.cos(th + 2.3)**2))
    # clear inner ring, with grooves
    ring = inside(r - R_CLEAR)
    L.over([.30, .36, .52], ring * .30)
    L.add([.60, .75, 1.0], line(r - 11.2, .14) * .30 + line(r - 9.7, .22) * .22)
    # small printed marks in the dark band, so you can see it turn
    for k in range(3):
        d = np.angle(np.exp(1j * (th - k*2.0944)))
        L.over([.62, .70, .86], inside(np.abs(r - 13.05) - .36) * inside(np.abs(d)*r - 1.7) * .85)
    return L.image((round(64.6/MW*TW), round(64.6/MH*TH)))

def shell():
    x, y = grid(); L = Layer(x.shape); r = np.hypot(x - CX, y - CY); th = np.arctan2(y - CY, x - CX)
    d = rrect(x, y, .3, .3, MW-.3, MH-.3, np.where(y < MH/2, 4.2, 1.2))         # round leading corners, squarer rear ones
    body = inside(d)
    hole = inside(rrect(x, y, SX + .9, SY + .9, MW + 4, SY + SH - .9, 1.0))         # opening behind the shutter
    chan = rrect(x, y, SX - .3, SY - .3, MW + 4, CHAN, 2.0)
    # smoked, slightly violet plastic: thin over the disc, denser at the rim, thinner in the channel
    dens = (.24 + .30 * smooth(31.5, 34, r)) * (1 - .45 * inside(chan)) * (1 - hole)
    L.over([.10, .10, .22], body * dens)
    lit = np.cos(th + 2.25)
    solid = body * (1 - hole)
    # moulded well around the disc, lit from top left
    well = line(r - 32.8, .45, .35) * solid
    L.add([.55, .80, 1.0], well * np.clip(-lit, 0, 1) * .10)
    L.add([.62, .74, 1.0], well * np.clip(lit, 0, 1)**1.5 * .75)
    L.over([.01, .01, .04], solid * line(r - 33.5, .3, .3) * .45)
    # rounded edge: cyan-white where the light hits, violet on the far side
    ny, nx = np.gradient(d); ln = np.hypot(nx, ny) + 1e-6; nx /= ln; ny /= ln
    face = -(nx*.62 + ny*.78)
    rim = np.exp(-((d + .75)/.42)**2)
    L.add([.62, .93, 1.0], rim * np.clip(face, 0, 1)**1.2 * .95)
    L.add([.62, .34, 1.0], rim * np.clip(-face, 0, 1)**1.2 * .75)
    L.over([.01, .01, .05], body * np.exp(-((d + 1.9)/.5)**2) * .40)
    # grip ribs along the leading edge
    for i in range(14):
        xx = 6.0 + i*4.0
        e = rrect(x, y, xx - .5, 1.6, xx + .5, 5.5, .5)
        L.over([.01, .01, .04], inside(e) * .55)
        L.add([.6, .8, 1.0], inside(rrect(x, y, xx + .45, 1.8, xx + .85, 5.3, .2)) * .38)
    # recess for the label
    e = rrect(x, y, 5.5, 8.8, 42.3, 62.8, 1.0)
    ey, ex = np.gradient(e); face2 = ex*.62 + ey*.78
    L.over([.01, .01, .04], line(e, .20) * solid * .35)
    L.add([.62, .82, 1.0], line(e + .35, .16) * solid * np.clip(face2 / (np.hypot(ex, ey) + 1e-6), 0, 1) * .55)
    # channel the shutter runs in
    ey, ex = np.gradient(chan); f3 = (ex*.62 + ey*.78) / (np.hypot(ex, ey) + 1e-6)
    L.over([.01, .01, .05], line(chan + .3, .5, .5) * solid * np.clip(-f3, 0, 1) * .60)         # its shaded walls
    L.add([.62, .86, 1.0], line(chan, .20) * solid * np.clip(f3, 0, 1) * .85)                   # and the lit ones
    L.over([.01, .01, .04], inside(rrect(x, y, 69.4, SY + SH, 70.0, CHAN - 1.6, .2)) * .5)      # rail
    L.add([.6, .8, 1.0], inside(rrect(x, y, 70.0, SY + SH, 70.35, CHAN - 1.6, .15)) * .45)
    # opening: a cut edge with thickness
    e = rrect(x, y, SX + .9, SY + .9, MW + 4, SY + SH - .9, 1.0)
    L.over([.01, .01, .05], hole * np.exp(-((e + .2)/.7)**2) * .55)
    L.add([.6, .85, 1.0], line(e, .16) * body * .40)
    # arrow (top right, pointing up), write-protect slot, moulding dimple
    ar = np.maximum.reduce([3.0 - y, np.abs(x - 66.0) - (y - 3.0)*.62, y - 6.6])
    L.over([.78, .88, 1.0], inside(ar) * .9)
    e = rrect(x, y, 2.6, 63.6, 6.2, 65.6, .6)
    L.over([.01, .01, .03], inside(e) * .8); L.add([.55, .7, 1.0], line(e, .12) * .5)
    q = np.hypot(x - 65.0, y - 56.3) - 1.6
    L.over([.01, .01, .04], line(q, .22) * .5); L.add([.6, .8, 1.0], line(q + .3, .15) * np.clip((x - 65.0) + (y - 56.3), 0, 1) * .5)
    # metal clamping plate
    p = R_PLATE; m = inside(r - p)
    ani = .50 + .34*np.cos(2*(th + .8)) + .16*np.cos(4*th + 1)
    g = (.40 + .42*ani) * (.96 + .04*np.sin(r*14))
    L.over([.0, .0, .03], inside(np.hypot(x - CX - .3, y - CY - .4) - R_GROOVE, .6) * .60)
    L.add([.6, .78, 1.0], line(r - R_GROOVE, .14) * np.clip(np.cos(th - .85), 0, 1) * .55)
    L.over(np.dstack([g*.86, g*.92, g*1.06]), m * .96)
    L.over([.95, .98, 1.0], m * line(r - p + .35, .16) * np.clip(-np.cos(th - .85), 0, 1) * .9)
    L.over([.08, .09, .16], m * line(r - R_STEP, .20) * .60)
    L.over([.90, .95, 1.0], m * line(r - R_STEP + .34, .12) * np.clip(np.cos(th - .85), 0, 1) * .7)
    L.over([.015, .02, .05], inside(r - R_HOLE) * .98); L.add([.6, .75, 1.0], line(r - R_HOLE - .1, .12) * np.clip(np.cos(th - .85), 0, 1) * .7)
    # broad soft reflection across the clear part
    s = x*.80 + y*.60; ref = np.exp(-((s - 27)/5.0)**2)*.13 + np.exp(-((s - 37.5)/1.6)**2)*.09
    L.add([.75, .88, 1.0], solid * (1 - m) * ref)
    return L.image((TW, TH))

def noise(shape, sx, sy, seed):
    """smooth noise stretched by sx, sy pixels, about -1 to 1"""
    n = np.random.default_rng(seed).normal(size=shape)
    for axis, k in ((1, sx), (0, sy)):
        f = np.fft.rfftfreq(shape[axis]); g = np.exp(-2*(np.pi*f*k)**2)
        n = np.fft.irfft(np.fft.rfft(n, axis=axis) * (g if axis == 1 else g[:, None]), shape[axis], axis=axis)
    return n / (n.std() + 1e-9) * .5

def shutter():
    """brushed steel, folded round the edge of the cartridge"""
    from PIL import ImageDraw, ImageFont
    x, y = grid(); L = Layer(x.shape)
    y1 = SY + SH; e = rrect(x, y, SX, SY, MW + 6, y1, 1.7)
    right = 1 - smooth(MW - .25, MW - .1, x)                    # stops where it folds over
    sh = inside(e, .09) * right
    # contact shadow, then a softer one falling down and to the right
    L.over([0, 0, .02], (1 - smooth(-.1, .8, rrect(x, y, SX - .1, SY + .1, MW + 6, y1 + .35, 1.7))) * right * .65)
    L.over([0, 0, .03], (1 - smooth(-.6, 2.4, rrect(x, y, SX + .2, SY + .8, MW + 6, y1 + .9, 1.9))) * right * .50)
    u = (x - SX)/(MW - SX); v = (y - SY)/SH
    # Brushing runs left to right, so highlights smear up and down into tall bands
    band = .40 + .40*np.exp(-((u - .27 - .05*v)/.15)**2) + .20*np.exp(-((u - .66 - .05*v)/.09)**2) + .10*np.exp(-((u - .90)/.07)**2)
    g = band * (1.08 - .30*v)
    fine = noise(x.shape, 70, .7, 5)*.060 + noise(x.shape, 26, .35, 6)*.040 + noise(x.shape, 160, 2.6, 7)*.030
    g = g + fine * (.55 + .7*band)
    # the coloured room it reflects: cyan on the left, violet on the right
    tint = np.dstack([.80 + .16*u, .93 - .09*u, 1.05 + .02*u])
    # sheet edge: a rolled lip that catches light above and left, and goes dark below
    ey, ex = np.gradient(e); n = np.hypot(ex, ey) + 1e-6; f = -(ex*.55 + ey*.83)/n
    lip = np.exp(-((e + .38)/.30)**2)
    g = g + lip * np.clip(f, 0, 1) * .55 - lip * np.clip(-f, 0, 1) * .42
    g = g - np.exp(-((e + .95)/.30)**2) * np.clip(f, 0, 1) * .10
    # the fold at the right: flat, bright ridge, then falling away
    g = g + .34*np.exp(-((x - 70.55)/.24)**2) - .46*smooth(70.7, 71.9, x) - .10*np.exp(-((x - 69.9)/.35)**2)
    L.over(np.clip(g, 0, 1.15)[..., None] * tint, sh * .985)
    # pressed line across, like the stiffening crease on the real thing
    for yy, dark, light in ((SY + 3.0, .38, .34), (y1 - 3.0, .38, .34)):
        m = sh * smooth(SX + 1.6, SX + 2.4, x) * (1 - smooth(69.0, 69.6, x))
        L.over([.05, .06, .13], m * np.exp(-((y - yy)/.17)**2) * dark)
        L.add([.80, .93, 1.0], m * np.exp(-((y - yy - .36)/.16)**2) * light)
    # printing: playing time, a rule and a colour flash, in dark ink that lets the metal through
    pw, ph = x.shape[1], x.shape[0]
    ink = Image.new('L', (pw, ph)); dr = ImageDraw.Draw(ink)
    B = '/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf'
    dr.text(((SX + 2.6)*S, (y1 - 5.0)*S), '80', font=ImageFont.truetype(B, int(10.4*S)), fill=255, anchor='ls')
    dr.text(((SX + 15.4)*S, (y1 - 5.0)*S), 'MIN', font=ImageFont.truetype(B, int(4.3*S)), fill=255, anchor='ls')
    a = np.asarray(ink).astype(float)/255
    L.over([.05, .06, .12], sh * a * .86)
    for i, c in enumerate(([.10, .80, .92], [.36, .42, .98], [.72, .28, .95])):
        L.over(c, sh * inside(rrect(x, y, SX + 15.5 + i*3.2, SY + 5.0, SX + 18.1 + i*3.2, SY + 6.7, .25)) * .85)
    # last, a clean glint running along the top edge
    L.add([.9, .98, 1.0], sh * np.exp(-((y - SY - .42)/.17)**2) * np.exp(-((u - .30)/.22)**2) * .55)
    full = L
    px = lambda v, n, m: int(round(v/m*n))
    whole = full.image((TW, TH))
    return whole[px(BY0, TH, MH):px(BY1, TH, MH), px(BX0, TW, MW):px(BX1, TW, MW)]

if __name__ == '__main__':
    d, s, u = disc(), shell(), shutter()
    ux, uy, slide = round(BX0/MW*TW), round(BY0/MH*TH), round((CHAN - .3 - SY - SH)/MH*TH)
    bgs = [photo(*p) for p in PHOTOS]
    if len(sys.argv) > 1:                                      # preview only
        for i, b in enumerate(bgs):
            a = np.asarray(b).astype(float)/255
            def put(t, px, py):
                h, w = t.shape[:2]; al = t[..., 3:]
                a[py:py+h, px:px+w] = t[..., :3]*al + a[py:py+h, px:px+w]*(1-al)
            px, py = 436, 192
            put(d, px + round((CX - 32.3)/MW*TW), py + round((CY - 32.3)/MH*TH)); put(s, px, py); put(u, px + ux, py + uy + (slide if i == 1 else 0))
            Image.fromarray((np.clip(a, 0, 1)*255).astype(np.uint8)).resize((640, 480), Image.LANCZOS).save(f'{sys.argv[1]}{i+1}.png')
        sys.exit()
    pal = [b.quantize(256, method=Image.Quantize.MEDIANCUT, kmeans=4, dither=Image.Dither.FLOYDSTEINBERG) for b in bgs]
    with open('ee/art.bin', 'wb') as o:
        for q in pal:
            p = np.array(q.getpalette()[:768] + [0]*768)[:768].reshape(256, 3)
            idx = np.arange(256); sw = np.where((idx & 0x18) == 8, idx+8, np.where((idx & 0x18) == 16, idx-8, idx))
            c = np.zeros((256, 4), np.uint8); c[sw, :3] = p; c[:, 3] = 128; o.write(c.tobytes()); o.write(np.asarray(q).tobytes())
        for t in (d, s, u):
            c = np.dstack([t[..., :3]*255, t[..., 3]*128]).round().astype(np.uint8); o.write(c.tobytes()); o.write(bytes(-c.nbytes % 64))
    with open('ee/art.h', 'w') as o:
        o.write('/* Generated by tools/bakeart.py */\n#define BG_BYTES (1024 + 640 * 448)\n')
        o.write('#define DISC_W %d\n#define DISC_H %d\n#define SHELL_W %d\n#define SHELL_H %d\n' % (d.shape[1], d.shape[0], TW, TH))
        o.write('#define SHUT_W %d\n#define SHUT_H %d\n#define SHUT_X %d\n#define SHUT_Y %d\n#define SHUT_SLIDE %d\n' % (u.shape[1], u.shape[0], ux, uy, slide))
        o.write('#define DISC_CX %.2ff\n#define DISC_CY %.2ff\n' % (CX/MW*TW, CY/MH*TH))
