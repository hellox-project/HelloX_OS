#include <types.h>
#include <string.h>
#include <ctype.h>
#include "test_common.h"

/* Declarations from kernel/lib/stdlib.h, kept local to avoid pulling
 * conflicting standard headers into the host test translation unit. */
int atob(unsigned int* vp, char* p, int base);
long atol(const char* nptr);
int atoi(const char* nptr);
char* itoa(int value, char* string, int radix);
char* btoa(char* dst, unsigned int value, int base);
int gethex(signed int* vp, char* p, int n);
long rand(void);
void srand(unsigned long seed);

#define HX_RAND_MAX 0x7FFFFFFFL

void hx_test_libc(void)
{
    char buf[64];
    char buf2[64];
    unsigned long ul;
    long l;
    char* endp;
    int i;

    /* memory.c */
    memset(buf, 0, sizeof(buf));
    memset(buf, 'A', 5);
    HX_CHECK(buf[0] == 'A' && buf[4] == 'A' && buf[5] == 0);
    HX_CHECK(memcmp("abc", "abc", 3) == 0);
    HX_CHECK(memcmp("abc", "abd", 3) < 0);
    HX_CHECK(memcmp("abd", "abc", 3) > 0);
    HX_CHECK(memchr("hello", 'l', 5) == &"hello"[2]);
    HX_CHECK(memchr("hello", 'z', 5) == NULL);
    memset(buf, 'x', 3);
    HX_CHECK(memcmp(buf, "xxx", 3) == 0);
    strcpy(buf, "abcdef");
    memcpy(buf2, buf, 6);
    buf2[6] = 0;
    HX_CHECK(strcmp(buf2, "abcdef") == 0);
    strcpy(buf, "abcdef");
    memmove(buf + 2, buf, 4);
    buf[6] = 0;
    HX_CHECK(strcmp(buf, "ababcd") == 0);
    memset(buf, 0, 8);
    memzero(buf, 8);
    HX_CHECK(buf[0] == 0 && buf[7] == 0);

    /* strlen / StrLen / strcmp / StrCmp */
    HX_CHECK(strlen("") == 0);
    HX_CHECK(strlen("hello") == 5);
    HX_CHECK(StrLen("hello") == 5);
    HX_CHECK(strcmp("abc", "abc") == 0);
    HX_CHECK(strcmp("abc", "abd") < 0);
    HX_CHECK(strcmp("abd", "abc") > 0);
    HX_CHECK(StrCmp("abc", "abc") == TRUE);
    HX_CHECK(StrCmp("abc", "abd") == FALSE);

    /* strcpy / StrCpy / strcat / strncpy / strncmp */
    strcpy(buf, "abc");
    strcat(buf, "def");
    HX_CHECK(strcmp(buf, "abcdef") == 0);
    StrCpy("xyz", buf2);
    HX_CHECK(strcmp(buf2, "xyz") == 0);
    memset(buf2, 0x55, sizeof(buf2));
    strncpy(buf2, "hello", 3);
    HX_CHECK(buf2[0] == 'h' && buf2[1] == 'e' && buf2[2] == 'l');
    memset(buf2, 0x55, sizeof(buf2));
    strncpy(buf2, "hi", 5);
    HX_CHECK(buf2[0] == 'h' && buf2[1] == 'i' &&
             buf2[2] == 0 && buf2[3] == 0 && buf2[4] == 0);
    HX_CHECK(strncmp("abc", "abc", 3) == 0);
    HX_CHECK(strncmp("abc", "abd", 3) < 0);
    HX_CHECK(strncmp("abc", "abcx", 3) == 0);

    /* strchr / strrchr / strstr / strcspn */
    HX_CHECK(strchr("hello", 'e') == &"hello"[1]);
    HX_CHECK(strchr("hello", 'z') == NULL);
    HX_CHECK(strrchr("abca", 'a') == &"abca"[3]);
    HX_CHECK(strstr("hello world", "world") == &"hello world"[6]);
    HX_CHECK(strstr("hello world", "xyz") == NULL);
    HX_CHECK(strcspn("hello world", "ow") == 4);

    /* strtol / atol / atoi / itoa */
    HX_CHECK(strtol("42", &endp, 10) == 42 && *endp == 0);
    HX_CHECK(strtol("-17", &endp, 10) == -17 && *endp == 0);
    HX_CHECK(strtol("0x1f", &endp, 0) == 31 && *endp == 0);
    HX_CHECK(strtol("101", &endp, 2) == 5 && *endp == 0);
    HX_CHECK(strtol("  12abc", &endp, 10) == 12 && *endp == 'a');
    HX_CHECK(atol("  -123x") == -123);
    HX_CHECK(atoi("456") == 456);
    HX_CHECK(atoi("-7") == -7);
    strcpy(buf2, itoa(255, buf, 16));
    HX_CHECK(strcmp(buf2, "ff") == 0);
    itoa(-123, buf, 10);
    HX_CHECK(strcmp(buf, "-123") == 0);
    itoa(0, buf, 10);
    HX_CHECK(strcmp(buf, "0") == 0);
    HX_CHECK(itoa(10, buf, 1) == NULL);
    HX_CHECK(itoa(10, buf, 37) == NULL);

    /* Kernel-specific string helpers. */
    Hex2Str(0x1234ABCDUL, buf);
    HX_CHECK(strcmp(buf, "1234ABCD") == 0);
    Int2Str(12345, buf);
    HX_CHECK(strcmp(buf, "12345") == 0);
    Int2Str(0, buf);
    HX_CHECK(strcmp(buf, "0") == 0);
    strcpy(buf, "1a2b");
    ul = 0;
    HX_CHECK(Str2Hex(buf, &ul) == TRUE);
    HX_CHECK(ul == 0x1A2BUL);
    strcpy(buf, "xyz");
    HX_CHECK(Str2Hex(buf, &ul) == FALSE);
    strcpy(buf, "aBcDeF");
    ConvertToUper(buf);
    HX_CHECK(strcmp(buf, "ABCDEF") == 0);
    strcpy(buf, "  hi  ");
    strtrim(buf, TRIM_LEFT | TRIM_RIGHT);
    HX_CHECK(strcmp(buf, "hi") == 0);
    strcpy(buf, "   ");
    strtrim(buf, TRIM_LEFT | TRIM_RIGHT);
    HX_CHECK(buf[0] == 0);
    HX_CHECK(ffs(0) == 0);
    HX_CHECK(ffs(1) == 1);
    HX_CHECK(ffs(8) == 4);
    HX_CHECK(ffs((int)0x80000000UL) == 32);

    strcpy(buf, "a,b,c");
    HX_CHECK(strcmp(strtok(buf, ","), "a") == 0);
    HX_CHECK(strcmp(strtok(NULL, ","), "b") == 0);
    HX_CHECK(strcmp(strtok(NULL, ","), "c") == 0);
    HX_CHECK(strtok(NULL, ",") == NULL);

    /* ctype.h */
    HX_CHECK(isalpha('A') && isalpha('z') && !isalpha('1'));
    HX_CHECK(isdigit('0') && isdigit('9') && !isdigit('a'));
    HX_CHECK(isalnum('a') && isalnum('7') && !isalnum('!'));
    HX_CHECK(isupper('A') && !isupper('a'));
    HX_CHECK(islower('a') && !islower('A'));
    HX_CHECK(isspace(' ') && isspace('\t') && isspace('\n') && !isspace('x'));
    HX_CHECK(isxdigit('f') && isxdigit('A') && !isxdigit('g'));
    HX_CHECK(isprint(' ') && !isprint('\n'));
    HX_CHECK(isgraph('!') && !isgraph(' '));
    HX_CHECK(ispunct('!') && !ispunct('a'));
    HX_CHECK(iscntrl('\n') && !iscntrl('a'));
    HX_CHECK(isblank(' ') && isblank('\t') && !isblank('\n'));
    HX_CHECK(tolower('A') == 'a' && tolower('a') == 'a');
    HX_CHECK(toupper('a') == 'A' && toupper('A') == 'A');
    HX_CHECK(tolower('1') == '1' && toupper('1') == '1');
    HX_CHECK(isascii(0x7F) && !isascii(0x80));
    HX_CHECK(toascii(0x81) == 0x01);

    /* atox.c (GCC build: atob/btoa/gethex are the compiled entry points) */
    {
        unsigned int uv = 0;
        signed int sv = 0;
        char* cp = "1f";
        HX_CHECK(atob(&uv, cp, 16) == 1 && uv == 0x1F);
        cp = "0x10";
        HX_CHECK(atob(&uv, cp, 0) == 1 && uv == 16);
        cp = "101";
        HX_CHECK(atob(&uv, cp, 2) == 1 && uv == 5);
        cp = "zz";
        HX_CHECK(atob(&uv, cp, 10) == 0);
        HX_CHECK(strcmp(btoa(buf, 255, 16), "ff") == 0);
        HX_CHECK(strcmp(btoa(buf, 0, 10), "0") == 0);
        HX_CHECK(strcmp(btoa(buf, 10, 10), "10") == 0);
        cp = "1a2";
        HX_CHECK(gethex(&sv, cp, 3) == 1 && sv == 0x1A2);
        cp = "1g";
        HX_CHECK(gethex(&sv, cp, 2) == 0);
    }

    /* rand.c */
    srand(1);
    l = rand();
    HX_CHECK(l >= 0 && l <= HX_RAND_MAX);
    srand(1);
    HX_CHECK(rand() == l);
    srand(12345);
    for (i = 0; i < 10; i++)
    {
        l = rand();
        HX_CHECK(l >= 0 && l <= HX_RAND_MAX);
    }
}
