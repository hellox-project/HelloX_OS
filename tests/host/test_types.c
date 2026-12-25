#include <types.h>
#include <string.h>
#include "test_common.h"

static __U64 mk64(unsigned long hi, unsigned long lo)
{
    __U64 v;
    v.dwLowPart = lo;
    v.dwHighPart = hi;
    return v;
}

static unsigned long long to_ull(const __U64* v)
{
    return ((unsigned long long)v->dwHighPart << 32) | v->dwLowPart;
}

static __U64 from_ull(unsigned long long x)
{
    return mk64((unsigned long)(x >> 32), (unsigned long)x);
}

static void check64(const __U64* v, unsigned long hi, unsigned long lo,
                    const char* expr, int line)
{
    hx_expect_u64(((unsigned long long)hi << 32) | lo, to_ull(v),
                  expr, __FILE__, line);
}

#define CHECK64(v, hi, lo) check64(&(v), (hi), (lo), #v, __LINE__)

void hx_test_types(void)
{
    __U64 a, b, c, r;
    int i;

    /* Locked increment / decrement / get / put. */
    a = mk64(0, 0);
    LockedIncrement64((__u64*)&a);
    CHECK64(a, 0, 1);

    a = mk64(0, 0xFFFFFFFFUL);
    LockedIncrement64((__u64*)&a);
    CHECK64(a, 1, 0);

    a = mk64(0xFFFFFFFFUL, 0xFFFFFFFFUL);
    LockedIncrement64((__u64*)&a);
    CHECK64(a, 0, 0);

    a = mk64(0, 0);
    LockedDecrement64((__u64*)&a);
    CHECK64(a, 0xFFFFFFFFUL, 0xFFFFFFFFUL);

    a = mk64(1, 0);
    LockedDecrement64((__u64*)&a);
    CHECK64(a, 0, 0xFFFFFFFFUL);

    a = mk64(0x11223344UL, 0x55667788UL);
    b = mk64(0, 0);
    LockedGet64((__u64*)&b, (__u64*)&a);
    CHECK64(b, 0x11223344UL, 0x55667788UL);

    c = mk64(0xAABBCCDDUL, 0xEEFF0011UL);
    LockedPut64((__u64*)&b, (__u64*)&c);
    CHECK64(b, 0xAABBCCDDUL, 0xEEFF0011UL);

    /* u64Add: normal, carry, overflow and aliasing. */
    a = mk64(1, 2);
    b = mk64(3, 4);
    c = mk64(0, 0);
    u64Add(&a, &b, &c);
    CHECK64(c, 4, 6);

    a = mk64(0, 0xFFFFFFFFUL);
    b = mk64(0, 1);
    u64Add(&a, &b, &c);
    CHECK64(c, 1, 0);

    a = mk64(0xFFFFFFFFUL, 0xFFFFFFFFUL);
    b = mk64(0, 1);
    u64Add(&a, &b, &c);
    CHECK64(c, 0, 0);

    a = mk64(0xFFFFFFFFUL, 0xFFFFFFFFUL);
    b = mk64(1, 0);
    u64Add(&a, &b, &a); /* result aliases input 1 */
    CHECK64(a, 0, 0xFFFFFFFFUL);

    a = mk64(0, 0xFFFFFFFFUL);
    b = mk64(1, 1);
    u64Add(&a, &b, &b); /* result aliases input 2 */
    CHECK64(b, 2, 0x00000000UL);

    u64Add(NULL, NULL, NULL); /* must not crash */

    /* u64Sub: normal, borrow, underflow and aliasing. */
    a = mk64(0, 5);
    b = mk64(0, 3);
    u64Sub(&a, &b, &c);
    CHECK64(c, 0, 2);

    a = mk64(0, 0);
    b = mk64(0, 1);
    u64Sub(&a, &b, &c);
    CHECK64(c, 0xFFFFFFFFUL, 0xFFFFFFFFUL);

    a = mk64(1, 0);
    b = mk64(0, 1);
    u64Sub(&a, &b, &c);
    CHECK64(c, 0, 0xFFFFFFFFUL);

    a = mk64(1, 0);
    b = mk64(0, 1);
    u64Sub(&a, &b, &a);
    CHECK64(a, 0, 0xFFFFFFFFUL);

    u64Sub(NULL, NULL, NULL); /* must not crash */

    /* Comparisons. */
    a = mk64(1, 2);
    b = mk64(1, 2);
    HX_CHECK(EqualTo(&a, &b));
    HX_CHECK(!LessThan(&a, &b));
    HX_CHECK(!MoreThan(&a, &b));
    b = mk64(1, 3);
    HX_CHECK(LessThan(&a, &b));
    HX_CHECK(MoreThan(&b, &a));
    b = mk64(2, 0);
    HX_CHECK(LessThan(&a, &b));
    HX_CHECK(MoreThan(&b, &a));
    HX_CHECK(!EqualTo(&a, &b));

    /* "Rotate" helpers actually implement 64-bit logical shifts. */
    a = mk64(0, 1);
    u64RotateLeft(&a, 1);
    CHECK64(a, 0, 2);
    a = mk64(1, 0x80000000UL);
    u64RotateLeft(&a, 1);
    CHECK64(a, 3, 0);
    a = mk64(0, 1);
    u64RotateRight(&a, 1);
    CHECK64(a, 0, 0);
    a = mk64(1, 0);
    u64RotateRight(&a, 1);
    CHECK64(a, 0, 0x80000000UL);
    a = mk64(2, 1);
    u64RotateRight(&a, 1);
    CHECK64(a, 1, 0);
    a = mk64(0x12345678UL, 0x9ABCDEF0UL);
    u64RotateLeft(&a, 64);
    CHECK64(a, 0, 0);
    a = mk64(0x12345678UL, 0x9ABCDEF0UL);
    u64RotateRight(&a, 64);
    CHECK64(a, 0, 0);
    a = mk64(0x12345678UL, 0x9ABCDEF0UL);
    b = a;
    u64RotateLeft(&a, 0);
    CHECK64(a, b.dwHighPart, b.dwLowPart);

    /* u64Div: basic cases, boundary cases and divide-by-zero convention. */
    a = mk64(0, 100);
    b = mk64(0, 7);
    u64Div(&a, &b, &c, &r);
    CHECK64(c, 0, 14);
    CHECK64(r, 0, 2);

    a = mk64(0xFFFFFFFFUL, 0xFFFFFFFFUL);
    b = mk64(0, 1);
    u64Div(&a, &b, &c, &r);
    CHECK64(c, 0xFFFFFFFFUL, 0xFFFFFFFFUL);
    CHECK64(r, 0, 0);

    a = mk64(0xFFFFFFFFUL, 0xFFFFFFFFUL);
    b = mk64(0xFFFFFFFFUL, 0xFFFFFFFFUL);
    u64Div(&a, &b, &c, &r);
    CHECK64(c, 0, 1);
    CHECK64(r, 0, 0);

    a = mk64(0, 7);
    b = mk64(0, 0);
    u64Div(&a, &b, &c, &r);
    CHECK64(c, 0xFFFFFFFFUL, 0xFFFFFFFFUL);
    CHECK64(r, 0, 0);

    a = mk64(0, 7);
    b = mk64(0, 9);
    u64Div(&a, &b, &c, &r);
    CHECK64(c, 0, 0);
    CHECK64(r, 0, 7);

    a = mk64(1, 0);
    b = mk64(1, 0);
    u64Div(&a, &b, &c, &r);
    CHECK64(c, 0, 1);
    CHECK64(r, 0, 0);

    a = mk64(0, 0);
    b = mk64(0, 3);
    u64Div(&a, &b, &c, &r);
    CHECK64(c, 0, 0);
    CHECK64(r, 0, 0);

    /* Result aliasing an input. */
    a = mk64(0, 100);
    b = mk64(0, 7);
    u64Div(&a, &b, &a, &r);
    CHECK64(a, 0, 14);
    CHECK64(r, 0, 2);

    /* Deterministic pseudo-random cross-check against native 64-bit division. */
    {
        unsigned long long state = 0x123456789ABCDEF0ULL;
        for (i = 0; i < 200; i++)
        {
            unsigned long long x, y, eq, er;
            __U64 ux, uy, uq, ur;

            state = state * 6364136223846793005ULL + 1442695040888963407ULL;
            x = state;
            state = state * 6364136223846793005ULL + 1442695040888963407ULL;
            y = (state >> 3) + 1; /* non-zero divisor */
            eq = x / y;
            er = x % y;
            ux = from_ull(x);
            uy = from_ull(y);
            u64Div(&ux, &uy, &uq, &ur);
            hx_expect_u64(eq, to_ull(&uq), "u64Div random quotient",
                          __FILE__, __LINE__);
            hx_expect_u64(er, to_ull(&ur), "u64Div random remainder",
                          __FILE__, __LINE__);
        }
    }

    u64Div(NULL, NULL, NULL, NULL); /* must not crash */

    /* u64Hex2Str relies on Hex2Str from kernel/lib/string.c. */
    {
        char buf[32];
        a = mk64(0x01234567UL, 0x89ABCDEFUL);
        HX_CHECK(u64Hex2Str(&a, buf));
        HX_CHECK(StrCmp(buf, "0123456789ABCDEF"));
    }
}
