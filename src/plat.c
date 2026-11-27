/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "plat.h"
#include <stdlib.h>

#ifdef _WIN32

void plat_mutex_init(plat_mutex_t *m)
{
	InitializeSRWLock(m);
}
void plat_mutex_destroy(plat_mutex_t *m)
{
	(void)m;
}
void plat_mutex_lock(plat_mutex_t *m)
{
	AcquireSRWLockExclusive(m);
}
bool plat_mutex_trylock(plat_mutex_t *m)
{
	return TryAcquireSRWLockExclusive(m) != 0;
}
void plat_mutex_unlock(plat_mutex_t *m)
{
	ReleaseSRWLockExclusive(m);
}

void plat_cond_init(plat_cond_t *c)
{
	InitializeConditionVariable(c);
}
void plat_cond_destroy(plat_cond_t *c)
{
	(void)c;
}
bool plat_cond_wait_ms(plat_cond_t *c, plat_mutex_t *m, uint32_t timeout_ms)
{
	return SleepConditionVariableSRW(c, m, timeout_ms, 0) != 0;
}
void plat_cond_broadcast(plat_cond_t *c)
{
	WakeAllConditionVariable(c);
}

struct thread_start {
	plat_thread_fn fn;
	void *arg;
};

static DWORD WINAPI thread_trampoline(LPVOID p)
{
	struct thread_start s = *(struct thread_start *)p;
	free(p);
	s.fn(s.arg);
	return 0;
}

bool plat_thread_create(plat_thread_t *t, plat_thread_fn fn, void *arg)
{
	struct thread_start *s = malloc(sizeof(*s));
	if (!s)
		return false;
	s->fn = fn;
	s->arg = arg;
	*t = CreateThread(NULL, 0, thread_trampoline, s, 0, NULL);
	if (!*t) {
		free(s);
		return false;
	}
	return true;
}
void plat_thread_join(plat_thread_t t)
{
	WaitForSingleObject(t, INFINITE);
	CloseHandle(t);
}
void plat_thread_detach(plat_thread_t t)
{
	CloseHandle(t);
}

uint64_t plat_now_ns(void)
{
	static LARGE_INTEGER freq;
	LARGE_INTEGER now;
	if (!freq.QuadPart)
		QueryPerformanceFrequency(&freq);
	QueryPerformanceCounter(&now);
	return (uint64_t)((double)now.QuadPart * 1e9 / (double)freq.QuadPart);
}
void plat_sleep_ms(uint32_t ms)
{
	Sleep(ms);
}

#else /* pthreads */

#include <errno.h>
#include <time.h>

void plat_mutex_init(plat_mutex_t *m)
{
	pthread_mutex_init(m, NULL);
}
void plat_mutex_destroy(plat_mutex_t *m)
{
	pthread_mutex_destroy(m);
}
void plat_mutex_lock(plat_mutex_t *m)
{
	pthread_mutex_lock(m);
}
bool plat_mutex_trylock(plat_mutex_t *m)
{
	return pthread_mutex_trylock(m) == 0;
}
void plat_mutex_unlock(plat_mutex_t *m)
{
	pthread_mutex_unlock(m);
}

void plat_cond_init(plat_cond_t *c)
{
	pthread_condattr_t a;
	pthread_condattr_init(&a);
	pthread_condattr_setclock(&a, CLOCK_MONOTONIC);
	pthread_cond_init(c, &a);
	pthread_condattr_destroy(&a);
}
void plat_cond_destroy(plat_cond_t *c)
{
	pthread_cond_destroy(c);
}
bool plat_cond_wait_ms(plat_cond_t *c, plat_mutex_t *m, uint32_t timeout_ms)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	ts.tv_sec += timeout_ms / 1000;
	ts.tv_nsec += (long)(timeout_ms % 1000) * 1000000L;
	if (ts.tv_nsec >= 1000000000L) {
		ts.tv_sec++;
		ts.tv_nsec -= 1000000000L;
	}
	return pthread_cond_timedwait(c, m, &ts) != ETIMEDOUT;
}
void plat_cond_broadcast(plat_cond_t *c)
{
	pthread_cond_broadcast(c);
}

bool plat_thread_create(plat_thread_t *t, plat_thread_fn fn, void *arg)
{
	return pthread_create(t, NULL, fn, arg) == 0;
}
void plat_thread_join(plat_thread_t t)
{
	pthread_join(t, NULL);
}
void plat_thread_detach(plat_thread_t t)
{
	pthread_detach(t);
}

uint64_t plat_now_ns(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}
void plat_sleep_ms(uint32_t ms)
{
	struct timespec ts = {ms / 1000, (long)(ms % 1000) * 1000000L};
	nanosleep(&ts, NULL);
}

#endif
