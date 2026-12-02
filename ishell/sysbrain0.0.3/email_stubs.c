/* email_stubs.c — Link stubs for libcurl-based email_main
 *
 * Provides 82 symbols that are otherwise undefined when linking
 * email_main.o + libcurl .o + sysbrain .o for HelloX.
 *
 * Compile: clang -m32 -nostdinc -nostdlib -ffreestanding -fno-builtin \
 *           -D__GNUC__=4 -D__i386__ -D_POSIX_ \
 *           -I. -I./ptmalloc -I./sockets \
 *           -c email_stubs.c -o email_stubs.o
 */

#include "stddef.h"
#include "stdint.h"
#include "string.h"
#include "time.h"
#include <stdarg.h>

#ifndef NULL
#define NULL ((void*)0)
#endif

/* ========== Memory (redirect to _hx_*) ========== */
extern long _hx_malloc(long);
extern long _hx_free(long);
extern long _hx_calloc(long);
extern long _hx_realloc(long,long);

/* Debug print via PrintChar */
extern void PrintChar(char);
static void debug_print(const char *s) { while(*s) { PrintChar(*s); s++; } }
static void debug_hex(unsigned long v) {
    char buf[11]; int i=10; buf[i]=0;
    while(i>2){ buf[--i]="0123456789ABCDEF"[v&0xF]; v>>=4; }
    buf[--i]='x'; buf[--i]='0';
    debug_print(buf);
}

void *malloc(size_t n)   {
    void *p = (void*)(intptr_t)_hx_malloc((long)n);
    debug_print("malloc("); debug_hex(n); debug_print(")=0x"); debug_hex((unsigned long)(intptr_t)p); debug_print("\n");
    return p;
}
void *calloc(size_t a, size_t b) {
    size_t sz = a*b;
    void *p = (void*)(intptr_t)_hx_calloc((long)sz);
    debug_print("calloc("); debug_hex(sz); debug_print(")=0x"); debug_hex((unsigned long)(intptr_t)p); debug_print("\n");
    return p;
}
void *realloc(void *p, size_t n) {
    void *q = (void*)(intptr_t)_hx_realloc((long)(intptr_t)p,(long)n);
    debug_print("realloc(0x"); debug_hex((unsigned long)(intptr_t)p); debug_print(","); debug_hex(n); debug_print(")=0x"); debug_hex((unsigned long)(intptr_t)q); debug_print("\n");
    return q;
}
void  free(void *p)      {
    /* debug_print("free(0x"); debug_hex((unsigned long)(intptr_t)p); debug_print(")\n"); */
    if (!p) return;
    _hx_free((long)(intptr_t)p);
}

/* ========== Memory (hx_* wrappers, expanded by curl_config.h macros) ========== */
void *hx_malloc(size_t n)   { return malloc(n); }
void *hx_calloc(size_t a, size_t b) { return calloc(a,b); }
void *hx_realloc(void *p, size_t n) { return realloc(p,n); }
void  hx_free(void *p)      { free(p); }

/* ========== Byte order ========== */
extern unsigned long _hx_htonl(unsigned long);
extern unsigned short _hx_htons(unsigned short);
extern unsigned long _hx_ntohl(unsigned long);
extern unsigned short _hx_ntohs(unsigned short);
unsigned long hx_htonl(unsigned long v) { return _hx_htonl(v); }
unsigned short hx_htons(unsigned short v) { return _hx_htons(v); }
unsigned long hx_ntohl(unsigned long v) { return _hx_ntohl(v); }
unsigned short hx_ntohs(unsigned short v) { return _hx_ntohs(v); }

/* ========== Misc strings ========== */
char *strdup(const char *s) {
    if (!s) return NULL;
    size_t len=0; while(s[len])len++;
    char *d=malloc(len+1); if(d){size_t i;for(i=0;i<=len;i++)d[i]=s[i];} return d;
}

unsigned long strtoul(const char *nptr, char **endptr, int base) {
    unsigned long r=0; const char *p=nptr; int neg=0;
    while(*p==' '||*p=='\t')p++;
    if(*p=='-'){neg=1;p++;}else if(*p=='+')p++;
    while(*p>='0'&&*p<='9'){r=r*base+(*p-'0');p++;}
    if(endptr)*endptr=(char*)p;
    return neg?(unsigned long)(-(long)r):r;
}

size_t wcslen(const wchar_t *s) { (void)s; return 0; }
wchar_t *wcsncpy(wchar_t *d, const wchar_t *s, size_t n) { (void)d;(void)s;(void)n; return d; }
int getchar(void) { return -1; }
char *getcwd(char *buf, size_t size) { (void)buf;(void)size; return NULL; }
void abort(void) { for(;;); }

/* ========== printf family (HelloX stdio.h maps printf -> _hx_printf) ========== */
extern void PrintChar(char);
int _hx_sprintf(char *buf, const char *fmt, ...) { (void)buf;(void)fmt; return 0; }
int _hx_snprintf(char *buf, size_t n, const char *fmt, ...) { (void)buf;(void)n;(void)fmt; return 0; }
int _hx_printf(const char *fmt, ...) { (void)fmt; return 0; }

/* ========== lwIP fcntl stub ========== */
int lwip_fcntl(int s, int cmd, int val) { (void)s;(void)cmd;(void)val; return 0; }

/* ========== cJSON stubs ========== */
struct cJSON { int dummy; };
struct cJSON *cJSON_CreateObject(void) { return NULL; }
struct cJSON *cJSON_CreateArray(void) { return NULL; }
struct cJSON *cJSON_Parse(const char *s) { (void)s; return NULL; }
struct cJSON *cJSON_GetArrayItem(struct cJSON *a, int i) { (void)a;(void)i; return NULL; }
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

/* ========== Curl_* stubs for things we don't need (HTTP proxy, SOCKS, HTTP3, etc.) ========== */
typedef struct Curl_easy Curl_easy;
typedef struct connectdata connectdata;

/* Content encoding */
void Curl_all_content_encodings(void) {}
void Curl_build_unencoding_stack(Curl_easy *data, const char *s) { (void)data;(void)s; }

/* HTTP proxy */
void Curl_cf_h1_proxy_insert_after(Curl_easy *data, struct connectdata *conn) { (void)data;(void)conn; }
void Curl_cf_haproxy_insert_after(Curl_easy *data, struct connectdata *conn) { (void)data;(void)conn; }
void Curl_cf_https_setup(Curl_easy *data, struct connectdata *conn, int sockindex) { (void)data;(void)conn;(void)sockindex; }
void Curl_cf_socks_proxy_insert_after(Curl_easy *data, struct connectdata *conn) { (void)data;(void)conn; }
void Curl_check_noproxy(const char *name) { (void)name; }
int Curl_conn_may_http3(Curl_easy *data, const struct connectdata *conn) { (void)data;(void)conn; return 0; }
void Curl_DIGEST_MD5(void) {}

/* DNS — provide hardcoded IP for smtp.163.com (111.124.203.45) */
/* We need the full struct definitions from libcurl and HelloX sockets.
 * Since HelloX socket API uses different struct layouts, we allocate
 * a proper sockaddr_in via HelloX malloc and build the addrinfo manually. */
#include "sockets.h"

/* Forward declare the libcurl Curl_addrinfo struct (from curl_addrinfo.h) */
struct Curl_addrinfo {
  int                   ai_flags;
  int                   ai_family;
  int                   ai_socktype;
  int                   ai_protocol;
  int                   ai_addrlen;   /* curl_socklen_t = int on i386 */
  char                 *ai_canonname;
  struct sockaddr      *ai_addr;
  struct Curl_addrinfo *ai_next;
};

int Curl_getaddrinfo(Curl_easy *data, const char *h, int port, int *w) {
    (void)data; (void)h; (void)port; (void)w;
    /* Allocate Curl_addrinfo */
    struct Curl_addrinfo *ai = calloc(1, sizeof(struct Curl_addrinfo));
    /* Allocate and fill sockaddr_in (HelloX version) */
    /* HelloX sockaddr_in layout: u8_t sin_len, u8_t sin_family, u16_t sin_port, struct in_addr sin_addr, char sin_zero[8] */
    /* Total: 1 + 1 + 2 + 4 + 8 = 16 bytes, same as standard */
    struct sockaddr_in *sa = calloc(1, sizeof(struct sockaddr_in));
    if (!ai || !sa) {
        if (ai) free(ai);
        if (sa) free(sa);
        return 0;
    }
    /* sin_family */
    sa->sin_family = 2; /* AF_INET */
    /* sin_port in network byte order */
    sa->sin_port = htons((unsigned short)(port & 0xFFFF));
    /* IP: 111.124.203.45 = 0x6F.7C.CB.2D (network byte order = big-endian) */
    sa->sin_addr.s_addr = htonl(0x6F7CCB2D);

    /* Fill Curl_addrinfo */
    ai->ai_family = 2;    /* AF_INET */
    ai->ai_socktype = 1;  /* SOCK_STREAM */
    ai->ai_protocol = 6;  /* IPPROTO_TCP */
    ai->ai_addrlen = 16;  /* sizeof(sockaddr_in) */
    ai->ai_addr = (struct sockaddr *)sa;
    ai->ai_next = NULL;

    *w = 0;  /* synchronous, no wait */
    return (int)(intptr_t)ai;
}
char *curl_getenv(const char *v) { (void)v; return NULL; }

/* HMAC */
void Curl_HMAC_final(void) {}
void Curl_HMAC_init(void) {}
void Curl_HMAC_MD5(void) {}
void Curl_HMAC_update(void) {}

/* HSTS */
void Curl_hsts_parse(Curl_easy *data, const char *s) { (void)data;(void)s; }

/* IDN */
int Curl_idnconvert_hostname(Curl_easy *data, char *host) { (void)data;(void)host; return 0; }

/* IP */
void Curl_if2ip(Curl_easy *data, int af) { (void)data;(void)af; }
/* IP address translation — needed for DNS resolution to work */
int Curl_inet_pton(int af, const char *src, void *dst) {
    (void)af; (void)src; (void)dst; return -1; /* not an IP */
}
const char *Curl_inet_ntop(int af, const void *src, char *dst, size_t size) {
    (void)size;
    if (af == 2 && dst) {  /* AF_INET = 2 */
        const unsigned char *b = (const unsigned char *)src;
        /* Format: xxx.xxx.xxx.xxx */
        dst[0] = '0' + (b[0]/100) % 10;
        dst[1] = '0' + (b[0]/10) % 10;
        dst[2] = '0' + b[0] % 10;
        dst[3] = '.'; 
        /* Strip leading zeros (IP convention: no leading zeros) */
        /* Actually simpler: use snprintf-style approach */
        /* Better approach: manually format without leading zeros */
        int o = 0;
        for (int bi = 0; bi < 4; bi++) {
            if (bi > 0) dst[o++] = '.';
            int v = b[bi];
            if (v >= 100) { dst[o++] = '0' + v/100; v %= 100; }
            if (v >= 10)  { dst[o++] = '0' + v/10; v %= 10; }
            dst[o++] = '0' + v;
            if (o >= (int)size - 1) break;
        }
        dst[o] = '\0';
        return dst;
    }
    return NULL;
}
int Curl_ipvalid(Curl_easy *data, struct connectdata *conn) { (void)data;(void)conn; return 1; } /* OK */
int Curl_is_ASCII_name(const char *h) { (void)h; return 1; }

/* MD5 */
void Curl_MD5_final(void) {}
void Curl_MD5_init(void) {}
void Curl_MD5_update(void) {}
void Curl_md5it(unsigned char *out, const unsigned char *in) { (void)out;(void)in; }

/* SHA */
void Curl_sha256it(unsigned char *out, const unsigned char *in, size_t inlen) { (void)out;(void)in;(void)inlen; }

/* Share */
void Curl_share_lock(Curl_easy *data, int s, int a) { (void)data;(void)s;(void)a; }
void Curl_share_unlock(Curl_easy *data, int s) { (void)data;(void)s; }

/* SSL peer & session cache */
void Curl_ssl_peer_key_make(Curl_easy *data, const struct connectdata *conn, void *k) { (void)data;(void)conn;(void)k; }
void Curl_ssl_scache_create(void) {}
void Curl_ssl_scache_destroy(void) {}

/* ========== wolfSSL stubs ========== */
/* Note: We DON'T actually need SSL (port 25, plain SMTP).
 * But libcurl vtls module references Curl_ssl_wolfssl as a struct.
 *
 * The struct Curl_ssl is defined in vtls_int.h:
 *   struct curl_ssl_backend { curl_sslbackend id; const char *name; }; // 8 bytes
 *   + unsigned int supports (4)
 *   + size_t sizeof_ssl_backend_data (4)
 *   + ~22 function pointers (each 4 bytes for i386)
 * Total ~96 bytes. We define it with all NULL/0 so libcurl skips it safely.
 */

/* Dummy Curl_ssl_wolfssl struct for libcurl vtls link.
 * All NULL -> libcurl falls back to plain TCP gracefully. */
struct Curl_ssl_dummy {
    int          id;        /* curl_sslbackend id */
    const char  *name;      /* backend name string */
    unsigned int supports;  /* bitfield */
    int          sizeof_ssl_backend_data;
    /* function pointers follow, all NULL */
    void *f[22];
};
const struct Curl_ssl_dummy Curl_ssl_wolfssl = {
    .id = 0,    /* CURLSSLBACKEND_NONE */
    .name = "wolfssl",
    .supports = 0,
    .sizeof_ssl_backend_data = 0,
    .f = { NULL }
};

typedef struct WOLFSSL WOLFSSL;
typedef struct WOLFSSL_CTX WOLFSSL_CTX;
typedef struct WOLFSSL_METHOD WOLFSSL_METHOD;

int wolfSSL_Init(void) { return 0; }
int wolfSSL_Cleanup(void) { return 0; }
WOLFSSL_CTX *wolfSSL_CTX_new(WOLFSSL_METHOD *m) { (void)m; return NULL; }
WOLFSSL_METHOD *wolfTLSv1_2_client_method(void) { return NULL; }
int wolfSSL_CTX_UseSNI(WOLFSSL_CTX *c, int t, const char *s, unsigned short sl) { (void)c;(void)t;(void)s;(void)sl; return -1; }
int wolfSSL_CTX_load_verify_buffer(WOLFSSL_CTX *c, const unsigned char *b, long sz, int f) { (void)c;(void)b;(void)sz;(void)f; return -1; }
void wolfSSL_CTX_set_verify(WOLFSSL_CTX *c, int m, void *vcb) { (void)c;(void)m;(void)vcb; }
void wolfSSL_CTX_free(WOLFSSL_CTX *c) { (void)c; }
WOLFSSL *wolfSSL_new(WOLFSSL_CTX *c) { (void)c; return NULL; }
int wolfSSL_set_fd(WOLFSSL *s, int fd) { (void)s;(void)fd; return -1; }
int wolfSSL_get_fd(const WOLFSSL *s) { (void)s; return -1; }
int wolfSSL_connect(WOLFSSL *s) { (void)s; return -1; }
int wolfSSL_write(WOLFSSL *s, const void *b, int sz) { (void)s;(void)b;(void)sz; return -1; }
int wolfSSL_read(WOLFSSL *s, void *b, int sz) { (void)s;(void)b;(void)sz; return -1; }
void wolfSSL_free(WOLFSSL *s) { (void)s; }
int wolfSSL_get_error(WOLFSSL *s, int r) { (void)s;(void)r; return -1; }
void wolfSSL_Debugging_ON(void) {}
void wolfSSL_SSLSetIORecv(WOLFSSL *s, void *cb, void *ctx) { (void)s;(void)cb;(void)ctx; }
void wolfSSL_SSLSetIOSend(WOLFSSL *s, void *cb, void *ctx) { (void)s;(void)cb;(void)ctx; }
