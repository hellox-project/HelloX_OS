/* Minimal curl link stubs — only functions not provided by any compiled .o file */

/* Types for freestanding */
typedef int bool;
#define true 1
#define false 0
#define CURLcode int
#define CURLE_OK 0
#define CURLE_SSL_ENGINE_NOTFOUND 53
#define CURLE_LOGIN_DENIED 67

/* Memory functions (used by email_main.c) */
extern void *_hx_malloc(int size);
void *calloc(int n, int sz) {
    int total = n * sz;
    void *p = _hx_malloc(total);
    if (p) {
        char *cp = (char *)p;
        for (int i = 0; i < total; i++) cp[i] = 0;
    }
    return p;
}
void free(void *p) {
    /* No-op for now — we don't have a proper free in ptmalloc */
    (void)p;
}
void *realloc(void *p, int sz) {
    void *np = _hx_malloc(sz);
    if (np && p) {
        /* copy minimal — caller knows size */
        char *src = (char *)p;
        char *dst = (char *)np;
        for (int i = 0; i < sz; i++) dst[i] = src[i];
    }
    return np;
}

/* stub implementations */
__attribute__((weak)) void Curl_ssl_close_all(void *d) { (void)d; }
__attribute__((weak)) void Curl_ssl_cleanup(void) {}
__attribute__((weak)) void Curl_ssl_free_certinfo(void *d) { (void)d; }
__attribute__((weak)) void Curl_ssl_conn_config_cleanup(void *d) { (void)d; }
__attribute__((weak)) void Curl_ssl_conn_config_init(void *d) { (void)d; }
__attribute__((weak)) void Curl_ssl_engines_list(void *d, void *s) { (void)d; (void)s; }
__attribute__((weak)) void Curl_ssl_set_engine_default(void *d) { (void)d; }
__attribute__((weak)) int Curl_ssl_set_engine(void *d, const char *e) { (void)d; (void)e; return CURLE_SSL_ENGINE_NOTFOUND; }
__attribute__((weak)) int Curl_ssl_init(void *d) { (void)d; return CURLE_OK; }
__attribute__((weak)) int Curl_ssl_random(void *d, unsigned char *r, int l) { (void)d; (void)r; (void)l; return CURLE_OK; }
__attribute__((weak)) const char *Curl_ssl_version(void) { return "wolfssl"; }
__attribute__((weak)) const char *Curl_ssl_backend(void) { return "wolfssl"; }
__attribute__((weak)) void Curl_init_sslset_nolock(void) {}
__attribute__((weak)) int Curl_pgrsTimeWas(void *d, int t, int c) { (void)d; (void)t; (void)c; return 0; }
