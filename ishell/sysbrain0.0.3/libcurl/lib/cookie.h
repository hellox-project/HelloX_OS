/* cookie.h — stub for HelloX (cookies disabled) */
#ifndef HEADER_CURL_COOKIE_H
#define HEADER_CURL_COOKIE_H

#include "curl_setup.h"
#include <curl/curl.h>
#include "llist.h"

/* Empty stub — cookies are disabled via CURL_DISABLE_COOKIES */
struct CookieInfo {
    int dummy;
};
struct Cookie {
    int dummy;
};

#define Curl_cookie_add(...) NULL
#define Curl_cookie_init(...) NULL
#define Curl_cookie_cleanup(...)
#define Curl_cookie_freelist(...)
#define Curl_cookie_clearall(...)
#define Curl_cookie_getlist(...) NULL
#define Curl_cookie_session(...)

#endif /* HEADER_CURL_COOKIE_H */
