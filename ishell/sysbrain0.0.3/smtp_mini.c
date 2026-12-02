/* smtp_mini.c — Minimal SMTP email sender for HelloX
 *
 * Features:
 * - Hardcoded SMTP server IP
 * - SMTP AUTH LOGIN support
 * - Full EHLO/MAIL/RCPT/DATA/QUIT conversation
 *
 * Compile:
 *   clang -m32 -ffreestanding -nostdlib -nostdinc -fno-builtin -fno-stack-protector \
 *         -fno-pic -fno-pie -D__GNUC__=4 -D__i386__ -D_POSIX_ -D__helloX__ \
 *         -Wno-implicit-function-declaration -Wno-incompatible-pointer-types \
 *         -Wno-int-conversion -Wno-missing-field-initializers \
 *         -I. -I./sockets -DLWIP_POSIX_SOCKETS_IO_NAMES=1 -c smtp_mini.c
 */

#include "hellox.h"
#include "string.h"
#include "sockets.h"
#include "errno.h"
#include "stdio.h"

#define p       PrintLine
#define pn(v)   do { char __b[16]; itoa(v, __b, 10); PrintLine(__b); } while(0)

/* Maximum email body */
#define MAX_BODY 4096

/* --------------------------
   Simple Base64 encoding
   (用于 AUTH LOGIN)
   -------------------------- */
static const char b64_tab[] = 
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static void b64_encode(const unsigned char *in, int in_len, char *out) {
    int i = 0, j = 0;
    unsigned char a[3];
    while (i < in_len) {
        int remaining = in_len - i;
        if (remaining >= 3) {
            a[0] = in[i]; a[1] = in[i+1]; a[2] = in[i+2];
            out[j++] = b64_tab[a[0] >> 2];
            out[j++] = b64_tab[((a[0] & 0x03) << 4) | (a[1] >> 4)];
            out[j++] = b64_tab[((a[1] & 0x0F) << 2) | (a[2] >> 6)];
            out[j++] = b64_tab[a[2] & 0x3F];
            i += 3;
        } else if (remaining == 2) {
            a[0] = in[i]; a[1] = in[i+1];
            out[j++] = b64_tab[a[0] >> 2];
            out[j++] = b64_tab[((a[0] & 0x03) << 4) | (a[1] >> 4)];
            out[j++] = b64_tab[(a[1] & 0x0F) << 2];
            out[j++] = '=';
            i += 2;
        } else {
            a[0] = in[i];
            out[j++] = b64_tab[a[0] >> 2];
            out[j++] = b64_tab[(a[0] & 0x03) << 4];
            out[j++] = '=';
            out[j++] = '=';
            i += 1;
        }
    }
    out[j] = 0;
}

/* --------------------------
   Receive a line from socket
   -------------------------- */
static int recv_line(int fd, char *buf, int sz) {
    int pos = 0;
    while (pos < sz - 1) {
        char c;
        int n = recv(fd, &c, 1, 0);
        if (n <= 0) break;
        if (c == '\n') break;
        if (c != '\r') buf[pos++] = c;
    }
    buf[pos] = 0;
    return pos;
}

static int rd_code(const char *buf) {
    if (buf[0] < '0' || buf[0] > '9') return -1;
    return (buf[0]-'0')*100 + (buf[1]-'0')*10 + (buf[2]-'0');
}

/* --------------------------
   SMTP conversation helpers
   -------------------------- */
static void send_line(int fd, const char *fmt, const char *arg) {
    char buf[512];
    if (arg)
        snprintf(buf, sizeof(buf), fmt, arg);
    else
        snprintf(buf, sizeof(buf), "%s", fmt);
    send(fd, buf, strlen(buf), 0);
    send(fd, "\r\n", 2, 0);
    p("> "); p(buf);
}

static int expect_ok(int fd, int timeout_secs) {
    char buf[256];
    while (1) {
        int len = recv_line(fd, buf, sizeof(buf));
        if (len <= 0) {
            p("[TIMEOUT] no response\n");
            return -1;
        }
        p("< "); p(buf);
        int code = rd_code(buf);
        if (code < 0) {
            p("[BAD] not a valid SMTP code\n");
            return -1;
        }
        /* If line has a dash after the code, it's a multi-line continuation */
        if (buf[3] == ' ' || len < 4) {
            return code;
        }
    }
}

/* ============== Main ============== */
void _hx_main(void) {
    /* 网络通过 serial shell 预先配置 */
    p("[SMTP] HelloX SMTP Mini\n");
    
    const char *host = "111.124.203.45";
    int port = 25;
    const char *user = "YOUR_PHONE_NUMBER";
    const char *pass = "YOUR_SMTP_AUTH_CODE";
    const char *from = "user@example.com";
    const char *to   = "recipient@example.com";
    
    p("Host: "); p(host); p(":"); pn(port); p("\n");
    p("User: "); p(user); p("\n");
    p("From: "); p(from); p("\n");
    p("To: "); p(to); p("\n");
    
    /* === TCP Connect === */
    p("[SMTP] Creating socket...\n");
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) { p("[FAIL] socket() errno="); pn(errno); while(1); }
    
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_len = sizeof(addr);
    addr.sin_port = htons((unsigned short)port);
    
    {
        unsigned char a=0,b=0,c=0,d=0;
        int idx=0;
        const char *hp = host;
        while (*hp && idx < 4) {
            unsigned char v=0;
            while (*hp >= '0' && *hp <= '9') { v=v*10+(*hp++-'0'); }
            if (idx==0) a=v; else if (idx==1) b=v; else if (idx==2) c=v; else d=v;
            idx++; if (*hp == '.') hp++;
        }
        addr.sin_addr.s_addr = htonl((a<<24)|(b<<16)|(c<<8)|d);
    }
    
    p("[SMTP] Connecting...\n");
    if (connect(fd, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        p("[FAIL] connect() errno=");
        pn(errno);
        close(fd);
        while(1);
    }
    p("[SMTP] Connected!\n");
    
    /* === SMTP Conversation === */
    int code;
    
    /* Read banner */
    code = expect_ok(fd, 5);
    if (code < 0) { p("[FAIL] no banner\n"); goto quit; }
    if (code != 220) { p("[FAIL] unexpected banner code\n"); goto quit; }
    
    /* EHLO */
    send_line(fd, "EHLO helloX", NULL);
    code = expect_ok(fd, 5);
    if (code != 250) { p("[FAIL] EHLO\n"); goto quit; }
    
    /* AUTH LOGIN */
    send_line(fd, "AUTH LOGIN", NULL);
    code = expect_ok(fd, 5);
    if (code != 334) { p("[FAIL] AUTH LOGIN start\n"); goto quit; }
    
    /* Username (base64) */
    {
        char b64user[128];
        b64_encode((unsigned char*)user, strlen(user), b64user);
        send_line(fd, b64user, NULL);
        code = expect_ok(fd, 5);
        if (code != 334) { p("[FAIL] auth username\n"); goto quit; }
    }
    
    /* Password (base64) */
    {
        char b64pass[128];
        b64_encode((unsigned char*)pass, strlen(pass), b64pass);
        send_line(fd, b64pass, NULL);
        code = expect_ok(fd, 5);
        if (code != 235) { p("[FAIL] auth password\n"); goto quit; }
    }
    
    p("[AUTH] OK!\n");
    
    /* MAIL FROM */
    {
        char cmd[256];
        snprintf(cmd, sizeof(cmd), "MAIL FROM:<%s>", from);
        send_line(fd, cmd, NULL);
        code = expect_ok(fd, 5);
        if (code != 250) { p("[FAIL] MAIL FROM\n"); goto quit; }
    }
    
    /* RCPT TO */
    {
        char cmd[256];
        snprintf(cmd, sizeof(cmd), "RCPT TO:<%s>", to);
        send_line(fd, cmd, NULL);
        code = expect_ok(fd, 5);
        if (code != 250) { p("[FAIL] RCPT TO\n"); goto quit; }
    }
    
    /* DATA */
    send_line(fd, "DATA", NULL);
    code = expect_ok(fd, 5);
    if (code != 354) { p("[FAIL] DATA start\n"); goto quit; }
    
    /* Email body */
    {
        char body[MAX_BODY];
        int blen = 0;
        blen += snprintf(body + blen, MAX_BODY - blen,
            "From: %s\r\n", from);
        blen += snprintf(body + blen, MAX_BODY - blen,
            "To: %s\r\n", to);
        blen += snprintf(body + blen, MAX_BODY - blen,
            "Subject: SMTP test from HelloX\r\n");
        blen += snprintf(body + blen, MAX_BODY - blen,
            "Date: Fri, 23 May 2025 10:00:00 +0800\r\n");
        blen += snprintf(body + blen, MAX_BODY - blen,
            "Content-Type: text/plain; charset=UTF-8\r\n");
        blen += snprintf(body + blen, MAX_BODY - blen, "\r\n");
        blen += snprintf(body + blen, MAX_BODY - blen,
            "Hello from HelloX!\r\n");
        blen += snprintf(body + blen, MAX_BODY - blen,
            "This is a test email sent from HelloX OS using lwIP TCP.\r\n");
        blen += snprintf(body + blen, MAX_BODY - blen,
            ".\r\n");
        send(fd, body, blen, 0);
        p("[DATA] sent\n");
    }
    
    code = expect_ok(fd, 5);
    if (code == 250) {
        p("[SUCCESS] Email sent!\n");
    } else {
        p("[FAIL] DATA end: "); pn(code); p("\n");
    }
    
quit:
    send_line(fd, "QUIT", NULL);
    close(fd);
    p("[SMTP] Done\n");
    while(1);
}
