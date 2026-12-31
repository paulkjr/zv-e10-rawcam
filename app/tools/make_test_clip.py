#!/usr/bin/env python3
"""Draws a made-up RAW clip, so you can try RawCam without a camera.

    python3 -m pip install numpy pillow
    python3 tools/make_test_clip.py test.RAW            wide picture (16:9)
    python3 tools/make_test_clip.py test.RAW --tall     camera on its side (9:16)
    ./RawCam.app/Contents/MacOS/RawCam --play test.RAW

The file is what the plugin sends over USB: a 4096-byte head ("ZCR1"), then pictures of 2016 x 1134 sensor pixels
(RGGB) in Sony's packed RAW, 16 bytes for 16 pixels of one colour.
"""
import math, struct, sys
import numpy as np
from PIL import Image, ImageDraw, ImageFilter

W, H, FRAMES = 2016, 1134, 30
BLACK, WHITE, CLIP = 512.0, 16383.0, 12.47                        # sensor black and white, and what white means in S-Log3 light
XYZ2CAM = np.array([[6355, -2067, -490], [-3653, 11542, 2400], [-406, 1258, 5506]]) / 1e4   # Sony ZV-E10 (LibRaw)


def rgb2xyz(p, w=(0.3127, 0.3290)):
    xr, yr, xg, yg, xb, yb = p
    M = np.array([[xr / yr, xg / yg, xb / yb], [1, 1, 1], [(1 - xr - yr) / yr, (1 - xg - yg) / yg, (1 - xb - yb) / yb]])
    return M * np.linalg.solve(M, np.array([w[0] / w[1], 1, (1 - w[0] - w[1]) / w[1]]))


def to_camera(kelvin=5200):
    """matrix: normal RGB light (Rec.709) -> what the sensor sees in daylight of this colour"""
    x = -4.6070e9 / kelvin**3 + 2.9678e6 / kelvin**2 + 0.09911e3 / kelvin + 0.244063
    y = -3.0 * x * x + 2.870 * x - 0.275
    n = XYZ2CAM @ np.array([x / y, 1.0, (1 - x - y) / y])
    M = XYZ2CAM @ rgb2xyz((0.64, 0.33, 0.30, 0.60, 0.15, 0.06))
    return (M / M.sum(1, keepdims=True)) * (n / n[1])[:, None]    # grey stays grey after the white balance


def mask(w, h, draw, blur=0):
    im = Image.new("L", (w, h), 0); draw(ImageDraw.Draw(im))
    return np.asarray(im.filter(ImageFilter.GaussianBlur(blur)) if blur else im, np.float32)[..., None] / 255


def scene(w, h):
    """a dark room with plants, a neon triangle of three lines, a grey ball and a colour card. Linear light, 1 = white paper"""
    rng = np.random.default_rng(4); s = min(w, h); yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
    img = np.ones((h, w, 3), np.float32) * np.array([.010, .017, .018], np.float32)
    cx, cy = w * .5, h * (.40 if w > h else .34); lamp = np.exp(-(((xx - cx) / (s * .55))**2 + ((yy - cy) / (s * .5))**2))[..., None]
    def leaf(x, y, a, L, fat, c):
        t = np.linspace(0, 1, 24); half = np.sin(t * math.pi)**.8 * L * fat; dx, dy = math.cos(a), math.sin(a)
        up = [(x + dx * L * u - dy * b, y + dy * L * u + dx * b) for u, b in zip(t, half)]; dn = [(x + dx * L * u + dy * b, y + dy * L * u - dx * b) for u, b in zip(t, half)]
        x0, y0 = int(max(0, x - L - 8)), int(max(0, y - L - 8)); x1, y1 = int(min(w, x + L + 8)), int(min(h, y + L + 8))
        if x1 - x0 < 4 or y1 - y0 < 4: return
        off = lambda P: [(p - x0, q - y0) for p, q in P]
        m = mask(x1 - x0, y1 - y0, lambda d: d.polygon(off(up + dn[::-1]), fill=255), 1.2); rib = mask(x1 - x0, y1 - y0, lambda d: d.line(off([(x, y), (x + dx * L, y + dy * L)]), fill=255, width=3), 1)
        img[y0:y1, x0:x1] = img[y0:y1, x0:x1] * (1 - m) + (c * (1 + rib * .8)) * m
    green = np.array([.012, .042, .034])
    for k in range(1500): leaf(rng.uniform(-.05 * w, w), rng.uniform(0, h * .92), rng.uniform(0, 2 * math.pi), rng.uniform(.045, .115) * s, rng.uniform(.13, .24), green * rng.uniform(.35, 1.9) * (.45 + .55 * k / 1500))
    img *= 1 + lamp * np.array([3.2, .7, .35], np.float32)          # red light on the leaves
    # the triangle: point down, three even lines (inset 0.1275 of the inner circle, around its middle), round corners
    B = s * (.60 if w > h else .70); T = B * .92; ring = B * T / (B + 2 * math.hypot(B / 2, T)); y0 = h * .155 if w > h else cy - T * .52; tri = []
    for k in (1, .8725, .745):
        v = [(cx + dx * k, y0 + ring + (dy - ring) * k) for dx, dy in ((-B / 2, 0), (B / 2, 0), (0, T))]; path = []
        for n in range(3):
            a, b, c = np.array(v[n - 1]), np.array(v[n]), np.array(v[(n + 1) % 3]); p, q = (b + (o - b) / np.linalg.norm(o - b) * s * .028 for o in (a, c))
            path += [tuple(p * (1 - u)**2 + b * 2 * u * (1 - u) + q * u * u) for u in np.linspace(0, 1, 9)]
        tri.append((v, path + path[:2]))
    def lines(d, g):
        for _, p in tri: d.line(p, fill=255, width=g, joint="curve")
    for g, b, c in ((int(s * .010), s * .038, (.95, .055, .03)), (int(s * .010), s * .008, (1.8, .11, .06))): img += mask(w, h, lambda d: lines(d, g), b) * np.array(c, np.float32)
    core = mask(w, h, lambda d: lines(d, int(s * .0075)), 1.2); img = img * (1 - core) + core * np.array([5.0, .60, .36], np.float32)
    for k in range(150):                                           # small leaves hang in front of the lines and catch the red light
        v = tri[rng.integers(3)][0]; i = rng.integers(3); u = rng.uniform(.03, .97); x, y = (v[i][n] * (1 - u) + v[(i + 1) % 3][n] * u + rng.normal(0, .012) * s for n in (0, 1)); a = rng.uniform(0, 2 * math.pi); L = rng.uniform(.020, .052) * s
        leaf(x - math.cos(a) * L * .5, y - math.sin(a) * L * .5, a, L, rng.uniform(.16, .28), green * rng.uniform(.4, 1.3) + np.array([.10, .008, .005]) * rng.uniform(.2, 1.6))
    desk = h * (.80 if w > h else .74); d = np.clip((yy - desk) / 3, 0, 1)[..., None]; img = img * (1 - d) + d * np.array([.030, .024, .022], np.float32) * (1 + 1.2 * lamp) * (1.6 - (yy - desk) / (h - desk))[..., None]
    R = s * .15; bx, by = w * (.24 if w > h else .27), desk + R * .10; nx, ny = (xx - bx) / R, (yy - by) / R; rr = nx * nx + ny * ny; nz = np.sqrt(np.clip(1 - rr, 0, 1))
    key = np.clip(-.55 * nx - .55 * ny + .63 * nz, 0, 1)[..., None]; side = np.clip(.85 * nx - .45 * ny + .1 * nz, 0, 1)[..., None]; m = np.clip((1 - np.sqrt(rr)) * R / 1.5, 0, 1)[..., None]
    img *= 1 - .75 * np.exp(-(((xx - bx - R * .3) / (R * 1.15))**2 + ((yy - by - R) / (R * .22))**2))[..., None]
    img = img * (1 - m) + m * (.18 * (.05 + 2.1 * key) + side * np.array([.55, .06, .02], np.float32) * .8)
    card = [(.09, .04, .03), (.55, .30, .22), (.11, .19, .33), (.09, .15, .05), (.22, .21, .43), (.12, .51, .40), (.70, .20, .03), (.06, .10, .38), (.54, .09, .12), (.11, .04, .14), (.34, .50, .05), (.76, .36, .03),
            (.03, .05, .29), (.06, .29, .06), (.42, .03, .04), (.84, .57, .01), (.50, .09, .30), (.00, .24, .38), (.89, .89, .89), (.59, .59, .59), (.36, .36, .36), (.19, .19, .19), (.09, .09, .09), (.03, .03, .03)]
    q = s * .062; kx, ky = (w * .60 if w > h else w * .50), desk - q * 1.4
    x0, y0, x1, y1 = int(kx - q * .2), int(ky - q * .2), int(kx + q * 6.2), int(ky + q * 4.2); img[y0:y1, x0:x1] = .012
    for i, c in enumerate(card):
        a, b = kx + (i % 6) * q, ky + (i // 6) * q; img[int(b + q * .07):int(b + q * .93), int(a + q * .07):int(a + q * .93)] = np.array(c, np.float32) * .85
    return np.clip(img, 0, None)


def curve():
    c, at = np.zeros(4096, np.int64), [0, 2000, 2600, 3225, 3525, 4095]
    for i in range(5): c[at[i] + 1:at[i + 1] + 1] = 1 << i
    return np.minimum(np.cumsum(c)[np.arange(2048) << 1], 16383).astype(np.float64)


def pack(code):
    """11-bit numbers -> Sony's packed RAW: highest, lowest, their two places, and 14 steps of 7 bits"""
    h, w = code.shape; px = code.reshape(h, w // 32, 16, 2).transpose(0, 1, 3, 2).astype(int); U = np.uint64
    ix, im = px.argmax(-1), px.argmin(-1); im = np.where(ix == im, (ix + 1) % 16, im)
    mx, mn = (np.take_along_axis(px, k[..., None], -1)[..., 0] for k in (ix, im)); sh = sum(((mx - mn) >= (0x80 << s)).astype(int) for s in range(4))
    lo = (mx | (mn << 11) | (ix << 22) | (im << 26)).astype(U); hi = np.zeros_like(lo); pos = np.full(ix.shape, 30)
    for i in range(16):
        d = np.minimum((px[..., i] - mn) >> sh, 127).astype(U); use = (i != ix) & (i != im)
        lo |= np.where(use & (pos < 64), d << np.minimum(pos, 63).astype(U), 0).astype(U)
        hi |= np.where(use & (pos > 57) & (pos < 64), d >> np.clip(64 - pos, 0, 63).astype(U), 0).astype(U)
        hi |= np.where(use & (pos >= 64), d << np.clip(pos - 64, 0, 63).astype(U), 0).astype(U)
        pos = np.where(use, pos + 7, pos)
    return np.stack([lo, hi], -1).astype("<u8").tobytes()


def main():
    names = [a for a in sys.argv[1:] if not a.startswith("-")]; tall = "--tall" in sys.argv
    if not names: sys.exit(__doc__)
    w, h = (H, W) if tall else (W, H); still = scene(w, h); A = to_camera().T.astype(np.float32); C = curve(); rng = np.random.default_rng(1); yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
    with open(names[0], "wb") as f:
        f.write((b"ZCR1" + struct.pack("<11I", 1, W, H, 12, 2, 30000, 1001, W * H, FRAMES, 0, 1)).ljust(4096, b"\0"))
        for k in range(FRAMES):
            a = 2 * math.pi * k / FRAMES; g = min(w, h); x, y = w * .5 + g * .43 * math.cos(a), h * (.40 if w > h else .34) + g * .16 * math.sin(a)      # a small lamp flies around the triangle
            r2 = (xx - x)**2 + (yy - y)**2; img = still + (np.exp(-r2 / (g * .006)**2) * 3 + np.exp(-r2 / (g * .03)**2) * .12)[..., None] * np.array([.6, .8, 1.0], np.float32)
            if tall: img = np.rot90(img, 1)
            cam = img @ A / CLIP; m = cam[..., 1].copy(); m[0::2, 0::2] = cam[0::2, 0::2, 0]; m[1::2, 1::2] = cam[1::2, 1::2, 2]
            q = np.clip(m, 0, 1) * (WHITE - BLACK) + BLACK; q = q + rng.normal(0, 1, q.shape) * np.sqrt(16 + (q - BLACK) * .8)
            f.write(pack(np.clip(np.searchsorted(C, np.clip(q, 0, 16383)), 0, 2047)))
    print(f"wrote {names[0]}: {FRAMES} pictures, {'9:16' if tall else '16:9'}")


if __name__ == "__main__":
    main()
