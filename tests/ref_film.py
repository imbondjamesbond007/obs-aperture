"""Numpy reference for the Film look in data/effects/aperture.effect (GlowPrefilter, GlowBlur, Composite film
branch), with tests. The room gets bloom, orange halation, a warm grade, lifted blacks, grain and a vignette;
the person (alpha = 1) is never changed and never glows.

Run: python3 tests/ref_film.py        -> runs the tests, writes build/ref_film_preview.png
"""
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ref_lens import composite, luma, sample_bilinear  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# Film stocks at 50 % on every slider; 0 % = neutral, 100 % = twice the step from neutral.
# Keep in sync with k_film_stocks in src/aperture.c (test_c_stock_table_matches_reference checks it).
REF_W = 1456.0
_ONE, _ZERO = (1.0, 1.0, 1.0), (0.0, 0.0, 0.0)


def _stock(wb, shadow, hi, sat, contrast, tint, black, white, vignette, grain, bloom, halation):
    return dict(wb=wb, shadow=shadow, hi=hi, sat=sat, contrast=contrast, tint=tint, black=black, white=white,
                vignette=vignette, grain=grain, bloom=bloom, halation=halation)


STOCK_TABLE = [
    ('cinema', _stock((1.08, 1.0, 0.82), (0.02, 0.006, -0.01), _ZERO, 0.9, 1.0, _ONE, (0.03, 0.02, 0.01), 0.98,
                      0.22, 0.012, 0.7, 1.8)),
    ('night', _stock((0.97, 1.0, 1.05), (-0.03, 0.02, 0.06), (0.09, 0.03, -0.05), 0.85, 1.05, _ONE,
                     (0.015, 0.03, 0.05), 0.98, 0.22, 0.012, 0.7, 2.8)),
    ('tealorange', _stock((1.07, 1.0, 0.88), (-0.05, 0.035, 0.075), (0.08, 0.02, -0.07), 1.15, 1.12, _ONE,
                          (0.0, 0.025, 0.035), 0.98, 0.22, 0.012, 0.7, 1.8)),
    ('noir', _stock(_ONE, _ZERO, _ZERO, 0.0, 1.25, _ONE, (0.02, 0.02, 0.02), 0.98, 0.22, 0.0216, 0.56, 0.0)),
    ('golden', _stock((1.15, 1.0, 0.70), (0.03, 0.01, -0.02), (0.07, 0.03, -0.05), 1.0, 0.92, _ONE,
                      (0.06, 0.035, 0.01), 0.98, 0.22, 0.012, 1.05, 2.6)),
    ('bleach', _stock((1.0, 1.0, 0.98), (0.0, 0.005, 0.01), _ZERO, 0.4, 1.35, _ONE, (0.01, 0.01, 0.012), 0.98,
                      0.22, 0.018, 0.7, 1.8)),
    ('faded70s', _stock((1.06, 1.02, 0.84), (0.0, 0.02, -0.01), (0.05, 0.03, -0.04), 0.8, 0.85, _ONE,
                        (0.09, 0.08, 0.05), 0.92, 0.22, 0.024, 0.7, 1.8)),
    ('neon', _stock((0.98, 0.95, 1.08), (-0.03, 0.03, 0.08), (0.08, -0.03, 0.06), 1.25, 1.1, _ONE,
                    (0.01, 0.0, 0.03), 0.98, 0.22, 0.012, 0.7, 1.0)),
    ('moonlight', _stock((0.82, 0.93, 1.20), (-0.02, 0.01, 0.06), (-0.03, 0.0, 0.05), 0.5, 1.05, _ONE,
                         (0.01, 0.02, 0.045), 0.98, 0.22, 0.012, 0.56, 0.6)),
    ('dreamy', _stock((1.03, 1.0, 0.98), (-0.01, 0.03, 0.03), (0.05, 0.0, 0.03), 0.85, 0.8, _ONE,
                      (0.07, 0.07, 0.08), 0.98, 0.22, 0.012, 1.26, 1.8)),
    ('sepia', _stock(_ONE, _ZERO, _ZERO, 0.0, 1.08, (1.08, 0.95, 0.75), (0.03, 0.02, 0.01), 0.98, 0.22, 0.0192,
                     0.7, 0.8)),
    ('vivid', _stock((1.02, 1.0, 0.97), (0.0, 0.0, 0.015), _ZERO, 1.3, 1.18, _ONE, (0.0, 0.0, 0.0), 0.98, 0.22,
                     0.012, 0.7, 1.8)),
]
STOCK_KEYS = [k for k, _ in STOCK_TABLE]
STOCKS = [s for _, s in STOCK_TABLE]
STOCK_LUT = len(STOCKS)  # "Your own LUT file": neutral grade + the LUT; glow, fade, grain, vignette as Cinema room
LUT_STOCK = dict(STOCKS[0], wb=_ONE, shadow=_ZERO, hi=_ZERO, sat=1.0, contrast=1.0, tint=_ONE)
LOOK_H = STOCKS[0]
NEUTRAL = _stock(_ONE, _ZERO, _ZERO, 1.0, 1.0, _ONE, _ZERO, 1.0, 0.0, 0.0, 0.0, 0.0)
SLIDER_OF = dict(wb='warmth', shadow='warmth', hi='warmth', sat='warmth', contrast='warmth', tint='warmth',
                 black='fade', white='fade', vignette='vignette', grain='grain', bloom='glow', halation='glow')
CLAMP = dict(wb=(0.0, None), tint=(0.0, None), sat=(0.0, 2.0), contrast=(0.5, 2.0))
ROLLOFF_KNEE = 0.62
ROLLOFF_CREAM = (1.0, 0.80, 0.55)
WRAP_SIGMA = 22.0                    # px at REF_W
WRAP_STRENGTH = 1.6                  # light wrap at 50 %
BLOOM_THR, HAL_THR = 0.55, 0.65      # on linear luminance
SIGMAS = (6.0, 14.0, 20.0, 60.0)     # bloom small, halation, bloom mid, bloom wide (px at REF_W)
BLOOM_WEIGHTS = (0.45, 0.35, 0.20)   # small, mid, wide
HAL_TINT = (1.0, 0.20, 0.05)
FRINGE_CORE = 0.6                    # halation = blur - 0.6 * mask: the glow sits around the light
SHADOW_PIVOT, SHADOW_POW = 0.45, 1.5
GRAIN_CELL = 0.7                     # px at REF_W
GRAIN_COLOR = 0.25
VIGNETTE_POW = 2.2
MAX_SIGMA_TEXELS = 4.5
MAX_TAPS = 13                        # each side of the centre tap


def glow_downscale(sigma_px):
    """Level (4, 8, 16 or 32) a blur of sigma_px full-res pixels runs at: the smallest keeping <= 4.5 texels."""
    for ds in (4, 8, 16):
        if sigma_px / ds <= MAX_SIGMA_TEXELS:
            return ds
    return 32


def film_uniforms(glow, warmth, fade, grain, vignette, frame_w, stock=0, rolloff=False, wrap=0, on=True, subject=0):
    """Shader uniforms for the sliders (warmth = the Colour slider) on a stock (STOCK_LUT = own LUT file)."""
    sl = dict(glow=glow, warmth=warmth, fade=fade, grain=grain, vignette=vignette)
    look = LUT_STOCK if stock == STOCK_LUT else STOCKS[stock]
    u = {}
    for k, neutral in NEUTRAL.items():
        t = min(max(float(sl[SLIDER_OF[k]]), 0.0), 100.0) / 50.0
        v = np.asarray(neutral, np.float64) + (np.asarray(look[k], np.float64) - np.asarray(neutral)) * t
        if k in CLAMP:
            v = np.clip(v, CLAMP[k][0], CLAMP[k][1])
        u[k] = tuple(float(x) for x in v) if v.ndim else float(v)
    tc = min(max(float(warmth), 0.0), 100.0) / 50.0
    u['lut'] = tc if stock == STOCK_LUT else 0.0
    u['rolloff'] = 1.0 if rolloff else 0.0
    u['wrap'] = WRAP_STRENGTH * min(max(float(wrap), 0.0), 100.0) / 50.0
    u['mix'] = 1.0 if on else 0.0
    u['subject'] = min(max(float(subject), 0.0), 100.0) / 100.0  # Film on you: 0..1
    scale = float(frame_w) / REF_W
    u['sigma_px'] = tuple(s * scale for s in SIGMAS)
    u['glow_ds'] = tuple(glow_downscale(s) for s in u['sigma_px'])
    u['wrap_sigma_px'] = WRAP_SIGMA * scale
    u['wrap_ds'] = glow_downscale(u['wrap_sigma_px'])
    u['grain_cell_px'] = GRAIN_CELL * scale
    u['bloom_thr'], u['hal_thr'] = BLOOM_THR, HAL_THR
    return u


def rolloff_lin(lin):
    """Highlight roll-off on linear light: a tanh shoulder on the brightest channel above the knee, easing the
    brightest light toward a warm cream instead of clipping. Below 0.6 nothing changes."""
    k = ROLLOFF_KNEE
    m = lin.max(axis=-1, keepdims=True)
    m2 = np.where(m < k, m, k + (1.0 - k) * np.tanh(np.minimum((m - k) / (1.0 - k), 10.0)))
    out = lin * (m2 / np.maximum(m, 1e-6))
    t = np.clip((m2 - 0.6) / 0.4, 0.0, 1.0) ** 2 * 0.3
    cream = np.array(ROLLOFF_CREAM, np.float32)
    cream = cream / luma(cream[None, None])[0, 0]
    return (out * (1.0 - t) + t * luma(out)[..., None] * cream).astype(np.float32)


def apply_lut(c, lut):
    """3D LUT lookup on sRGB values, trilinear between grid points (the shader samples texel centres)."""
    n = lut['n']
    x = np.clip((c - lut['dmin']) / (lut['dmax'] - lut['dmin']), 0.0, 1.0) * (n - 1)
    i0 = np.minimum(np.floor(x).astype(np.int64), n - 2)
    f = (x - i0).astype(np.float32)
    out = np.zeros(c.shape, np.float32)
    for db in (0, 1):
        for dg in (0, 1):
            for dr in (0, 1):
                w = ((f[..., 0] if dr else 1 - f[..., 0]) * (f[..., 1] if dg else 1 - f[..., 1])
                     * (f[..., 2] if db else 1 - f[..., 2]))
                out += w[..., None] * lut['rgb'][i0[..., 2] + db, i0[..., 1] + dg, i0[..., 0] + dr]
    return out


def wrap_light(wr, u):
    """Colour of the room light wrapped onto the person: the blurred room light after the stock's white balance,
    saturation and tint (so a black & white stock wraps grey light)."""
    wc = lin_to_srgb(wr[..., :3] / np.maximum(wr[..., 3:], 1e-3)) * np.array(u['wb'], np.float32)
    lum = luma(wc)[..., None]
    wc = np.clip(lum + (wc - lum) * np.float32(u['sat']), 0.0, 1.0)
    return np.clip(wc * np.array(u.get('tint', _ONE), np.float32), 0.0, 1.0)


def wrap_chain(src, alpha, u):
    """Light-wrap texture: room colour (linear) premultiplied by (1 - person) and the room weight, blurred."""
    q = downscale2(downscale2(src))
    aq = downscale2(downscale2(alpha))[..., None]
    t = np.clip((aq - 0.25) / 0.5, 0.0, 1.0)
    room = 1.0 - t * t * (3.0 - 2.0 * t)  # hardened: a soft (Fast) mask inside the person is not room
    p = np.concatenate([srgb_to_lin(q) * room, room], axis=2).astype(np.float32)
    ds = 4
    while ds < u['wrap_ds']:
        p = downscale2(p)
        ds *= 2
    return glow_blur(p, u['wrap_sigma_px'] / ds)


def srgb_to_lin(x):
    x = np.clip(x, 0.0, None)
    return np.where(x <= 0.04045, x / 12.92, ((x + 0.055) / 1.055) ** 2.4).astype(np.float32)


def lin_to_srgb(x):
    x = np.clip(x, 0.0, None)
    return np.where(x <= 0.0031308, x * 12.92, 1.055 * np.power(x, 1.0 / 2.4) - 0.055).astype(np.float32)


def downscale2(img):
    """Mirror of the Downscale pass for an exact halving: 2x2 box average (edge-padded to even)."""
    h, w = img.shape[:2]
    pad = [(0, h % 2), (0, w % 2)] + [(0, 0)] * (img.ndim - 2)
    img = np.pad(img, pad, mode='edge')
    h2, w2 = img.shape[0] // 2, img.shape[1] // 2
    return img.reshape(h2, 2, w2, 2, *img.shape[2:]).mean(axis=(1, 3)).astype(np.float32)


def glow_prefilter(color_q, alpha_q, u):
    """GlowPrefilter at 1/4 res. Returns (rgb, hal): bright room colour in linear light, and the halation weight.
    Luminance is taken after removing the person, so the person never glows."""
    lin = srgb_to_lin(color_q)
    lum = luma(lin) * (1.0 - alpha_q)
    bw = np.clip((lum - u['bloom_thr']) / (1.0 - u['bloom_thr']), 0.0, None)
    hal = np.clip((lum - u['hal_thr']) / (1.0 - u['hal_thr']), 0.0, 1.0)
    return (lin * bw[..., None]).astype(np.float32), hal.astype(np.float32)


def glow_blur(img, sigma_texels):
    """Separable Gaussian (GlowBlur run twice: across, then down), +-min(13, ceil(3 sigma)) taps, clamp to edge."""
    n = int(min(MAX_TAPS, max(1, np.ceil(3.0 * sigma_texels))))
    k = np.arange(-n, n + 1, dtype=np.float32)
    wts = np.exp(-(k * k) / (2.0 * sigma_texels * sigma_texels))
    wts /= wts.sum()
    out = img.astype(np.float32)
    for axis in (1, 0):
        size = out.shape[axis]
        acc = np.zeros_like(out)
        for kk, wt in zip(k.astype(int), wts):
            idx = np.clip(np.arange(size) + kk, 0, size - 1)
            acc += wt * np.take(out, idx, axis=axis)
        out = acc
    return out


def glow_chain(src, alpha, u):
    """All glow textures (RGBA: rgb = bright room colour, a = halation weight) at their own resolutions."""
    q = downscale2(downscale2(src))
    aq = downscale2(downscale2(alpha))
    rgb, hal = glow_prefilter(q, aq, u)
    p = np.concatenate([rgb, hal[..., None]], axis=2)
    levels = {4: p}
    levels[8] = downscale2(p)
    levels[16] = downscale2(levels[8])
    levels[32] = downscale2(levels[16])
    out = {'p': p}
    for name, sigma, ds in zip(('s', 'h', 'm', 'w'), u['sigma_px'], u['glow_ds']):
        out[name] = glow_blur(levels[ds], sigma / ds)
    return out


def hash33(p):
    """'Hash without Sine' (Dave Hoskins), float only, as in the shader. p (..., 3) -> 3 uniforms in [0, 1)."""
    p = p.astype(np.float32)
    p3 = np.mod(p * np.array([0.1031, 0.1030, 0.0973], np.float32), 1.0)
    p3 = p3 + np.sum(p3 * (p3[..., [1, 0, 2]] + np.float32(33.33)), axis=-1, keepdims=True)
    return np.mod((p3[..., [0, 0, 1]] + p3[..., [1, 0, 0]]) * p3[..., [2, 1, 0]], 1.0).astype(np.float32)


def lattice_gauss(ix, iy, seed):
    """Independent N(0,1) values at a lattice point: one luminance value and three colour values."""
    p = np.stack([ix, iy, np.full_like(ix, seed)], axis=-1).astype(np.float32)
    u1 = hash33(p)
    u2 = hash33(p + np.array([17.0, 59.0, 113.0], np.float32))
    two_pi = np.float32(2.0 * np.pi)
    r1 = np.sqrt(-2.0 * np.log(np.maximum(u1[..., 0], 1e-6)))
    r2 = np.sqrt(-2.0 * np.log(np.maximum(u1[..., 2], 1e-6)))
    r3 = np.sqrt(-2.0 * np.log(np.maximum(u2[..., 1], 1e-6)))
    g = r1 * np.cos(two_pi * u1[..., 1])
    c = np.stack([r2 * np.cos(two_pi * u2[..., 0]), r2 * np.sin(two_pi * u2[..., 0]),
                  r3 * np.cos(two_pi * u2[..., 2])], axis=-1)
    return g.astype(np.float32), c.astype(np.float32)


def grain_noise(xx, yy, cell, seed):
    """Soft grain: lattice Gaussians every `cell` px, bilinear between them, renormalised to unit deviation."""
    qx, qy = xx / cell, yy / cell
    ix, iy = np.floor(qx), np.floor(qy)
    fx, fy = (qx - ix)[..., None], (qy - iy)[..., None]
    g = np.zeros(xx.shape + (1,), np.float32)
    c = np.zeros(xx.shape + (3,), np.float32)
    for dx, dy, wt in ((0, 0, (1 - fx) * (1 - fy)), (1, 0, fx * (1 - fy)), (0, 1, (1 - fx) * fy), (1, 1, fx * fy)):
        gg, cc = lattice_gauss(ix + dx, iy + dy, seed)
        g += wt * gg[..., None]
        c += wt * cc
    norm = np.sqrt(((1 - fx) ** 2 + fx ** 2) * ((1 - fy) ** 2 + fy ** 2))
    return g / norm, c / norm


def film_room(c, glow, u, seed, lut=None):
    """The film look on an sRGB room picture c (H, W, 3)."""
    h, w = c.shape[:2]
    yy, xx = (np.mgrid[0:h, 0:w] + 0.5).astype(np.float32)

    def up(tex):
        th, tw = tex.shape[:2]
        return sample_bilinear(tex, xx * (tw / w), yy * (th / h))

    s, m, wd, hb, p = up(glow['s']), up(glow['m']), up(glow['w']), up(glow['h']), up(glow['p'])
    lin = srgb_to_lin(c)
    bloom = BLOOM_WEIGHTS[0] * s[..., :3] + BLOOM_WEIGHTS[1] * m[..., :3] + BLOOM_WEIGHTS[2] * wd[..., :3]
    fringe = np.maximum(0.0, hb[..., 3] - FRINGE_CORE * p[..., 3])[..., None]
    lin = lin + u['bloom'] * bloom + u['halation'] * fringe * np.array(HAL_TINT, np.float32)
    if u.get('rolloff', 0.0) > 0.0:
        lin = lin + (rolloff_lin(lin) - lin) * np.float32(u['rolloff'])
    c = lin_to_srgb(lin)
    if lut is not None and u.get('lut', 0.0) > 0.0:
        c = c + (apply_lut(c, lut) - c) * np.float32(u['lut'])
    c = c * np.array(u['wb'], np.float32)
    lum = luma(c)[..., None]
    c = (c + np.clip(1.0 - lum / SHADOW_PIVOT, 0.0, 1.0) ** SHADOW_POW * np.array(u['shadow'], np.float32)
         + np.clip((lum - SHADOW_PIVOT) / (1.0 - SHADOW_PIVOT), 0.0, 1.0) * np.array(u.get('hi', _ZERO), np.float32))
    lum = luma(c)[..., None]
    c = np.clip(lum + (c - lum) * u['sat'], 0.0, 1.0)
    c = np.clip(0.5 + (c - 0.5) * np.float32(u.get('contrast', 1.0)), 0.0, 1.0)
    c = np.clip(c * np.array(u.get('tint', _ONE), np.float32), 0.0, 1.0)
    black = np.array(u['black'], np.float32)
    c = black + (u['white'] - black) * c
    r = np.sqrt(((xx - w / 2) / (w / 2)) ** 2 + ((yy - h / 2) / (h / 2)) ** 2) / np.sqrt(2.0)
    c = c * (1.0 - u['vignette'] * r[..., None] ** VIGNETTE_POW)
    g, cg = grain_noise(xx, yy, u['grain_cell_px'], seed)
    lum = luma(np.clip(c, 0.0, 1.0))[..., None]
    gcol = GRAIN_COLOR * min(max(2.0 * u['sat'], 0.0), 1.0)  # colour grain fades out toward black & white
    c = c + u['grain'] * (0.35 + 1.6 * lum * (1.0 - lum)) * (g + np.float32(gcol) * cg)
    return np.clip(c, 0.0, 1.0).astype(np.float32)


def film_composite(src, base, alpha, glow, u, seed, mode=0, show_mask=False, film_on=True, wrap=None, lut=None):
    """Composite with the film branch. base = what Composite shows without film (blurred room merged with the
    person in mode 0, the source in mode 2); alpha = the final person alpha. Returns premultiplied RGBA."""
    a = alpha[..., None].astype(np.float32)
    one = np.ones_like(a)
    if show_mask:
        return np.concatenate([np.repeat(a, 3, axis=2), one], axis=2)
    if mode == 1:
        return np.concatenate([src * a, a], axis=2)
    if not film_on or u.get('mix', 1.0) <= 0.0:
        return np.concatenate([base, one], axis=2)
    room = film_room(base, glow, u, seed, lut)
    person = src
    if u.get('subject', 0.0) > 0.0:  # Film on you: the stock's colour, fade, grain, vignette; never glow or roll-off
        graded = film_room(src, glow, dict(u, bloom=0.0, halation=0.0, rolloff=0.0), seed, lut)
        person = src + (graded - src) * np.float32(u['subject'])
    if wrap is not None and u.get('wrap', 0.0) > 0.0:
        h, w = alpha.shape
        th, tw = wrap.shape[:2]
        yy, xx = (np.mgrid[0:h, 0:w] + 0.5).astype(np.float32)
        wr = sample_bilinear(wrap, xx * (tw / w), yy * (th / h))
        wc = wrap_light(wr, u)
        k = a * wr[..., 3:] * np.float32(u['wrap'])
        person = 1.0 - (1.0 - person) * (1.0 - np.clip(k * wc, 0.0, 1.0))
    filmed = room * (1.0 - a) + person * a
    mix = np.float32(u.get('mix', 1.0))
    return np.concatenate([base * (1.0 - mix) + filmed * mix, one], axis=2)


# ------------------------------------------------------------------ tests

def to8(x):
    return (np.clip(x, 0.0, 1.0) * 255.0 + 0.5).astype(np.uint8)


def make_scene(h=160, w=240, person_value=0.45, lamp=True, lamp_at=(50.0, 50.0), lamp_r=10.0):
    """Dark warm room, optional warm lamp disc, a person ellipse with a soft 4 px edge."""
    yy, xx = np.mgrid[0:h, 0:w] + 0.5
    room = np.empty((h, w, 3), np.float32)
    room[...] = (0.10, 0.08, 0.06)
    lamp_mask = np.zeros((h, w), np.float32)
    if lamp:
        d = np.sqrt((xx - lamp_at[0]) ** 2 + (yy - lamp_at[1]) ** 2)
        lamp_mask = np.clip(lamp_r + 0.5 - d, 0.0, 1.0).astype(np.float32)
        room = room * (1 - lamp_mask[..., None]) + np.array([1.0, 0.85, 0.55], np.float32) * lamp_mask[..., None]
    e = np.sqrt(((xx - w * 0.62) / 40.0) ** 2 + ((yy - h * 0.6) / 55.0) ** 2)  # person ellipse
    alpha = np.clip((1.0 - e) * 40.0 / 4.0, 0.0, 1.0).astype(np.float32)      # ~4 px soft edge
    src = room * (1 - alpha[..., None]) + np.float32(person_value) * alpha[..., None]
    return src.astype(np.float32), alpha, (xx, yy), lamp_mask


def run(src, alpha, sliders=(50, 50, 50, 50, 50), seed=1, mode=0, show_mask=False, film_on=True, u=None,
        stock=0, rolloff=False, wrap=0, lut=None, subject=0):
    """Sharp-background pipeline (base = src) unless mode says otherwise."""
    h, w = alpha.shape
    if u is None:
        u = film_uniforms(*sliders, frame_w=w, stock=stock, rolloff=rolloff, wrap=wrap, subject=subject)
    glow = glow_chain(src, alpha, u)
    wtex = wrap_chain(src, alpha, u) if u.get('wrap', 0.0) > 0.0 else None
    return film_composite(src, src, alpha, glow, u, seed, mode=mode, show_mask=show_mask, film_on=film_on,
                          wrap=wtex, lut=lut)


def test_person_untouched():
    src, alpha, _, _ = make_scene()
    out = run(src, alpha)
    inside = alpha == 1.0
    assert inside.sum() > 1000
    assert np.array_equal(to8(out[..., :3])[inside], to8(src)[inside])


def test_film_off_is_identity():
    src, alpha, _, _ = make_scene()
    out = run(src, alpha, film_on=False)
    assert np.abs(out[..., :3] - src).max() == 0.0


def test_zero_sliders_are_identity():
    src, alpha, _, _ = make_scene()
    out = run(src, alpha, sliders=(0, 0, 0, 0, 0))
    assert np.abs(out[..., :3] - src).max() < 1.0 / 255.0


def test_person_is_not_a_glow_source():
    bright, alpha, (xx, yy), _ = make_scene(person_value=1.0, lamp=False)
    dark, _, _, _ = make_scene(person_value=0.3, lamp=False)
    ob = run(bright, alpha)
    od = run(dark, alpha)
    h, w = alpha.shape
    e = np.sqrt(((xx - w * 0.62) / 40.0) ** 2 + ((yy - h * 0.6) / 55.0) ** 2)
    outside = (e > 1.0 + 10.0 / 40.0)  # at least 10 px outside the ellipse
    diff = np.abs(ob[..., :3] - od[..., :3])[outside].max()
    assert diff < 2.0 / 255.0, f"glow from the person reached the room: {diff * 255:.1f}/255"


def test_room_light_glows_orange():
    src, alpha, (xx, yy), _ = make_scene()
    w = alpha.shape[1]
    d = np.sqrt((xx - 50.0) ** 2 + (yy - 50.0) ** 2) - 10.0  # distance from the lamp edge
    base = film_uniforms(0, 0, 0, 0, 0, frame_w=w)
    lit = film_uniforms(50, 0, 0, 0, 0, frame_w=w)
    no_hal = dict(lit, halation=0.0)
    o0 = run(src, alpha, u=base)[..., :3]
    o1 = run(src, alpha, u=lit)[..., :3]
    o2 = run(src, alpha, u=no_hal)[..., :3]
    ring = (d > 6) & (d < 16) & (alpha == 0)
    dl = float((luma(o1) - luma(o0))[ring].mean())
    dr = float((o1[..., 0] - o0[..., 0])[ring].mean())
    db = float((o1[..., 2] - o0[..., 2])[ring].mean())
    # the approved mock-up gives dL ~0.017-0.019 on this scene; this one gives ~0.012 at 240 px, ~0.019 at 1440 px
    assert dl > 0.01, f"lamp glow too weak: dL {dl:.3f}"
    assert dr > 2 * db, f"glow not warm: dR {dr:.3f} dB {db:.3f}"
    near = (d > 0.5) & (d < 6) & (alpha == 0)
    warm_hal = float((o1[..., 0] - o1[..., 2])[near].mean())
    warm_nohal = float((o2[..., 0] - o2[..., 2])[near].mean())
    assert warm_hal > warm_nohal + 0.01, f"halation adds no orange: {warm_hal:.3f} vs {warm_nohal:.3f}"


def test_lamp_next_to_person_keeps_interior():
    h, w = 160, 240
    src, alpha, _, _ = make_scene(lamp_at=(w * 0.62 - 44.0, h * 0.6), lamp_r=12.0)
    out = run(src, alpha, sliders=(100, 100, 100, 100, 100))
    exact = alpha == 1.0
    assert np.array_equal(to8(out[..., :3])[exact], to8(src)[exact])
    near_edge = (alpha > 0.99) & (alpha < 1.0)
    if near_edge.any():
        assert np.abs(out[..., :3][near_edge] - src[near_edge]).max() < 0.02


def test_grain_zero_mean_and_animated():
    h, w = 160, 240
    src = np.full((h, w, 3), 0.5, np.float32)
    alpha = np.zeros((h, w), np.float32)
    a = run(src, alpha, sliders=(0, 0, 0, 100, 0), seed=1)[..., :3]
    b = run(src, alpha, sliders=(0, 0, 0, 100, 0), seed=2)[..., :3]
    d = a - src
    assert abs(float(d.mean())) < 0.002, f"grain shifts brightness: {d.mean():.4f}"
    assert float(d.std()) > 0.01, f"grain too weak: {d.std():.4f}"
    assert np.abs(a - b).mean() > 0.005, "grain does not change between frames"


def test_extremes_stay_in_range():
    src, alpha, _, _ = make_scene()
    for s in ((100, 100, 100, 100, 100), (0, 0, 0, 0, 0), (100, 0, 100, 0, 100)):
        out = run(src, alpha, sliders=s)
        assert np.isfinite(out).all()
        assert out.min() >= 0.0 and out.max() <= 1.0


def test_remove_and_show_mask_ignore_film():
    src, alpha, _, _ = make_scene()
    rem = run(src, alpha, mode=1)
    ref = composite(src, src, alpha, softness=0.0, offset=0.0, mode=1, matte=True)
    assert np.abs(rem - ref).max() < 1e-6
    sm = run(src, alpha, show_mask=True)
    ref = composite(src, src, alpha, softness=0.0, offset=0.0, mode=2, matte=True)
    assert np.abs(sm - ref).max() < 1e-6


def test_uniforms_at_defaults_match_look_h():
    u = film_uniforms(50, 50, 50, 50, 50, frame_w=1456)
    assert np.allclose(u['wb'], (1.08, 1.0, 0.82)) and np.allclose(u['shadow'], (0.02, 0.006, -0.01))
    assert np.isclose(u['sat'], 0.9) and np.allclose(u['black'], (0.03, 0.02, 0.01)) and np.isclose(u['white'], 0.98)
    assert np.isclose(u['vignette'], 0.22) and np.isclose(u['grain'], 0.012)
    assert np.isclose(u['bloom'], 0.7) and np.isclose(u['halation'], 1.8)
    assert np.allclose(u['sigma_px'], (6, 14, 20, 60)) and np.isclose(u['grain_cell_px'], 0.7)


def realised_sigma_px(sigma_texels, ds):
    """Standard deviation, in full-res pixels, of the GlowBlur kernel as actually sampled."""
    n = int(min(MAX_TAPS, max(1, np.ceil(3.0 * sigma_texels))))
    k = np.arange(-n, n + 1, dtype=np.float64)
    wts = np.exp(-(k * k) / (2.0 * sigma_texels * sigma_texels))
    return ds * float(np.sqrt((wts * k * k).sum() / wts.sum()))


def test_realised_glow_sigma_matches_at_every_width():
    for frame_w in (1456, 1920, 2560, 3840):
        u = film_uniforms(50, 50, 50, 50, 50, frame_w=frame_w)
        for want, ds in zip(u['sigma_px'], u['glow_ds']):
            got = realised_sigma_px(want / ds, ds)
            assert abs(got - want) <= 0.05 * want, f"{frame_w} px wide: sigma {want:.1f} px realised as {got:.1f}"


def effect_function(name):
    import re
    src = open(os.path.join(ROOT, 'data', 'effects', 'aperture.effect'), encoding='utf-8').read()
    m = re.search(r'\b' + name + r'\s*\([^)]*\)\s*(?::\s*\w+\s*)?\{', src)
    depth, i = 1, m.end()
    while depth:
        depth += {'{': 1, '}': -1}.get(src[i], 0)
        i += 1
    return src[m.end():i - 1]


def test_film_shader_can_skip_when_off():
    """FilmRoom runs inside `if (film_on)`: implicit-derivative .Sample() there makes the compiler flatten the branch,
    so every pixel would pay for the film look even with it off. Glow reads must use SampleLevel, and the grain
    (8 hashes per pixel) must be skipped when Grain is 0."""
    body = effect_function('FilmRoom')
    assert '.Sample(' not in body, 'FilmRoom uses .Sample(): use SampleLevel(..., 0.0)'
    assert 'if (film_grain > 0.0)' in body, 'grain is not skipped when Grain is 0'


# ------------------------------------------------------------------ v2: stocks, roll-off, light wrap, LUT, fades

def make_lut(n, fn):
    """A 3D LUT dict from fn(rgb) on an n^3 grid: rgb indexed [b, g, r] like a .cube file (red fastest)."""
    g = np.linspace(0.0, 1.0, n, dtype=np.float32)
    b, gg, r = np.meshgrid(g, g, g, indexing='ij')
    rgb = fn(np.stack([r, gg, b], axis=-1)).astype(np.float32)
    return dict(n=n, rgb=rgb, dmin=np.zeros(3, np.float32), dmax=np.ones(3, np.float32))


def test_v1_settings_render_like_v1():
    gold = np.load(os.path.join(ROOT, 'tests', 'data', 'film_v1_golden.npz'))
    src, alpha, _, _ = make_scene(h=80, w=120, lamp_at=(25.0, 25.0), lamp_r=6.0)
    for name, s in (('d50', (50,) * 5), ('mix', (100, 0, 100, 0, 100)), ('hi', (100,) * 5),
                    ('glowonly', (75, 25, 0, 60, 30))):
        got = to8(run(src, alpha, sliders=s, seed=5)[..., :3])
        assert np.array_equal(got, gold[name]), f"v1 look changed for sliders {s}"


def test_every_stock_keeps_person_untouched():
    src, alpha, _, _ = make_scene()
    inside = alpha == 1.0
    for stock in range(len(STOCKS)):
        out = run(src, alpha, stock=stock, rolloff=True)
        assert np.array_equal(to8(out[..., :3])[inside], to8(src)[inside]), f"stock {stock} touched the person"


def test_every_stock_zero_sliders_identity():
    src, alpha, _, _ = make_scene()
    for stock in range(len(STOCKS)):
        out = run(src, alpha, sliders=(0, 0, 0, 0, 0), stock=stock)
        assert np.abs(out[..., :3] - src).max() < 1.0 / 255.0, f"stock {stock} not neutral at 0 %"


def test_noir_room_is_monochrome():
    src, alpha, _, _ = make_scene()
    out = run(src, alpha, stock=STOCK_KEYS.index('noir'))[..., :3]
    room = alpha == 0.0
    assert np.abs(out[..., 0] - out[..., 1])[room].max() < 1e-5
    assert np.abs(out[..., 1] - out[..., 2])[room].max() < 1e-5


def test_sepia_room_is_warm_mono():
    src, alpha, _, _ = make_scene()
    out = run(src, alpha, stock=STOCK_KEYS.index('sepia'))[..., :3]
    room = alpha == 0.0
    assert (out[..., 0] >= out[..., 1] - 1e-5)[room].all() and (out[..., 1] >= out[..., 2] - 1e-5)[room].all()
    bright = room & (luma(out) > 0.3)
    assert float((out[..., 0] - out[..., 2])[bright].mean()) > 0.05


def test_rolloff_leaves_darks_and_tames_lamp():
    src, alpha, (xx, yy), _ = make_scene()
    plain = run(src, alpha, rolloff=False)[..., :3]
    soft = run(src, alpha, rolloff=True)[..., :3]
    d = np.sqrt((xx - 50.0) ** 2 + (yy - 50.0) ** 2)
    far = (d > 40) & (alpha == 0.0)
    assert np.abs(plain - soft)[far].max() < 1e-6, "roll-off changed the dark room"
    core = d < 4
    assert float(luma(soft)[core].mean()) < float(luma(plain)[core].mean()) - 0.01, "lamp not rolled off"
    c = soft[core].mean(axis=0)
    assert c[0] >= c[1] >= c[2], f"rolled-off lamp is not cream: {c}"


def test_rolloff_curve_is_monotonic_and_continuous():
    m = np.linspace(0.0, 4.0, 4001, dtype=np.float32)
    lin = np.stack([m, m * 0.8, m * 0.5], axis=-1)
    out = rolloff_lin(lin).max(axis=-1)
    assert (np.diff(out) >= -1e-6).all()  # float32 rounding where tanh flattens
    assert np.abs(np.diff(out)).max() < 0.01
    assert out.max() <= 1.0 + 1e-6


def wrap_scene(h=120, w=180):
    """Bright grey room, dark person disc with a soft 3 px edge."""
    yy, xx = np.mgrid[0:h, 0:w] + 0.5
    d = np.sqrt((xx - w / 2) ** 2 + (yy - h / 2) ** 2)
    alpha = np.clip((40.0 - d) / 3.0, 0.0, 1.0).astype(np.float32)
    src = (np.float32(0.7) * (1 - alpha[..., None]) + np.float32(0.15) * alpha[..., None]).astype(np.float32)
    src = np.repeat(src, 3, axis=2) if src.shape[-1] == 1 else src
    return np.broadcast_to(src, (h, w, 3)).copy(), alpha, d


def test_wrap_zero_is_identity():
    src, alpha, _ = wrap_scene()
    a = run(src, alpha, wrap=0)
    b = run(src, alpha)
    assert np.array_equal(a, b)


def test_wrap_only_brightens_edges():
    src, alpha, d = wrap_scene()
    off = run(src, alpha, wrap=0)[..., :3]
    on = run(src, alpha, wrap=100)[..., :3]
    assert (on >= off - 1e-6).all(), "light wrap darkened something"
    edge = (alpha > 0.5) & (d > 34)
    assert float((on - off)[edge].max()) > 0.03, "light wrap too weak at the edge"


def test_wrap_leaves_interior():
    src, alpha, d = wrap_scene()
    u = film_uniforms(50, 50, 50, 50, 50, frame_w=src.shape[1], wrap=100)
    off = run(src, alpha, wrap=0)[..., :3]
    on = run(src, alpha, wrap=100)[..., :3]
    deep = d < 40.0 - 3.0 - 4.0 * u['wrap_sigma_px']
    assert deep.sum() > 50
    assert np.array_equal(to8(on)[deep], to8(off)[deep]), "light wrap reached the inside of the person"


def test_wrap_ignores_soft_interior():
    """The Fast engine's mask is a probability: inside the person it can sit at 0.8-0.97. The wrap must not read
    that as room and screen the person's own colour back onto their face."""
    src, alpha, d = wrap_scene()
    w = src.shape[1]
    u = film_uniforms(50, 50, 50, 50, 50, frame_w=w, wrap=100)
    glow = glow_chain(src, alpha, u)
    hard = film_composite(src, src, alpha, glow, u, 1)[..., :3]
    for p in (0.97, 0.9, 0.8):
        soft = np.where(alpha >= 1.0, np.float32(p), alpha).astype(np.float32)
        out = film_composite(src, src, alpha, glow, u, 1, wrap=wrap_chain(src, soft, u))[..., :3]
        deep = d < 40.0 - 3.0 - 4.0 * u['wrap_sigma_px']
        assert np.array_equal(to8(out)[deep], to8(hard)[deep]), f"interior probability {p} hazes the face"


def test_wrap_light_follows_mono_stocks():
    """Noir and Sepia: the light wrapped onto the person is the room's light after the stock's colour, so a black &
    white room does not put coloured light on the outline."""
    src, alpha, d = wrap_scene()
    src = src * np.array([1.0, 0.6, 0.3], np.float32)  # a warm room
    noir = film_uniforms(50, 50, 50, 50, 50, frame_w=src.shape[1], stock=STOCK_KEYS.index('noir'), wrap=100)
    wc = wrap_light(np.array([[[0.3, 0.1, 0.02, 0.5]]], np.float32), noir)
    assert abs(float(wc[0, 0, 0] - wc[0, 0, 1])) < 1e-6 and abs(float(wc[0, 0, 1] - wc[0, 0, 2])) < 1e-6


def test_film_on_you_grades_the_person_without_glow():
    """Film on you: the person gets the stock's colour, fade, grain and vignette at this strength; never the glow,
    halation or roll-off, even next to a lamp."""
    h, w = 160, 240
    src, alpha, _, _ = make_scene(lamp_at=(w * 0.62 - 44.0, h * 0.6), lamp_r=12.0)
    inside = alpha == 1.0
    for stock in (0, STOCK_KEYS.index('noir')):
        u = film_uniforms(100, 50, 50, 50, 50, frame_w=w, stock=stock, rolloff=True, subject=100)
        assert u['subject'] == 1.0
        glow = glow_chain(src, alpha, u)
        graded = film_room(src, glow, dict(u, bloom=0.0, halation=0.0, rolloff=0.0), 1)
        full = film_composite(src, src, alpha, glow, u, 1)[..., :3]
        assert np.abs(full - graded)[inside].max() < 1e-6
        half = film_composite(src, src, alpha, glow, dict(u, subject=0.5), 1)[..., :3]
        assert np.abs(half - 0.5 * (src + graded))[inside].max() < 1e-6
    assert film_uniforms(50, 50, 50, 50, 50, frame_w=w)['subject'] == 0.0
    assert film_uniforms(50, 50, 50, 50, 50, frame_w=w, subject=150)['subject'] == 1.0


def test_wrap_sigma_scales_with_width():
    for frame_w in (1456, 1920, 3840):
        u = film_uniforms(50, 50, 50, 50, 50, frame_w=frame_w, wrap=50)
        assert np.isclose(u['wrap_sigma_px'], 22.0 * frame_w / 1456.0)
        got = realised_sigma_px(u['wrap_sigma_px'] / u['wrap_ds'], u['wrap_ds'])
        assert abs(got - u['wrap_sigma_px']) <= 0.05 * u['wrap_sigma_px']


def test_lut_identity_is_neutral():
    src, alpha, _, _ = make_scene()
    ident = make_lut(17, lambda c: c)
    a = run(src, alpha, stock=STOCK_LUT, lut=ident)
    b = run(src, alpha, stock=STOCK_LUT, lut=None)
    assert np.abs(a - b).max() < 1e-5


def test_lut_invert_inverts_room_and_follows_colour():
    src, alpha, _, _ = make_scene()
    inv = make_lut(9, lambda c: 1.0 - c)
    room = alpha == 0.0
    full = run(src, alpha, sliders=(0, 50, 0, 0, 0), stock=STOCK_LUT, lut=inv)[..., :3]
    assert np.abs(full - (1.0 - src))[room].max() < 1e-4
    half = run(src, alpha, sliders=(0, 25, 0, 0, 0), stock=STOCK_LUT, lut=inv)[..., :3]
    assert np.abs(half - 0.5)[room].max() < 1e-4
    assert np.array_equal(to8(full)[alpha == 1.0], to8(src)[alpha == 1.0])


def test_mix_half_is_halfway():
    src, alpha, _, _ = make_scene()
    w = alpha.shape[1]
    on = run(src, alpha)[..., :3]
    u = dict(film_uniforms(50, 50, 50, 50, 50, frame_w=w), mix=0.5)
    half = run(src, alpha, u=u)[..., :3]
    assert np.abs(half - 0.5 * (on + src)).max() < 1e-6


def test_extremes_stay_in_range_every_stock():
    src, alpha, _, _ = make_scene()
    inv = make_lut(5, lambda c: 1.0 - c)
    for stock in range(len(STOCKS) + 1):
        for s in ((100, 100, 100, 100, 100), (100, 0, 100, 0, 100)):
            out = run(src, alpha, sliders=s, stock=stock, rolloff=True, wrap=100, lut=inv)
            assert np.isfinite(out).all() and out.min() >= 0.0 and out.max() <= 1.0, f"stock {stock} {s}"


def test_c_stock_table_matches_reference():
    """src/aperture.c k_film_stocks lists the same numbers, in field order, as STOCK_TABLE."""
    import re
    src = open(os.path.join(ROOT, 'src', 'aperture.c'), encoding='utf-8').read()
    table = src[src.index('/* stocks:begin */'):src.index('/* stocks:end */')]
    rows = re.findall(r'\{\s*"(\w+)",(.*?)\},?\s*\n', table)
    assert [k for k, _ in rows] == STOCK_KEYS, [k for k, _ in rows]
    for (key, body), look in zip(rows, STOCKS):
        got = [float(x) for x in re.findall(r'-?\d+\.\d+', body)]
        want = [*look['wb'], *look['shadow'], *look['hi'], look['sat'], look['contrast'], *look['tint'],
                *look['black'], look['white'], look['vignette'], look['grain'], look['bloom'], look['halation']]
        assert np.allclose(got, want), f"{key}: C {got} != reference {want}"


def test_shader_has_v2_grade():
    """The shader carries every v2 step of film_room / film_composite (the reference is what the tests check)."""
    room = effect_function('FilmRoom')
    for name in ('RollOff(', 'film_rolloff', 'ApplyLut(', 'film_lut', 'film_hi', 'film_contrast', 'film_tint'):
        assert name in room, f'FilmRoom is missing {name}'
    assert 'if (room > 0.5 && film_bloom + film_halation > 0.0)' in room, 'glow not skipped at Glow 0 / on the person'
    assert 'if (room > 0.5 && film_rolloff > 0.0)' in room, 'roll-off reaches the person'
    comp = effect_function('PSComposite')
    for name in ('film_mix', 'film_wrap', 'wrap_tex.SampleLevel', 'film_subject'):
        assert name in comp, f'Composite is missing {name}'
    assert 'tanh(min(' in effect_function('RollOff'), 'tanh argument not clamped (NaN for very bright light)'
    assert 'film_lut_tex.SampleLevel(' in effect_function('ApplyLut')
    assert 'technique WrapPrefilter' in open(os.path.join(ROOT, 'data', 'effects', 'aperture.effect')).read()


def test_stock_names_and_lut_entry():
    assert len(STOCKS) == 12 and STOCK_LUT == 12
    assert STOCK_KEYS[0] == 'cinema' and len(set(STOCK_KEYS)) == 12


def preview():
    """Before/after of the synthetic scene at defaults: build/ref_film_preview.png."""
    try:
        from PIL import Image
    except ImportError:
        return
    src, alpha, _, _ = make_scene(h=320, w=480, lamp_at=(100.0, 100.0), lamp_r=20.0)
    out = run(src, alpha)[..., :3]
    os.makedirs(os.path.join(ROOT, 'build'), exist_ok=True)
    Image.fromarray(np.concatenate([to8(src), to8(out)], axis=1)).save(
        os.path.join(ROOT, 'build', 'ref_film_preview.png'))


if __name__ == '__main__':
    failed = 0
    for name, fn in list(globals().items()):
        if name.startswith('test_') and callable(fn):
            try:
                fn()
                print('ok  ', name)
            except Exception as e:  # noqa: BLE001
                failed += 1
                print('FAIL', name, '-', type(e).__name__, e)
    if failed:
        sys.exit(1)
    preview()
    print('ref_film: all passed')
