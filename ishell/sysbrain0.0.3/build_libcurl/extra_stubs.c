/* extra_stubs.c — Stubs for functions not provided by compiled
 * libcurl .o files, wolfssl .o files, or project .o files.
 * 
 * NOTE: This file should NOT be compiled with -D__helloX__ or -DWOLFSSL_USER_SETTINGS
 * because those macros pull in conflicting definitions. Keep it plain.
 */
#define NULL ((void *)0)
typedef unsigned int size_t;

/* malloc.h already provides malloc — let's just include it and don't redefine */
/* But to avoid conflict, we use the project's _hx_malloc directly */
extern void *_hx_malloc(int size);
void abort(void) { for(;;); }
double pow(double x, double y) { (void)x; (void)y; return 0.0; }
int Curl_is_ASCII_name(const char *name) { (void)name; return 1; }

/* Network stubs */
int Curl_if2ip(int af, unsigned int scope, const void *iface, char *buf, int bufsize) {
    (void)af; (void)scope; (void)iface; (void)buf; (void)bufsize;
    return 0;
}
const char *Curl_inet_ntop(int af, const void *src, char *dst, int size) {
    (void)af; (void)src; (void)dst; (void)size;
    return NULL;
}
int Curl_inet_pton(int af, const char *src, void *dst) {
    (void)af; (void)src; (void)dst;
    return 0;
}
int Curl_ipvalid(const void *conn) { (void)conn; return 1; }
int Curl_check_noproxy(const char *name, const char *no_proxy) {
    (void)name; (void)no_proxy; return 0;
}
char *curl_getenv(const char *name) { (void)name; return NULL; }
int lwip_fcntl(int fd, int cmd, int arg) { (void)fd; (void)cmd; (void)arg; return 0; }
int HxGenerateSeed(void *buf, int count) { (void)buf; (void)count; return 0; }

/* Curl crypto stubs */
void Curl_MD5_init(void *ctx) { (void)ctx; }
void Curl_MD5_update(void *ctx, const unsigned char *data, unsigned int len) { (void)ctx; (void)data; (void)len; }
void Curl_MD5_final(unsigned char *result, void *ctx) { (void)result; (void)ctx; }
void Curl_md5it(unsigned char *out, const unsigned char *input) { (void)out; (void)input; }
void Curl_HMAC_init(void *ctx, const void *key, unsigned int len) { (void)ctx; (void)key; (void)len; }
void Curl_HMAC_update(void *ctx, const unsigned char *data, unsigned int len) { (void)ctx; (void)data; (void)len; }
void Curl_HMAC_final(void *ctx, unsigned char *out) { (void)ctx; (void)out; }
void Curl_HMAC_MD5(const unsigned char *key, int keylen, const unsigned char *data, int datalen, unsigned char *out) {
    (void)key; (void)keylen; (void)data; (void)datalen; (void)out;
}
void Curl_sha256it(unsigned char *out, const unsigned char *input) { (void)out; (void)input; }

/* Curl SSL config stubs */
int Curl_ssl_cert_status_request(void) { return 0; }
int Curl_ssl_cfilter_add(void *e, void *conn, int sockindex) { (void)e; (void)conn; (void)sockindex; return 0; }
int Curl_ssl_conn_config_match(void *d, void *conn, int sockindex) { (void)d; (void)conn; (void)sockindex; return 1; }
int Curl_ssl_conn_config_update(void *d, void *conn, int sockindex) { (void)d; (void)conn; (void)sockindex; return 0; }
int Curl_ssl_easy_config_complete(void *d, int sockindex) { (void)d; (void)sockindex; return 0; }
int Curl_ssl_easy_config_init(void *d, void *conn, int sockindex) { (void)d; (void)conn; (void)sockindex; return 0; }
int Curl_ssl_false_start(void *d) { (void)d; return 0; }
void *Curl_ssl_get_internals(void *d, int sockindex, int blobs, int n) { (void)d; (void)sockindex; (void)blobs; (void)n; return NULL; }
int Curl_ssl_supports(void *d) { (void)d; return 0; }
void *Curl_ssl_scache_create(void *d) { (void)d; return NULL; }
void Curl_ssl_scache_destroy(void *cache) { (void)cache; }

/* Curl proxy stubs */
int Curl_cf_h1_proxy_insert_after(void *cf, void *e) { (void)cf; (void)e; return 0; }
int Curl_cf_haproxy_insert_after(void *cf, void *e) { (void)cf; (void)e; return 0; }
int Curl_cf_ssl_insert_after(void *cf, void *e) { (void)cf; (void)e; return 0; }
int Curl_cf_ssl_proxy_insert_after(void *cf, void *e) { (void)cf; (void)e; return 0; }
int Curl_cf_https_setup(void *e, void *conn, int sockindex) { (void)e; (void)conn; (void)sockindex; return 0; }
int Curl_cf_socks_proxy_insert_after(void *cf, void *e) { (void)cf; (void)e; return 0; }

/* Other Curl stubs */
int Curl_conn_may_http3(void *e, void *conn) { (void)e; (void)conn; return 0; }
int Curl_idnconvert_hostname(void *conn, void *host) { (void)conn; (void)host; return 0; }
int Curl_build_unencoding_stack(void *d, void *conn, int early) { (void)d; (void)conn; (void)early; return 0; }
void Curl_all_content_encodings(void) {}

/* Curl share stubs */
void Curl_share_lock(void *d, int type, int acc) { (void)d; (void)type; (void)acc; }
void Curl_share_unlock(void *d, int type) { (void)d; (void)type; }

/* string stubs */
char *strdup(const char *s) {
    if (!s) return 0;
    int len = 0;
    while (s[len]) len++;
    char *n = _hx_malloc(len + 1);
    if (n) { for (int i = 0; i <= len; i++) n[i] = s[i]; }
    return n;
}

/* Curl_DIGEST_MD5 stub */
void Curl_DIGEST_MD5(void *d, void *resp) { (void)d; (void)resp; }

/* External declaration for printf-style functions used by wolfssl */
int log(int level, const char *fmt, ...) { (void)level; (void)fmt; return 0; }

/* More missing functions from curl core */
void *malloc(int size) { extern void *_hx_malloc(int); return _hx_malloc(size); }
int Curl_getaddrinfo(void *e, const char *host, int port, int *waitp) { (void)e; (void)host; (void)port; (void)waitp; return 0; }
void *Curl_ssl_scache_put(void *e, void *conn, int sockindex, void *ssl, void *ssl_session) { (void)e; (void)conn; (void)sockindex; (void)ssl; (void)ssl_session; return (void*)1; }
void *Curl_ssl_scache_take(void *e, void *conn, int sockindex) { (void)e; (void)conn; (void)sockindex; return NULL; }
void *wolfSSL_d2i_SSL_SESSION(void *s, const unsigned char **pp, int len) { (void)s; (void)pp; (void)len; return NULL; }
void Curl_ssl_session_destroy(void *session) { (void)session; }
void Curl_ssl_scache_return(void *e, void *ssl, void *ssl_session) { (void)e; (void)ssl; (void)ssl_session; }
void *Curl_ssl_cf_get_primary_config(void *cf) { (void)cf; return NULL; }
void *Curl_ssl_cf_get_config(void *cf, void *e) { (void)cf; (void)e; return NULL; }
void wolfSSL_ERR_clear_error(void) {}
void wolfSSL_CTX_sess_set_new_cb(void *ctx, void *cb) { (void)ctx; (void)cb; }
int Curl_ssl_cf_is_proxy(void *cf) { (void)cf; return 0; }
int Curl_parseX509(const char *hdr, const unsigned char *der, int derlen) { (void)hdr; (void)der; (void)derlen; return 0; }
int Curl_pin_peer_pubkey(void *d, const char *pinkey, int len) { (void)d; (void)pinkey; (void)len; return 0; }
void Curl_ssl_adjust_pollset(void *cf, void *d, void *ps) { (void)cf; (void)d; (void)ps; }
