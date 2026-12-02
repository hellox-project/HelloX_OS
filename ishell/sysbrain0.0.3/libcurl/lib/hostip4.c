/* hostip4.c — HelloX minimal IPv4 DNS resolver stub.
 * Only compiled for CURLRES_IPV4 builds.
 * Returns NULL to signal "not resolved" — the caller will handle
 * fallback. Real DNS resolution will be implemented later.
 */
#include "curl_setup.h"

#ifdef CURLRES_IPV4

#include <curl/curl.h>
#include "urldata.h"
#include "sendf.h"
#include "hostip.h"
#include "hash.h"
#include "share.h"
#include "url.h"
#include "curl_printf.h"
#include "curl_memory.h"
#include "memdebug.h"

struct Curl_addrinfo *Curl_ipv4_resolve_r(const char *hostname, int port)
{
    (void)hostname;
    (void)port;
    return NULL;
}

#endif /* CURLRES_IPV4 */
