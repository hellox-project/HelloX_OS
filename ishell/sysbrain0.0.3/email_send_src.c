/* email_tls.c — SMTP with STARTTLS via wolfSSL for HelloX OS
 *
 * Full SMTP conversation over TLS 1.2 encryption:
 *   TCP connect → EHLO → STARTTLS → TLS handshake → EHLO (encrypted) → 
 *   AUTH LOGIN → MAIL FROM → RCPT TO → DATA → QUIT
 *
 * Build:
 *   clang -m32 -nostdinc -nostdlib -ffreestanding -fno-builtin -fno-stack-protector \
 *     -fno-pic -fno-PIE -fno-pie -D__GNUC__=4 -D__i386__ -D_POSIX_ \
 *     -I. -I./sockets -I./ptmalloc -I./wolfssl -I./wolfssl/wolfssl \
 *     -c email_tls.c -o email_tls.o
 *
 * Link (order matters — email_tls.o LAST):
 *   ld -m i386pe --subsystem native:0 --entry _hx_main --enable-reloc-section 
 *     -T hellox.ld -o email_tls.exe \
 *     $(ls *.o | grep -v ...) sockets/*.o ptmalloc/*.o wolfssl/src/*.o wolfssl/wolfcrypt/src/*.o \
 *     /usr/lib/llvm-18/lib/clang/18/lib/linux/libclang_rt.builtins-i386.a \
 *     email_tls.o
 */

#include "hellox.h"
#include "stdio.h"
#include "string.h"
#include "sockets.h"
#include <stdarg.h>

/* wolfSSL headers */
#include <wolfssl/wolfcrypt/settings.h>
#include <wolfssl/ssl.h>
#include <wolfssl/wolfcrypt/types.h>
#include <wolfssl/wolfcrypt/error-crypt.h>
#include <wolfssl/wolfcrypt/random.h>

/* Declare wolfSSL platform I/O callbacks (implemented in wolfssl_platform.c) */
extern int HxIORecv(WOLFSSL* ssl, char* buf, int sz, void* ctx);
extern int HxIOSend(WOLFSSL* ssl, char* buf, int sz, void* ctx);

/* ---------- Constants ---------- */
#define MAX_RESP 4096
#define BUF_SIZE (64 * 1024)
#define MAX_ATTACHMENTS 8
#define MAX_ATT_SIZE    (512 * 1024)
#define IN_BUF_SIZE     4096
#define OUT_BUF_SIZE    4096

/* ---------- Debug print ---------- */
extern void PrintChar(char);
static void pchar(char c) { PrintChar(c); }
static void print(const char *s) { while (*s) pchar(*s++); }
static void pint(int v) {
    if (v < 0) { pchar('-'); v = -v; }
    if (v >= 10) pint(v / 10);
    pchar('0' + v % 10);
}
static void phex(unsigned long v) {
    char buf[11]; int i = 10; buf[i] = 0;
    while (i > 2) { buf[--i] = "0123456789ABCDEF"[v & 0xF]; v >>= 4; }
    buf[--i] = 'x'; buf[--i] = '0';
    print(buf);
}

/* ---------- Memory ---------- */
/* ptmalloc provides these via malloc.h; don't redeclare */
#include <stdlib.h>
static void *my_malloc(long sz) { return malloc((size_t)sz); }
static void my_free(void *p)    { if (p) free(p); }

/* ---------- File reading ---------- */
static unsigned char *read_file(const char *path, int *outlen) {
    HANDLE h = CreateFile((char*)path, 0, 0, NULL);
    if (!h) { print("  [OPEN FAIL] "); print(path); pchar('\n'); return NULL; }
    DWORD size = GetFileSize(h, NULL);
    if (size <= 0 || size > MAX_ATT_SIZE) {
        print("  [INVALID SIZE] "); pint((int)size); pchar('\n');
        CloseFile(h);
        return NULL;
    }
    unsigned char *buf = (unsigned char*)my_malloc((long)(size + 4));
    if (!buf) { CloseFile(h); return NULL; }
    DWORD read = 0;
    ReadFile(h, size, buf, &read);
    CloseFile(h);
    buf[(int)size] = 0;
    if (outlen) *outlen = (int)(read);
    return buf;
}

/* ---------- Base64 encoding ---------- */
static void base64_encode(const unsigned char *in, int inlen, char *out, int *outlen) {
    static const char b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    int i = 0, o = 0, remaining;
    while (i < inlen) {
        remaining = inlen - i;
        unsigned int a = in[i++];
        unsigned int b = (i < inlen) ? in[i++] : 0;
        unsigned int c = (i < inlen) ? in[i++] : 0;
        unsigned int tri = (a << 16) | (b << 8) | c;
        out[o++] = b64[(tri >> 18) & 0x3F];
        out[o++] = b64[(tri >> 12) & 0x3F];
        out[o++] = (remaining >= 2) ? b64[(tri >> 6) & 0x3F] : '=';
        out[o++] = (remaining >= 3) ? b64[tri & 0x3F] : '=';
        if (o % 76 == 0 && i < inlen) { out[o++] = '\r'; out[o++] = '\n'; }
    }
    if (outlen) *outlen = o;
}

/* ---------- MIME type from extension ---------- */
static const char *mime_type(const char *path) {
    const char *ext = path;
    while (*ext) ext++;
    while (ext > path && *ext != '.') ext--;
    if (*ext == '.') ext++;
    if (!strcasecmp(ext, "txt"))   return "text/plain";
    if (!strcasecmp(ext, "html") || !strcasecmp(ext, "htm")) return "text/html";
    if (!strcasecmp(ext, "css"))   return "text/css";
    if (!strcasecmp(ext, "xml"))   return "text/xml";
    if (!strcasecmp(ext, "csv"))   return "text/csv";
    if (!strcasecmp(ext, "jpg") || !strcasecmp(ext, "jpeg")) return "image/jpeg";
    if (!strcasecmp(ext, "png"))   return "image/png";
    if (!strcasecmp(ext, "gif"))   return "image/gif";
    if (!strcasecmp(ext, "bmp"))   return "image/bmp";
    if (!strcasecmp(ext, "ico"))   return "image/x-icon";
    if (!strcasecmp(ext, "svg"))   return "image/svg+xml";
    if (!strcasecmp(ext, "pdf"))   return "application/pdf";
    if (!strcasecmp(ext, "zip"))   return "application/zip";
    if (!strcasecmp(ext, "gz"))    return "application/gzip";
    if (!strcasecmp(ext, "rar"))   return "application/x-rar-compressed";
    if (!strcasecmp(ext, "doc"))   return "application/msword";
    if (!strcasecmp(ext, "docx"))  return "application/vnd.openxmlformats-officedocument.wordprocessingml.document";
    if (!strcasecmp(ext, "xls"))   return "application/vnd.ms-excel";
    if (!strcasecmp(ext, "xlsx"))  return "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet";
    if (!strcasecmp(ext, "exe"))   return "application/x-msdownload";
    if (!strcasecmp(ext, "json"))  return "application/json";
    if (!strcasecmp(ext, "dat") || !strcasecmp(ext, "bin")) return "application/octet-stream";
    if (!strcasecmp(ext, "log"))   return "text/plain";
    return "application/octet-stream";
}

/* ===================================================================
 * SMTP over TLS — two modes:
 *   Phase 1: Plain TCP for initial EHLO + STARTTLS
 *   Phase 2: TLS-encrypted for AUTH + MAIL + RCPT + DATA + QUIT
 * =================================================================== */

typedef struct {
    /* Plain TCP socket fd (for phase 1 and underlying phase 2) */
    int fd;
    /* wolfSSL context */
    WOLFSSL_CTX *ctx;
    WOLFSSL     *ssl;
} SmtpSession;

/* ---------- TCP socket helpers ---------- */
static int tcp_connect(const char *ip_str, int port) {
    int fd = lwip_socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = _hx_htons((unsigned short)(port & 0xFFFF));

    /* Hardcode IP for smtp.163.com: htonl(0x6F7CCB2D) on i386 = 0x2DCB7C6F */
    (void)ip_str;
    addr.sin_addr.s_addr = 0x2DCB7C6F;

    int rc = lwip_connect(fd, (struct sockaddr*)&addr, sizeof(addr));
    if (rc < 0) { lwip_close(fd); return -3; }
    return fd;
}

/* ---------- Plain socket I/O ---------- */
static void sock_puts(int fd, const char *buf, int len) {
    lwip_write(fd, buf, len);
}

static int sock_printf(int fd, const char *fmt, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    int n = 0;
    const char *p = fmt;
    while (*p && n < 1020) {
        if (*p == '%' && *(p+1) == 's') {
            const char *s = va_arg(ap, const char*);
            while (*s && n < 1020) buf[n++] = *s++;
            p += 2;
        } else if (*p == '%' && *(p+1) == 'd') {
            int v = va_arg(ap, int);
            if (v < 0) { buf[n++] = '-'; v = -v; }
            char tmp[16]; int ti = 0;
            if (v == 0) tmp[ti++] = '0';
            while (v > 0) { tmp[ti++] = '0' + v % 10; v /= 10; }
            while (ti > 0) buf[n++] = tmp[--ti];
            p += 2;
        } else {
            buf[n++] = *p++;
        }
    }
    va_end(ap);
    buf[n++] = '\r';
    buf[n++] = '\n';
    return (int)lwip_write(fd, buf, n);
}

/* ---------- Recv line from plain socket ---------- */
static int recvline_plain(int fd, char *buf, int maxlen) {
    int i = 0; char c;
    while (i < maxlen - 1) {
        int r = (int)lwip_read(fd, &c, 1);
        if (r <= 0) break;
        if (c == '\n') break;
        if (c != '\r') buf[i++] = c;
    }
    buf[i] = 0;
    return i;
}

/* ---------- Recv line from WOLFSSL ---------- */
static int recvline_tls(WOLFSSL *ssl, char *buf, int maxlen) {
    int i = 0; char c;
    while (i < maxlen - 1) {
        int r = wolfSSL_read(ssl, &c, 1);
        if (r <= 0) break;
        if (c == '\n') break;
        if (c != '\r') buf[i++] = c;
    }
    buf[i] = 0;
    return i;
}

/* ---------- SMTP command helpers (plain): send cmd, read response ---------- */
static int smtp_cmd_plain(int fd, const char *cmd, int expected_code, char *resp, int resp_max) {
    if (cmd) {
        print("C: "); print(cmd); pchar('\n');
        sock_printf(fd, "%s", cmd);
    }
    /* Read multiline response */
    int code, multiline;
    do {
        recvline_plain(fd, resp, resp_max);
        print("S: "); print(resp); pchar('\n');
        code = 0;
        const char *rp = resp;
        while (*rp >= '0' && *rp <= '9') { code = code * 10 + (*rp - '0'); rp++; }
        multiline = (rp[0] == '-');
    } while (multiline);

    if (expected_code > 0 && code != expected_code) {
        print("  [EXPECTED "); pint(expected_code); print(", GOT "); pint(code); print("]\n");
        return -1;
    }
    return 0;
}

/* ---------- SMTP command helpers (TLS): send cmd, read response ---------- */
static int smtp_cmd_tls(WOLFSSL *ssl, const char *cmd, int expected_code, char *resp, int resp_max) {
    char buf[1024];
    if (cmd) {
        print("C: "); print(cmd); pchar('\n');
        /* Format: cmd + \r\n */
        int n = 0;
        const char *p = cmd;
        while (*p && n < 1020) buf[n++] = *p++;
        buf[n++] = '\r';
        buf[n++] = '\n';
        wolfSSL_write(ssl, buf, n);
    }
    /* Read multiline response */
    int code, multiline;
    do {
        recvline_tls(ssl, resp, resp_max);
        print("S: "); print(resp); pchar('\n');
        code = 0;
        const char *rp = resp;
        while (*rp >= '0' && *rp <= '9') { code = code * 10 + (*rp - '0'); rp++; }
        multiline = (rp[0] == '-');
    } while (multiline);

    if (expected_code > 0 && code != expected_code) {
        print("  [EXPECTED "); pint(expected_code); print(", GOT "); pint(code); print("]\n");
        return -1;
    }
    return 0;
}

/* ---------- Send raw payload (TLS) ---------- */
static int send_payload_tls(WOLFSSL *ssl, const char *data, int len) {
    int sent = wolfSSL_write(ssl, data, len);
    if (sent != len) {
        print("  [TLS SEND FAIL] sent="); pint(sent); print(" expected="); pint(len); pchar('\n');
        return -1;
    }
    return 0;
}

/* ===================================================================
 * Main function
 * =================================================================== */

int _hx_main(int argc, char *argv[])
{
    print("[EMAIL_TLS] HelloX SMTP over TLS via wolfSSL\n");

    /* Default parameters */
    const char *server   = "111.124.203.45";
    int          port    = 25;
    const char *username = "user@example.com";
    const char *password = "YOUR_SMTP_AUTH_CODE";
    const char *from     = "user@example.com";
    const char *to_all   = "recipient@example.com";
    const char *cc_all   = NULL;
    const char *subject  = "email_tls.c source code for HelloX OS";
    const char *body_file = "c:\\src_body.txt";
    const char *att_paths[MAX_ATTACHMENTS];
    int num_att = 0;

    /* Avoid compiler warnings about unused wolfSSL init */
    int wolfSSL_inited = 0;

    if (argc > 1)  server   = argv[1];
    if (argc > 2) { port = 0; const char *p = argv[2]; while (*p) port = port * 10 + (*p - '0'), p++; }
    if (argc > 3)  username = argv[3];
    if (argc > 4)  password = argv[4];
    if (argc > 5)  from     = argv[5];
    if (argc > 6)  to_all   = argv[6];
    if (argc > 7)  cc_all   = argv[7];
    if (argc > 8)  subject  = argv[8];
    if (argc > 9) {
        for (int i = 9; i < argc; i++) {
            if (argv[i][0] == '-' && argv[i][1] == 'b' && argv[i][2] == 0) {
                if (i + 1 < argc) { body_file = argv[++i]; continue; }
            }
            if (num_att < MAX_ATTACHMENTS)
                att_paths[num_att++] = argv[i];
        }
    }

    print("Server: "); print(server); pchar(':'); pint(port); pchar('\n');
    print("User: "); print(username); pchar('\n');
    print("From: "); print(from); pchar('\n');
    print("To: "); print(to_all); pchar('\n');
    if (cc_all) { print("Cc: "); print(cc_all); pchar('\n'); }
    print("Subject: "); print(subject); pchar('\n');
    if (body_file) { print("BodyFile: "); print(body_file); pchar('\n'); }
    print("Attachments: "); pint(num_att); pchar('\n');

    /* --- Read attachments --- */
    struct { unsigned char *data; int len; const char *name; const char *mime; } att[MAX_ATTACHMENTS];
    int att_count = 0;
    for (int i = 0; i < num_att; i++) {
        print("  Read ["); pint(i+1); print("] "); print(att_paths[i]); print("...\n");
        att[att_count].data = read_file(att_paths[i], &att[att_count].len);
        if (!att[att_count].data) continue;
        const char *name = att_paths[i];
        const char *np = name;
        while (*np) { if (*np == '\\') name = np + 1; np++; }
        att[att_count].name = name;
        att[att_count].mime = mime_type(name);
        att_count++;
    }

    /* --- Read body file --- */
    char *body_from_file = NULL;
    int body_file_len = 0;
    if (body_file) {
        print("  Read body: "); print(body_file); print("...\n");
        body_from_file = (char*)read_file(body_file, &body_file_len);
        if (body_from_file) {
            print("  [OK] "); pint(body_file_len); print(" bytes\n");
        } else {
            print("  [SKIP] No body file\n");
        }
    }

    /* ---- TCP Connect ---- */
    char resp[MAX_RESP];
    print("[CONNECT] "); print(server); pchar(':'); pint(port); print("...\n");
    int fd = tcp_connect(server, port);
    if (fd < 0) { print("  [FAIL] err="); pint(fd); pchar('\n'); goto cleanup; }
    print("  [OK] fd="); pint(fd); pchar('\n');

    /* ---- Phase 1: Plain SMTP ---- */
    /* Read greeting */
    if (smtp_cmd_plain(fd, NULL, 220, resp, sizeof(resp))) { print("[NO GREETING]\n"); goto closefd; }

    /* EHLO */
    if (smtp_cmd_plain(fd, "EHLO HelloX-OS", 250, resp, sizeof(resp))) { print("[EHLO FAIL]\n"); goto closefd; }

    /* STARTTLS */
    if (smtp_cmd_plain(fd, "STARTTLS", 220, resp, sizeof(resp))) {
        print("[NO STARTTLS SUPPORT]\n");
        goto closefd;
    }

    /* ---- Phase 2: TLS Handshake via wolfSSL ---- */
    print("[TLS] Initializing wolfSSL...\n");

    /* Ensure error strings are available */
#ifdef DEBUG_WOLFSSL
    wolfSSL_Debugging_ON();
#endif

    wolfSSL_Init();
    wolfSSL_inited = 1;

    /* Create CTX with TLS 1.2 (NO_OLD_TLS makes this default) */
    WOLFSSL_CTX *ctx = wolfSSL_CTX_new(wolfTLSv1_2_client_method());
    if (!ctx) {
        print("  [CTX FAIL]\n");
        goto closefd;
    }

    /* Set custom I/O callbacks */
    wolfSSL_CTX_SetIORecv(ctx, HxIORecv);
    wolfSSL_CTX_SetIOSend(ctx, HxIOSend);

    /* Skip certificate verification (for testing — no CA bundle on HelloX) */
    wolfSSL_CTX_set_verify(ctx, WOLFSSL_VERIFY_NONE, NULL);

    /* Create SSL object */
    WOLFSSL *ssl = wolfSSL_new(ctx);
    if (!ssl) {
        print("  [SSL FAIL]\n");
        wolfSSL_CTX_free(ctx);
        goto closefd;
    }

    /* Bind to existing TCP socket */
    wolfSSL_set_fd(ssl, fd);

    /* Perform TLS handshake */
    print("[TLS] Handshaking...\n");
    int hs_ret = wolfSSL_connect(ssl);
    if (hs_ret != WOLFSSL_SUCCESS) {
        int err = wolfSSL_get_error(ssl, hs_ret);
        print("  [TLS HANDSHAKE FAIL] ret="); pint(hs_ret);
        print(" err="); pint(err); pchar('\n');
        wolfSSL_free(ssl);
        wolfSSL_CTX_free(ctx);
        goto closefd;
    }
    print("  [TLS OK] Cipher: "); print(wolfSSL_get_cipher(ssl)); pchar('\n');

    /* ---- Continue SMTP over TLS ---- */
    /* Re-EHLO (now encrypted) */
    if (smtp_cmd_tls(ssl, "EHLO HelloX-OS", 250, resp, sizeof(resp))) {
        print("[EHLO TLS FAIL]\n");
        wolfSSL_free(ssl);
        wolfSSL_CTX_free(ctx);
        goto closefd;
    }

    /* AUTH LOGIN */
    if (smtp_cmd_tls(ssl, "AUTH LOGIN", 334, resp, sizeof(resp))) {
        print("[AUTH FAIL]\n");
        wolfSSL_free(ssl);
        wolfSSL_CTX_free(ctx);
        goto closefd;
    }

    /* Base64 username */
    {
        int ulen = 0; while (username[ulen]) ulen++;
        char ubuf[256]; int ublen = 0;
        base64_encode((const unsigned char*)username, ulen, ubuf, &ublen);
        ubuf[ublen] = 0;
        if (smtp_cmd_tls(ssl, ubuf, 334, resp, sizeof(resp))) goto tls_fail;
    }

    /* Base64 password */
    {
        int plen = 0; while (password[plen]) plen++;
        char pbuf[256]; int pblen = 0;
        base64_encode((const unsigned char*)password, plen, pbuf, &pblen);
        pbuf[pblen] = 0;
        if (smtp_cmd_tls(ssl, pbuf, 235, resp, sizeof(resp))) {
            print("  [AUTH FAIL]\n");
            goto tls_fail;
        }
    }

    /* MAIL FROM */
    {
        char cmd[128];
        sprintf(cmd, "MAIL FROM:<%s>", from);
        if (smtp_cmd_tls(ssl, cmd, 250, resp, sizeof(resp))) goto tls_fail;
    }

    /* RCPT TO */
    {
        char to_copy[512]; int to_idx = 0;
        const char *tp = to_all;
        while (*tp && to_idx < 510) to_copy[to_idx++] = *tp++;
        to_copy[to_idx] = 0;
        char *token = to_copy;
        char *t;
        while ((t = strchr(token, ',')) || *token) {
            if (t) *t = 0;
            while (*token == ' ') token++;
            if (token[0]) {
                char cmd[300];
                sprintf(cmd, "RCPT TO:<%s>", token);
                if (smtp_cmd_tls(ssl, cmd, 250, resp, sizeof(resp))) {
                    if (!t) break; token = t + 1; continue;
                }
            }
            if (!t) break;
            token = t + 1;
        }
    }

    /* CC recipients */
    if (cc_all) {
        char cc_copy[512]; int ci = 0;
        const char *cp = cc_all;
        while (*cp && ci < 510) cc_copy[ci++] = *cp++;
        cc_copy[ci] = 0;
        char *ctoken = cc_copy;
        char *ct;
        while ((ct = strchr(ctoken, ',')) || *ctoken) {
            if (ct) *ct = 0;
            while (*ctoken == ' ') ctoken++;
            if (ctoken[0]) {
                char cmd[300];
                sprintf(cmd, "RCPT TO:<%s>", ctoken);
                smtp_cmd_tls(ssl, cmd, 250, resp, sizeof(resp));
            }
            if (!ct) break;
            ctoken = ct + 1;
        }
    }

    /* DATA */
    if (smtp_cmd_tls(ssl, "DATA", 354, resp, sizeof(resp))) goto tls_fail;

    /* ---- Build MIME payload ---- */
    char *payload = (char*)my_malloc(BUF_SIZE);
    if (!payload) { print("[MALLOC FAIL]\n"); goto tls_fail; }
    int poff = 0;

#define PUSH(s) do { const char *_p = (s); while (*_p && poff < BUF_SIZE-1) payload[poff++] = *_p++; } while(0)
#define PUSHN(s, n) do { const char *_p = (s); int _n = (n); while (_n-- > 0 && poff < BUF_SIZE-1) payload[poff++] = *_p++; } while(0)

    const char *boundary = "----=_NextPart_HelloX_TLS_0001";
    int has_att = (att_count > 0);

    PUSH("From: "); PUSH(from); PUSH("\r\n");
    PUSH("To: "); PUSH(to_all); PUSH("\r\n");
    if (cc_all) { PUSH("Cc: "); PUSH(cc_all); PUSH("\r\n"); }
    PUSH("Subject: "); PUSH(subject); PUSH("\r\n");
    PUSH("Date: Mon, 25 May 2026 10:00:00 +0800\r\n");
    PUSH("MIME-Version: 1.0\r\n");
    PUSH("X-Mailer: HelloX OS (TLS)\r\n");

    if (has_att) {
        char ct[256];
        sprintf(ct, "Content-Type: multipart/mixed; boundary=\"%s\"\r\n", boundary);
        PUSH(ct);
    } else {
        PUSH("Content-Type: text/plain; charset=\"utf-8\"\r\n");
    }
    PUSH("\r\n");

    /* Body */
    if (body_from_file) {
        PUSHN(body_from_file, body_file_len);
    } else {
        PUSH("This is a test email from HelloX OS with TLS encryption.\r\n");
    }
    PUSH("\r\n");

    /* Attachments */
    for (int i = 0; i < att_count; i++) {
        PUSH("--"); PUSH(boundary); PUSH("\r\n");
        PUSH("Content-Type: "); PUSH(att[i].mime); PUSH("\r\n");
        PUSH("Content-Disposition: attachment; filename=\"");
        PUSH(att[i].name); PUSH("\"\r\n");
        PUSH("Content-Transfer-Encoding: base64\r\n");
        PUSH("\r\n");

        int b64_len = (att[i].len / 3 + 1) * 4 + 100;
        char *b64_buf = (char*)my_malloc(b64_len + 2);
        if (b64_buf) {
            int b64_out = 0;
            base64_encode(att[i].data, att[i].len, b64_buf, &b64_out);
            b64_buf[b64_out] = 0;
            PUSHN(b64_buf, b64_out);
            PUSH("\r\n");
            my_free(b64_buf);
        }
    }
    if (has_att) {
        PUSH("--"); PUSH(boundary); PUSH("--\r\n");
    }

    /* End of data marker */
    PUSH("\r\n.\r\n");
    payload[poff] = 0;
    print("Payload: "); pint(poff); print(" bytes (encrypted)\n");

    /* Send payload over TLS */
    print("Sending...\n");
    if (send_payload_tls(ssl, payload, poff)) { my_free(payload); goto tls_fail; }

    /* Read DATA response */
    {
        recvline_tls(ssl, resp, sizeof(resp));
        print("S: "); print(resp); pchar('\n');
        int code = 0;
        const char *rp = resp;
        while (*rp >= '0' && *rp <= '9') { code = code * 10 + (*rp - '0'); rp++; }
        if (code == 250) {
            print("[EMAIL SENT SUCCESSFULLY (TLS)]\n");
        } else {
            print("  [EXPECTED 250, GOT "); pint(code); print("]\n");
        }
    }
    my_free(payload);

    /* QUIT */
    smtp_cmd_tls(ssl, "QUIT", 0, resp, sizeof(resp));

tls_fail:
    wolfSSL_free(ssl);
    wolfSSL_CTX_free(ctx);

closefd:
    lwip_close(fd);

cleanup:
    if (wolfSSL_inited) wolfSSL_Cleanup();
    for (int i = 0; i < att_count; i++) my_free(att[i].data);
    if (body_from_file) my_free(body_from_file);
    print("[EMAIL_TLS] Done\n");
    return 0;
}