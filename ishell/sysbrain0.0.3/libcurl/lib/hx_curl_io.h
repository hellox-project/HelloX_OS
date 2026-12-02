/* hx_curl_io.h — I/O forward declarations for freestanding libcurl on HelloX
 * Include before .c files needing fread/fwrite (sendf.c, setopt.c).
 * Needs <stddef.h> included first (for size_t).
 */
#ifndef HX_CURL_IO_H
#define HX_CURL_IO_H

#if !defined(__helloX__)
#error "This header is HelloX-specific"
#endif

/* FILE forward declaration — matches curl_setup_once.h's typedef void FILE */
#ifndef FILE
typedef void FILE;
#endif

/* I/O functions — stubs in curl_link_stubs.c or real in hellox.o */
extern size_t fread(void *ptr, size_t size, size_t nmemb, FILE *stream);
extern size_t fwrite(const void *ptr, size_t size, size_t nmemb, FILE *stream);
extern FILE *fopen(const char *path, const char *mode);
extern int fclose(FILE *fp);

#endif /* HX_CURL_IO_H */
