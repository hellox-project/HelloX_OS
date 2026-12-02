/* wolfssl_stubs.c — Stub implementations for wolfSSL functions missing
 * from our compiled wolfssl .o files due to conditional compilation.
 * These are functionally sufficient for SMTP STARTTLS on HelloX.
 */
typedef int bool;
#define true 1
#define false 0
#include <wolfssl/ssl.h>

void *wolfSSL_get_app_data(const WOLFSSL *ssl)
{
    (void)ssl;
    return NULL;
}

int wolfSSL_set_app_data(WOLFSSL *ssl, void *arg)
{
    (void)ssl;
    (void)arg;
    return WOLFSSL_SUCCESS;
}

WOLFSSL_X509_STORE *wolfSSL_X509_STORE_new(void)
{
    /* Return a non-NULL pointer; callers won't dereference it meaningfully */
    return (WOLFSSL_X509_STORE *)0x1;
}

void wolfSSL_X509_STORE_free(WOLFSSL_X509_STORE *store)
{
    (void)store;
}

int wolfSSL_X509_STORE_up_ref(WOLFSSL_X509_STORE *store)
{
    (void)store;
    return WOLFSSL_SUCCESS;
}

WOLFSSL_X509_STORE *wolfSSL_CTX_get_cert_store(const WOLFSSL_CTX *ctx)
{
    /* Return a dummy pointer */
    (void)ctx;
    return (WOLFSSL_X509_STORE *)0x1;
}

void wolfSSL_CTX_set_cert_store(WOLFSSL_CTX *ctx, WOLFSSL_X509_STORE *store)
{
    (void)ctx;
    (void)store;
}

int wolfSSL_CTX_set1_curves_list(WOLFSSL_CTX *ctx, const char *names)
{
    (void)ctx;
    (void)names;
    return WOLFSSL_SUCCESS;
}

int SSL_CTX_set_cipher_list(WOLFSSL_CTX *ctx, const char *str)
{
    (void)ctx;
    (void)str;
    return 1;
}

/* SSL session functions needed by libcurl wolfssl.c */
int wolfSSL_i2d_SSL_SESSION(WOLFSSL_SESSION *ses, unsigned char **pp)
{
    (void)ses;
    (void)pp;
    return 0;
}

long wolfSSL_SESSION_get_timeout(const WOLFSSL_SESSION *ses)
{
    (void)ses;
    return 3600; /* 1 hour default timeout */
}

long wolfSSL_SESSION_get_time(const WOLFSSL_SESSION *ses)
{
    (void)ses;
    return 0; /* epoch */
}

/* Curl_ssl_session_create — from curl vtls */
void *Curl_ssl_session_create(struct Curl_easy *data,
                              const unsigned char *id, size_t idlen,
                              const unsigned char *ssl_data, size_t ssl_datalen,
                              bool is_peer)
{
    (void)data;
    (void)id;
    (void)idlen;
    (void)ssl_data;
    (void)ssl_datalen;
    (void)is_peer;
    return NULL; /* Skip session caching */
}
