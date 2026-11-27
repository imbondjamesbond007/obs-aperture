/* Tiny test helpers. */
#pragma once
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int tu_failures = 0;

#define CHECK(cond)                                                                \
	do {                                                                       \
		if (!(cond)) {                                                     \
			fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
			tu_failures++;                                             \
		}                                                                  \
	} while (0)

#define CHECK_NEAR(a, b, tol)                                                      \
	do {                                                                       \
		double _a = (double)(a), _b = (double)(b);                         \
		if (!(fabs(_a - _b) <= (tol))) {                                   \
			fprintf(stderr, "%s:%d: CHECK_NEAR failed: %s=%g vs %s=%g (tol %g)\n", __FILE__, \
				__LINE__, #a, _a, #b, _b, (double)(tol));          \
			tu_failures++;                                             \
		}                                                                  \
	} while (0)

#define RUN(test)                                                                  \
	do {                                                                       \
		int _before = tu_failures;                                         \
		test();                                                            \
		fprintf(stderr, "%s %s\n", tu_failures == _before ? "ok  " : "FAIL", #test); \
	} while (0)

#define TEST_MAIN_END(name)                                                        \
	if (tu_failures) {                                                         \
		fprintf(stderr, "%s: %d failure(s)\n", name, tu_failures);         \
		return 1;                                                          \
	}                                                                          \
	fprintf(stderr, "%s: all passed\n", name);                                 \
	return 0;
