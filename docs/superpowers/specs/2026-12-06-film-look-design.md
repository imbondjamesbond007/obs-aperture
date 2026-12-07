# Aperture: Film look — Design

Date: 2026-12-06 · Status: draft for approval · Builds on `2026-11-27-obs-aperture-design.md`

## 1. Intent and why

The user streams from a dim room lit by warm practical lamps. They want the webcam to look like a still from a film,
like three reference photos they shared: amber lamp light, warm brown shadows instead of pure black, a soft glow and an
orange halation bleeding around the lamps, fine film grain, gently darker corners.

What they said while we tried looks on a frame of their own webcam:

- **"No effects on face."** The person stays exactly as the camera sees them. A first mock-up that graded the whole
  frame (face included) was rejected: "the original looks good, you messed up".
- The camera's own picture is the base. The look adds to the room; it never replaces the picture.
- It is its own on/off switch, separate from Aperture's background blur.
- Picked look: "whichever looks cinematic and clean that stands out" → look **H, "Cinema room"** (warm room, lifted
  brown shadows, lamp glow + halation, fine grain, mild vignette; the person untouched). Defaults reproduce H.

Why the room-only rule works visually: the person stays crisp and natural while the room gets the film treatment, so
they separate from the background like a lit actor on a moody set.

## 2. Decisions

| Decision | Choice | By |
|---|---|---|
| Where | Inside the Aperture filter, reusing its person detection (one detection run for blur and film) | user |
| What it touches | Only pixels outside the person cut-out; person pixels bit-identical to the input | user |
| Switch | Independent of blur: a **Film look** checkbox | user |
| Default look | H "Cinema room" | user (handed to me) |
| Ship | Commit to the GitHub repo, then test in their OBS | user |
| Using film without blur | New Mode option **Sharp background** (no blur, no removal) | my call |
| Controls | Film look on/off + Glow, Warmth, Fade, Grain, Vignette sliders, 0–100 %, 50 % = look H, 0 = that part off | my call |
| Remove-background mode | Film look hidden and ignored (there is no room left to treat) | my call |
| Grain | Changes every frame like real film; default kept low because grain costs stream bitrate | my call |

## 3. Goals, non-goals, anti-goals

**Goals**
1. Film look on the room: bloom + orange halation from bright room areas (lamps, screens), warm grade with warm
   lifted blacks, fine animated grain, vignette.
2. The person cut-out is never altered: not graded, not grained, not glowed on, and the person is never a glow source.
3. Works with Blur background (film over the blurred room) and with the new Sharp background mode.
4. Off by default; turning it off gives exactly today's output.
5. Cheap: ≤ 0.5 ms extra GPU per frame at 4K source on the reference PC (RX 9070 XT), no extra CPU, no extra latency.

**Non-goals**: loading LUTs or presets, film looks on the person, per-lamp controls, colour grading for
HDR canvases, a separate OBS filter, releases/installers (a GitHub release is a separate request).

**Anti-goals** (failure even if it technically works): any visible change on the face/hair/clothes; washing out or
re-grading the camera's own picture under the person; a halo of glow or warmth hugging the person's outline at
defaults with the High Quality engine; flicker or crawling edges; banding in the glow; dropped frames or stutter;
added video delay; crashes.

## 4. Approaches

| Approach | Trade-off | Outcome |
|---|---|---|
| Second effect inside Aperture, using its cut-out | One detection for both effects, same no-stall pipeline; the cut-out quality decides how cleanly the look stops at the outline (HQ: hair-accurate; Fast: softer, slight warmth/glow may touch hair edges) | **Chosen** |
| Separate plugin with its own detection | Independent, but detection runs twice when both are on | Declined |
| Shader plugin or LUT in OBS | No person mask, so the face gets the effect | Ruled out |

## 5. Design

### 5.1 Controls (added to the Aperture properties)

| Control | Key | Values | Default |
|---|---|---|---|
| Mode | `mode` | 0 Blur background / 1 Remove background / **2 Sharp background** | 0 (unchanged) |
| Film look | `film` | bool | false |
| Glow | `film_glow` | 0–100 % | 50 |
| Warmth | `film_warmth` | 0–100 % | 50 |
| Fade | `film_fade` | 0–100 % | 50 |
| Grain | `film_grain` | 0–100 % | 50 |
| Vignette | `film_vignette` | 0–100 % | 50 |

Film sliders are visible only when Film look is on and Mode is not Remove. Aperture and Bokeh stay visible only in
Blur mode; Depth-aware blur stays as in v0.1 (Blur and Remove; Remove uses the depth-gated cut-out) and is hidden in
Sharp background, where the depth model is not run. Switching modes never flashes the unfiltered picture: a worker
restart that keeps the person engine keeps showing the last cut-out until the new one arrives. Show mask still shows the mask (film not applied). Existing saved settings keep working (new keys default
off).

### 5.2 Look H at 50 % (from the approved mock-up, frame 1456 px wide; scale every radius and the grain size with frame width)

Work on sRGB-encoded values from OBS; convert to linear for the glow, back for the grade.

- **Glow sources**: room luminance (linear) × (1 − person alpha). Bloom from luminance above 0.55, halation from
  above 0.65 (linear), so normal room surfaces and the person never glow; lamps and screens do.
- **Bloom**: sum of blurs of the bright room colour at σ ≈ 6, 20 and 60 px (weights 0.45/0.35/0.20), added in linear
  light × 0.7 × Glow/50.
- **Halation**: blur of the bright-room mask at σ ≈ 14 px, minus 0.6 × the mask itself (the glow sits around the
  light, not on it), tinted (1.0, 0.20, 0.05), added × 1.8 × Glow/50.
- **Warmth**: multiply (1.08, 1.0, 0.82) and add a warm tint to shadows (+0.02, +0.006, −0.01) × shadow weight
  (`(1 − L/0.45)^1.5`), saturation 0.9; all scaled from neutral by Warmth/50.
- **Fade**: lift blacks to (0.03, 0.02, 0.01) and pull whites to 0.98, × Fade/50.
- **Vignette**: × (1 − 0.22 × r^2.2), r = normalised distance from centre (corner = 1), × Vignette/50.
- **Grain**: zero-mean, soft-edged (≈ 0.7 px), mostly luminance with 25 % colour, strongest in mid-tones
  (`0.35 + 1.6·L(1−L)`), amplitude 0.012 × Grain/50, new pattern each video frame (same pattern for every render of
  that frame).
- **Protection**: final = lerp(film(room), input, person alpha), using the same person alpha the Composite already
  computes (`a`, after edge offset/feather), not the depth "what stays sharp" value, so the room right behind the
  person still gets the look.

### 5.3 Pipeline changes (graphics thread only)

- Glow chain at low resolution from the existing downscale levels: a prefilter at ¼ res (bright room colour in RGB,
  halation weight in A, person excluded using the refined mask), separable Gaussian blurs at ¼ res (small bloom,
  halation) and at 1⁄16 res (wide bloom), upsampled with bilinear filtering in the final pass.
- The grade, glow add, vignette, grain and person protection run inside the existing full-res **Composite** pass
  (no extra full-resolution pass), behind a `film_on` uniform; with film off the Composite output is unchanged.
- Sharp background (mode 2): no lens-blur passes; Composite returns the source (plus film when on).
- Every new pass sets all its uniforms after the previous pass (OBS clears parameters per technique);
  `tests/check_pass_params.py` must pass.
- The render cache (one render per video frame) also covers film, so a second canvas shows the same grain.

### 5.4 Safety

Same rules as v0.1: never block the graphics thread, skip cleanly on zero size, any missing texture → draw the
unchanged picture. Film adds no CPU work and no worker changes.

## 6. Verification

- `tests/ref_film.py` (numpy mirror of the shader, like `ref_lens.py`), tests:
  1. person alpha 1 ⇒ output equals input exactly (8-bit);
  2. film off ⇒ identical to the current Composite;
  3. a bright patch inside the person produces no glow outside it; a bright room patch does;
  4. grain has mean ≈ 0 (no brightness shift) and differs between frames;
  5. defaults on the saved test frame reproduce look H (preview PNG written to `build/`).
- `check_pass_params.py`, native tests, DLL build, `tools/check-dll.sh`.
- On the user's PC (OBS 32.2.2, EMEET S800 source "z6iii", lamp in shot): install with OBS closed; Film on/off in
  Blur and Sharp modes, both engines; face unchanged (side by side with Film off); lamp glow visible; no stutter
  (OBS stats 60/60 fps, no skipped frames); second canvas; turn Film look on/off repeatedly. Screenshot to the user.
- Merge `film-look` into `main` and push after the user is happy with the on-PC result. README table gets the new
  controls; version 0.2.0.

## 7. Left to the builder

Blur kernel sizes and tap counts, how the three bloom radii map to the ¼ and 1⁄16 levels, the grain hash, exact
upsampling, code structure, log wording, slider labels/tooltips.
