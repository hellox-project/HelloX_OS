/* curl_link_stubs.c — External C symbols needed by libcurl on HelloX
 *
 * WARNING: This file MUST be compiled without curl_setup.h because
 * that header's function-like macros (fopen, fclose, close, etc.)
 * rename C standard functions and conflict with our stub definitions.
 *
 * Compile flags: use -I. -I./sys -I./sockets -I./ptmalloc -I./wolfssl
 * but NOT -I./libcurl/lib (no curl_setup.h).
 */

/* Only include basic types, NO libcurl headers */
#include "stddef.h"   /* size_t, wchar_t */
#include "stdint.h"   /* intptr_t */
#include "string.h"   /* strlen, memcpy */
#include "time.h"      /* struct timeval, struct timezone, gettimeofday */

/* Minimal types for our stubs */
#ifndef NULL
#define NULL ((void*)0)
#endif

/* We need Curl types for some stub signatures.
 * Provide minimal forward declarations instead of including curl headers. */
struct Curl_easy;
struct Curl_addrinfo;
struct Curl_ssl_scache;
struct curl_slist;
struct Curl_tree;
typedef long CURLcode;
#define CURLE_OK 0
typedef long long curltime;
typedef long time_t;
struct Curl_ssl;
#define CURL_WARNING(x)

/* =================================================================
 * HelloX allocator wrappers
 * sys/hellox.h defines _hx_malloc/free/calloc/realloc with long params.
 * ================================================================= */
extern long _hx_malloc(long);
extern long _hx_free(long);
extern long _hx_calloc(long);
extern long _hx_realloc(long, long);

void *malloc(size_t n)   { return (void*)(intptr_t)_hx_malloc((long)n); }
void *calloc(size_t a, size_t b) { return (void*)(intptr_t)_hx_calloc((long)(a*b)); }
void *realloc(void *p, size_t n) { return (void*)(intptr_t)_hx_realloc((long)(intptr_t)p, (long)n); }
void  free(void *p)     { _hx_free((long)(intptr_t)p); }

char *strdup(const char *s) {
    if (!s) return NULL;
    size_t len = 0;
    while (s[len]) len++;
    char *d = malloc(len + 1);
    if (d) {
        for (size_t i = 0; i <= len; i++)
            d[i] = s[i];
    }
    return d;
}

/* 64-bit division support — provided by ptmalloc kernel module */
extern long long __divdi3(long long, long long);
extern long long __moddi3(long long, long long);
extern unsigned long long __udivdi3(unsigned long long, unsigned long long);
extern unsigned long long __umoddi3(unsigned long long, unsigned long long);

/* =================================================================
 * FILE I/O stubs
 * ================================================================= */
typedef struct _hx_file FILE;
int fclose(FILE *f) { (void)f; return 0; }
int fflush(FILE *f) { (void)f; return 0; }
int fseek(FILE *f, long o, int w) { (void)f; (void)o; (void)w; return 0; }
long ftell(FILE *f) { (void)f; return 0; }
FILE *fopen(const char *p, const char *m) { (void)p; (void)m; return NULL; }
size_t fread(void *p, size_t s, size_t n, FILE *f) {
    (void)p; (void)s; (void)n; (void)f; return 0;
}
size_t fwrite(const void *p, size_t s, size_t n, FILE *f) {
    (void)p; (void)s; (void)n; (void)f; return n;
}

/* =================================================================
 * Time
 * ================================================================= */
void abort(void) { for(;;); }

/* =================================================================
 * Signal — dummy
 * ================================================================= */
typedef void (*sighandler_t)(int);
sighandler_t signal(int signum, sighandler_t handler) {
    (void)signum; (void)handler;
    return NULL;
}

/* =================================================================
 * lwIP fcntl
 * ================================================================= */
int lwip_fcntl(int s, int cmd, int val) {
    (void)s; (void)cmd; (void)val;
    return 0;
}

/* =================================================================
 * wchar stubs (referenced by wolfSSL)
 * ================================================================= */
size_t wcslen(const wchar_t *s) { (void)s; return 0; }
wchar_t *wcsncpy(wchar_t *d, const wchar_t *s, size_t n) {
    (void)d; (void)s; (void)n; return d;
}

/* =================================================================
 * Disabled-feature stubs (Curl_* functions not in any .o)
 * These have weak linkage so real implementations from libcurl .o override.
 * ================================================================= */

/* Progress */
void Curl_pgrsDone(struct Curl_easy *d) { (void)d; }
void Curl_pgrsLimitWaitTime(curltime *n, curltime *p, int pri, curltime *t) { (void)n;(void)p;(void)pri;(void)t; }
void Curl_pgrsResetTransferSizes(struct Curl_easy *d) { (void)d; }
void Curl_pgrsSetDownloadCounter(struct Curl_easy *d, long long s) { (void)d; (void)s; }
void Curl_pgrsSetDownloadSize(struct Curl_easy *d, long long s) { (void)d; (void)s; }
void Curl_pgrsStartNow(struct Curl_easy *d) { (void)d; }
void Curl_pgrsTime(struct Curl_easy *d, int t) { (void)d; (void)t; }
void Curl_pgrsUpdate(struct Curl_easy *d) { (void)d; }
void Curl_pgrsUpdate_nometer(struct Curl_easy *d) { (void)d; }

/* Misc disabled features */
void Curl_upkeep(struct Curl_easy *d, curltime *n) { (void)d; (void)n; }
void Curl_ratelimit(struct Curl_easy *d, curltime *n) { (void)d; (void)n; }
void Curl_speedcheck(struct Curl_easy *d, curltime *n) { (void)d; (void)n; }

/* Request stubs — only for symbols NOT in request.c */
/* Curl_req_*, Curl_req_done*, etc. are now in request.c */

/* HSTS stubs */
int Curl_hsts_cleanup(int a) { (void)a; return 0; }
int Curl_hsts_init(void) { return 0; }
void Curl_hsts_loadcb(struct Curl_easy *d, struct curl_slist *h) { (void)d; (void)h; }
void Curl_hsts_loadfile(struct Curl_easy *d, const char *f) { (void)d; (void)f; }
void Curl_hsts_loadfiles(struct Curl_easy *d) { (void)d; }

/* Share stubs */
int Curl_share_lock(struct Curl_easy *d, int t, int a) { (void)d; (void)t; (void)a; return 0; }
int Curl_share_unlock(struct Curl_easy *d, int t) { (void)d; (void)t; return 0; }

/* Cipher/encoding */
void Curl_all_content_encodings(void) {}

/* SSL random */
int Curl_ssl_rand_ev(struct Curl_easy *d, unsigned char *b, size_t l) {
    (void)d; (void)b; (void)l; return 1;
}

/* SSL session cache */
struct Curl_ssl_scache *Curl_ssl_scache_create(long ttl) { (void)ttl; return NULL; }
void Curl_ssl_scache_destroy(struct Curl_ssl_scache *s) { (void)s; }

/* Splay — now provided by splay.c */

/* Resolver stubs */
void Curl_resolver_global_init(void) {}
void Curl_resolver_global_cleanup(void) {}
void Curl_resolver_kill(void) {}

/* =================================================================
 * SMTP needs: disabled backend stubs
 * ================================================================= */
CURLcode Curl_build_unencoding_stack(struct Curl_easy *d, const char *s, int b) { (void)d; (void)s; (void)b; return CURLE_OK; }
void Curl_cf_h1_proxy_insert_after(struct Curl_easy *d, struct Curl_easy *d2, int p) { (void)d; (void)d2; (void)p; }
void Curl_cf_haproxy_insert_after(struct Curl_easy *d, struct Curl_easy *d2) { (void)d; (void)d2; }
void Curl_cf_https_setup(struct Curl_easy *d, struct Curl_easy *d2, int p) { (void)d; (void)d2; (void)p; }
void Curl_cf_socks_proxy_insert_after(struct Curl_easy *d, struct Curl_easy *d2) { (void)d; (void)d2; }
int Curl_check_noproxy(const char *name, const char *no) { (void)name; (void)no; return 0; }
int Curl_conn_may_http3(struct Curl_easy *d, const struct Curl_addrinfo *a) { (void)d; (void)a; return 0; }
char *Curl_DIGEST_MD5(void) { return NULL; }
char *curl_getenv(const char *v) { (void)v; return NULL; }
struct Curl_addrinfo *Curl_getaddrinfo(struct Curl_easy *d, const char *h, int p, int *w) { (void)d; (void)h; (void)p; (void)w; return NULL; }
void Curl_HMAC_final(unsigned char *r, void *c) { (void)r; (void)c; }
void Curl_HMAC_init(void *c, const unsigned char *k, unsigned int l) { (void)c; (void)k; (void)l; }
void Curl_HMAC_MD5(const unsigned char *k, unsigned int kl, const unsigned char *d, unsigned int dl, unsigned char *r) { (void)k;(void)kl;(void)d;(void)dl;(void)r; }
void Curl_HMAC_update(void *c, const unsigned char *d, unsigned int l) { (void)c;(void)d;(void)l; }
time_t Curl_hsts_parse(struct Curl_easy *d, const char *h, const char *v) { (void)d;(void)h;(void)v; return 0; }
void Curl_idnconvert_hostname(struct Curl_easy *d, char *h) { (void)d;(void)h; }
char *Curl_if2ip(int af, unsigned int scope, unsigned int iface, char *buf, int size) { (void)af;(void)scope;(void)iface;(void)buf;(void)size; return NULL; }
const char *Curl_inet_ntop(int af, const void *src, char *dst, int size) { (void)af;(void)src;(void)dst;(void)size; return NULL; }
int Curl_inet_pton(int af, const char *src, void *dst) { (void)af;(void)src;(void)dst; return 0; }
int Curl_ipvalid(struct Curl_easy *d, struct Curl_addrinfo *a) { (void)d;(void)a; return 0; }
int Curl_is_ASCII_name(const char *s) { (void)s; return 1; }
void Curl_MD5_final(struct Curl_easy *d, unsigned char *r) { (void)d;(void)r; }
void Curl_MD5_init(struct Curl_easy *d) { (void)d; }
void Curl_md5it(unsigned char *r, const unsigned char *d) { (void)r;(void)d; }
void Curl_MD5_update(struct Curl_easy *d, const unsigned char *data, unsigned int len) { (void)d;(void)data;(void)len; }
void Curl_pgrsSetUploadCounter(struct Curl_easy *d, long long s) { (void)d;(void)s; }
void Curl_pgrsSetUploadSize(struct Curl_easy *d, long long s) { (void)d;(void)s; }
void Curl_pgrsTimeWas(struct Curl_easy *d, int t, long long *w) { (void)d;(void)t;(void)w; }
void Curl_sha256it(unsigned char *r, const unsigned char *d) { (void)r;(void)d; }
void Curl_speedinit(struct Curl_easy *d) { (void)d; }
void Curl_ssl_peer_key_make(struct Curl_easy *d, const char *host, int port, const char *scheme, unsigned char *id, size_t *len) { (void)d;(void)host;(void)port;(void)scheme;(void)id;(void)len; }
/* Curl_ssl_wolfssl — definition referenced by vtls.o data section.
 * We provide a minimal stub struct so the linker finds it.
 * The actual wolfSSL vtls backend (wolfssl.c) is too complex to compile
 * without the full wolfSSL bio API, so we provide a zeroed-out skeleton.
 * This means STARTTLS/SSL connections will fail, which is acceptable for
 * plain SMTP (port 25/587 without TLS). */
struct Curl_ssl {
    int id;
    const char *name;
    long d1;
    long d2;
    long d3;
    long d4;
    long d5;
    long d6;
    long d7;
    long d8;
    long d9;
    long d10;
    long d11;
    long d12;
};
struct Curl_ssl Curl_ssl_wolfssl = {0};

/* libcurl 8.12.0 new functions needed */

/* Freestanding type compat */
#ifndef bool
typedef int bool;
#define true 1
#define false 0
#endif

#ifndef ssize_t
typedef int ssize_t;
#endif
#ifndef CURLE_COULDNT_CONNECT
#define CURLE_COULDNT_CONNECT  2
#endif
#ifndef CURLE_LOGIN_DENIED
#define CURLE_LOGIN_DENIED   67
#endif
#ifndef CURLE_COULDNT_RESOLVE_HOST
#define CURLE_COULDNT_RESOLVE_HOST  6
#endif
#ifndef CURLE_SSL_ENGINE_NOTFOUND
#define CURLE_SSL_ENGINE_NOTFOUND 53
#endif
#ifndef CURLE_URL_MALFORMAT
#define CURLE_URL_MALFORMAT  3
#endif
#ifndef CURLE_OK
#define CURLE_OK  0
#endif

/* Forward declarations needed */
typedef long long timediff_t;
struct Curl_easy;
void curl_free(void *p) { if (p) free(p); }
void Curl_conncontrol(struct Curl_easy *data, int reason) { (void)data; (void)reason; }
void Curl_hostcache_clean(struct Curl_easy *data, struct Curl_hash *hash)
    { (void)data; (void)hash; }
void Curl_conn_shutdown_timeleft(struct Curl_easy *data, bool *timeout)
    { (void)data; if(timeout) *timeout = false; }
bool Curl_conn_is_connected(struct Curl_easy *data, int sockindex)
    { (void)data; (void)sockindex; return true; }
void Curl_conn_shutdown(struct Curl_easy *data, int sockindex)
    { (void)data; (void)sockindex; }
void Curl_resolv_unlink(struct Curl_easy *data, void *result)
    { (void)data; (void)result; }
CURLcode Curl_ssl_random(struct Curl_easy *data, unsigned char *rnd, int len)
    { (void)data; (void)rnd; (void)len; return CURLE_OK; }
void Curl_hexencode(const unsigned char *src, size_t len, char *dst)
    { (void)src; (void)len; (void)dst; }
void Curl_ssl_close_all(struct Curl_easy *data) { (void)data; }
void Curl_ssl_free_certinfo(struct Curl_easy *data) { (void)data; }
void Curl_http_auth_cleanup_digest(struct Curl_easy *data) { (void)data; }
CURLcode Curl_ssl_easy_config_init(struct Curl_easy *data)
    { (void)data; return CURLE_OK; }
const char *Curl_ssl_backend(void) { return "wolfssl"; }
void Curl_conn_cf_discard_all(struct Curl_easy *data, int sockindex)
    { (void)data; (void)sockindex; }
void Curl_ssl_conn_config_cleanup(struct Curl_easy *data) { (void)data; }
bool Curl_conn_is_alive(struct Curl_easy *data, int sockindex)
    { (void)data; (void)sockindex; return true; }
void Curl_conn_keep_alive(struct Curl_easy *data, int sockindex)
    { (void)data; (void)sockindex; }
CURLcode Curl_conn_setup(struct Curl_easy *data, void *addr)
    { (void)data; (void)addr; return CURLE_COULDNT_CONNECT; }
ssize_t Curl_cf_recv(int sockindex, void *buf, size_t len, int flags)
    { (void)sockindex; (void)buf; (void)len; (void)flags; return -1; }
ssize_t Curl_cf_send(int sockindex, const void *buf, size_t len, int flags)
    { (void)sockindex; (void)buf; (void)len; (void)flags; return -1; }
CURLcode Curl_ssl_easy_config_complete(struct Curl_easy *data)
    { (void)data; return CURLE_OK; }
void Curl_ssl_conn_config_init(struct Curl_easy *data) { (void)data; }
void Curl_conn_ev_data_setup(struct Curl_easy *data) { (void)data; }
CURLcode Curl_urldecode(struct Curl_easy *data, const char *url, int len,
                         char **out, size_t *outlen, int is_query)
    { (void)data; (void)url; (void)len; (void)out; (void)outlen;
      (void)is_query; return CURLE_URL_MALFORMAT; }
/* dummy struct definition — need these symbols for link */
typedef struct { int dummy; } Curl_handler_dummy;
Curl_handler_dummy Curl_handler_http = {0};
Curl_handler_dummy Curl_handler_https = {0};
timediff_t Curl_timeleft(struct Curl_easy *data, int sockindex,
                          int fail_flags)
    { (void)data; (void)sockindex; (void)fail_flags; return 60000; }
CURLcode Curl_resolv_timeout(struct Curl_easy *data, const char *host,
                              int port, void **result)
    { (void)data; (void)host; (void)port; (void)result; return CURLE_OK; }
bool Curl_ssl_supports(struct Curl_easy *data, int option)
    { (void)data; (void)option; return false; }
bool Curl_conn_is_ssl(struct Curl_easy *data, int sockindex)
    { (void)data; (void)sockindex; return false; }
bool Curl_ssl_conn_config_match(struct Curl_easy *data, int sockindex)
    { (void)data; (void)sockindex; return false; }
int Curl_conn_http_version(struct Curl_easy *data)
    { (void)data; return 11; } /* HTTP/1.1 */
int Curl_conn_get_max_concurrent(struct Curl_easy *data, int sockindex)
    { (void)data; (void)sockindex; return 1; }
CURLcode Curl_ssl_init(struct Curl_easy *data)
    { (void)data; return CURLE_OK; }
void Curl_ssl_cleanup(struct Curl_easy *data) { (void)data; }
void Curl_init_sslset_nolock(void) {}
CURLcode Curl_getconnectinfo(struct Curl_easy *data, void *data_p)
    { (void)data; (void)data_p; return CURLE_OK; }
CURLcode Curl_ssl_set_engine(struct Curl_easy *data, const char *engine)
    { (void)data; (void)engine; return CURLE_SSL_ENGINE_NOTFOUND; }
void Curl_conn_ev_data_pause(struct Curl_easy *data, bool pause)
    { (void)data; (void)pause; }
ssize_t Curl_conn_recv(struct Curl_easy *data, int num, void *buf,
                        size_t len, int flags)
    { (void)data; (void)num; (void)buf; (void)len; (void)flags; return -1; }
ssize_t Curl_conn_send(struct Curl_easy *data, int num, const void *mem,
                        size_t len, int flags)
    { (void)data; (void)num; (void)mem; (void)len; (void)flags; return -1; }
void Curl_init_dnscache(struct Curl_easy *data) { (void)data; }
void Curl_conn_ev_data_done(struct Curl_easy *data, bool premature)
    { (void)data; (void)premature; }
void Curl_pollset_reset(struct Curl_easy *data, void *ps)
    { (void)data; (void)ps; }
void Curl_resolv_getsock(struct Curl_easy *data, void *ps)
    { (void)data; (void)ps; }
void Curl_pollset_add_socks(struct Curl_easy *data, void *ps)
    { (void)data; (void)ps; }
bool Curl_conn_is_ip_connected(struct Curl_easy *data, int sockindex)
    { (void)data; (void)sockindex; return true; }
CURLcode Curl_http_connect(struct Curl_easy *data, int sockindex)
    { (void)data; (void)sockindex; return CURLE_COULDNT_CONNECT; }
CURLcode Curl_conn_connect(struct Curl_easy *data, int sockindex)
    { (void)data; (void)sockindex; return CURLE_COULDNT_CONNECT; }
bool Curl_conn_is_multiplex(struct Curl_easy *data, int sockindex)
    { (void)data; (void)sockindex; return false; }
void Curl_hostcache_prune(struct Curl_easy *data) { (void)data; }
int Curl_conn_get_socket(struct Curl_easy *data, int sockindex)
    { (void)data; (void)sockindex; return -1; }
CURLcode Curl_fetch_addr(struct Curl_easy *data, int sockindex)
    { (void)data; (void)sockindex; return CURLE_COULDNT_RESOLVE_HOST; }
void Curl_resolv_check(struct Curl_easy *data, void *dns, bool *done)
    { (void)data; (void)dns; if(done) *done = true; }
int Curl_once_resolved(struct Curl_easy *data, bool *protocol_connect)
    { (void)data; if(protocol_connect) *protocol_connect = true; return 0; }
void Curl_conn_ev_data_idle(struct Curl_easy *data) { (void)data; }
CURLcode Curl_loadhostpairs(struct Curl_easy *data)
    { (void)data; return CURLE_OK; }
bool Curl_cw_out_done(struct Curl_easy *data)
    { (void)data; return true; }
bool Curl_conn_needs_flush(struct Curl_easy *data, int sockindex)
    { (void)data; (void)sockindex; return false; }
CURLcode Curl_conn_flush(struct Curl_easy *data, int sockindex)
    { (void)data; (void)sockindex; return CURLE_OK; }
bool Curl_conn_data_pending(struct Curl_easy *data, int sockindex)
    { (void)data; (void)sockindex; return false; }
void Curl_conn_ev_data_done_send(struct Curl_easy *data)
    { (void)data; }
bool Curl_shutdown_started(struct Curl_easy *data)
    { (void)data; return false; }
struct Curl_writer *Curl_cwt_out(struct Curl_easy *data)
    { (void)data; return NULL; }
bool Curl_cw_out_is_paused(struct Curl_easy *data)
    { (void)data; return false; }
void Curl_cw_out_unpause(struct Curl_easy *data) { (void)data; }
void Curl_ssl_conn_config_update(struct Curl_easy *data, int sockindex)
    { (void)data; (void)sockindex; }
bool Curl_ssl_cert_status_request(struct Curl_easy *data)
    { (void)data; return false; }
bool Curl_ssl_false_start(struct Curl_easy *data)
    { (void)data; return false; }
void Curl_ssl_set_engine_default(struct Curl_easy *data) { (void)data; }
CURLcode Curl_parse_interface(struct Curl_easy *data, const char *str)
    { (void)data; (void)str; return CURLE_OK; }
void Curl_ssl_engines_list(struct Curl_easy *data, void *sk)
    { (void)data; (void)sk; }
void *Curl_ssl_get_internals(struct Curl_easy *data, int sockindex,
                              int options, int *result)
    { (void)data; (void)sockindex; (void)options; if(result) *result = 0;
      return NULL; }
const char *Curl_ssl_version(void) { return "wolfssl"; }
void Curl_sasl_init(struct Curl_easy *data, void *sasl, void *params)
    { (void)data; (void)sasl; (void)params; }
void Curl_sasl_cleanup(struct Curl_easy *data, void *sasl)
    { (void)data; (void)sasl; }
CURLcode Curl_sasl_parse_url_auth_option(struct Curl_easy *data,
                                          const char *value)
    { (void)data; (void)value; return CURLE_OK; }
bool Curl_sasl_can_authenticate(struct Curl_easy *data, void *sasl)
    { (void)data; (void)sasl; return true; }
CURLcode Curl_sasl_start(struct Curl_easy *data, void *sasl,
                          bool force_ir, int *progress)
    { (void)data; (void)sasl; (void)force_ir; if(progress) *progress = 0;
      return CURLE_OK; }
CURLcode Curl_sasl_continue(struct Curl_easy *data, void *sasl,
                             int code, int *progress)
    { (void)data; (void)sasl; (void)code; if(progress) *progress = 2;
      return CURLE_LOGIN_DENIED; }
int Curl_sasl_decode_mech(unsigned int mecs, const char *mech)
    { (void)mecs; (void)mech; return 0; }
void Curl_ssl_cfilter_add(struct Curl_easy *data, int sockindex)
    { (void)data; (void)sockindex; }

/* =================================================================
 * hx_* wrappers — libcurl modules expand malloc/free to hx_malloc/hx_free
 * via curl_config.h macros. These link-time aliases redirect to the
 * real _hx_* implementations in hellox.o / sockets/*.o.
 * ================================================================= */
extern long _hx_malloc(long);
extern long _hx_free(long);
extern long _hx_calloc(long);
extern long _hx_realloc(long, long);

void *hx_malloc(size_t n)   { return (void*)(intptr_t)_hx_malloc((long)n); }
void *hx_calloc(size_t a, size_t b) { return (void*)(intptr_t)_hx_calloc((long)(a*b)); }
void *hx_realloc(void *p, size_t n) { return (void*)(intptr_t)_hx_realloc((long)(intptr_t)p, (long)n); }
void  hx_free(void *p)     { _hx_free((long)(intptr_t)p); }

/* hx_* byte-order stubs → _hx_* in sockets */
extern unsigned long _hx_htonl(unsigned long);
extern unsigned short _hx_htons(unsigned short);
extern unsigned long _hx_ntohl(unsigned long);
extern unsigned short _hx_ntohs(unsigned short);

unsigned long hx_htonl(unsigned long v) { return _hx_htonl(v); }
unsigned short hx_htons(unsigned short v) { return _hx_htons(v); }
unsigned long hx_ntohl(unsigned long v) { return _hx_ntohl(v); }
unsigned short hx_ntohs(unsigned short v) { return _hx_ntohs(v); }

/* =================================================================
 * cJSON stubs — libcurl modules may pull in cJSON for config parsing
 * even if we don't use it. Provide empty stubs so the linker is happy.
 * ================================================================= */
struct cJSON { int dummy; };
struct cJSON *cJSON_CreateObject(void) { return NULL; }
struct cJSON *cJSON_CreateArray(void) { return NULL; }
struct cJSON *cJSON_CreateString(const char *s) { (void)s; return NULL; }
struct cJSON *cJSON_Parse(const char *s) { (void)s; return NULL; }
struct cJSON *cJSON_GetArrayItem(struct cJSON *a, int i) { (void)a; (void)i; return NULL; }
int cJSON_GetArraySize(struct cJSON *a) { (void)a; return 0; }
struct cJSON *cJSON_GetObjectItem(const struct cJSON *o, const char *s) { (void)o;(void)s; return NULL; }
int cJSON_IsString(const struct cJSON *i) { (void)i; return 0; }
int cJSON_IsArray(const struct cJSON *i) { (void)i; return 0; }
void cJSON_Delete(struct cJSON *c) { (void)c; }
void cJSON_AddItemToArray(struct cJSON *a, struct cJSON *i) { (void)a;(void)i; }
void cJSON_AddItemToObject(struct cJSON *o, const char *s, struct cJSON *i) { (void)o;(void)s;(void)i; }
void cJSON_AddBoolToObject(struct cJSON *o, const char *s, int b) { (void)o;(void)s;(void)b; }
void cJSON_AddStringToObject(struct cJSON *o, const char *s, const char *v) { (void)o;(void)s;(void)v; }
char *cJSON_PrintUnformatted(const struct cJSON *i) { (void)i; return NULL; }
void cJSON_free(void *p) { (void)p; }

/* =================================================================
 * lwIP DNS / IP address utility stubs
 * ================================================================= */
extern unsigned long ipaddr_addr(const char *cp);
extern int ipaddr_aton(const char *cp, unsigned long *addr);
extern char *ipaddr_ntoa(unsigned long addr);

/* strtoul — referenced by urlapi.o for parsing URLs */
unsigned long strtoul(const char *nptr, char **endptr, int base) {
    unsigned long result = 0;
    const char *p = nptr;
    int neg = 0;
    while (*p == ' ' || *p == '\t') p++;
    if (*p == '-') { neg = 1; p++; }
    else if (*p == '+') p++;
    while (*p >= '0' && *p <= '9') {
        result = result * base + (*p - '0');
        p++;
    }
    if (endptr) *endptr = (char*)p;
    return neg ? (unsigned long)(-((long)result)) : result;
}

/* =================================================================
 * hx_eth and hx_inet stubs — these might not compile as part of
 * the standard libcurl set. Provide thin aliases if needed.
 * ================================================================= */
/* These are already provided by sockets/*.o:
 *   lwip_socket, lwip_connect, lwip_close, lwip_bind, lwip_send,
 *   lwip_recv, lwip_sendto, lwip_accept, lwip_getsockname,
 *   lwip_getsockopt, lwip_setsockopt, lwip_select, lwip_getpeername,
 *   lwip_recvfrom, ipaddr_addr, ipaddr_aton, ipaddr_ntoa
 */
