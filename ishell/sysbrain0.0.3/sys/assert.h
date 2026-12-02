/* assert.h — stub for HelloX */
#ifndef _ASSERT_H_
#define _ASSERT_H_

#ifdef NDEBUG
#define assert(expr) ((void)0)
#else
#include <stdio.h>
#include <hellox.h>
#define assert(expr) \
    ((expr) ? (void)0 : \
     (printf("Assertion failed: " #expr " at %s:%d\r\n", __FILE__, __LINE__), \
      _hx_panic("assert failed")))
void _hx_panic(const char* msg);
#endif

#endif /* _ASSERT_H_ */
