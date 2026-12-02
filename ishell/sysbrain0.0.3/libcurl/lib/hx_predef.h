#ifndef _HX_PREDEF_H_
#define _HX_PREDEF_H_
/* Types that must be defined BEFORE curl_setup.h's #include chain */
typedef unsigned int socklen_t;
#define CURL_TYPEOF_CURL_SOCKLEN_T unsigned int
#define CURL_TYPEOF_CURL_OFF_T long long
#define CURL_SIZEOF_CURL_OFF_T 8
#define __int64 long long
#define sread(s,b,n) recv(s,b,n,0)
#define swrite(s,b,n) send(s,b,n,0)
#endif
