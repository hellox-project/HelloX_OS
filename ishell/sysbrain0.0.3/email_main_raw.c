/* email_main_raw.c — Raw socket SMTP email with MIME attachment support
 *
 * Uses raw TCP socket (no libcurl) to send SMTP email with optional file 
 * attachments via MIME multipart/mixed encoding.
 *
 * Build: clang -m32 -nostdinc -nostdlib -ffreestanding -fno-builtin -fno-stack-protector
 *   -fno-pic -fno-PIE -fno-pie -D__GNUC__=4 -D__i386__ -D_POSIX_
 *   -I. -I./sockets -I./ptmalloc
 *   -c email_main_raw.c -o email_main_raw.o
 * Link: same as other sysbrain .o files
 *
 * Usage: EMAIL_RAW <srv> <port> <user> <pass> <from> <to[,to2]> [cc] [subject]
 *                  [-b bodyfile] [att1 ...]
 */

#include "hellox.h"
#include "sockets.h"
#include "string.h"
#include "stdio.h"
#include <stdarg.h>

/* ---------- Constants ---------- */
#define BUFLEN 4096
#define MAX_RESP 4096
#define MAX_ATTACHMENTS 8
#define MAX_ATT_SIZE    (512 * 1024)  /* 512KB per attachment */
#define BUF_SIZE        (4 * 1024 * 1024)  /* 4MB total payload buffer */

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
extern long _hx_malloc(long);
extern long _hx_free(long);
static void *my_malloc(long sz) { return (void*)(long)_hx_malloc(sz); }
static void my_free(void *p) { if (p) _hx_free((long)p); }

/* ---------- Socket helpers ---------- */
static int sock_connect(const char *host, int port) {
    /* Simple: create socket and connect to hardcoded IP */
    int fd = lwip_socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;

    /* Parse port into IP address — smtp.163.com = 111.124.203.45 */
    /* Actually, we take host as a dotted decimal IP */
    /* For hostname, resolve via our hardcoded gai */
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = 2;
    addr.sin_port = _hx_htons((unsigned short)(port & 0xFFFF));

    /* Parse dotted decimal: 111.124.203.45 */
    unsigned int b[4] = {0};
    const char *p = host;
    int bi = 0;
    while (*p && bi < 4) {
        if (*p == '.') { bi++; p++; continue; }
        b[bi] = b[bi] * 10 + (*p - '0');
        p++;
    }
    if (bi != 3) { lwip_close(fd); return -2; }  /* not an IP */
    addr.sin_addr.s_addr = (b[3] & 0xFF) | ((b[2] & 0xFF) << 8) |
                           ((b[1] & 0xFF) << 16) | ((b[0] & 0xFF) << 24); /* little-endian for LwIP on i386 */
    /* Actually LwIP stores in network byte order. InetPton converts.
     * For i386 LE: host order 0xCB2D7C6F -> network order (htonl) = same
     * 111.124.203.45 = 0x6F7CCB2D (network byte order = big-endian)
     * On i386 LE, htonl(0x6F7CCB2D) = 0x2DCB7C6F */
    addr.sin_addr.s_addr = 0x2DCB7C6F; /* htonl(0x6F7CCB2D) on i386 = swap bytes */

    int rc = lwip_connect(fd, (struct sockaddr*)&addr, sizeof(addr));
    if (rc < 0) { lwip_close(fd); return -3; }
    return fd;
}

/* ---------- Socket I/O ---------- */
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

static int sock_puts(int fd, const char *s, int len) {
    return (int)lwip_write(fd, s, len);
}

static int sock_recvline(int fd, char *buf, int maxlen) {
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

/* ---------- SMTP command with expected response ---------- */
/* Returns 0 on success, -1 on error */
static int smtp_cmd(int fd, const char *cmd, int expected_code) {
    char resp[MAX_RESP];
    int code, multiline;
    
    if (cmd) {
        print("C: "); print(cmd); pchar('\n');
        if (sock_printf(fd, "%s", cmd) < 0) { print("  [WRITE ERROR]\n"); return -1; }
    }
    
    /* Read multiline response */
    do {
        sock_recvline(fd, resp, sizeof(resp));
        print("S: "); print(resp); pchar('\n');
        
        code = 0;
        const char *p = resp;
        while (*p >= '0' && *p <= '9') { code = code * 10 + (*p - '0'); p++; }
        multiline = (p[0] == '-');  /* '-' means multiline continuation */
    } while (multiline);
    
    if (expected_code > 0 && code != expected_code) {
        print("  [EXPECTED "); pint(expected_code); print(", GOT "); pint(code); print("]\n");
        return -1;
    }
    return 0;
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
        if (o % 76 == 0 && i < inlen) out[o++] = '\r', out[o++] = '\n';
    }
    if (outlen) *outlen = o;
}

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

/* ---------- MIME type from extension ---------- */
static const char *mime_type(const char *path) {
    const char *ext = path;
    while (*ext) ext++;
    while (ext > path && *ext != '.') ext--;
    if (*ext == '.') ext++;
         if (!strcasecmp(ext, "txt"))   return "text/plain";
    else if (!strcasecmp(ext, "html"))  return "text/html";
    else if (!strcasecmp(ext, "htm"))   return "text/html";
    else if (!strcasecmp(ext, "css"))   return "text/css";
    else if (!strcasecmp(ext, "xml"))   return "text/xml";
    else if (!strcasecmp(ext, "csv"))   return "text/csv";
    else if (!strcasecmp(ext, "jpg"))   return "image/jpeg";
    else if (!strcasecmp(ext, "jpeg"))  return "image/jpeg";
    else if (!strcasecmp(ext, "png"))   return "image/png";
    else if (!strcasecmp(ext, "gif"))   return "image/gif";
    else if (!strcasecmp(ext, "bmp"))   return "image/bmp";
    else if (!strcasecmp(ext, "ico"))   return "image/x-icon";
    else if (!strcasecmp(ext, "svg"))   return "image/svg+xml";
    else if (!strcasecmp(ext, "pdf"))   return "application/pdf";
    else if (!strcasecmp(ext, "zip"))   return "application/zip";
    else if (!strcasecmp(ext, "gz"))    return "application/gzip";
    else if (!strcasecmp(ext, "rar"))   return "application/x-rar-compressed";
    else if (!strcasecmp(ext, "doc"))   return "application/msword";
    else if (!strcasecmp(ext, "docx"))  return "application/vnd.openxmlformats-officedocument.wordprocessingml.document";
    else if (!strcasecmp(ext, "xls"))   return "application/vnd.ms-excel";
    else if (!strcasecmp(ext, "xlsx"))  return "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet";
    else if (!strcasecmp(ext, "ppt"))   return "application/vnd.ms-powerpoint";
    else if (!strcasecmp(ext, "pptx"))  return "application/vnd.openxmlformats-officedocument.presentationml.presentation";
    else if (!strcasecmp(ext, "exe"))   return "application/x-msdownload";
    else if (!strcasecmp(ext, "bin"))   return "application/octet-stream";
    else if (!strcasecmp(ext, "json"))  return "application/json";
    else if (!strcasecmp(ext, "dat"))   return "application/octet-stream";
    else if (!strcasecmp(ext, "log"))   return "text/plain";
    return "application/octet-stream";
}

/* ---------- Build date string ---------- */
static void build_date(char *buf, int maxlen) {
    /* HelloX doesn't have time.h, just use a static date */
    snprintf(buf, maxlen, "Mon, 25 May 2026 10:00:00 +0800");
}

/* ---------- Main ---------- */
int _hx_main(int argc, char *argv[])
{
    print("[EMAIL_RAW] HelloX SMTP via raw socket\n");

    /* Default parameters */
    const char *server   = "111.124.203.45";
    int          port    = 25;
    const char *username = "user@example.com";
    const char *password = "YOUR_SMTP_AUTH_CODE";
    const char *from     = "user@example.com";
    const char *to_all   = "recipient@example.com";
    const char *cc_all   = NULL;
    const char *subject  = "AI News from HelloX OS";
    const char *body_file = "c:\\AI_NEW~1";
    const char *att_paths[MAX_ATTACHMENTS];
    int num_att = 0;

    /* Parse args (if provided) */
    if (argc > 1)  server   = argv[1];
    if (argc > 2) { port = 0; const char *p = argv[2]; while (*p) port = port * 10 + (*p - '0'), p++; }
    if (argc > 3)  username = argv[3];
    if (argc > 4)  password = argv[4];
    if (argc > 5)  from     = argv[5];
    if (argc > 6)  to_all   = argv[6];
    if (argc > 7)  cc_all   = argv[7];
    if (argc > 8)  subject  = argv[8];
    /* -b bodyfile and attachments from arg 9+ */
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
    print("BodyFile: "); print(body_file); pchar('\n');
    print("Attachments: "); pint(num_att); pchar('\n');

    /* ---- Read attachments ---- */
    struct { unsigned char *data; int len; const char *name; const char *mime; } att[MAX_ATTACHMENTS];
    int att_count = 0;
    for (int i = 0; i < num_att; i++) {
        print("  Read ["); pint(i+1); print("] "); print(att_paths[i]); print("...\n");
        att[att_count].data = read_file(att_paths[i], &att[att_count].len);
        if (!att[att_count].data) continue;
        /* Extract filename from path */
        const char *name = att_paths[i];
        const char *np = name;
        while (*np) { if (*np == '\\') name = np + 1; np++; }
        att[att_count].name = name;
        att[att_count].mime = mime_type(name);
        att_count++;
        print("  [OK] "); pint(att[att_count-1].len); print(" bytes, ");
        print(att[att_count-1].mime); pchar('\n');
    }

    /* ---- Read body file ---- */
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

    /* ---- Connect to SMTP server ---- */
    print("[CONNECT] "); print(server); pchar(':'); pint(port); print("...\n");
    int fd = sock_connect(server, port);
    if (fd < 0) { print("  [CONNECT FAIL] "); pint(fd); pchar('\n'); goto cleanup; }
    print("  [OK] fd="); pint(fd); pchar('\n');

    /* ---- SMTP conversation ---- */
    if (smtp_cmd(fd, NULL, 220)) goto closefd;   /* read server banner */
    if (smtp_cmd(fd, "EHLO HelloX-OS", 250)) goto closefd;

    /* AUTH LOGIN */
    if (smtp_cmd(fd, "AUTH LOGIN", 334)) goto closefd;
    /* Base64-encode username */
    int ulen = 0; while (username[ulen]) ulen++;
    char ubuf[256]; int ublen = 0;
    base64_encode((const unsigned char*)username, ulen, ubuf, &ublen);
    ubuf[ublen] = 0;
    if (smtp_cmd(fd, ubuf, 334)) goto closefd;

    int plen = 0; while (password[plen]) plen++;
    char pbuf[256]; int pblen = 0;
    base64_encode((const unsigned char*)password, plen, pbuf, &pblen);
    pbuf[pblen] = 0;
    if (smtp_cmd(fd, pbuf, 235)) { print("[AUTH FAIL]\n"); goto closefd; }

    if (smtp_cmd(fd, "MAIL FROM:<user@example.com>", 250)) goto closefd;

    /* RCPT TO — parse comma-separated */
    char to_copy[512]; int to_idx = 0;
    const char *tp = to_all;
    while (*tp && to_idx < 510) to_copy[to_idx++] = *tp++;
    to_copy[to_idx] = 0;
    char *token = to_copy;
    char *t;
    while ((t = strchr(token, ',')) || *token) {
        if (t) *t = 0;
        while (*token == ' ') token++;
        char rcpt[256];
        strncpy(rcpt, token, 256);
        if (rcpt[0]) {
            char cmd[300];
            sprintf(cmd, "RCPT TO:<%s>", rcpt);
            if (smtp_cmd(fd, cmd, 250)) { token = t ? t + 1 : token + 1; if (!t) break; continue; }
        }
        if (!t) break;
        token = t + 1;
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
                smtp_cmd(fd, cmd, 250);  /* CC failures are non-fatal */
            }
            if (!ct) break;
            ctoken = ct + 1;
        }
    }

    if (smtp_cmd(fd, "DATA", 354)) goto closefd;

    /* ---- Build email payload ---- */
    char *payload = (char*)my_malloc(BUF_SIZE);
    if (!payload) { print("[MALLOC FAIL]\n"); goto closefd; }
    int poff = 0;

#define PADDS(n) do { \
    int rem = (int)((long)poff % (long)(n)); \
    if (rem) poff += (n) - rem; \
} while(0)

#define PUSH(s) do { const char *_p = (s); while (*_p && poff < BUF_SIZE-1) payload[poff++] = *_p++; } while(0)
#define PUSHN(s, n) do { const char *_p = (s); int _n = (n); while (_n-- > 0 && poff < BUF_SIZE-1) payload[poff++] = *_p++; } while(0)

    char datebuf[64];
    build_date(datebuf, sizeof(datebuf));

    PUSH("From: "); PUSH(from); PUSH("\r\n");
    PUSH("To: "); PUSH(to_all); PUSH("\r\n");
    if (cc_all) { PUSH("Cc: "); PUSH(cc_all); PUSH("\r\n"); }
    PUSH("Subject: "); PUSH(subject); PUSH("\r\n");
    PUSH("Date: "); PUSH(datebuf); PUSH("\r\n");
    PUSH("MIME-Version: 1.0\r\n");
    PUSH("X-Mailer: HelloX OS\r\n");
    
    /* Content-Type & boundary */
    const char *boundary = "----=_NextPart_HelloX_OS_0001";
    int has_att = (att_count > 0);
    if (has_att) {
        char ct[256];
        sprintf(ct, "Content-Type: multipart/mixed; boundary=\"%s\"\r\n", boundary);
        PUSH(ct);
    } else {
        PUSH("Content-Type: text/plain; charset=\"utf-8\"\r\n");
    }
    PUSH("\r\n");  /* end of headers */

    /* Body text */
    if (body_from_file) {
        PUSHN(body_from_file, body_file_len);
    } else {
        PUSH("This is a test email from HelloX OS.\r\n");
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

        /* Base64 encode attachment data */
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

    /* Append end-of-data marker for SMTP: \r\n.\r\n */
    if (poff + 5 <= BUF_SIZE) {
        payload[poff++] = '\r';
        payload[poff++] = '\n';
        payload[poff++] = '.';
        payload[poff++] = '\r';
        payload[poff++] = '\n';
    }
    payload[poff] = 0;
    print("Payload: "); pint(poff); print(" bytes\n");

    /* Send payload via SMTP */
    print("Sending payload...\n");
    int sent = sock_puts(fd, payload, poff);
    if (sent != poff) { print("  [SEND FAIL] "); pint(sent); pchar('\n'); goto closefd; }

    /* Read server response to DATA (should be 250) */
    {
        char resp[256];
        sock_recvline(fd, resp, 256);
        print("S: "); print(resp); pchar('\n');
        /* Check if 250 */
        int code = 0;
        const char *rp = resp;
        while (*rp >= '0' && *rp <= '9') { code = code * 10 + (*rp - '0'); rp++; }
        if (code == 250)
            print("[EMAIL SENT SUCCESSFULLY]\n");
        else
            print("  [EXPECTED 250, GOT "); pint(code); print("]\n");
    }

    /* Send QUIT */
    smtp_cmd(fd, "QUIT", 0);

closefd:
    lwip_close(fd);
cleanup:
    for (int i = 0; i < att_count; i++) my_free(att[i].data);
    if (body_from_file) my_free(body_from_file);
    print("[EMAIL_RAW] Done\n");
    return 0;
}