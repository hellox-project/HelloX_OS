/* hx_curl_platform.h — HelloX platform compat defines for libcurl engine
 * Include before any engine .c file via -include.
 */
#ifndef HX_CURL_PLATFORM_H
#define HX_CURL_PLATFORM_H

/* signal(2): for SIG_IGN */
#ifndef SIG_IGN
#define SIG_IGN ((void(*)(int))1)
#endif

#ifndef SIG_ERR
#define SIG_ERR ((void(*)(int))-1)
#endif

#ifndef SIG_DFL
#define SIG_DFL ((void(*)(int))0)
#endif

#endif
