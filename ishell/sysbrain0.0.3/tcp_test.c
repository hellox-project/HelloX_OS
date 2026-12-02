/* tcp_test.c — Minimal TCP connect test for HelloX
 * Tests basic TCP socket/connect with errno display.
 */
#include "hellox.h"
#include "string.h"
#include "sockets.h"
#include "errno.h"

#define htons(x) ((unsigned short)(((x) >> 8) | ((x) << 8)))

static void p(const char *s) { while (*s) PrintChar(*s++); }
static void pn(int v) {
    char buf[16]; int i = 0;
    if (v < 0) { p("-"); v = -v; }
    if (v == 0) { PrintChar('0'); return; }
    while (v && i < 14) { buf[i++] = '0' + v % 10; v /= 10; }
    while (i > 0) PrintChar(buf[--i]);
}

int _hx_main(int argc, char *argv[])
{
    char buf[256];
    int fd;

    p("[TCP] TCP Connect Test\n");
    p("[TCP] Using pre-configured network\n");
    p("[TCP] Target: 220.181.12.14:25\n");

    /* Test 1: raw socket creation */
    fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        p("[FAIL] socket() errno="); pn(errno); p("\n");
        while(1);
    }
    p("[OK] socket()="); pn(fd); p("\n");

    /* Test 2: connect */
    struct sockaddr_in addr;
    int i;
    for (i = 0; i < sizeof(addr); i++) ((unsigned char*)&addr)[i] = 0;

    addr.sin_family = AF_INET;
    addr.sin_port = htons(25);
    /* 220.181.12.14 */
    addr.sin_addr.s_addr = (220<<24)|(181<<16)|(12<<8)|14;

    p("[TCP] Calling connect()...\n");
    if (connect(fd, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        p("[FAIL] connect() errno=");
        pn(errno);
        p("\n");
        
        /* Show raw errno value */
        p("[TCP] Global variable 'errno' value: ");
        pn(errno);
        p("\n");
        
        close(fd);
        while(1);
    }
    p("[OK] Connected!\n");

    /* Test 3: recv banner */
    p("[TCP] Reading banner...\n");
    int n;
    for (i = 0; i < 200; i++) {
        n = recv(fd, &buf[i], 1, 0);
        if (n <= 0) break;
        if (buf[i] == '\n') break;
    }
    buf[i] = 0;
    p("[S] "); p(buf); p("\n");

    /* Test 4: send EHLO */
    send(fd, "EHLO HelloX\r\n", 13, 0);
    p("[C] EHLO HelloX\n");
    for (i = 0; i < 200; i++) {
        n = recv(fd, &buf[i], 1, 0);
        if (n <= 0) break;
        if (buf[i] == '\n') break;
    }
    buf[i] = 0;
    p("[S] "); p(buf); p("\n");

    send(fd, "QUIT\r\n", 6, 0);
    close(fd);
    p("[TCP] Done.\n");
    return 0;
}
