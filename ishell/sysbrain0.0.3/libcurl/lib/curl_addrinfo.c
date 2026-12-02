/* curl_addrinfo.c — HelloX stub for addrinfo operations */
#include "curl_setup.h"
#include "curl_addrinfo.h"
#include "curl_printf.h"
#include "curl_memory.h"
#include "memdebug.h"

struct Curl_addrinfo *Curl_unix2addr(const char *path, bool *longpath,
                                      bool abstract)
{
    (void)path; (void)longpath; (void)abstract;
    return NULL;
}

void Curl_freeaddrinfo(struct Curl_addrinfo *ca)
{
    (void)ca;
}

#if !defined(HAVE_GETADDRINFO) || !defined(HAVE_GETADDRINFO_THREADSAFE)
struct Curl_addrinfo *Curl_he2ai(const struct hostent *he, int port)
{
    (void)he; (void)port;
    return NULL;
}
#endif

struct Curl_addrinfo *Curl_ip2addr(int af, const void *inaddr,
                                    const char *hostname, int port)
{
    (void)af; (void)inaddr; (void)hostname; (void)port;
    return NULL;
}

struct Curl_addrinfo *Curl_str2addr(char *dotted, int port)
{
    (void)dotted; (void)port;
    return NULL;
}

CURLcode Curl_addrinfo_callback(struct Curl_easy *data,
                                 int status,
                                 struct Curl_addrinfo *ai)
{
    (void)data; (void)status; (void)ai;
    return CURLE_OK;
}
