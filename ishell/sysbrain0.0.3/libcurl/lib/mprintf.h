/* mprintf.h — stub for libcurl internal use
 * 
 * libcurl's curl_printf.h #include "mprintf.h" but mprintf.c
 * doesn't provide a dedicated header. The declarations are
 * actually in curl_printf.h which already includes mprintf.c's
 * exported symbols via <curl/mprintf.h>.
 *
 * This stub just includes curl_printf.h to satisfy the dependency.
 */
#ifndef HEADER_CURL_MPRINTF_H
#define HEADER_CURL_MPRINTF_H

/* The actual mprintf declarations are in curl_printf.h or
 * indirectly through curl.h's #include "mprintf.h" */
#include "curl_printf.h"

#endif /* HEADER_CURL_MPRINTF_H */
