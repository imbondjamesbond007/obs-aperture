/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Person detection with ONNX Runtime (loaded at runtime, C API only). */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum ap_engine_kind {
	AP_ENGINE_FAST = 0, /* MediaPipe Selfie Segmentation, CPU */
	AP_ENGINE_HQ = 1,   /* Robust Video Matting, DirectML GPU */
	AP_ENGINE_DEPTH = 2 /* TCMonoDepth small, relative inverse depth (larger = nearer) */
};

/* Loads ONNX Runtime from runtime_dir (Windows: DirectML.dll + onnxruntime.dll; elsewhere libonnxruntime.so).
 * Refcounted; every successful call needs a matching eng_runtime_release(). */
bool eng_runtime_load(const char *runtime_dir, char *err, size_t errlen);
void eng_runtime_release(void);

/* Exact input (and output) size for an engine: Fast 256x144, HQ 640x360, Depth 320x192. */
void eng_input_size(enum ap_engine_kind kind, uint32_t *w, uint32_t *h);

struct ap_engine;
/* use_gpu: HQ only, appends the DirectML execution provider (Windows). Returns NULL with err set on failure. */
struct ap_engine *eng_create(enum ap_engine_kind kind, const char *model_path, bool use_gpu, char *err, size_t errlen);
/* rgba is exactly eng_input_size() pixels; mask_out receives w*h bytes (0 background .. 255 person). */
bool eng_run(struct ap_engine *e, const uint8_t *rgba, uint32_t stride, uint8_t *mask_out, char *err, size_t errlen);
/* Depth engine: rgba is exactly 320x192; depth_out receives 320*192 raw (unnormalised) values. */
bool eng_run_depth(struct ap_engine *e, const uint8_t *rgba, uint32_t stride, float *depth_out, char *err,
		   size_t errlen);
/* HQ: forget the recurrent state (new scene/resolution). Fast: no-op. */
void eng_reset_state(struct ap_engine *e);
void eng_destroy(struct ap_engine *e);
