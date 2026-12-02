extern void PrintChar(char c);
void print(const char *s) { while (*s) PrintChar(*s++); }

int _hx_main(int argc, char *argv[]) {
    (void)argc; (void)argv;
    print("[WOLFSSL] Testing wolfSSL_Init...\n");
    /* We can't include wolfssl headers directly, so call via stub */
    /* Just test if program loads at all */
    extern int wolfSSL_Init(void);
    int rc = wolfSSL_Init();
    print("wolfSSL_Init returned ");
    /* print number */
    if (rc == 0) print("SUCCESS\n");
    else print("FAILED\n");
    if (rc) {
        print("code=");
        char buf[12];
        int i = 0;
        int v = rc;
        if (v < 0) { PrintChar('-'); v = -v; }
        if (v == 0) { PrintChar('0'); }
        while (v > 0 && i < 11) { buf[i++] = '0' + (v % 10); v /= 10; }
        while (i > 0) PrintChar(buf[--i]);
        PrintChar('\n');
    }
    print("[WOLFSSL] Done.\n");
    return 0;
}
