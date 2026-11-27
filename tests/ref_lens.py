"""Numpy reference for data/effects/aperture.effect (LensBlur, MaskRefine, Composite), with tests.

Run: python3 tests/ref_lens.py        -> runs the tests, writes build/ref_*.png previews
"""
import os
import sys

import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GOLDEN = 2.39996323  # golden angle in radians
HIGHLIGHT_GAIN = 60.0
HIGHLIGHT_KNEE = 0.7
DEPTH_DEAD_ZONE = 0.05   # depth difference that stays perfectly sharp
DEPTH_FULL_BLUR = 0.40   # depth difference that gets the full aperture blur
DEPTH_BEHIND_START = 0.35  # mask pixels this far behind the subject start to be dropped (Fast only);
DEPTH_BEHIND_END = 0.50    # coarse depth puts hair edges ~0.3 behind the face, so stay above that


def luma(rgb):
    return rgb[..., 0] * 0.2126 + rgb[..., 1] * 0.7152 + rgb[..., 2] * 0.0722


def sample_bilinear(img, x, y):
    """Clamp-to-edge bilinear sample of img (H,W,C) at float pixel centers x,y (arrays)."""
    h, w = img.shape[:2]
    x = np.clip(x - 0.5, 0, w - 1)
    y = np.clip(y - 0.5, 0, h - 1)
    x0 = np.floor(x).astype(int); y0 = np.floor(y).astype(int)
    x1 = np.minimum(x0 + 1, w - 1); y1 = np.minimum(y0 + 1, h - 1)
    fx = (x - x0)[..., None]; fy = (y - y0)[..., None]
    a = img[y0, x0] * (1 - fx) + img[y0, x1] * fx
    b = img[y1, x0] * (1 - fx) + img[y1, x1] * fx
    return a * (1 - fy) + b * fy


def smoothstep(e0, e1, x):
    t = np.clip((x - e0) / (e1 - e0), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def lens_blur(color, mask, radius, taps, highlight):
    """Normalized Vogel-spiral disc blur of the background only.
    color (H,W,3) in [0,1]; mask (H,W) person alpha at the same resolution; radius in pixels."""
    h, w = mask.shape
    yy, xx = np.mgrid[0:h, 0:w] + 0.5
    acc = np.zeros_like(color)
    wsum = np.zeros((h, w), np.float32)
    for i in range(int(taps)):
        r = np.sqrt((i + 0.5) / taps) * radius
        th = i * GOLDEN
        sx, sy = xx + r * np.cos(th), yy + r * np.sin(th)
        c = sample_bilinear(color, sx, sy)
        m = sample_bilinear(mask[..., None], sx, sy)[..., 0]
        wt = (1.0 - m) * (1.0 + highlight * HIGHLIGHT_GAIN * np.maximum(0.0, luma(c) - HIGHLIGHT_KNEE) ** 2)
        acc += c * wt[..., None]
        wsum += wt
    return np.where(wsum[..., None] > 1e-4, acc / np.maximum(wsum, 1e-4)[..., None], color)


def mask_refine(mask_new, mask_prev, stability):
    """Temporal smoothing: more history where the mask barely changed."""
    k = stability * 0.85 * (1.0 - smoothstep(0.15, 0.5, np.abs(mask_new - mask_prev)))
    return mask_new * (1.0 - k) + mask_prev * k


def edge_alpha(alpha, softness, offset, matte):
    """matte (High Quality): the model's alpha is a real matte, keep it. Otherwise feather the probability."""
    a = np.clip(alpha + offset * 0.15, 0.0, 1.0)
    if matte:
        return a
    width = 0.02 + 0.33 * softness
    return smoothstep(0.5 - width, 0.5 + width, a)


def composite(src, blurred, alpha, softness, offset, mode, matte=False):
    """src/blurred (H,W,3), alpha (H,W) already upsampled. mode 0 blur, 1 remove, 2 show mask.
    Returns premultiplied RGBA."""
    a = edge_alpha(alpha, softness, offset, matte)[..., None]
    one = np.ones_like(a)
    if mode == 0:
        return np.concatenate([blurred * (1.0 - a) + src * a, one], axis=2)
    if mode == 1:
        return np.concatenate([src * a, a], axis=2)
    return np.concatenate([np.repeat(a, 3, axis=2), one], axis=2)


def sharpness(mask, depth, focus, gate=True):
    """Depth mode. Returns (R, G): R = person alpha, dropping pixels clearly behind the subject;
    G = 1 - circle of confusion from the distance to the focus plane. depth: larger = nearer."""
    behind = np.maximum(0.0, focus - depth)
    r = mask * (1.0 - smoothstep(DEPTH_BEHIND_START, DEPTH_BEHIND_END, behind)) if gate else mask
    coc = np.clip((np.abs(depth - focus) - DEPTH_DEAD_ZONE) / (DEPTH_FULL_BLUR - DEPTH_DEAD_ZONE), 0.0, 1.0)
    return r, 1.0 - coc


def composite_depth(src, mid, full, r, g, softness, offset, matte=False):
    """Depth mode blur: sharp -> medium blur -> full blur by b = 1 - max(edge alpha of R, G)."""
    a = edge_alpha(r, softness, offset, matte)
    b = (1.0 - np.maximum(a, g))[..., None]
    near = src + (mid - src) * np.clip(b * 3.0, 0.0, 1.0)
    far = mid + (full - mid) * np.clip((b - 1.0 / 3.0) * 1.5, 0.0, 1.0)
    return np.where(b < 1.0 / 3.0, near, far)


# ------------------------------------------------------------------ tests

def make_scene(h=160, w=240, r=40):
    yy, xx = np.mgrid[0:h, 0:w] + 0.5
    stripes = ((xx // 8) % 2).astype(np.float32) * 0.6 + 0.2
    color = np.repeat(stripes[..., None], 3, axis=2)  # grey background (R == G == B)
    person = ((xx - w / 2) ** 2 + (yy - h / 2) ** 2) <= r * r
    color[person] = (1.0, 0.0, 0.0)  # pure red person
    return color.astype(np.float32), person.astype(np.float32), (xx, yy)


def test_no_halo():
    color, mask, (xx, yy) = make_scene()
    out = lens_blur(color, mask, radius=10.0, taps=64, highlight=0.0)
    d = np.sqrt((xx - 120) ** 2 + (yy - 80) ** 2)
    ring = (d > 41) & (d < 48)  # within blur reach of the 40 px person disk
    leak = float((out[..., 0] - out[..., 1])[ring].mean())
    # the same blur without normalisation by background weight must show the halo (proves the test can fail)
    naive = lens_blur(color, np.zeros_like(mask), radius=10.0, taps=64, highlight=0.0)
    naive_leak = float((naive[..., 0] - naive[..., 1])[ring].mean())
    assert leak < 0.02, f"halo: mean R-G in ring = {leak:.3f}"
    assert naive_leak > 0.1, f"test cannot detect halos (naive leak {naive_leak:.3f})"


def test_bokeh_disc_radius():
    h, w = 101, 101
    color = np.zeros((h, w, 3), np.float32)
    color[50, 50] = 1.0
    out = lens_blur(color, np.zeros((h, w), np.float32), radius=20.0, taps=96, highlight=1.0)
    ys, xs = np.nonzero(luma(out) > 1e-4)
    reach = np.sqrt((xs + 0.5 - 50.5) ** 2 + (ys + 0.5 - 50.5) ** 2).max()
    assert abs(reach - 20.0) <= 0.15 * 20.0, f"disc radius {reach:.1f} vs 20"


def test_highlights_get_brighter():
    h, w = 101, 101
    color = np.full((h, w, 3), 0.1, np.float32)
    color[48:53, 48:53] = 1.0
    plain = lens_blur(color, np.zeros((h, w), np.float32), radius=10.0, taps=64, highlight=0.0)
    boosted = lens_blur(color, np.zeros((h, w), np.float32), radius=10.0, taps=64, highlight=1.0)
    assert luma(boosted)[50, 50] > luma(plain)[50, 50] + 0.1


def test_dense_taps_remove_stipple():
    """Same lens (f/2 at 2160p): old params r=16.2 px / 32 taps at 1/4 res vs new r=8.1 px / 69 taps at 1/8 res."""
    rng = np.random.default_rng(1)
    noise = np.repeat(rng.random((120, 160, 1)).astype(np.float32), 3, axis=2)  # busy wallpaper
    old = lens_blur(noise, np.zeros((120, 160), np.float32), radius=16.2, taps=32, highlight=0.0)
    half = noise.reshape(60, 2, 80, 2, 3).mean(axis=(1, 3))
    new = lens_blur(half, np.zeros((60, 80), np.float32), radius=8.1, taps=69, highlight=0.0)
    s_old = float(luma(old)[20:-20, 20:-20].std())
    s_new = float(luma(new)[10:-10, 10:-10].std())
    assert s_new < 0.6 * s_old, f"residual texture {s_new:.4f} vs old {s_old:.4f}"


def test_depth_sharpness_cases():
    focus = 0.8
    one = np.ones(1, np.float32)
    r, g = sharpness(one, np.array([0.8], np.float32), focus)          # me, in focus
    assert r[0] > 0.99 and g[0] > 0.99
    r, g = sharpness(one, np.array([0.25], np.float32), focus)         # in the mask but 0.55 behind (mask glitch)
    assert r[0] < 0.01 and g[0] < 0.01
    r, g = sharpness(np.zeros(1, np.float32), np.array([0.2], np.float32), focus)  # wall 0.6 behind
    assert g[0] < 0.01
    r, g = sharpness(np.zeros(1, np.float32), np.array([0.7], np.float32), focus)  # chair 0.1 behind
    assert 0.05 < 1 - g[0] < 0.6
    r, g = sharpness(one, np.array([1.0], np.float32), 0.7)            # hand 0.3 in front, in the mask
    assert r[0] > 0.99


def test_depth_composite_blends_levels():
    src = np.zeros((1, 3, 3), np.float32); mid = np.full((1, 3, 3), 0.5, np.float32); full = np.ones((1, 3, 3), np.float32)
    r = np.zeros((1, 3), np.float32)
    g = np.array([[1.0, 0.85, 0.0]], np.float32)  # sharp, slightly soft, far
    out = composite_depth(src, mid, full, r, g, softness=0.3, offset=0.0)
    assert out[0, 0, 0] < 1e-5                    # in focus: the sharp picture
    assert 0.1 < out[0, 1, 0] < 0.5               # slightly behind: between sharp and medium
    assert out[0, 2, 0] > 0.999                   # far: full blur
    rp = np.array([[0.0, 1.0, 0.0]], np.float32)  # the person keeps their own crisp outline
    out = composite_depth(src, mid, full, rp, np.zeros((1, 3), np.float32), softness=0.3, offset=0.0)
    assert out[0, 1, 0] < 1e-5


def test_matte_keeps_partial_hair_alpha():
    """High Quality gives a true alpha matte: curly-hair alpha 0.3 must survive, not be feathered to 0."""
    src = np.ones((1, 1, 3), np.float32); bg = np.zeros((1, 1, 3), np.float32)
    alpha = np.array([[0.3]], np.float32)
    out = composite(src, bg, alpha, softness=0.3, offset=0.0, mode=0, matte=True)
    assert abs(out[0, 0, 0] - 0.3) < 1e-4
    out = composite(src, bg, alpha, softness=0.3, offset=0.0, mode=0, matte=False)  # Fast: feathered
    assert out[0, 0, 0] < 0.05


def test_depth_gate_keeps_hair_edges():
    """Coarse depth puts hair edges ~0.29 behind the face; the gate must keep them and only drop far things."""
    mask = np.array([0.8, 1.0], np.float32)
    depth = np.array([0.88 - 0.29, 0.88 - 0.55], np.float32)   # hair edge, far wall patch
    r, _ = sharpness(mask, depth, 0.88, gate=True)
    assert r[0] >= 0.75 * 0.8, f"hair edge cut: {r[0]:.2f}"
    assert r[1] < 0.01
    r, _ = sharpness(mask, depth, 0.88, gate=False)            # High Quality matte: no gate
    assert np.allclose(r, mask)


def test_composite_keeps_person():
    color, mask, _ = make_scene()
    blurred = np.zeros_like(color)
    out = composite(color, blurred, mask, softness=0.3, offset=0.0, mode=0)
    inside = mask > 0.5
    assert np.abs(out[..., :3][inside] - color[inside]).max() < 1e-5
    rem = composite(color, blurred, mask, softness=0.3, offset=0.0, mode=1)
    assert rem[..., 3][~inside].max() < 1e-5 and rem[..., 3][inside].min() > 0.999


def test_mask_refine_follows_big_changes():
    prev = np.zeros((4, 4), np.float32)
    new = np.ones((4, 4), np.float32)
    out = mask_refine(new, prev, stability=1.0)
    assert out.min() > 0.9, "a big change must not be smeared by history"
    small = mask_refine(np.full((4, 4), 0.55, np.float32), np.full((4, 4), 0.5, np.float32), stability=1.0)
    assert small.max() < 0.55, "small flicker must be damped"


def preview():
    """Blur the astronaut with the real Fast mask; writes build/ref_*.png."""
    try:
        from skimage import data, io, transform
        import onnxruntime as ort
    except ImportError:
        return
    img = data.astronaut().astype(np.float32) / 255.0
    full = transform.resize(img, (360, 640), anti_aliasing=True).astype(np.float32)
    s = ort.InferenceSession(os.path.join(ROOT, 'deps', 'models', 'mediapipe.onnx'))
    x = transform.resize(img, (144, 256), anti_aliasing=True).astype(np.float32)[None]
    lg = s.run(None, {'input_1:0': x})[0][0]
    m = 1.0 / (1.0 + np.exp(lg[..., 0] - lg[..., 1]))
    m_full = transform.resize(m, (360, 640)).astype(np.float32)
    os.makedirs(os.path.join(ROOT, 'build'), exist_ok=True)
    for fstop, radius in (('f2', 360 * 0.03), ('f1.2', 360 * 0.05)):
        b = lens_blur(full, m_full, radius=radius, taps=96, highlight=0.4)
        out = composite(full, b, m_full, softness=0.3, offset=0.0, mode=0)
        io.imsave(os.path.join(ROOT, 'build', f'ref_blur_{fstop}.png'), (np.clip(out[..., :3], 0, 1) * 255).astype(np.uint8))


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
        print(f'ref_lens: {failed} failure(s)')
        sys.exit(1)
    preview()
    print('ref_lens: all passed')
