/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "engine.h"
#include "plat.h"
#include "prepost.h"
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wmacro-redefined" /* ORT redefines SAL macros that MinGW's sal.h has */
#endif
#include <onnxruntime_c_api.h>
#if defined(__clang__)
#pragma clang diagnostic pop
#endif
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef _WIN32
#include <dlfcn.h>
#endif

#define AP_ORT_API_VERSION 24

/* ---------------------------------------------------------------- errors */

static void set_err(char *err, size_t len, const char *fmt, ...)
{
	if (!err || !len)
		return;
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(err, len, fmt, ap);
	va_end(ap);
}

/* ---------------------------------------------------------------- runtime */

typedef OrtStatus *(ORT_API_CALL *dml_append_fn)(OrtSessionOptions *options, int device_id);

static struct {
	plat_mutex_t lock;
	int refs;
	const OrtApi *api;
	OrtEnv *env;
	dml_append_fn dml_append;
#ifdef _WIN32
	HMODULE dml_module, ort_module;
#else
	void *ort_module;
#endif
} g_rt = {.lock = PLAT_MUTEX_STATIC_INIT};

#ifdef _WIN32
static wchar_t *utf8_to_wide(const char *s)
{
	int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
	if (n <= 0)
		return NULL;
	wchar_t *w = malloc((size_t)n * sizeof(wchar_t));
	if (w)
		MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
	return w;
}

static HMODULE load_dll(const char *dir, const char *name, char *err, size_t errlen)
{
	char path[1024];
	snprintf(path, sizeof(path), "%s\\%s", dir, name);
	wchar_t *wpath = utf8_to_wide(path);
	HMODULE h = wpath ? LoadLibraryExW(wpath, NULL, LOAD_WITH_ALTERED_SEARCH_PATH) : NULL;
	free(wpath);
	if (!h)
		set_err(err, errlen, "could not load %s (Windows error %lu)", path, (unsigned long)GetLastError());
	return h;
}
#endif

static void runtime_unload_locked(void)
{
	if (g_rt.env && g_rt.api)
		g_rt.api->ReleaseEnv(g_rt.env);
	g_rt.env = NULL;
	g_rt.api = NULL;
	g_rt.dml_append = NULL;
#ifdef _WIN32
	if (g_rt.ort_module)
		FreeLibrary(g_rt.ort_module);
	if (g_rt.dml_module)
		FreeLibrary(g_rt.dml_module);
	g_rt.dml_module = NULL;
#else
	if (g_rt.ort_module)
		dlclose(g_rt.ort_module);
#endif
	g_rt.ort_module = NULL;
}

bool eng_runtime_load(const char *runtime_dir, char *err, size_t errlen)
{
	bool ok = false;
	plat_mutex_lock(&g_rt.lock);
	if (g_rt.refs > 0) {
		g_rt.refs++;
		plat_mutex_unlock(&g_rt.lock);
		return true;
	}

	const OrtApiBase *(ORT_API_CALL * get_base)(void) = NULL;
#ifdef _WIN32
	/* DirectML first, by full path: System32 has an older DirectML.dll that ORT must not pick up. */
	g_rt.dml_module = load_dll(runtime_dir, "DirectML.dll", err, errlen);
	if (!g_rt.dml_module)
		goto out;
	g_rt.ort_module = load_dll(runtime_dir, "onnxruntime.dll", err, errlen);
	if (!g_rt.ort_module)
		goto out;
	get_base = (const OrtApiBase *(ORT_API_CALL *)(void))(void *)GetProcAddress(g_rt.ort_module, "OrtGetApiBase");
	g_rt.dml_append = (dml_append_fn)(void *)GetProcAddress(g_rt.ort_module,
								 "OrtSessionOptionsAppendExecutionProvider_DML");
#else
	char path[1024];
	snprintf(path, sizeof(path), "%s/libonnxruntime.so", runtime_dir);
	g_rt.ort_module = dlopen(path, RTLD_NOW | RTLD_LOCAL);
	if (!g_rt.ort_module) {
		set_err(err, errlen, "could not load %s: %s", path, dlerror());
		goto out;
	}
	*(void **)&get_base = dlsym(g_rt.ort_module, "OrtGetApiBase");
#endif
	if (!get_base) {
		set_err(err, errlen, "OrtGetApiBase not found in ONNX Runtime from %s", runtime_dir);
		goto out;
	}
	g_rt.api = get_base()->GetApi(AP_ORT_API_VERSION);
	if (!g_rt.api) {
		set_err(err, errlen, "ONNX Runtime in %s is too old (needs API %d)", runtime_dir, AP_ORT_API_VERSION);
		goto out;
	}
	OrtStatus *st = g_rt.api->CreateEnv(ORT_LOGGING_LEVEL_WARNING, "obs-aperture", &g_rt.env);
	if (st) {
		set_err(err, errlen, "CreateEnv failed: %s", g_rt.api->GetErrorMessage(st));
		g_rt.api->ReleaseStatus(st);
		g_rt.env = NULL;
		goto out;
	}
	g_rt.refs = 1;
	ok = true;
out:
	if (!ok)
		runtime_unload_locked();
	plat_mutex_unlock(&g_rt.lock);
	return ok;
}

void eng_runtime_release(void)
{
	plat_mutex_lock(&g_rt.lock);
	if (g_rt.refs > 0 && --g_rt.refs == 0)
		runtime_unload_locked();
	plat_mutex_unlock(&g_rt.lock);
}

/* ---------------------------------------------------------------- engine */

#define HQ_STATES 4
static const char *const k_fast_in[] = {"input_1:0"};
static const char *const k_fast_out[] = {"segment:0"};
static const char *const k_hq_in[] = {"src", "r1i", "r2i", "r3i", "r4i", "downsample_ratio"};
static const char *const k_hq_out[] = {"pha", "r1o", "r2o", "r3o", "r4o"};
static const char *const k_depth_in[] = {"input"};
static const char *const k_depth_out[] = {"output"};
static const float k_hq_ratio = 0.5f;
static const uint16_t k_zero16[4];
static const float k_zero32[4];

struct ap_engine {
	enum ap_engine_kind kind;
	const OrtApi *api;
	OrtSession *session;
	OrtMemoryInfo *mem;
	uint32_t w, h;
	bool fp16;             /* HQ: model takes float16 tensors */
	void *in_buf;          /* preprocessed input */
	size_t in_bytes;
	OrtValue *in_value;    /* wraps in_buf */
	OrtValue *ratio_value; /* HQ downsample_ratio */
	float ratio;
	OrtValue *state[HQ_STATES];
	bool state_owned[HQ_STATES]; /* false: wraps the static zero buffer */
};

void eng_input_size(enum ap_engine_kind kind, uint32_t *w, uint32_t *h)
{
	if (kind == AP_ENGINE_HQ) {
		*w = 640;
		*h = 360;
	} else if (kind == AP_ENGINE_DEPTH) {
		*w = 320;
		*h = 192;
	} else {
		*w = 256;
		*h = 144;
	}
}

static bool ort_ok(const OrtApi *api, OrtStatus *st, const char *what, char *err, size_t errlen)
{
	if (!st)
		return true;
	set_err(err, errlen, "%s: %s", what, api->GetErrorMessage(st));
	api->ReleaseStatus(st);
	return false;
}

static void release_states(struct ap_engine *e)
{
	for (int i = 0; i < HQ_STATES; i++) {
		if (e->state[i])
			e->api->ReleaseValue(e->state[i]);
		e->state[i] = NULL;
		e->state_owned[i] = false;
	}
}

static bool init_states(struct ap_engine *e, char *err, size_t errlen)
{
	static const int64_t shape[4] = {1, 1, 1, 1};
	release_states(e);
	for (int i = 0; i < HQ_STATES; i++) {
		OrtStatus *st = e->fp16
					? e->api->CreateTensorWithDataAsOrtValue(e->mem, (void *)k_zero16, sizeof(uint16_t),
										   shape, 4,
										   ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT16,
										   &e->state[i])
					: e->api->CreateTensorWithDataAsOrtValue(e->mem, (void *)k_zero32, sizeof(float),
										   shape, 4, ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT,
										   &e->state[i]);
		if (!ort_ok(e->api, st, "create recurrent state", err, errlen))
			return false;
	}
	return true;
}

static bool file_exists(const char *path)
{
#ifdef _WIN32
	wchar_t *w = utf8_to_wide(path);
	DWORD attr = w ? GetFileAttributesW(w) : INVALID_FILE_ATTRIBUTES;
	free(w);
	return attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY);
#else
	FILE *f = fopen(path, "rb");
	if (f)
		fclose(f);
	return f != NULL;
#endif
}

static bool hq_model_is_fp16(struct ap_engine *e, char *err, size_t errlen)
{
	OrtTypeInfo *ti = NULL;
	const OrtTensorTypeAndShapeInfo *tsi = NULL;
	ONNXTensorElementDataType t = ONNX_TENSOR_ELEMENT_DATA_TYPE_UNDEFINED;
	if (!ort_ok(e->api, e->api->SessionGetInputTypeInfo(e->session, 0, &ti), "input type", err, errlen))
		return false;
	if (ort_ok(e->api, e->api->CastTypeInfoToTensorInfo(ti, &tsi), "input type", err, errlen) && tsi)
		ort_ok(e->api, e->api->GetTensorElementType(tsi, &t), "input type", err, errlen);
	e->api->ReleaseTypeInfo(ti);
	e->fp16 = (t == ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT16);
	return true;
}

struct ap_engine *eng_create(enum ap_engine_kind kind, const char *model_path, bool use_gpu, char *err, size_t errlen)
{
	plat_mutex_lock(&g_rt.lock);
	const OrtApi *api = g_rt.api;
	OrtEnv *env = g_rt.env;
	dml_append_fn dml_append = g_rt.dml_append;
	plat_mutex_unlock(&g_rt.lock);
	if (!api || !env) {
		set_err(err, errlen, "ONNX Runtime is not loaded");
		return NULL;
	}
	if (!file_exists(model_path)) {
		set_err(err, errlen, "model file not found: %s", model_path);
		return NULL;
	}

	struct ap_engine *e = calloc(1, sizeof(*e));
	OrtSessionOptions *opts = NULL;
	if (!e) {
		set_err(err, errlen, "out of memory");
		return NULL;
	}
	e->kind = kind;
	e->api = api;
	eng_input_size(kind, &e->w, &e->h);

	if (!ort_ok(api, api->CreateSessionOptions(&opts), "session options", err, errlen))
		goto fail;
	if (!ort_ok(api, api->SetIntraOpNumThreads(opts, 1), "threads", err, errlen) ||
	    !ort_ok(api, api->SetInterOpNumThreads(opts, 1), "threads", err, errlen) ||
	    !ort_ok(api, api->SetSessionGraphOptimizationLevel(opts, ORT_ENABLE_ALL), "optimization", err, errlen))
		goto fail;
	if (kind != AP_ENGINE_FAST && use_gpu) {
		if (!dml_append) {
			set_err(err, errlen, "this ONNX Runtime has no DirectML support");
			goto fail;
		}
		if (!ort_ok(api, api->DisableMemPattern(opts), "DirectML options", err, errlen) ||
		    !ort_ok(api, api->SetSessionExecutionMode(opts, ORT_SEQUENTIAL), "DirectML options", err, errlen) ||
		    !ort_ok(api, dml_append(opts, 0), "DirectML", err, errlen))
			goto fail;
	}

#ifdef _WIN32
	wchar_t *wpath = utf8_to_wide(model_path);
	OrtStatus *st = api->CreateSession(env, wpath, opts, &e->session);
	free(wpath);
#else
	OrtStatus *st = api->CreateSession(env, model_path, opts, &e->session);
#endif
	if (!ort_ok(api, st, "load model", err, errlen))
		goto fail;
	if (!ort_ok(api, api->CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault, &e->mem), "memory info", err,
		    errlen))
		goto fail;

	const size_t px = (size_t)e->w * e->h;
	if (kind == AP_ENGINE_DEPTH) {
		static const int64_t shape_depth[4] = {1, 3, 192, 320};
		e->in_bytes = px * 3 * sizeof(float);
		e->in_buf = malloc(e->in_bytes);
		if (!e->in_buf ||
		    !ort_ok(api,
			    api->CreateTensorWithDataAsOrtValue(e->mem, e->in_buf, e->in_bytes, shape_depth, 4,
								ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &e->in_value),
			    "input tensor", err, errlen))
			goto fail;
	} else if (kind == AP_ENGINE_FAST) {
		static const int64_t shape_fast[4] = {1, 144, 256, 3};
		e->in_bytes = px * 3 * sizeof(float);
		e->in_buf = malloc(e->in_bytes);
		if (!e->in_buf ||
		    !ort_ok(api,
			    api->CreateTensorWithDataAsOrtValue(e->mem, e->in_buf, e->in_bytes, shape_fast, 4,
								ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &e->in_value),
			    "input tensor", err, errlen))
			goto fail;
	} else {
		static const int64_t shape_ratio[1] = {1};
		const int64_t shape_src[4] = {1, 3, e->h, e->w};
		if (!hq_model_is_fp16(e, err, errlen))
			goto fail;
		e->in_bytes = px * 3 * (e->fp16 ? sizeof(uint16_t) : sizeof(float));
		e->in_buf = malloc(e->in_bytes);
		e->ratio = k_hq_ratio;
		if (!e->in_buf ||
		    !ort_ok(api,
			    api->CreateTensorWithDataAsOrtValue(e->mem, e->in_buf, e->in_bytes, shape_src, 4,
								e->fp16 ? ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT16
									: ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT,
								&e->in_value),
			    "input tensor", err, errlen) ||
		    !ort_ok(api,
			    api->CreateTensorWithDataAsOrtValue(e->mem, &e->ratio, sizeof(float), shape_ratio, 1,
								ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &e->ratio_value),
			    "ratio tensor", err, errlen) ||
		    !init_states(e, err, errlen))
			goto fail;
	}
	api->ReleaseSessionOptions(opts);
	return e;

fail:
	if (opts)
		api->ReleaseSessionOptions(opts);
	eng_destroy(e);
	return NULL;
}

static bool run_fast(struct ap_engine *e, const uint8_t *rgba, uint32_t stride, uint8_t *mask, char *err, size_t errlen)
{
	OrtValue *out = NULL;
	void *data = NULL;
	pp_rgba_to_nhwc_f32(rgba, stride, e->w, e->h, e->in_buf);
	const OrtValue *const in[1] = {e->in_value};
	if (!ort_ok(e->api, e->api->Run(e->session, NULL, k_fast_in, in, 1, k_fast_out, 1, &out), "run", err, errlen))
		return false;
	bool ok = ort_ok(e->api, e->api->GetTensorMutableData(out, &data), "output", err, errlen);
	if (ok)
		pp_logits2_to_mask(data, e->w * e->h, mask);
	e->api->ReleaseValue(out);
	return ok;
}

static bool run_hq(struct ap_engine *e, const uint8_t *rgba, uint32_t stride, uint8_t *mask, char *err, size_t errlen)
{
	OrtValue *out[5] = {NULL};
	void *data = NULL;
	if (e->fp16)
		pp_rgba_to_nchw_f16(rgba, stride, e->w, e->h, e->in_buf);
	else
		pp_rgba_to_nchw_f32(rgba, stride, e->w, e->h, e->in_buf);
	const OrtValue *const in[6] = {e->in_value, e->state[0], e->state[1], e->state[2], e->state[3], e->ratio_value};
	if (!ort_ok(e->api, e->api->Run(e->session, NULL, k_hq_in, in, 6, k_hq_out, 5, out), "run", err, errlen))
		return false;
	bool ok = ort_ok(e->api, e->api->GetTensorMutableData(out[0], &data), "output", err, errlen);
	if (ok) {
		if (e->fp16)
			pp_f16_to_mask(data, e->w * e->h, mask);
		else
			pp_f32_to_mask(data, e->w * e->h, mask);
	}
	e->api->ReleaseValue(out[0]);
	/* the new recurrent state replaces the old one */
	release_states(e);
	for (int i = 0; i < HQ_STATES; i++) {
		e->state[i] = out[i + 1];
		e->state_owned[i] = true;
	}
	return ok;
}

bool eng_run_depth(struct ap_engine *e, const uint8_t *rgba, uint32_t stride, float *depth_out, char *err,
		   size_t errlen)
{
	OrtValue *out = NULL;
	void *data = NULL;
	if (!e || !e->session || e->kind != AP_ENGINE_DEPTH) {
		set_err(err, errlen, "depth engine not ready");
		return false;
	}
	pp_rgba_to_nchw_f32_255(rgba, stride, e->w, e->h, e->in_buf);
	const OrtValue *const in[1] = {e->in_value};
	if (!ort_ok(e->api, e->api->Run(e->session, NULL, k_depth_in, in, 1, k_depth_out, 1, &out), "run", err, errlen))
		return false;
	bool ok = ort_ok(e->api, e->api->GetTensorMutableData(out, &data), "output", err, errlen);
	if (ok)
		memcpy(depth_out, data, sizeof(float) * e->w * e->h);
	e->api->ReleaseValue(out);
	return ok;
}

bool eng_run(struct ap_engine *e, const uint8_t *rgba, uint32_t stride, uint8_t *mask_out, char *err, size_t errlen)
{
	if (!e || !e->session || e->kind == AP_ENGINE_DEPTH) {
		set_err(err, errlen, "engine not ready");
		return false;
	}
	return e->kind == AP_ENGINE_FAST ? run_fast(e, rgba, stride, mask_out, err, errlen)
					 : run_hq(e, rgba, stride, mask_out, err, errlen);
}

void eng_reset_state(struct ap_engine *e)
{
	if (e && e->kind == AP_ENGINE_HQ && e->mem)
		init_states(e, NULL, 0);
}

void eng_destroy(struct ap_engine *e)
{
	if (!e)
		return;
	if (e->api) {
		release_states(e);
		if (e->in_value)
			e->api->ReleaseValue(e->in_value);
		if (e->ratio_value)
			e->api->ReleaseValue(e->ratio_value);
		if (e->mem)
			e->api->ReleaseMemoryInfo(e->mem);
		if (e->session)
			e->api->ReleaseSession(e->session);
	}
	free(e->in_buf);
	free(e);
}
