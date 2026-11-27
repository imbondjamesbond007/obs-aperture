# Aperture for OBS Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Build `obs-aperture.dll`, an OBS 32.x Windows filter that blurs (f-stop lens blur) or removes the background behind people, using a Fast CPU engine or a High Quality GPU engine.

**Architecture:** Plain C11 plugin cross-compiled with `zig cc`. Worker thread runs ONNX Runtime (loaded dynamically) on a small downscaled frame; graphics thread does readback, mask refine, Vogel-spiral lens blur and compositing in one `.effect` file and never blocks. Pure logic (aperture math, pre/post-processing, mailbox, engine, worker) is built and tested natively on Linux; only the OBS glue is Windows-only.

**Tech Stack:** C11, libobs 32.2.2 headers, ONNX Runtime 1.24.4 C API (DirectML build on Windows, Linux `libonnxruntime.so` from the `onnxruntime` wheel for tests), zig 0.17 (`python3 -m ziglang`), Python 3 + numpy/onnxruntime/scikit-image for reference tests.

**Spec:** `docs/superpowers/specs/2026-11-27-obs-aperture-design.md`

## Global Constraints

- Module `obs-aperture`, filter id `aperture_filter`, display name `Aperture`.
- Target OBS 32.2.2 x64 Windows; DLL imports only `obs.dll`, `KERNEL32.dll`, `api-ms-win-crt-*.dll`.
- ONNX Runtime C API `ORT_API_VERSION` 24; runtime DLLs from PyPI `onnxruntime-directml==1.24.4`.
- f-stops: 1.2, 1.4, 1.8, 2, 2.8, 4, 5.6, 8, 11, 16; default index 3; `r = 0.03 · (2.0/N) · frame_h`.
- Fast input 256×144 NHWC float RGB [0,1], output logits `[1,144,256,2]`, person = `sigmoid(c1 − c0)`.
- HQ input 640×360 NCHW fp16 [0,1], `downsample_ratio` 0.5, recurrent states start `[1,1,1,1]` zeros.
- Property keys/defaults: `mode` 0, `quality` 0, `aperture` 3, `bokeh` 40, `softness` 30, `offset` 0 (−10…10), `stability` 50, `show_mask` false.
- Graphics thread never blocks on worker/ORT; any engine/runtime/effect failure ⇒ pass-through + status text, never a crash.
- Large binaries (ONNX models, ORT/DirectML DLLs) are not committed; `tools/fetch-deps.sh` fetches them.
- License GPL-3.0-or-later.

## Review Focus

- Camera source 0×0 / not started / unplugged mid-stream ⇒ filter passes through, no texture creation with zero size (Task 8 `video_render` guard + Task 9 on-PC unplug check).
- Source rendered several times per frame (second canvas) ⇒ detection and passes run once, later calls draw the cache (Task 8 render-cache step + Task 9 check).
- High Quality engine failing during `Run` (DirectML device removed) ⇒ automatic switch to Fast with status text, no retry loop (Task 6 `test_worker_hq_failure_falls_back`).
- Filter destroyed while inference is in flight ⇒ worker joins cleanly, no use-after-free (Task 6 `test_worker_destroy_during_run`).
- Missing model / runtime / effect file ⇒ status message and pass-through (Task 5 `test_engine_missing_model`, Task 8 effect-null guard).

---

### Task 1: Repo scaffold, dependency fetch, cross-build of a minimal module

**Files:**
- Create: `tools/fetch-deps.sh`, `tools/obs-32.2.2.def`, `tools/check-dll.sh`, `build.sh`, `src/plugin-main.c`, `src/compat/obsconfig.h`, `.gitignore`, `LICENSE`, `README.md`

**Interfaces:**
- Produces: `./build.sh` → `build/obs-aperture.dll`; `./build.sh native` → `build/native/` test binaries; deps in `deps/` (`deps/obs-studio/libobs`, `deps/ort/include`, `deps/ort/win64/*.dll`, `deps/ort/linux/libonnxruntime.so*`, `deps/models/*`).

- [ ] **Step 1:** `tools/fetch-deps.sh`: shallow-clone obs-studio tag `32.2.2` into `deps/obs-studio`; extract `Library/include/onnxruntime/core/session/*.h` from conda-forge `win-64/onnxruntime-cpp-1.24.4-h50ebc8d_0_cpu.conda` into `deps/ort/include`; extract `onnxruntime/capi/{onnxruntime,DirectML,onnxruntime_providers_shared}.dll` from `pip download onnxruntime-directml==1.24.4 --platform win_amd64 --python-version 3.12`; copy Linux `libonnxruntime.so.*` from the installed `onnxruntime` wheel. Models are copied from a directory given as `$1` (they are fetched from GitHub releases separately; README documents the URLs).
- [ ] **Step 2:** Commit `tools/obs-32.2.2.def` (all 1784 export names of obs.dll 32.2.2, `LIBRARY obs.dll`).
- [ ] **Step 3:** `src/plugin-main.c` with `OBS_DECLARE_MODULE()`, `OBS_MODULE_USE_DEFAULT_LOCALE("obs-aperture","en-US")`, `obs_module_load` logging `[obs-aperture] loaded version %s`.
- [ ] **Step 4:** `build.sh`: `zig dlltool -d tools/obs-32.2.2.def -l build/libobs.a -m i386:x86-64`, then `zig cc -target x86_64-windows-gnu -O2 -shared -std=c11 -Wall -Wextra -Werror` with `-Ideps/obs-studio/libobs -Isrc/compat -Ideps/ort/include`.
- [ ] **Step 5:** `tools/check-dll.sh build/obs-aperture.dll`: fails if `objdump -p` lists any DLL other than `obs.dll`, `KERNEL32.dll`, `api-ms-win-crt-*`, or if `obs_module_load` is not exported.
- [ ] **Step 6:** Run `./tools/fetch-deps.sh <models-dir> && ./build.sh && ./tools/check-dll.sh build/obs-aperture.dll` — expected `OK`.
- [ ] **Step 7:** Commit.

### Task 2: Aperture math

**Files:** Create `src/aperture.h`, `src/aperture.c`; Test `tests/test_aperture.c`

**Interfaces:**
- Produces: `int ap_fstop_count(void)` (=10); `float ap_fstop(int index)` (clamped); `float ap_blur_radius_px(float fstop, uint32_t frame_h)`; `int ap_blur_downscale(float radius_full_px)` (4, or 8 when `radius_full_px / 4 > 48`); `int ap_tap_count(float radius_work_px)` (`clamp(round(radius_work_px * 2), 24, 96)`).

- [ ] **Step 1: Write failing tests** `test_fstops` (count 10, `ap_fstop(0)==1.2f`, `ap_fstop(3)==2.0f`, `ap_fstop(9)==16.0f`, `ap_fstop(-1)==1.2f`, `ap_fstop(99)==16.0f`); `test_radius` (`ap_blur_radius_px(2.0f,2160)` ≈ 64.8, `(1.2f,2160)` ≈ 108.0, `(16.0f,2160)` ≈ 8.1, within 0.05); `test_downscale` (`ap_blur_downscale(64.8f)==4`, `ap_blur_downscale(200.0f)==8`); `test_taps` (`ap_tap_count(2.0f)==24`, `ap_tap_count(20.0f)==40`, `ap_tap_count(100.0f)==96`).
- [ ] **Step 2:** `./build.sh native && build/native/test_aperture` — expected FAIL (link error).
- [ ] **Step 3:** Implement in `src/aperture.c`.
- [ ] **Step 4:** Run — expected `test_aperture: all passed`.
- [ ] **Step 5:** Commit.

### Task 3: Pre/post-processing and half floats

**Files:** Create `src/prepost.h`, `src/prepost.c`; Test `tests/test_prepost.c`

**Interfaces:**
- Produces: `uint16_t pp_f32_to_f16(float)`; `float pp_f16_to_f32(uint16_t)`; `void pp_rgba_to_nhwc_f32(const uint8_t *rgba, uint32_t stride, uint32_t w, uint32_t h, float *out)`; `void pp_rgba_to_nchw_f16(const uint8_t *rgba, uint32_t stride, uint32_t w, uint32_t h, uint16_t *out)`; `void pp_logits2_to_mask(const float *logits, uint32_t n, uint8_t *mask)`; `void pp_f16_to_mask(const uint16_t *pha, uint32_t n, uint8_t *mask)`.

- [ ] **Step 1: Write failing tests**: `test_half_roundtrip` (0, 1, 0.5, −2, 65504 exact; 0.1 within 1e-3); `test_nhwc` (2×1 image RGBA `{255,0,0,255, 0,128,255,255}` with stride 8 ⇒ `{1,0,0, 0,0.50196,1}`); `test_nchw_f16` (same image ⇒ planes R `{1,0}`, G `{0,0.502}`, B `{0,1}`); `test_logits` (`{-10,10}`⇒255, `{10,-10}`⇒0, `{0,0}`⇒128 ±1); `test_f16_mask` (f16 of 0, 0.5, 1, 1.5, −0.2 ⇒ 0, 128±1, 255, 255, 0).
- [ ] **Step 2:** Run — FAIL.
- [ ] **Step 3:** Implement (rgba input is OBS `GS_RGBA` byte order R,G,B,A).
- [ ] **Step 4:** Run — PASS.
- [ ] **Step 5:** Commit.

### Task 4: Platform threading shim and mailboxes

**Files:** Create `src/plat.h` (Win32 SRWLOCK/CONDITION_VARIABLE/CreateThread; pthreads elsewhere), `src/mailbox.h`, `src/mailbox.c`; Test `tests/test_mailbox.c`

**Interfaces:**
- Produces:
  - `struct ap_frame { uint8_t *rgba; uint32_t w, h, stride; uint64_t ts; };`
  - `struct ap_frame_slot` with `void fs_init(struct ap_frame_slot*)`, `void fs_free(...)`, `void fs_put(struct ap_frame_slot*, const uint8_t *rgba, uint32_t w, uint32_t h, uint32_t stride, uint64_t ts)` (copies; overwrites any pending frame), `bool fs_take(struct ap_frame_slot*, struct ap_frame *out, uint32_t timeout_ms)` (blocks up to timeout; false on timeout or stop; `out->rgba` owned by the slot until next take), `void fs_stop(struct ap_frame_slot*)`.
  - `struct ap_mask_box` with `mb_init/mb_free`, `void mb_publish(struct ap_mask_box*, const uint8_t *mask, uint32_t w, uint32_t h)`, `bool mb_try_fetch(struct ap_mask_box*, uint64_t *seq_inout, uint8_t *dst, uint32_t cap, uint32_t *w, uint32_t *h)` (never blocks: try-lock; true only if a newer mask was copied).

- [ ] **Step 1: Write failing tests**: `test_latest_wins` (put ts 1,2,3 then take ⇒ ts 3, second take times out in 10 ms); `test_stop_unblocks` (thread blocked in `fs_take(…, 5000)` returns false within 100 ms of `fs_stop`); `test_mask_seq` (publish twice; fetch with seq 0 ⇒ true and seq 2; fetch again ⇒ false); `test_try_fetch_never_blocks` (holding the box lock from another thread, `mb_try_fetch` returns false in <1 ms); `test_stress` (producer 10 000 puts, consumer takes until stop; no crash, last ts taken equals last put).
- [ ] **Step 2:** Run — FAIL.
- [ ] **Step 3:** Implement.
- [ ] **Step 4:** Run under `-fsanitize=thread` native build — PASS, no reports.
- [ ] **Step 5:** Commit.

### Task 5: ONNX Runtime engine

**Files:** Create `src/engine.h`, `src/engine.c`; Test `tests/test_engine.c`, `tests/data/astronaut.rgba` (+ generator `tests/gen_testdata.py`, scikit-image `data.astronaut()` resized to 256×144 and 640×360)

**Interfaces:**
- Consumes: Task 3 `pp_*`.
- Produces: `enum ap_engine_kind { AP_ENGINE_FAST = 0, AP_ENGINE_HQ = 1 };`; `bool eng_runtime_load(const char *runtime_dir, char *err, size_t errlen)` (Windows: preload DirectML.dll then onnxruntime.dll by full path; Linux: `dlopen` `libonnxruntime.so*` in `runtime_dir`; idempotent, refcounted); `void eng_runtime_release(void)`; `void eng_input_size(enum ap_engine_kind, uint32_t *w, uint32_t *h)` (256×144 / 640×360); `struct ap_engine *eng_create(enum ap_engine_kind, const char *model_path, bool use_gpu, char *err, size_t errlen)` (HQ+`use_gpu` ⇒ DirectML via `GetProcAddress("OrtSessionOptionsAppendExecutionProvider_DML")`; HQ without GPU uses the fp32 model on CPU, test-only); `bool eng_run(struct ap_engine*, const uint8_t *rgba, uint32_t stride, uint8_t *mask_out, char *err, size_t errlen)` (input is exactly `eng_input_size`; mask is the same size); `void eng_reset_state(struct ap_engine*)`; `void eng_destroy(struct ap_engine*)`.

- [ ] **Step 1: Write failing tests**: `test_engine_fast_astronaut` (mask at face center (128,50) > 200; top-left (5,5) < 50); `test_engine_hq_cpu_astronaut` (fp32 RVM on CPU, run 3 frames; same thresholds at 640×360 coordinates (320,125) and (10,10)); `test_engine_hq_state_reset` (after `eng_reset_state`, run still succeeds); `test_engine_missing_model` (`eng_create` with a nonexistent path returns NULL and `err` contains the path); `test_runtime_missing` (`eng_runtime_load("/nonexistent")` false with readable `err`).
- [ ] **Step 2:** Run — FAIL.
- [ ] **Step 3:** Implement with `OrtGetApiBase()->GetApi(24)`; every `OrtStatus*` converted to `err` and released.
- [ ] **Step 4:** Compare C mask with Python reference (`tests/ref_engine.py` writes `build/ref_fast.u8`); max abs diff ≤ 2 — PASS.
- [ ] **Step 5:** Commit.

### Task 6: Worker thread with fallback

**Files:** Create `src/worker.h`, `src/worker.c`; Test `tests/test_worker.c`

**Interfaces:**
- Consumes: Task 4 slot/box, Task 5 engine.
- Produces: `struct ap_worker_cfg { enum ap_engine_kind kind; const char *data_dir; bool use_gpu; };`; `struct ap_worker *wk_start(const struct ap_worker_cfg*)` (creates engine on the worker thread; on HQ creation failure falls back to Fast); `void wk_submit(struct ap_worker*, const uint8_t *rgba, uint32_t w, uint32_t h, uint32_t stride, uint64_t ts)`; `bool wk_fetch_mask(struct ap_worker*, uint64_t *seq, uint8_t *dst, uint32_t cap, uint32_t *w, uint32_t *h)`; `enum ap_engine_kind wk_active_kind(struct ap_worker*)`; `void wk_status(struct ap_worker*, char *buf, size_t len)` (`"Fast (CPU) · 1.6 ms"`, `"High Quality (GPU) · 3.1 ms"`, or `"High Quality unavailable (<reason>) — using Fast"`, or `"Error: <reason>"`); `void wk_stop(struct ap_worker*)` (joins, frees). Test hook: env var `APERTURE_TEST_FAIL_HQ_AFTER=<n>` makes HQ `eng_run` fail after n runs.

- [ ] **Step 1: Write failing tests**: `test_worker_fast_roundtrip` (submit astronaut, mask arrives within 500 ms, status starts with `Fast`); `test_worker_hq_failure_falls_back` (HQ on CPU with fail-after 2; after 5 submits `wk_active_kind == AP_ENGINE_FAST` and status contains `using Fast`; masks keep arriving); `test_worker_destroy_during_run` (submit then immediately `wk_stop`, 200 iterations, no crash/leak under ASan); `test_worker_bad_model_dir` (status starts with `Error:`, `wk_submit` is harmless).
- [ ] **Step 2:** Run — FAIL.
- [ ] **Step 3:** Implement; worker owns engine lifetime; timings averaged over last 30 runs.
- [ ] **Step 4:** Run with ASan and TSan — PASS.
- [ ] **Step 5:** Commit.

### Task 7: Lens blur and compositing shaders + numpy reference

**Files:** Create `data/effects/aperture.effect`, `tests/ref_lens.py`

**Interfaces:**
- Produces techniques and uniforms used by Task 8:
  - `Downscale`: `image`, `texel` (float2) — 2×2 box average.
  - `MaskRefine`: `mask_new`, `mask_prev`, `stability` (0–1), `offset` (−1…1 mapped to threshold shift ±0.15) → refined mask.
  - `LensBlur`: `image` (¼ or ⅛ res colour), `mask` (refined), `radius` (px at working res), `taps` (int), `highlight` (0–1), `texel` → normalized background blur.
  - `Composite`: `image` (full res), `blurred`, `mask`, `mask_texel`, `softness` (0–1), `mode` (0 blur, 1 remove, 2 show mask).

- [ ] **Step 1: Write failing reference test** `tests/ref_lens.py`: implements the same Vogel spiral normalized blur and composite in numpy; on a synthetic image (red person disk on a white-and-black striped background with a few bright dots) asserts (a) **no halo**: mean red in a ring 3–12 px outside the disk after blur < 0.05; (b) **bokeh**: a single bright dot becomes a disc whose radius is within 15% of the requested radius; (c) composite with alpha=1 inside the disk equals the source there.
- [ ] **Step 2:** Run `python3 tests/ref_lens.py` — FAIL (not implemented).
- [ ] **Step 3:** Implement the numpy reference, then port each technique to HLSL in `aperture.effect` (OBS effect syntax: `uniform float4x4 ViewProj; uniform texture2d image; sampler_state …`, `technique Draw`-style blocks named as above).
- [ ] **Step 4:** Run reference — PASS; write `build/ref_*.png` previews for eyeballing.
- [ ] **Step 5:** Commit.

### Task 8: OBS filter

**Files:** Create `src/aperture-filter.c`, `src/aperture-filter.h`, `data/locale/en-US.ini`; Modify `src/plugin-main.c` (register `aperture_filter`)

**Interfaces:**
- Consumes: Tasks 2, 6, 7.
- Produces: `extern struct obs_source_info aperture_filter_info;` with `id "aperture_filter"`, `type OBS_SOURCE_TYPE_FILTER`, `output_flags OBS_SOURCE_VIDEO`, callbacks `get_name`, `create`, `destroy`, `update`, `get_defaults`, `get_properties`, `video_tick`, `video_render`, `filter_video`.

- [ ] **Step 1:** Properties/defaults exactly as Global Constraints; `aperture` is an int slider 0–9 whose label shows `f/N` (via `obs_property_int_set_suffix` is not enough: use a list `OBS_COMBO_FORMAT_INT` with items `"f/1.2"`…`"f/16"`); `mode` change toggles visibility of `aperture`/`bokeh` via `obs_property_set_modified_callback`; status is an `OBS_TEXT_INFO` property refreshed on `get_properties`.
- [ ] **Step 2:** `create`: resolve `obs_module_file("")` data dir; `eng_runtime_load(<data>/runtime)`; load effect with `gs_effect_create_from_file` inside `obs_enter_graphics`; on any failure keep `ok=false` and the reason for status. `update` restarts the worker when `quality` changes (stop old, start new).
- [ ] **Step 3:** `filter_video`: set `new_frame = true` (atomic), return frame unchanged.
- [ ] **Step 4:** `video_render`: guards (target null, width/height 0, `!ok`) ⇒ `obs_source_skip_video_filter` before any begin. If `obs_get_video_frame_time()` equals the cached frame time, draw cached texture and return. Otherwise: process_filter into full-res texrender; if `new_frame` (or non-async and ≥33 ms since last), Downscale to `eng_input_size` and `gs_stage_texture` into ring slot `i % 3`, map slot `(i+1) % 3` (written 2 frames ago) and `wk_submit`; `wk_fetch_mask` into a CPU buffer and `gs_texture_set_image` into a dynamic `GS_R8` texture; MaskRefine ping-pong; LensBlur at `ap_blur_downscale` res with `ap_blur_radius_px`/`ap_tap_count`; Composite into the cache texrender; draw it.
- [ ] **Step 5:** Reallocate all textures and `eng_reset_state` (via worker restart) when source size changes.
- [ ] **Step 6:** `destroy`: `wk_stop`, then free textures/effect inside `obs_enter_graphics`, then `eng_runtime_release`.
- [ ] **Step 7:** `./build.sh && ./tools/check-dll.sh build/obs-aperture.dll` — OK; `objdump -p` exports `obs_module_load`.
- [ ] **Step 8:** Commit.

### Task 9: Package, install, verify on Windows

**Files:** Create `tools/package.sh`, `THIRD_PARTY_NOTICES.md`; Modify `README.md`

**Interfaces:**
- Produces: `dist/obs-aperture-0.1.0-windows-x64/` mirroring the OBS install layout (spec §5.1), and a zip of it.

- [ ] **Step 1:** `tools/package.sh` assembles the layout, licenses (plugin GPL-3.0, ORT MIT, DirectML redistributable license text from the wheel, MediaPipe Apache-2.0 `.license`, RVM GPL-3.0) and zips it.
- [ ] **Step 2:** Install with OBS closed; verify every file name and size on the target machine.
- [ ] **Step 3:** Start OBS; the log must contain `[obs-aperture] loaded version 0.1.0` and no `[obs-aperture]` error lines; add Aperture to the webcam; status shows `Fast (CPU) · <ms>`.
- [ ] **Step 4:** Visual checks per spec §6; switch to High Quality; status shows `High Quality (GPU) · <ms>` or a fallback message.
- [ ] **Step 5:** Stress checklist per spec §6 (including unplug/replug and second canvas). Zero crashes; budgets per spec §7 from the status line.
- [ ] **Step 6:** Commit, tag `v0.1.0`, push.

---

## Addendum: depth-aware blur (spec §9)

### Task 10: Depth pre/post-processing and focus

**Files:** Modify `src/prepost.h`, `src/prepost.c`; Test `tests/test_prepost.c`

**Interfaces:**
- Produces: `void pp_resize_rgba_bilinear(const uint8_t *src, uint32_t sw, uint32_t sh, uint32_t sstride, uint8_t *dst, uint32_t dw, uint32_t dh)` (dst stride dw*4); `void pp_rgba_to_nchw_f32_255(const uint8_t *rgba, uint32_t stride, uint32_t w, uint32_t h, float *out)`; `void pp_minmax(const float *v, uint32_t n, float *lo, float *hi)`; `void pp_depth_to_u8(const float *v, uint32_t n, float lo, float hi, uint8_t *out)`; `float pp_focus_depth(const uint8_t *depth, uint32_t dw, uint32_t dh, const uint8_t *mask, uint32_t mw, uint32_t mh, float fallback)` (mean depth/255 where the mask, sampled nearest at the depth pixel's position, is ≥ 128; fallback if none).

- [ ] Tests: `test_resize` (2×2 → 1×1 averages; 1×1 → 2×2 copies; same size identity), `test_nchw_255` (red pixel → 255 in R plane), `test_depth_u8` (lo..hi maps to 0..255, clamped), `test_focus` (left half mask on, depth 200 there and 50 elsewhere → 200/255; empty mask → fallback).

### Task 11: Depth engine and worker integration

**Files:** Modify `src/engine.h`, `src/engine.c`, `src/worker.h`, `src/worker.c`; Test `tests/test_engine.c`, `tests/test_worker.c`

**Interfaces:**
- Produces: `AP_ENGINE_DEPTH = 2` (`eng_input_size` 320×192, model `tcmonodepth_tcsmallnet_192x320.onnx`, raw float output via `bool eng_run_depth(struct ap_engine*, const uint8_t *rgba, uint32_t stride, float *depth_out, char *err, size_t)`); `struct ap_worker_cfg` gains `bool depth`; `bool wk_fetch_depth(struct ap_worker*, uint64_t *seq, uint8_t *dst, uint32_t cap, uint32_t *w, uint32_t *h, float *focus)`; mailbox gains `float aux` via `mb_publish_aux` / `mb_try_fetch_aux`.

- [ ] Tests: `test_engine_depth_astronaut` (mean depth inside the reference person mask > mean outside + 0.1); `test_worker_depth_published` (depth 320×192 and a focus in (0,1] arrive after a submit); `test_worker_depth_bad_model_keeps_mask` (missing depth model: masks still arrive, status contains `depth off`); `test_worker_depth_disabled` (cfg.depth false → no depth ever published).

### Task 12: Depth shaders and filter wiring

**Files:** Modify `data/effects/aperture.effect`, `tests/ref_lens.py`, `src/aperture-filter.c`, `data/locale/en-US.ini`

- [ ] Reference tests (numpy) for `sharpness()` and the depth composite: in-mask at focus → sharp; in-mask but 0.4 behind focus → not person; wall 0.6 behind → fully blurred; object 0.1 behind → partly blurred (0.05 < b < 0.6); hand 0.3 in front inside mask → kept sharp.
- [ ] Port to HLSL (`Sharpness` technique; LensBlur uses `max(mask.r, mask.g)`; Composite gains `blurred_mid`, `depth_on`).
- [ ] Filter: `depth` setting (default true, restarts the worker), depth texture upload, Sharpness pass, medium blur pass, composite uniforms. Build + import check.
