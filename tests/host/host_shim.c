/*
 * Host shim for compiling selected HelloX kernel library sources as a
 * normal 32-bit Linux user-space test binary.
 *
 * This file intentionally does NOT include any kernel headers; it uses
 * the host libc to report results and to back the kernel allocator hooks.
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "test_common.h"

static int g_checks = 0;
static int g_failures = 0;

void hx_log(const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
}

void hx_expect(int cond, const char* expr, const char* file, int line)
{
    g_checks++;
    if (!cond)
    {
        g_failures++;
        fprintf(stderr, "FAIL %s:%d: %s\n", file, line, expr);
    }
}

void hx_expect_u64(unsigned long long expected,
                   unsigned long long actual,
                   const char* expr,
                   const char* file, int line)
{
    g_checks++;
    if (expected != actual)
    {
        g_failures++;
        fprintf(stderr,
                "FAIL %s:%d: %s: expected 0x%016llx, got 0x%016llx\n",
                file, line, expr, expected, actual);
    }
}

int hx_finish(void)
{
    printf("host tests: %d checks, %d failure(s)\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}

/* ------------------------------------------------------------------ */
/* Kernel runtime hooks required by the sources under test.            */
/* ------------------------------------------------------------------ */

void* _hx_malloc(unsigned long n)
{
    return malloc((size_t)n);
}

void _hx_free(void* p)
{
    free(p);
}

void* _hx_realloc(void* p, unsigned long n)
{
    return realloc(p, (size_t)n);
}

void* _hx_calloc(unsigned long n, unsigned long s)
{
    return calloc((size_t)n, (size_t)s);
}

int _hx_sprintf(char* buf, const char* fmt, ...)
{
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = vsnprintf(buf, 1024, fmt, ap);
    va_end(ap);
    return r;
}

int _hx_snprintf(char* buf, unsigned long n, const char* fmt, ...)
{
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = vsnprintf(buf, (size_t)n, fmt, ap);
    va_end(ap);
    return r;
}

int _hx_printk(const char* fmt, ...)
{
    (void)fmt;
    return 0;
}

/* Console hooks used by string.c PrintLine(). */
void CD_PrintString(char* str, unsigned long cl)
{
    (void)str;
    (void)cl;
}

void GotoHome(void)
{
}

void ChangeLine(void)
{
}

void __BUG(void)
{
    fprintf(stderr, "kernel __BUG() called in host test\n");
    abort();
}

/* Mutex hooks used by rdxtree.c. */
void* CreateMutex(void)
{
    return (void*)1;
}

void DestroyMutex(void* h)
{
    (void)h;
}

void ReleaseMutex(void* h)
{
    (void)h;
}

void WaitForThisObject(void* h)
{
    (void)h;
}
