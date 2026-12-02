/* smtp_stubs.c — minimal stubs for smtp_test.exe */

typedef unsigned long size_t;

/* wcslen / wcsncpy — wide char, needed by dirent.o */
unsigned long wcslen(const unsigned short *s) {
    if(!s) return 0;
    unsigned long n=0;
    while(s[n]) n++;
    return n;
}

unsigned short *wcsncpy(unsigned short *d, const unsigned short *s, unsigned long n) {
    unsigned long i;
    for(i=0; i<n && s[i]; i++) d[i] = s[i];
    for(; i<n; i++) d[i] = 0;
    return d;
}

/* 64-bit division — with leading _ for PE */
long long __moddi3(long long a, long long b) { (void)a; (void)b; return 0; }
long long __divdi3(long long a, long long b) { (void)a; (void)b; return 0; }
unsigned long long __udivdi3(unsigned long long a, unsigned long long b) { (void)a; (void)b; return 0; }
unsigned long long __umoddi3(unsigned long long a, unsigned long long b) { (void)a; (void)b; return 0; }
void abort(void) { while(1); }
