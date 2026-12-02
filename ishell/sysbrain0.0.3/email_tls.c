/* email_tls.c — SMTP with STARTTLS via wolfSSL for HelloX OS
 *
 * TLS-encrypted email sender. Sends MIME multipart messages with
 * optional attachments over SMTP. Uses wolfSSL for TLS 1.2.
 *
 * --- Usage ---
 *   loadapp c:\email_tls.exe [options]
 *
 *   Options (positional, all optional — defaults shown):
 *     1  server      smtp.163.com            (dotted-decimal IP)
 *     2  port        25                      (always 25 for STARTTLS)
 *     3  user        user@example.com
 *     4  password    (authorization code)
 *     5  from        user@example.com
 *     6  to          recipient@example.com         (comma-separated for multiple)
 *     7  cc          (empty = none)
 *     8  subject     "AI News from HelloX OS (TLS)"
 *     9+ attachments / -b bodyfile
 *        -b <file>   use file content as email body (plain text)
 *        <file> ...  attachment files (up to 8, max 512KB each)
 *
 *   Use "?" as the first argument to show this usage screen.
 *   Use "." to keep default for a positional parameter.
 *
 *   Examples:
 *     loadapp c:\email_tls.exe
 *     loadapp c:\email_tls.exe 111.124.203.45 25 user pass from@ex.com to@ex.com "" "Subject"
 *     loadapp c:\email_tls.exe . . . . . to@qq.com "" "Subj" -b c:\body.txt
 *
 * --- Limitations ---
 *   - Server IP only (no DNS resolution)
 *   - SMTP port 25 + STARTTLS only (no SMTPS 465)
 *   - Plain-text body file only (no HTML)
 *   - Attachments base64-encoded, max 8 files @ 512KB each
 *   - Certificate verification skipped (no CA store)
 *   - One-shot: sends then exits
 */

#include "hellox.h"
#include "stdio.h"
#include "string.h"
#include "sockets.h"
#include <stdlib.h>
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
#define MAX_RESP      4096
#define MAX_ATTACH     8
#define MAX_ATT_SIZE  (512 * 1024)

/* ---------- Debug print ---------- */
extern void PrintChar(char);
static void pchar(char c) { PrintChar(c); }
static void print(const char *s) { while (*s) pchar(*s++); }
static void pint(int v) {
    if (v < 0) { pchar('-'); v = -v; }
    if (v >= 10) pint(v / 10);
    pchar('0' + v % 10);
}

/* ---------- Dot-stuffing: prepend '.' to lines starting with '.' ---------- */
/* Returns number of bytes written to out (must be big enough: allow up to 2x) */
static int dot_stuff(const char *in, int inlen, char *out, int outmax)
{
    int o = 0;
    int i = 0;
    while (i < inlen && o < outmax - 1) {
        int line_start = (i == 0 || (i > 0 && in[i-1] == '\n'));
        if (line_start && in[i] == '.') {
            if (o >= outmax - 2) break;
            out[o++] = '.';
            out[o++] = '.';
            i++;
        } else if (in[i] == '\r' && i+1 < inlen && in[i+1] == '\n') {
            if (o >= outmax - 2) break;
            out[o++] = '\r';
            out[o++] = '\n';
            i += 2;
        } else {
            if (o >= outmax - 1) break;
            out[o++] = in[i++];
        }
    }
    return o;
}

/* ---------- File reading (returns malloc'd buffer) ---------- */
static char *read_file(const char *path, int *outlen)
{
    HANDLE h = CreateFile((char*)path, 0, 0, NULL);
    if (!h) {
        print("  [OPEN FAIL] "); print(path); pchar('\n');
        return NULL;
    }
    DWORD size = GetFileSize(h, NULL);
    if (size <= 0 || size > MAX_ATT_SIZE) {
        print("  [INVALID SIZE] "); pint((int)size); pchar('\n');
        CloseFile(h);
        return NULL;
    }
    char *buf = (char*)malloc((size_t)(size + 4));
    if (!buf) { CloseFile(h); return NULL; }
    DWORD read = 0;
    ReadFile(h, size, buf, &read);
    CloseFile(h);
    buf[(int)read] = 0;
    if (outlen) *outlen = (int)read;
    return buf;
}

/* ---------- Base64 encoding (returns output length) ---------- */
static int base64_encode(const unsigned char *in, int inlen, char *out)
{
    static const char b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    int i = 0, o = 0;
    while (i < inlen) {
        int rem = inlen - i;
        unsigned int a = in[i++];
        unsigned int b = (i < inlen) ? in[i++] : 0;
        unsigned int c = (i < inlen) ? in[i++] : 0;
        unsigned int tri = (a << 16) | (b << 8) | c;
        out[o++] = b64[(tri >> 18) & 0x3F];
        out[o++] = b64[(tri >> 12) & 0x3F];
        out[o++] = (rem >= 2) ? b64[(tri >> 6) & 0x3F] : '=';
        out[o++] = (rem >= 3) ? b64[tri & 0x3F] : '=';
        if (o % 76 == 0 && i < inlen) { out[o++] = '\r'; out[o++] = '\n'; }
    }
    return o;
}

/* ---------- MIME type from extension ---------- */
static const char *mime_type(const char *path)
{
    const char *ext = path;
    while (*ext) ext++;
    while (ext > path && *ext != '.') ext--;
    if (*ext == '.') ext++;
    if (!strcasecmp(ext, "txt"))          return "text/plain";
    if (!strcasecmp(ext, "html") || !strcasecmp(ext, "htm")) return "text/html";
    if (!strcasecmp(ext, "jpg") || !strcasecmp(ext, "jpeg")) return "image/jpeg";
    if (!strcasecmp(ext, "png"))          return "image/png";
    if (!strcasecmp(ext, "pdf"))          return "application/pdf";
    if (!strcasecmp(ext, "doc") || !strcasecmp(ext, "docx")) return "application/msword";
    if (!strcasecmp(ext, "zip"))          return "application/zip";
    return "application/octet-stream";
}

/* ===================================================================
 * SMTP protocol layer
 * =================================================================== */

/* TCP connect (IP hardcoded for smtp.163.com) */
static int tcp_connect(int port)
{
    int fd = lwip_socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family  = AF_INET;
    addr.sin_port    = _hx_htons((unsigned short)(port & 0xFFFF));
    addr.sin_addr.s_addr = 0x2DCB7C6F; /* smtp.163.com = 111.124.203.45, host-order LE */

    if (lwip_connect(fd, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        lwip_close(fd);
        return -3;
    }
    return fd;
}

/* Read one line from plain TCP socket */
static int recvline_plain(int fd, char *buf, int maxlen)
{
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

/* Read one line from TLS socket */
static int recvline_tls(WOLFSSL *ssl, char *buf, int maxlen)
{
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

/* Parse 3-digit SMTP response code */
static int resp_code(const char *line)
{
    int code = 0;
    while (*line >= '0' && *line <= '9')
        code = code * 10 + (*line++ - '0');
    return code;
}

/* Send plain SMTP command, read multiline response */
static int smtp_cmd_plain(int fd, const char *cmd, int expected,
                           char *resp, int resp_max)
{
    if (cmd) {
        char buf[1024];
        int n = 0;
        while (cmd[n] && n < 1020) { buf[n] = cmd[n]; n++; }
        buf[n++] = '\r'; buf[n++] = '\n';
        lwip_write(fd, buf, n);
        print("C: "); print(cmd); pchar('\n');
    }
    int code;
    do {
        recvline_plain(fd, resp, resp_max);
        print("S: "); print(resp); pchar('\n');
        code = resp_code(resp);
    } while (resp[3] == '-');
    if (expected > 0 && code != expected) {
        print("  [EXP "); pint(expected); print(" GOT "); pint(code); print("]\n");
        return -1;
    }
    return 0;
}

/* Send TLS SMTP command, read multiline response */
static int smtp_cmd_tls(WOLFSSL *ssl, const char *cmd, int expected,
                         char *resp, int resp_max)
{
    if (cmd) {
        char buf[1024];
        int n = 0;
        while (cmd[n] && n < 1020) { buf[n] = cmd[n]; n++; }
        buf[n++] = '\r'; buf[n++] = '\n';
        wolfSSL_write(ssl, buf, n);
        print("C: "); print(cmd); pchar('\n');
    }
    int code;
    do {
        recvline_tls(ssl, resp, resp_max);
        print("S: "); print(resp); pchar('\n');
        code = resp_code(resp);
    } while (resp[3] == '-');
    if (expected > 0 && code != expected) {
        print("  [EXP "); pint(expected); print(" GOT "); pint(code); print("]\n");
        return -1;
    }
    return 0;
}

/* Send raw data over TLS (loop until all sent or error) */
static int send_payload_tls(WOLFSSL *ssl, const char *data, int len)
{
    int total = 0;
    while (total < len) {
        int sent = wolfSSL_write(ssl, data + total, len - total);
        if (sent <= 0) {
            int err = wolfSSL_get_error(ssl, sent);
            print("  [SEND FAIL] sent="); pint(sent); print(" total="); pint(total);
            print(" err="); pint(err); pchar('\n');
            return -1;
        }
        total += sent;
    }
    return 0;
}

/* ---------- Usage ---------- */
static void usage(void)
{
    print("=== EMAIL_TLS - TLS SMTP sender for HelloX OS ===\r\n");
    print("\r\n");
    print("Syntax:\r\n");
    print("  loadapp c:\\\\email_tls.exe [server] [port] [user]\r\n");
    print("         [password] [from] [to] [cc] [subject]\r\n");
    print("         [-b bodyfile] [attachment ...]\r\n");
    print("\r\n");
    print("Positional params (use '.' to keep default):\r\n");
    print("  1 server   SMTP server IP       (default 111.124.203.45)\r\n");
    print("  2 port     TCP port             (default 25)\r\n");
    print("  3 user     SMTP login           (default user@example.com)\r\n");
    print("  4 password SMTP auth code       (default YOUR_SMTP_AUTH_CODE)\r\n");
    print("  5 from     Sender address       (default user@example.com)\r\n");
    print("  6 to       Recipient(s)         (default recipient@example.com)\r\n");
    print("  7 cc       Cc recipients         (default none)\r\n");
    print("  8 subject  Email subject        (default built-in)\r\n");
    print("\r\n");
    print("Options after params:\r\n");
    print("  -b <file>  Body from file (plain text)\r\n");
    print("  <file>...  Attachments, max 8, max 512KB each, base64 encoded\r\n");
    print("\r\n");
    print("Examples:\r\n");
    print("  loadapp c:\\\\email_tls.exe\r\n");
    print("  loadapp c:\\\\email_tls.exe . . . . . user@qq.com \"\" \"Hello\"\r\n");
    print("  loadapp c:\\\\email_tls.exe . 25 . . . a@x.com \"\" \"Sub\" -b c:\\\\body.txt c:\\\\file.pdf\r\n");
    print("\r\n");
    print("Limits: no DNS, STARTTLS:25 only, body plain-text only,\r\n");
    print("  no cert verify (embedded, no CA store), one-shot.\r\n");
    print("====================================================\r\n");
}

/* ===================================================================
 * Main
 * =================================================================== */

int main(int argc, char *argv[])
{
    int wolfSSL_inited = 0;

    /* --- Default parameters --- */
    const char *server   = "111.124.203.45";
    int         port     = 25;
    const char *username = "user@example.com";
    const char *password = "YOUR_SMTP_AUTH_CODE";
    const char *from     = "user@example.com";
    const char *to_all   = "recipient@example.com";
    const char *cc_all   = NULL;
    const char *subject  = "hellox USB EHCI源代码";
    const char *body_file = NULL;

    /* --- Parse arguments --- */
    if (argc > 1 && argv[1][0] == '?' && argv[1][1] == 0) {
        usage();
        return 0;
    }
    if (argc > 1 && argv[1][0] != '.') server   = argv[1];
    if (argc > 2 && argv[2][0] != '.') {
        port = 0;
        const char *p = argv[2];
        while (*p) port = port * 10 + (*p++ - '0');
    }
    if (argc > 3 && argv[3][0] != '.') username = argv[3];
    if (argc > 4 && argv[4][0] != '.') password = argv[4];
    if (argc > 5 && argv[5][0] != '.') from     = argv[5];
    if (argc > 6 && argv[6][0] != '.') to_all   = argv[6];
    if (argc > 7 && argv[7][0] != '.') cc_all   = argv[7];
    if (argc > 8 && argv[8][0] != '.') subject  = argv[8];

    /* Parse attachments (-b flag + filenames) */
    const char *att_paths[MAX_ATTACH];
    int num_att = 0;
    for (int i = 9; i < argc; i++) {
        if (argv[i][0] == '-' && argv[i][1] == 'b' && argv[i][2] == 0) {
            if (i + 1 < argc) { body_file = argv[++i]; continue; }
        }
        if (num_att < MAX_ATTACH)
            att_paths[num_att++] = argv[i];
    }

    /* Read body file */
    char *body_data = NULL;
    int   body_len  = 0;
    if (body_file) {
        body_data = read_file(body_file, &body_len);
        if (body_data) print("  BODY READ: "), pint(body_len), print(" bytes\n");
        else print("  BODY SKIP (not found)\n");
    }

    /* Read attachments */
    struct { unsigned char *data; int len; const char *fname; const char *mime; } atts[MAX_ATTACH];
    int att_cnt = 0;
    for (int i = 0; i < num_att; i++) {
        atts[att_cnt].data = (unsigned char*)read_file(att_paths[i], &atts[att_cnt].len);
        if (!atts[att_cnt].data) continue;
        const char *fn = att_paths[i];
        const char *p = fn; while (*p) { if (*p == '\\') fn = p + 1; p++; }
        atts[att_cnt].fname = fn;
        atts[att_cnt].mime  = mime_type(fn);
        att_cnt++;
    }

    /* ---- TCP Connect ---- */
    char resp[MAX_RESP];
    print("[CONNECT] "); print(server); pchar(':'); pint(port); print("...\n");
    int fd = tcp_connect(port);
    if (fd < 0) { print("  [FAIL] err="); pint(fd); pchar('\n'); goto cleanup; }
    print("  [OK] fd="); pint(fd); pchar('\n');

    /* ---- Phase 1: Plain SMTP ---- */
    if (smtp_cmd_plain(fd, NULL, 220, resp, sizeof(resp))) goto closefd;
    if (smtp_cmd_plain(fd, "EHLO HelloX-OS", 250, resp, sizeof(resp))) goto closefd;
    if (smtp_cmd_plain(fd, "STARTTLS", 220, resp, sizeof(resp))) {
        print("[NO STARTTLS]\n"); goto closefd;
    }

    /* ---- Phase 2: TLS Handshake ---- */
    print("[TLS] wolfSSL init...\n");
    wolfSSL_Init();
    wolfSSL_inited = 1;

    WOLFSSL_CTX *ctx = wolfSSL_CTX_new(wolfTLSv1_2_client_method());
    if (!ctx) { print("  [CTX FAIL]\n"); goto closefd; }
    wolfSSL_CTX_SetIORecv(ctx, HxIORecv);
    wolfSSL_CTX_SetIOSend(ctx, HxIOSend);
    wolfSSL_CTX_set_verify(ctx, WOLFSSL_VERIFY_NONE, NULL);

    WOLFSSL *ssl = wolfSSL_new(ctx);
    if (!ssl) { print("  [SSL FAIL]\n"); goto free_ctx; }
    wolfSSL_set_fd(ssl, fd);

    print("[TLS] Handshaking...\n");
    if (wolfSSL_connect(ssl) != WOLFSSL_SUCCESS) {
        int err = wolfSSL_get_error(ssl, 0);
        print("  [HANDSHAKE FAIL] err="); pint(err); pchar('\n');
        goto free_ssl;
    }
    print("  [TLS OK] Cipher: "); print(wolfSSL_get_cipher(ssl)); pchar('\n');

    /* ---- Phase 3: SMTP over TLS ---- */
    if (smtp_cmd_tls(ssl, "EHLO HelloX-OS", 250, resp, sizeof(resp))) goto free_ssl;
    if (smtp_cmd_tls(ssl, "AUTH LOGIN", 334, resp, sizeof(resp))) goto free_ssl;

    /* AUTH base64 */
    {
        char b64[512]; int n;
        n = base64_encode((const unsigned char*)username, (int)strlen(username), b64);
        b64[n] = 0;
        if (smtp_cmd_tls(ssl, b64, 334, resp, sizeof(resp))) goto free_ssl;
        n = base64_encode((const unsigned char*)password, (int)strlen(password), b64);
        b64[n] = 0;
        if (smtp_cmd_tls(ssl, b64, 235, resp, sizeof(resp))) {
            print("  [AUTH FAIL]\n"); goto free_ssl;
        }
    }

    /* MAIL FROM */
    {
        char cmd[256];
        sprintf(cmd, "MAIL FROM:<%s>", from);
        if (smtp_cmd_tls(ssl, cmd, 250, resp, sizeof(resp))) goto free_ssl;
    }

    /* RCPT TO (support commas) */
    {
        char copy[1024];
        int ci = 0; const char *tp = to_all;
        while (*tp && ci < 1022) copy[ci++] = *tp++;
        copy[ci] = 0;
        char *tok = copy;
        while (1) {
            char *comma = strchr(tok, ',');
            if (comma) *comma = 0;
            while (*tok == ' ') tok++;
            if (*tok) {
                char cmd[300];
                sprintf(cmd, "RCPT TO:<%s>", tok);
                smtp_cmd_tls(ssl, cmd, 250, resp, sizeof(resp));
            }
            if (!comma) break;
            tok = comma + 1;
        }
    }

    /* CC recipients */
    if (cc_all) {
        char copy[1024];
        int ci = 0; const char *cp = cc_all;
        while (*cp && ci < 1022) copy[ci++] = *cp++;
        copy[ci] = 0;
        char *tok = copy;
        while (1) {
            char *comma = strchr(tok, ',');
            if (comma) *comma = 0;
            while (*tok == ' ') tok++;
            if (*tok) {
                char cmd[300];
                sprintf(cmd, "RCPT TO:<%s>", tok);
                smtp_cmd_tls(ssl, cmd, 250, resp, sizeof(resp));
            }
            if (!comma) break;
            tok = comma + 1;
        }
    }

    /* DATA */
    if (smtp_cmd_tls(ssl, "DATA", 354, resp, sizeof(resp))) goto free_ssl;

    /* ---- Build MIME payload (dynamic allocation) ---- */
    const char *boundary = "----=_HelloX_TLS_0001";
    int has_att = (att_cnt > 0);

    /* ---- Estimate total payload size ---- */
    int est = 8192; /* headers + boundary lines + safety margin */
    if (body_data) est += body_len * 2 + 256; else est += 256;
    for (int i = 0; i < att_cnt; i++)
        est += 512 + (atts[i].len / 3 + 1) * 4 + 64;
    /* Extra safety factor */
    est = est * 2 / 1 + 8192;

    char *payload = (char*)malloc((size_t)est);
    if (!payload) { print("[MALLOC FAIL] size="); pint(est); pchar('\n'); goto free_ssl; }
    int poff = 0;

#define PUSH(s) do { const char *_p = (s); while (*_p && poff < est - 1) payload[poff++] = *_p++; } while(0)
#define PUSHN(d, n) do { int _i; for (_i = 0; _i < (n) && poff < est - 1; _i++) payload[poff++] = (d)[_i]; } while(0)

    PUSH("From: "); PUSH(from); PUSH("\r\n");
    PUSH("To: "); PUSH(to_all); PUSH("\r\n");
    if (cc_all) { PUSH("Cc: "); PUSH(cc_all); PUSH("\r\n"); }
    PUSH("Subject: "); PUSH(subject); PUSH("\r\n");
    PUSH("Date: Mon, 25 May 2026 10:00:00 +0800\r\n");
    PUSH("MIME-Version: 1.0\r\n");
    PUSH("X-Mailer: HelloX OS (TLS)\r\n");

    if (has_att) {
        PUSH("Content-Type: multipart/mixed; boundary=\"");
        PUSH(boundary); PUSH("\"\r\n");
    } else {
        PUSH("Content-Type: text/plain; charset=\"utf-8\"\r\n");
    }
    PUSH("\r\n");

    if (has_att) {
        /* In multipart mode, body is the first MIME part */
        PUSH("--"); PUSH(boundary); PUSH("\r\n");
        PUSH("Content-Type: text/plain; charset=\"utf-8\"\r\n");
        PUSH("Content-Transfer-Encoding: 7bit\r\n");
        PUSH("\r\n");
    }

    /* Body with dot-stuffing */
    if (body_data) {
        /* Create dot-stuffed copy */
        int stuffed_max = body_len * 2 + 64;
        char *stuffed = (char*)malloc((size_t)stuffed_max);
        if (stuffed) {
            int slen = dot_stuff(body_data, body_len, stuffed, stuffed_max);
            PUSHN(stuffed, slen);
            free(stuffed);
        } else {
            /* fallback: send raw (will fail if line starts with '.') */
            PUSHN(body_data, body_len);
        }
    } else {
        PUSH("This is a TLS-encrypted email from HelloX OS.\r\n");
    }
    /* Ensure body ends with \r\n */
    if (poff < 2 || payload[poff-1] != '\n') {
        PUSH("\r\n");
    } else if (poff < 1 || payload[poff-2] != '\r') {
        PUSH("\r\n");
    }

    /* Attachments */
    for (int i = 0; i < att_cnt; i++) {
        PUSH("--"); PUSH(boundary); PUSH("\r\n");
        PUSH("Content-Type: "); PUSH(atts[i].mime); PUSH("\r\n");
        PUSH("Content-Transfer-Encoding: base64\r\n");
        PUSH("Content-Disposition: attachment; filename=\"");
        PUSH(atts[i].fname); PUSH("\"\r\n");
        PUSH("\r\n");

        int b64sz = (atts[i].len / 3 + 1) * 4 + 100;
        char *b64 = (char*)malloc((size_t)b64sz);
        if (b64) {
            int n = base64_encode(atts[i].data, atts[i].len, b64);
            PUSHN(b64, n); PUSH("\r\n");
            free(b64);
        }
    }
    if (has_att) { PUSH("--"); PUSH(boundary); PUSH("--\r\n"); }
    PUSH("\r\n.\r\n");
    payload[poff] = 0;

    print("Payload: "); pint(poff); print(" bytes (encrypted)\n");

    /* Send */
    if (send_payload_tls(ssl, payload, poff)) { free(payload); goto free_ssl; }
    free(payload);

    recvline_tls(ssl, resp, sizeof(resp));
    print("S: "); print(resp); pchar('\n');
    if (resp_code(resp) == 250)
        print("[EMAIL SENT SUCCESSFULLY (TLS)]\n");
    else
        print("  [EXP 250 GOT "), pint(resp_code(resp)), print("]\n");

    smtp_cmd_tls(ssl, "QUIT", 0, resp, sizeof(resp));

free_ssl:
    wolfSSL_free(ssl);
free_ctx:
    wolfSSL_CTX_free(ctx);
closefd:
    lwip_close(fd);
cleanup:
    if (wolfSSL_inited) wolfSSL_Cleanup();
    free(body_data);
    for (int i = 0; i < att_cnt; i++) free(atts[i].data);
    print("[EMAIL_TLS] Done\n");
    return 0;
}