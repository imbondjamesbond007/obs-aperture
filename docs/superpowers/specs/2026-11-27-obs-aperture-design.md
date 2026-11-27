# Aperture for OBS — Design

Date: 2026-11-27 · Status: approved

## 1. Intent

A single OBS Studio video filter for webcams that:

- blurs the background with a control that behaves **like a real camera aperture** (f-stops, round bokeh),
- can **remove the background like a green screen without one**, detecting every person in frame,
- **never crashes OBS** and costs very little CPU/GPU, so it can run during live streams and games,
- runs **entirely locally**: no network at runtime, no frames leave the PC.

Reference setup it is tuned for: OBS 32.2.x on Windows 11 x64, a 4K/30 fps MJPEG webcam on a 1440p/60 canvas, a
second canvas (Vertical Canvas plugin) rendering the same webcam, 8-core desktop CPU, AMD RDNA4 GPU. Often two
people share the camera.

## 2. Decisions

| Decision | Choice |
|---|---|
| What "like a real aperture" means | One f-stop control that sets blur strength with a real lens look (round bokeh discs on bright points). The whole background gets the same blur. Depth-aware blur is out of scope for v1. |
| Detection engines | **Both**: **Fast** (small detector on the CPU) and **High Quality** (larger matting model on the GPU), switchable per filter |
| Local only | Models run on the user's PC. No runtime network access. |
| Remove mode output | Transparent background (like chroma key), so any OBS source behind it shows through |

## 3. Goals, non-goals, anti-goals

**Goals**
1. One filter, **Aperture**, with modes **Blur background** and **Remove background**.
2. Aperture control f/1.2 to f/16: lower = blurrier; bright background points bloom into soft round discs.
3. Detects all people in frame.
4. Fast engine (CPU, default) and High Quality engine (GPU, better hair/edges).
5. Low cost (budgets in §7) and zero stutter: OBS rendering never waits on detection.
6. Correct when the source is rendered more than once per frame (second canvas, projectors, multiview, studio mode).

**Non-goals (v1)**: depth-aware blur, beautify/relighting, built-in background picker, macOS/Linux builds, installer
.exe, auto-update, OBS versions other than 32.x, choosing which person stays sharp.

**Anti-goals**: crashing or freezing OBS in any situation; dropped frames; visible flicker or boiling edges at
defaults; a halo of the person's colours smeared into the blurred background; network access at runtime.

## 4. Approaches

| Approach | Trade-off | Outcome |
|---|---|---|
| Small detector on CPU (MediaPipe Selfie Segmentation via ONNX Runtime CPU EP), blur on GPU | ~1–2% CPU, <1 ms GPU, no GPU driver involvement in detection; softer hair, mask may trail fast motion by a frame | **Fast engine** |
| Matting model on GPU (Robust Video Matting MobileNetV3 via ONNX Runtime + DirectML) | hair-level, temporally stable; a few ms GPU per frame; depends on DirectML and the GPU driver | **High Quality engine** |
| Network written as OBS shaders, no runtime (an Apache-2.0 MediaPipe Landscape port exists in obs-backgroundremoval `main`) | no readback, no extra DLLs; a second inference path to maintain | Deferred (possible third engine) |
| No AI, empty-room snapshot | lightest, but fails with lighting/exposure changes | Declined |
| Depth-aware aperture | more realistic, ~2× cost, edge flicker | Declined for v1 |

Both engines share one ONNX Runtime build (CPU + DirectML execution providers in one DLL).

## 5. Design

### 5.1 Identity and install layout

- Module `obs-aperture`, filter id `aperture_filter`, display name **Aperture**.
- In-install layout:
  ```
  <OBS>\obs-plugins\64bit\obs-aperture.dll
  <OBS>\data\obs-plugins\obs-aperture\
      locale\en-US.ini
      effects\aperture.effect
      models\mediapipe.onnx (+ .license)            Fast
      models\rvm_mobilenetv3_fp16.onnx (+ LICENSE)   High Quality
      runtime\onnxruntime.dll, DirectML.dll, onnxruntime_providers_shared.dll
      LICENSES\
  ```
- License GPL-3.0-or-later (RVM is GPL-3.0; compatible with OBS's GPL-2.0-or-later).

### 5.2 Controls

| Control | Key | Range / values | Default |
|---|---|---|---|
| Mode | `mode` | 0 Blur background / 1 Remove background | 0 |
| Quality | `quality` | 0 Fast (CPU) / 1 High Quality (GPU) | 0 |
| Aperture | `aperture` | index into f/1.2, 1.4, 1.8, 2, 2.8, 4, 5.6, 8, 11, 16 | 3 (f/2) |
| Bokeh highlights | `bokeh` | 0–100 % | 40 |
| Edge softness | `softness` | 0–100 % | 30 |
| Edge offset | `offset` | −10 … +10 | 0 |
| Stability | `stability` | 0–100 % | 50 |
| Show mask | `show_mask` | bool | false |
| Status | (read-only text) | e.g. "Fast (CPU) · 1.6 ms" or plain-English error + fallback | |

Aperture and Bokeh are shown only in Blur mode. HQ falls back to Fast automatically on any failure.

**Aperture mapping**: disc radius `r = K · (2.0 / N) · frame_height`, K = 0.03 (≈3% of height at f/2).

### 5.3 Per-frame pipeline

Graphics work in OBS's graphics thread (libobs `gs_*`, one `.effect` file). Detection on a worker thread.

1. Capture: `obs_source_process_filter_begin/end` into a full-res texrender.
2. Detector input: GPU downscale into the engine's input size (Fast 256×144; HQ 640×360 with `downsample_ratio` 0.5).
3. Readback: ring of 3 `gs_stagesurf`; map the one written 2 frames ago; copy into the worker's input slot.
   Revision: map the frame staged during the previous render (>= 1 video frame old, so no GPU stall) instead of
   waiting for the next camera frame. The cut-out is then one camera frame behind instead of 1-2, without delaying video.
   Latest frame wins; never a queue.
4. Worker thread: preprocess → ORT `Run` → postprocess to 8-bit mask → publish to a mailbox (mutex + sequence number).
5. Upload: graphics thread **try-locks** the mailbox; if newer, `gs_texture_set_image` into a dynamic mask texture.
6. Mask refine (mask resolution): temporal smoothing vs. previous refined mask (Stability; less smoothing where the mask
   changes a lot), edge offset.
   Revision: High Quality skips this smoothing (RVM is recurrent; smoothing on top left a ghost of the hair
   where the head had just been). Stability applies to Fast only.
7. Full-res alpha in composite: joint-bilateral upsample guided by source luma, then `smoothstep` feather (Softness).
8. Blur mode, lens blur at ¼ res (⅛ for large radii): weights `w = (1 − alpha) · (1 + gain · max(0, luma − 0.7)²)`,
   golden-angle (Vogel) spiral disc sampling with 24–96 taps, **normalized convolution** `Σ(c·w)/Σw` so person pixels
   never leak into the background.
9. Composite: Blur → `lerp(blur, src, alpha)`; Remove → `src.rgb` with `alpha`; Show mask → alpha as grey.
10. Runs once per video frame (keyed on `obs_get_video_frame_time()`); further `video_render` calls in the same frame
    draw the cached result.

**Detection rate** = camera frame rate: `filter_video` (async sources) marks a new camera frame; steps 2–4 run only
then. Non-async sources: capped at 30/s. Mask latency 1–3 frames, accepted.

### 5.4 Engines and runtime

- ONNX Runtime 1.24.4 with DirectML (`onnxruntime.dll`, `DirectML.dll`, `onnxruntime_providers_shared.dll` from the
  PyPI wheel `onnxruntime-directml==1.24.4`). C API only (`ORT_API_VERSION` 24 headers).
- Loaded lazily at first filter creation: preload `runtime\DirectML.dll` by full path (System32 has an older one), then
  `LoadLibraryExW(runtime\onnxruntime.dll, LOAD_WITH_ALTERED_SEARCH_PATH)`, `GetProcAddress("OrtGetApiBase")`. One
  shared `OrtEnv`, refcounted. Any failure → status message, video passes through unchanged, logged once.
- Fast: CPU EP, 1 intra-op / 1 inter-op thread. MediaPipe Selfie Segmentation (landscape): input `input_1:0`
  NHWC `[1,144,256,3]` float RGB in [0,1]; output `segment:0` `[1,144,256,2]` logits, person = `sigmoid(c1 − c0)`.
- High Quality: DirectML EP (`OrtSessionOptionsAppendExecutionProvider_DML`, device 0), memory pattern off, sequential
  execution. RVM MobileNetV3 fp16: inputs `src` NCHW fp16 [0,1], `r1i..r4i` fp16 (start as zeros `[1,1,1,1]`),
  `downsample_ratio` float `[1]`; outputs `pha` (alpha) and `r1o..r4o` fed back next frame. States reset on resolution
  change, engine switch, re-enable. On any DirectML failure: switch to Fast, status "High Quality unavailable (reason) —
  using Fast", never retry in a loop.

### 5.5 Crash-safety rules

- Graphics thread never blocks on the worker or ORT.
- `obs_source_skip_video_filter` only when the target is null / size 0 / filter can't run, never after a partial begin.
- Size changes reallocate textures; 0×0 sources are skipped.
- Destroy: signal worker → join → release session → free graphics resources inside `obs_enter_graphics()`.
- Missing/corrupt models or effect → status message + pass-through.

### 5.6 Build

Cross-compiled for `x86_64-windows-gnu` with `zig cc`, plain C11. Only C ABI crosses into MSVC-built OBS; memory handed
to OBS uses `bmalloc`. libobs headers from obs-studio tag 32.2.2; `obs.dll` import library from a `.def` of its exports.
No obs-frontend-api, no Qt. The output DLL may import only `obs.dll`, `KERNEL32.dll` and UCRT `api-ms-win-crt-*`.

## 6. Verification

- Workspace: run both models on test images and compare C pre/postprocessing with a Python reference; numpy reference of
  the lens blur to check the look and the no-halo property; native stress tests of the mailbox/worker.
- On Windows: OBS log shows module loaded, effect compiled, runtime loaded, engine chosen, no errors. Visual checks at
  f/1.2, f/2, f/8, both modes, both engines, one and two people. Stress: add/remove filter 10×, rapid Fast↔HQ and
  Blur↔Remove switching, scene switches, second canvas, unplug/replug camera, close OBS with the filter running.

## 7. Performance budgets (reference setup)

| | CPU (whole CPU) | GPU per frame |
|---|---|---|
| Fast | ≤ 3% | ≤ 1.0 ms all passes |
| High Quality | ≤ 3% | ≤ 4 ms inference + ≤ 1 ms passes |

## 8. Left to the builder

Shader specifics, tap counts and thresholds, K and highlight curve tuning, mask refine filter details, code structure,
log wording.

## 9. Addendum (2026-11-27): depth-aware blur

**Why:** on the first on-PC test the Fast mask kept the chair behind the user sharp. The user asked for depth-based
blur instead of pure masking.

**Decision (user):** *Depth + edge mask.* Depth sets how blurry each part of the picture is; the person cutout only keeps
the subject's own outline crisp. A chair directly behind the shoulders still ends up only slightly soft (as with a real
lens); the user accepted this.

**Approaches considered:** depth + edge mask (chosen); depth only (soft subject edges); no depth (High Quality already
drops the chair from the cutout, but the falloff stays flat).

**Design:**
- Model: TCMonoDepth small net (`tcmonodepth_tcsmallnet_192x320.onnx`, MIT, 0.8 MB, temporally consistent), input NCHW
  float RGB in [0, 255] at 320×192, output relative inverse depth `[1,1,192,320]` (larger = nearer). Runs in the same
  worker after the person model, on the same device (CPU for Fast, DirectML for High Quality).
- Worker: resizes the detector frame to 320×192 on the CPU, runs depth, normalizes with a temporally smoothed min/max
  range, computes the focus depth = mean depth under the person mask (smoothed over time), publishes depth + focus
  next to the mask. If the depth model fails, depth is switched off with a status note; the flat blur continues.
- Shader: a `Sharpness` pass at mask resolution outputs R = person alpha gated by depth (pixels clearly *behind* the
  focus plane are dropped from the person, hands in front are kept) and G = 1 − circle-of-confusion from
  |depth − focus| (dead zone 0.05, full blur at 0.40). Lens blur weights samples by 1 − max(R, G). Composite blends
  sharp → medium blur (R/3) → full blur (R) by 1 − max(feathered R, G). Remove mode uses R.
- Setting: **Depth-aware blur** (`depth`, default on). Off = the previous flat blur.

**Revision after on-PC test (hair):** curly hair was being cut. Two causes, both measured on the user's frame:
(1) the composite feathered the High Quality *matte* into hard in/out (5% of hair pixels lost) — High Quality now
uses its alpha as is, Fast keeps the feather; (2) the depth gate (0.15–0.30 behind) cut hair edges that the coarse depth
map places ~0.3 behind the face (12.6% of hair pixels) — the gate now applies to Fast only and starts at 0.35 behind.
