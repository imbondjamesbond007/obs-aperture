/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "cube.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct cursor {
	const char *p, *end; /* current line, already stripped of '\r' and comments */
};

static bool is_space(char c)
{
	return c == ' ' || c == '\t';
}

static void skip_space(struct cursor *c)
{
	while (c->p < c->end && is_space(*c->p))
		c->p++;
}

static bool at_end(struct cursor *c)
{
	skip_space(c);
	return c->p >= c->end;
}

/* Decimal number, optional sign, fraction and exponent; must end at a space or the end of the line. */
static bool read_number(struct cursor *c, double *out)
{
	skip_space(c);
	const char *p = c->p;
	double sign = 1.0, mant = 0.0;
	int digits = 0, frac = 0, exp = 0;
	if (p < c->end && (*p == '+' || *p == '-'))
		sign = *p++ == '-' ? -1.0 : 1.0;
	for (; p < c->end && *p >= '0' && *p <= '9'; p++, digits++)
		mant = mant * 10.0 + (double)(*p - '0');
	if (p < c->end && *p == '.') {
		for (p++; p < c->end && *p >= '0' && *p <= '9'; p++, digits++, frac++)
			mant = mant * 10.0 + (double)(*p - '0');
	}
	if (!digits)
		return false;
	if (p < c->end && (*p == 'e' || *p == 'E')) {
		int esign = 1, edigits = 0;
		p++;
		if (p < c->end && (*p == '+' || *p == '-'))
			esign = *p++ == '-' ? -1 : 1;
		for (; p < c->end && *p >= '0' && *p <= '9' && edigits < 4; p++, edigits++)
			exp = exp * 10 + (*p - '0');
		if (!edigits)
			return false;
		exp *= esign;
	}
	if (p < c->end && !is_space(*p))
		return false;
	static const double k_pow10[] = {1e0, 1e1, 1e2, 1e3, 1e4, 1e5, 1e6, 1e7, 1e8, 1e9, 1e10, 1e11, 1e12};
	const int e = exp - frac;
	if (e >= 0 && e <= 12)
		*out = sign * mant * k_pow10[e];
	else if (e < 0 && e >= -12)
		*out = sign * mant / k_pow10[-e];
	else
		*out = sign * mant * pow(10.0, (double)e);
	c->p = p;
	return isfinite(*out);
}

static bool keyword(struct cursor *c, const char *kw)
{
	const size_t n = strlen(kw);
	if ((size_t)(c->end - c->p) < n || memcmp(c->p, kw, n) != 0)
		return false;
	if (c->p + n < c->end && !is_space(c->p[n]))
		return false;
	c->p += n;
	return true;
}

static bool read_vec3(struct cursor *c, float *v)
{
	for (int i = 0; i < 3; i++) {
		double d;
		if (!read_number(c, &d))
			return false;
		v[i] = (float)d;
	}
	return at_end(c);
}

static bool fail(struct ap_cube *out, char *err, size_t errsz, const char *msg, int line)
{
	free(out->rgba);
	out->rgba = NULL;
	if (err && errsz) {
		if (line > 0)
			snprintf(err, errsz, "line %d: %s", line, msg);
		else
			snprintf(err, errsz, "%s", msg);
	}
	return false;
}

bool ap_cube_parse(const char *text, size_t len, struct ap_cube *out, char *err, size_t errsz)
{
	memset(out, 0, sizeof(*out));
	for (int i = 0; i < 3; i++)
		out->dmax[i] = 1.0f;
	const char *p = text, *end = text + len;
	if (len >= 3 && (unsigned char)p[0] == 0xEF && (unsigned char)p[1] == 0xBB && (unsigned char)p[2] == 0xBF)
		p += 3;
	size_t rows = 0, total = 0;
	int line = 0;
	char msg[96];

	while (p < end) {
		const char *eol = memchr(p, '\n', (size_t)(end - p));
		const char *next = eol ? eol + 1 : end;
		struct cursor c = {p, eol ? eol : end};
		const char *hash = memchr(c.p, '#', (size_t)(c.end - c.p));
		if (hash)
			c.end = hash;
		while (c.end > c.p && (c.end[-1] == '\r' || is_space(c.end[-1])))
			c.end--;
		p = next;
		line++;
		if (at_end(&c))
			continue;

		const char ch = *c.p;
		if ((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || ch == '_') {
			if (keyword(&c, "TITLE")) {
				skip_space(&c);
				const char *t = c.p, *te = c.end;
				if (t < te && *t == '"') {
					t++;
					const char *q = memchr(t, '"', (size_t)(te - t));
					te = q ? q : te;
				}
				size_t n = (size_t)(te - t);
				if (n >= sizeof(out->title))
					n = sizeof(out->title) - 1;
				memcpy(out->title, t, n);
				out->title[n] = '\0';
			} else if (keyword(&c, "LUT_1D_SIZE")) {
				return fail(out, err, errsz, "1D LUTs are not supported, use a 3D .cube", line);
			} else if (keyword(&c, "LUT_3D_SIZE")) {
				double d;
				if (rows || !read_number(&c, &d) || !at_end(&c) || d != floor(d))
					return fail(out, err, errsz, "bad LUT_3D_SIZE", line);
				if (d < AP_CUBE_MIN_SIZE || d > AP_CUBE_MAX_SIZE)
					return fail(out, err, errsz, "LUT_3D_SIZE must be 2..128", line);
				out->size = (uint32_t)d;
			} else if (keyword(&c, "DOMAIN_MIN")) {
				if (!read_vec3(&c, out->dmin))
					return fail(out, err, errsz, "bad DOMAIN_MIN", line);
			} else if (keyword(&c, "DOMAIN_MAX")) {
				if (!read_vec3(&c, out->dmax))
					return fail(out, err, errsz, "bad DOMAIN_MAX", line);
			} else if (keyword(&c, "LUT_3D_INPUT_RANGE")) {
				double lo, hi;
				if (!read_number(&c, &lo) || !read_number(&c, &hi) || !at_end(&c))
					return fail(out, err, errsz, "bad LUT_3D_INPUT_RANGE", line);
				for (int i = 0; i < 3; i++) {
					out->dmin[i] = (float)lo;
					out->dmax[i] = (float)hi;
				}
			}
			/* other keywords (LUT_IN_VIDEO_RANGE, ...) do not change the table: ignored */
			continue;
		}

		if (!out->size)
			return fail(out, err, errsz, "numbers before LUT_3D_SIZE", line);
		if (!out->rgba) {
			total = (size_t)out->size * out->size * out->size;
			out->rgba = malloc(total * 4 * sizeof(float));
			if (!out->rgba)
				return fail(out, err, errsz, "out of memory", 0);
		}
		if (rows >= total)
			return fail(out, err, errsz, "more rows than LUT_3D_SIZE^3", line);
		float *px = out->rgba + rows * 4;
		if (!read_vec3(&c, px))
			return fail(out, err, errsz, "expected three numbers", line);
		px[3] = 1.0f;
		rows++;
	}

	if (!out->size)
		return fail(out, err, errsz, "no LUT_3D_SIZE (not a 3D .cube file)", 0);
	for (int i = 0; i < 3; i++)
		if (!(out->dmax[i] > out->dmin[i]))
			return fail(out, err, errsz, "DOMAIN_MAX must be above DOMAIN_MIN", 0);
	if (rows != total || !total) {
		snprintf(msg, sizeof(msg), "%zu rows, expected %zu", rows,
			 (size_t)out->size * out->size * out->size);
		return fail(out, err, errsz, msg, 0);
	}
	return true;
}

void ap_cube_free(struct ap_cube *c)
{
	free(c->rgba);
	c->rgba = NULL;
}

void ap_lut_slot_put(struct ap_lut_slot *s, struct ap_cube *cube)
{
	ap_cube_free(&s->cube);
	s->cube = *cube;
	s->clear = cube->rgba == NULL;
	cube->rgba = NULL;
}

enum ap_lut_take ap_lut_slot_take(struct ap_lut_slot *s, struct ap_cube *out)
{
	memset(out, 0, sizeof(*out));
	if (s->cube.rgba) {
		*out = s->cube;
		s->cube.rgba = NULL;
		return AP_LUT_NEW;
	}
	if (s->clear) {
		s->clear = false;
		return AP_LUT_CLEAR;
	}
	return AP_LUT_NONE;
}

void ap_lut_slot_free(struct ap_lut_slot *s)
{
	ap_cube_free(&s->cube);
	s->clear = false;
}
