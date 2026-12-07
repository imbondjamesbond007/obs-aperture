# Aperture: Film look v2 — Design

Date: 2026-12-07 · Status: approved ("do it") · Builds on `2026-12-06-film-look-design.md`

## 1. Intent and why

The user loves Film look v1 ("Cinema room": warm room, glow, halation, grain, vignette; the person untouched) and
wants it "more optimised, awesome, better and cinematic". From mock-ups on their own camera frame they picked, as
**optional settings**: highlight roll-off, a film-stock dropdown with more looks, light wrap, and a smooth fade with a
hotkey. They dropped the anamorphic flare. "Do it" accepted all 12 stocks shown, the "your own LUT file" extra, and
the speed fixes.

## 2. Decisions

| Decision | Choice | By |
|---|---|---|
| Anamorphic flare | Not built | user |
| New features | All optional; every new setting starts off, so v1's look is unchanged until the user changes something | user / my call |
| Film stocks | 12: Cinema room (default, = v1), Night tungsten, Teal & orange, Noir, Golden hour, Bleach bypass, Faded 70s, Neon night, Moonlight, Dreamy pastel, Sepia, Vivid slide | user picked from mock-ups |
| Moonlight / Golden hour | Pushed further from Night tungsten / Cinema room than in the mock-up (they were too close) | my call, offered to user |
| Own LUT | Extra dropdown entry "Your own LUT file (.cube)" + file picker; room only | user ("do it") |
| Sliders | The 5 sliders work on every stock; "Warmth" is renamed **Colour** (scales the stock's colour grade; 50 % = the stock as designed, 0 % = no colour change, 100 % = twice) | my call, told user |
| Roll-off | Checkbox | user / my call |
| Light wrap | One slider 0–100 %, 0 = off (no separate checkbox: no panel refresh) | my call |
| Fade | **Fade time** slider 0–3 s (default 0 = instant). Fades Film look on/off, stock changes and roll-off on/off; slider drags apply at once | my call |
| Hotkey | A hotkey pair "Film look on" / "Film look off" on the Aperture filter (OBS Settings → Hotkeys, listed under the filter's name) | my call |
| Panel jump | Film controls live in a checkable group named `film` (same settings key as v1's checkbox), so ticking it no longer rebuilds the panel | my call |
| Film on you | Added after review at the user's request: slider 0–100 %, default 0; the stock's colour, fade, grain and vignette on the person, never glow, halation or roll-off. Rim light was mocked up and declined | user |
| Speed | Skip the glow passes when Glow is 0; skip the light-wrap passes when it is 0; in Sharp background with Film look fully off, skip the whole filter (no detection) | my call |

## 3. Goals, non-goals, anti-goals

**Goals**
1. v1 settings files load unchanged and look identical (stock 0, roll-off off, wrap 0, fade 0).
2. Person pixels stay bit-identical to the camera with light wrap at 0, whatever the stock, roll-off or LUT.
3. Light wrap, when on, only ever *adds* room light to the person's outline (screen blend) and leaves the interior
   (more than ~3 σ from the edge) unchanged.
4. Roll-off: dark and mid tones unchanged; bright room light compresses smoothly into a warm cream instead of clipping.
5. Fades are smooth (smoothstep) and can be interrupted (a new change starts from what is on screen).
6. Cost: still 60 fps on the user's PC; Glow 0 + wrap 0 cost no glow/wrap passes; Sharp + Film off costs nothing.

**Non-goals**: anamorphic flare, film looks on the person, 1D LUTs, HDR canvases, per-stock slider memory, crossfading
between two LUT files (switching files snaps).

**Anti-goals**: a visible change on face/hair/clothes with wrap at 0; a halo or dark rim at the outline with wrap on;
flicker or a flash of the unfiltered picture when stocks change or Film look fades; a bad .cube file crashing OBS or
freezing the UI; dropped frames.

## 4. Approaches

| Approach | Trade-off | Outcome |
|---|---|---|
| Stocks as parameter sets on one shader grade (white balance, shadow tint, highlight tint, saturation, contrast, mono tint, black/white point, grain, glow) | Tiny, no files, sliders apply to every stock, fades are a parameter blend | **Chosen** |
| Stocks as built-in 3D LUT files | Exact film emulation, but needs LUT authoring/licensing, sliders can only scale strength | Declined (kept for user-supplied LUTs) |
| Crossfade by rendering two looks during a fade | Exact crossfade, double cost while fading, more uniforms | Declined: parameter blend looks the same for these grades |

## 5. Design

### 5.1 Grade (per pixel, room only)
Linear: `lin = srgb_to_lin(c) + bloom·B + halation·fringe·(1,0.2,0.05)`; roll-off: `m = max(rgb)`,
`m' = m < 0.62 ? m : 0.62 + 0.38·tanh((m−0.62)/0.38)`, `lin *= m'/m`, then blend toward
`luma(lin)·cream/luma(cream)` (cream = (1, 0.80, 0.55)) by `0.3·clamp((m'−0.6)/0.4)²`; result `lerp(lin, rolled, rolloff)`.
sRGB: `o = lin_to_srgb(lin)`; LUT: `o = lerp(o, lut(o), lut)`; `o *= wb`; `l = luma(o)`;
`o += (1−l/0.45)⁺^1.5·shadow + clamp((l−0.45)/0.55)·hi`; saturation around luma, clamp; contrast
`clamp(0.5 + (o−0.5)·contrast)`; `clamp(o·tint)`; `black + (white−black)·o`; vignette; grain with colour part
`0.25·clamp(2·sat, 0, 1)` (none in black & white; equals v1's 0.25 for every v1 Warmth). With hi = 0, contrast = 1, tint = 1, LUT 0, roll-off 0 this is v1.

### 5.2 Slider mapping (t = value/50, 0..2)
Colour: wb, sat, contrast, tint from 1; shadow, hi from 0; LUT strength = t on the LUT entry (else 0);
sat clamped 0..2, contrast 0.5..2, wb and tint ≥ 0. Fade: black from 0, white from 1. Glow: bloom, halation from 0.
Grain, Vignette from 0. Light wrap: strength 1.6·t, σ = 22 px at 1456 px width. Roll-off: 1/0. On: mix 1/0.

### 5.3 Light wrap
Quarter-res prefilter `(srgb_to_lin(room)·(1−m), 1−m)`, Gaussian σ = 22 px (full res, scaled with width) at its own
level (`ap_glow_downscale`). In Composite: `wc = lin_to_srgb(w.rgb / w.a)·wb`, `k = a·w.a·wrap`,
`wc` then gets the stock's saturation and tint; the prefilter room weight is `1 − smoothstep(0.25, 0.75, m)` (a soft Fast interior is not room); `person = 1 − (1−src)·(1 − clamp(k·wc))`; `filmed = lerp(FilmRoom(c), person, a)`; `out = lerp(c, filmed, mix)`.

### 5.4 Fades
One animated parameter set (everything in 5.2 except geometry). A change of on/off, stock or roll-off starts a
smoothstep transition of length Fade time from the value on screen; any other change updates the target (a running
transition continues to it, otherwise it snaps). First frame snaps. The LUT texture is kept while it fades out.

### 5.5 LUT files
`.cube` 3D only: `TITLE`, `#` comments, `LUT_3D_SIZE` 2..128, `DOMAIN_MIN/MAX`, CRLF; numbers parsed without the C
locale. Errors (1D LUT, missing size, wrong count, bad number, unreadable file) show in the filter's status line and
leave the colour unchanged (a failed load drops the previous LUT). Read and parsed on a loader thread when the path
changes (OBS runs a video filter's `update()` on the video thread); uploaded on the graphics thread as an RGBA32F
volume texture; trilinear lookup at texel centres on the sRGB value.

### 5.6 Properties
Mode, Quality, Depth, Aperture, Bokeh, Edge softness, Edge offset, Stability, Show mask, then the checkable group
**Film look** (hidden in Remove): Film stock, LUT file (only on the LUT entry), Glow, Colour, Fade, Grain, Vignette,
Highlight roll-off, Light wrap, Fade time. Status line.

## 6. Left to the builder
Exact uniform names, texture formats beyond those above, how the anim stores times, locale wording.
