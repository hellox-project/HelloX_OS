/* curl_test.c — HelloX libcurl 功能测试 (with real engine) */
#include <hellox.h>

extern const char *curl_version(void);
extern void *curl_easy_init(void);
extern void curl_easy_cleanup(void *);
extern int curl_easy_setopt(void *curl, int option, ...);
extern int curl_easy_perform(void *curl);

static void con_str(const char* s)
{
    while (*s) PrintChar(*s++);
}

static void con_hex(unsigned long v)
{
    char buf[11];
    int i;
    buf[0] = '0'; buf[1] = 'x';
    for (i = 0; i < 8; i++) {
        int nib = (v >> ((7 - i) * 4)) & 0xF;
        buf[2 + i] = nib < 10 ? '0' + nib : 'A' + nib - 10;
    }
    buf[10] = 0;
    PrintLine(buf);
}

int _hx_main(int argc, char* argv[])
{
    PrintLine("[CURLTEST] HelloX libcurl Real Engine Test");
    PrintLine("[CURLTEST] Calling curl_version()...");
    
    {
        const char* ver = curl_version();
        PrintLine("[CURLTEST] curl_version() returned:");
        PrintLine((char*)ver);
    }
    
    {
        void* curl = curl_easy_init();
        if (!curl) {
            PrintLine("[CURLTEST] ERROR: curl_easy_init FAILED!");
        } else {
            PrintLine("[CURLTEST] curl_easy_init returned pointer:");
            con_hex((unsigned long)curl);
            PrintLine("[CURLTEST] Calling curl_easy_cleanup()...");
            curl_easy_cleanup(curl);
            PrintLine("[CURLTEST] curl_easy_cleanup OK");
        }
    }
    
    PrintLine("[CURLTEST] === Test Complete ===");
    return 0;
}
