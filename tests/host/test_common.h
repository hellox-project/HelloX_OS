#ifndef HX_TEST_COMMON_H
#define HX_TEST_COMMON_H

/* Host-side test helpers. Implemented in host_shim.c (compiled without
 * kernel headers so it can use the host C library for reporting). */
void hx_expect(int cond, const char* expr, const char* file, int line);
void hx_expect_u64(unsigned long long expected,
                   unsigned long long actual,
                   const char* expr,
                   const char* file, int line);
void hx_log(const char* fmt, ...);
int  hx_finish(void);

#define HX_CHECK(expr) \
    hx_expect(!!(expr), #expr, __FILE__, __LINE__)

#define HX_CHECK_U64(expected, actual) \
    hx_expect_u64((unsigned long long)(expected), \
                  (unsigned long long)(actual), \
                  #actual, __FILE__, __LINE__)

void hx_test_types(void);
void hx_test_libc(void);
void hx_test_cjson(void);
void hx_test_utils(void);

#endif /* HX_TEST_COMMON_H */
