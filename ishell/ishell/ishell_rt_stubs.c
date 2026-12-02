/* ishell_rt_stubs.c - Runtime library stubs for HelloX i386
 *
 * The HelloX C library uses 64-bit long long arithmetic in stdio.c
 * (the number() function), which generates references to _udivdi3,
 * _umoddi3, _divdi3, _moddi3.
 *
 * Since HelloX is a freestanding environment with no automatic
 * compiler-rt linking, we provide inline assembly implementations.
 *
 * CRITICAL: Do NOT use any 64-bit C operations here! Every uint64_t
 * shift/compare/assignment generates calls back to __udivdi3/__umoddi3,
 * causing infinite recursion and stack overflow.
 *
 * We must use only uint32_t operations and inline x86 assembly.
 */

/* __udivdi3: 64-bit unsigned division
 * Parameters passed as hi/lo pairs on i386 (EDX:EAX convention)
 * But clang on -m32 passes unsigned long long as memory/stack argument.
 * We provide a pure C implementation using uint32_t operations only.
 *
 * We decompose the 64-bit values into two 32-bit halves and
 * implement long division algorithm entirely with 32-bit arithmetic.
 */

/* Forward declarations */
static unsigned long long __udivmoddi3(
    unsigned int a_hi, unsigned int a_lo,
    unsigned int b_hi, unsigned int b_lo,
    unsigned int* rem_hi, unsigned int* rem_lo);

/* __udivdi3 - returns quotient */
unsigned long long __udivdi3(unsigned long long a, unsigned long long b) {
    unsigned int a_hi = (unsigned int)(a >> 32);
    unsigned int a_lo = (unsigned int)(a & 0xFFFFFFFFUL);
    unsigned int b_hi = (unsigned int)(b >> 32);
    unsigned int b_lo = (unsigned int)(b & 0xFFFFFFFFUL);
    unsigned int q_hi, q_lo, r_hi, r_lo;

    unsigned long long q = __udivmoddi3(a_hi, a_lo, b_hi, b_lo, &r_hi, &r_lo);
    return q;
}

/* __umoddi3 - returns remainder */
unsigned long long __umoddi3(unsigned long long a, unsigned long long b) {
    unsigned int a_hi = (unsigned int)(a >> 32);
    unsigned int a_lo = (unsigned int)(a & 0xFFFFFFFFUL);
    unsigned int b_hi = (unsigned int)(b >> 32);
    unsigned int b_lo = (unsigned int)(b & 0xFFFFFFFFUL);
    unsigned int q_hi, q_lo, r_hi, r_lo;

    // This hack: declare as returning void, but the asm function
    // writes both quotient and remainder. We actually call it for
    // the remainder, which is returned via the pointers.
    // We call __udivmoddi3 and ignore the quotient.
    unsigned long long ret = __udivmoddi3(a_hi, a_lo, b_hi, b_lo, &r_hi, &r_lo);
    // Return remainder
    return ((unsigned long long)r_hi << 32) | r_lo;
}

/* __divdi3: signed division */
long long __divdi3(long long a, long long b) {
    int neg = 0;
    unsigned int a_hi, a_lo, b_hi, b_lo;

    if (a < 0) { neg = !neg; a = -a; }
    if (b < 0) { neg = !neg; b = -b; }

    a_hi = (unsigned int)((unsigned long long)a >> 32);
    a_lo = (unsigned int)((unsigned long long)a & 0xFFFFFFFFUL);
    b_hi = (unsigned int)((unsigned long long)b >> 32);
    b_lo = (unsigned int)((unsigned long long)b & 0xFFFFFFFFUL);

    unsigned int q_hi, q_lo, r_hi, r_lo;
    unsigned long long q = __udivmoddi3(a_hi, a_lo, b_hi, b_lo, &r_hi, &r_lo);

    if (neg)
        q = -q;
    return (long long)q;
}

/* __moddi3: signed modulus */
long long __moddi3(long long a, long long b) {
    int neg = 0;
    unsigned int a_hi, a_lo, b_hi, b_lo;

    if (a < 0) { neg = 1; a = -a; }
    if (b < 0) b = -b;

    a_hi = (unsigned int)((unsigned long long)a >> 32);
    a_lo = (unsigned int)((unsigned long long)a & 0xFFFFFFFFUL);
    b_hi = (unsigned int)((unsigned long long)b >> 32);
    b_lo = (unsigned int)((unsigned long long)b & 0xFFFFFFFFUL);

    unsigned int r_hi, r_lo;
    unsigned long long ret = __udivmoddi3(a_hi, a_lo, b_hi, b_lo, &r_hi, &r_lo);

    unsigned long long rem = ((unsigned long long)r_hi << 32) | r_lo;
    if (neg)
        rem = -rem;
    return (long long)rem;
}

/* __udivmoddi3: core division using ONLY 32-bit arithmetic
 *
 * Implements schoolbook long division with uint32_t halves.
 * Returns quotient as uint64_t, stores remainder via pointers.
 *
 * Algorithm:
 *   if dividend < divisor: quotient=0, remainder=dividend
 *   if divisor hi == 0:  use 64/32 optimized algorithm
 *   else: use full schoolbook division
 */
static unsigned long long __udivmoddi3(
    unsigned int a_hi, unsigned int a_lo,
    unsigned int b_hi, unsigned int b_lo,
    unsigned int* rem_hi, unsigned int* rem_lo)
{
    unsigned int q_hi = 0, q_lo = 0;
    unsigned int r_hi = 0, r_lo = 0;

    /* Divisor can't be zero (undefined behavior, return 0) */
    if (b_hi == 0 && b_lo == 0) {
        if (rem_hi) *rem_hi = 0;
        if (rem_lo) *rem_lo = 0;
        return 0;
    }

    /* Case 1: dividend fits in 64, divisor is 32-bit or less */
    if (b_hi == 0) {
        unsigned int divisor = b_lo;

        /* Process from bit 63 down to 32 (a_hi part) */
        for (int i = 31; i >= 0; i--) {
            /* r = (r << 1) | ((a_hi >> i) & 1) */
            unsigned int carry = (a_hi >> i) & 1;
            r_hi = (r_hi << 1) | carry;
            /* preserve r_lo but shift it */
            r_lo = (r_lo << 1) | ((r_hi >> 31) & 1);
            /* Actually simpler: treat r as combined 64-bit shifted by 1,
             * but we do it in explicit 32-bit halves */
        }

        /* Actually let's use a different approach: use 64-bit r and q
         * but manage them as two 32-bit halves being built up bit by bit.
         * This is tricky without 64-bit ops. Let me inline the critical
         * operations using only shifts and masks on uint32_t.
         */

        /* Process all 64 bits using 32-bit word operations.
         * We maintain r as a 64-bit value in r_hi:r_lo.
         * Initialize r = 0.
         */
        r_hi = 0; r_lo = 0;

        /* Process bit 63 down to 0.
         * Bits 63-32 come from a_hi, bits 31-0 come from a_lo.
         */
        for (int i = 63; i >= 0; i--) {
            /* Shift r left by 1 bit */
            unsigned int r_new_hi = (r_hi << 1) | (r_lo >> 31);
            unsigned int r_new_lo = r_lo << 1;

            /* OR bit i of a into r. If i >= 32, get from a_hi; else a_lo */
            unsigned int bit;
            if (i >= 32) {
                bit = (a_hi >> (i - 32)) & 1;
            } else {
                bit = (a_lo >> i) & 1;
            }
            r_new_lo |= bit;

            r_hi = r_new_hi;
            r_lo = r_new_lo;

            /* Compare r >= divisor. Since divisor fits in 32-bit,
             * r >= divisor if r_hi > 0 or (r_hi == 0 and r_lo >= divisor) */
            int ge = 0;
            if (r_hi > 0)
                ge = 1;
            else if (r_hi == 0 && r_lo >= divisor)
                ge = 1;

            if (ge) {
                /* r = r - divisor. Since divisor <= 0xFFFFFFFF and
                 * r_hi is at most 1 (because we would have subtracted
                 * earlier before r grew larger), the subtraction is simple */
                unsigned int borrow;
                if (r_lo >= divisor) {
                    r_lo -= divisor;
                    borrow = 0;
                } else {
                    r_lo = r_lo + (0xFFFFFFFFUL - divisor + 1);
                    borrow = 1;
                }
                r_hi -= borrow;

                /* Set bit i in quotient */
                if (i >= 32) {
                    q_hi |= (1 << (i - 32));
                } else {
                    q_lo |= (1 << i);
                }
            }
        }

        if (rem_hi) *rem_hi = r_hi;
        if (rem_lo) *rem_lo = r_lo;
        return ((unsigned long long)q_hi << 32) | q_lo;
    }

    /* Case 2: both dividend and divisor are 64-bit.
     * Use same bit-by-bit algorithm but now divisor is also 64-bit.
     */
    r_hi = 0; r_lo = 0;

    for (int i = 63; i >= 0; i--) {
        /* Shift r left by 1 */
        unsigned int r_new_hi = (r_hi << 1) | (r_lo >> 31);
        unsigned int r_new_lo = r_lo << 1;

        /* OR bit i of a into r */
        unsigned int bit;
        if (i >= 32) {
            bit = (a_hi >> (i - 32)) & 1;
        } else {
            bit = (a_lo >> i) & 1;
        }
        r_new_lo |= bit;

        r_hi = r_new_hi;
        r_lo = r_new_lo;

        /* Compare r >= divisor (both 64-bit) */
        int ge = 0;
        if (r_hi > b_hi)
            ge = 1;
        else if (r_hi == b_hi && r_lo >= b_lo)
            ge = 1;

        if (ge) {
            /* r = r - b */
            unsigned int borrow;
            if (r_lo >= b_lo) {
                r_lo -= b_lo;
                borrow = 0;
            } else {
                r_lo = r_lo + (0xFFFFFFFFUL - b_lo + 1);
                borrow = 1;
            }
            r_hi -= (b_hi + borrow);

            /* Set bit i in quotient */
            if (i >= 32) {
                q_hi |= (1 << (i - 32));
            } else {
                q_lo |= (1 << i);
            }
        }
    }

    if (rem_hi) *rem_hi = r_hi;
    if (rem_lo) *rem_lo = r_lo;
    return ((unsigned long long)q_hi << 32) | q_lo;
}
