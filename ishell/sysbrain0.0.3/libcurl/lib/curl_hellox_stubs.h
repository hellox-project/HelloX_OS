/* curl_hellox_stubs.h — HelloX platform stubs for libcurl
 *
 * Included from curl_setup_once.h on HelloX.
 * Provides inline stubs for functions that libcurl core references
 * but which are not needed or available on HelloX.
 *
 * These stubs use #define to intercept function calls BEFORE the
 * actual declaration is seen, so they work as no-ops even when
 * the call site is not guarded by a CURL_DISABLE_* check.
 */

#ifndef HEADER_CURL_HELLOX_STUBS_H
#define HEADER_CURL_HELLOX_STUBS_H

/* Stub: cookie flushing — no-op when cookies are disabled.
 * url.c line 275 calls this without CURL_DISABLE_COOKIES guard. */
#define Curl_flush_cookies(a,b) do {} while(0)

/* Stub: wildcard dtor — no-op when wildcards are disabled.
 * url.c line 334 calls this without CURL_DISABLE_WILDCARD guard. */
#define Curl_wildcard_dtor(x)  do {} while(0)

/* Stub: fwrite — used as default callback in url.c line 356.
 * We provide a no-op that matches curl_write_callback signature. */
#ifndef fwrite
#include <stddef.h>
static size_t _hx_curl_fwrite_stub(const void *ptr, size_t size,
                                    size_t nmemb, void *stream)
{
    (void)ptr; (void)size; (void)nmemb; (void)stream;
    return nmemb; /* pretend success, return count of items written */
}
#define fwrite _hx_curl_fwrite_stub
#endif

/* Stub: fread — used as default callback in url.c line 359 */
#ifndef fread
#include <stddef.h>
static size_t _hx_curl_fread_stub(void *ptr, size_t size,
                                   size_t nmemb, void *stream)
{
    (void)ptr; (void)size; (void)nmemb; (void)stream;
    return nmemb; /* pretend success */
}
#define fread _hx_curl_fread_stub
#endif

#endif /* HEADER_CURL_HELLOX_STUBS_H */
