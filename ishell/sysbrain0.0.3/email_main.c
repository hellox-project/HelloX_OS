/* email_main.c — SMTP email via libcurl (MIME attachment support)
 *
 * Sends email via libcurl SMTP API with optional file attachments.
 * Attachments are base64-encoded and embedded as MIME multipart/mixed.
 *
 * Usage:
 *   EMAIL <srv> <port> <user> <pass> <from> <to[,to2]> [cc[,cc2]] [subject] [-b bodyfile] [att1 ...]
 *
 * Example:
 *   EMAIL smtp.163.com 25 user pass from@163.com to@qq.com
 *   EMAIL smtp.163.com 25 user pass from@163.com to@qq.com "" "" -b c:\body.txt
 *   EMAIL smtp.163.com 25 user pass from@163.com to@qq.com "" "" -b c:\body.txt c:\file.zip
 *
 * This is a libcurl-based SMTP client for HelloX.
 * libcurl 8.12.0 ported to HelloX, part of sysbrain0.0.3.
 * Compile: see build_email.sh
 */

#include "string.h"
#include "stdio.h"

/* Include curl_setup.h FIRST — it provides HelloX patches
 * (sockaddr, fd_set, FILE, struct timeval) and declares
 * malloc/calloc/realloc/free for freestanding mode.
 * It includes sockets/sockets.h which includes sockets+arch headers. */
#include "curl_setup.h"

/* Now include hellox.h which provides HANDLE/DWORD etc.
 * We intentionally do NOT include stdlib.h because curl_setup.h
 * already declared malloc/calloc/realloc/free/strdup and we
 * must avoid redefining them (curl uses signed char arg for
 * realloc, conflicting with HelloX's size_t-based signature). */
#include "hellox.h"

/* curl.h uses sockaddr, fd_set, etc. which are now available
 * via curl_setup.h -> sockets/sockets.h. */
#include <curl/curl.h>

/* Prevent curl's debug macros from hiding our names */
#ifdef free
#undef free
#endif
#ifdef malloc
#undef malloc
#endif
#ifdef realloc
#undef realloc
#endif
#ifdef calloc
#undef calloc
#endif
extern void *malloc(unsigned long size);
extern void *calloc(unsigned long nmemb, unsigned long size);
extern void *realloc(void *ptr, unsigned long size);
extern void free(void *ptr);

/* ---------- Default SMTP configuration (can be overridden at compile time) ---------- */
#ifndef DEFAULT_SMTP_SERVER
#define DEFAULT_SMTP_SERVER "smtp.163.com"
#endif
#ifndef DEFAULT_SMTP_PORT
#define DEFAULT_SMTP_PORT    25
#endif
#ifndef DEFAULT_SMTP_USER
#define DEFAULT_SMTP_USER    "user@example.com"
#endif
#ifndef DEFAULT_SMTP_PASS
#define DEFAULT_SMTP_PASS    "YOUR_SMTP_AUTH_CODE"
#endif
#ifndef DEFAULT_MAIL_FROM
#define DEFAULT_MAIL_FROM    "user@example.com"
#endif
#ifndef DEFAULT_MAIL_TO
#define DEFAULT_MAIL_TO      "recipient@example.com"
#endif
#ifndef DEFAULT_MAIL_SUBJECT
#define DEFAULT_MAIL_SUBJECT "Test from HelloX OS via libcurl"
#endif
#ifndef DEFAULT_BODY_FILE
#define DEFAULT_BODY_FILE    "c:\\AI_NEW~1"
#endif

/* ---------- Console I/O ---------- */
extern void PrintChar(char c);
extern unsigned long GetClockCounter(unsigned long *high);

static void print(const char *s) {
    while (*s) PrintChar(*s++);
}
static void pchar(char c) { PrintChar(c); }
static void pint(long long v) {
    char buf[24];
    int i = 0;
    if (v == 0) { pchar('0'); return; }
    if (v < 0) { pchar('-'); v = -v; }
    while (v > 0 && i < 23) { buf[i++] = '0' + (v % 10); v /= 10; }
    while (i > 0) pchar(buf[--i]);
}

/* ---------- Dynamic buffer ---------- */
typedef struct {
    char *data;
    int   len;
    int   cap;
} DynBuf;

static int db_init(DynBuf *b, int init_cap) {
    b->data = (char*)malloc(init_cap);
    if (!b->data) return -1;
    b->len = 0;
    b->cap = init_cap;
    return 0;
}

static int db_grow(DynBuf *b, int needed) {
    if (b->len + needed + 1 <= b->cap) return 0;
    int new_cap = b->cap * 2;
    if (new_cap < b->len + needed + 4096)
        new_cap = b->len + needed + 4096;
    char *p = (char*)realloc(b->data, new_cap);
    if (!p) return -1;
    b->data = p;
    b->cap = new_cap;
    return 0;
}

static int db_append(DynBuf *b, const char *s, int slen) {
    if (!s || slen == 0) return 0;
    if (slen < 0) { slen = 0; while (s[slen]) slen++; }
    if (db_grow(b, slen) < 0) return -1;
    for (int i = 0; i < slen; i++)
        b->data[b->len + i] = s[i];
    b->len += slen;
    b->data[b->len] = '\0';
    return 0;
}

static void db_puts(DynBuf *b, const char *s) { db_append(b, s, -1); }
static void db_putc(DynBuf *b, char c) { db_append(b, &c, 1); }
static void db_free(DynBuf *b) {
    if (b->data) free(b->data);
    b->data = NULL; b->len = 0; b->cap = 0;
}

/* ---------- Base64 ---------- */
static const char b64tab[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static void b64_encode_chunk(const unsigned char *in, int inlen, char *out) {
    unsigned int v = ((unsigned int)in[0]) << 16;
    if (inlen > 1) v |= ((unsigned int)in[1]) << 8;
    if (inlen > 2) v |= in[2];
    out[0] = b64tab[(v >> 18) & 0x3F];
    out[1] = b64tab[(v >> 12) & 0x3F];
    out[2] = (inlen > 1) ? b64tab[(v >> 6) & 0x3F] : '=';
    out[3] = (inlen > 2) ? b64tab[v & 0x3F] : '=';
}

static void db_append_b64(DynBuf *b, const unsigned char *data, int len) {
    int col = 0;
    char enc[4];
    for (int i = 0; i < len; i += 3) {
        int chunk = (len - i >= 3) ? 3 : (len - i);
        b64_encode_chunk(data + i, chunk, enc);
        if (col + 4 > 76) { db_puts(b, "\r\n"); col = 0; }
        db_append(b, enc, 4);
        col += 4;
    }
    db_puts(b, "\r\n");
}

/* ---------- Date builder (RFC 2822) ---------- */
static void utoa_pad2(unsigned long v, char *buf, int *pos) {
    if (v < 10) buf[(*pos)++] = '0';
    char tmp[12]; int ti = 0;
    while (v) { tmp[ti++] = '0' + (v % 10); v /= 10; }
    for (int j = ti - 1; j >= 0; j--) buf[(*pos)++] = tmp[j];
}

static void build_date(char *buf, int bufsz) {
    extern time_t time(time_t *);
    time_t now = time(NULL);
    unsigned long ts = (unsigned long)now;
    unsigned long t, ss, mm, hh, z;
    unsigned long y, m, d;
    int leap, di = 0, i;

    if (ts <= 100000) {
        static const char *fb = "Mon, 25 May 2026 04:00:00 +0800";
        for (i = 0; fb[i] && i < bufsz - 1; i++) buf[i] = fb[i];
        buf[i] = 0;
        return;
    }

    t = ts + 8 * 3600;
    ss = t % 60; t /= 60;
    mm = t % 60; t /= 60;
    hh = t % 24; t /= 24;

    z = t;
    y = 1970;
    for (;;) {
        leap = (y % 4 == 0 && (y % 100 != 0 || y % 400 == 0));
        if (z >= (unsigned long)(leap ? 366 : 365)) {
            z -= (leap ? 366 : 365); y++;
        } else break;
    }
    leap = (y % 4 == 0 && (y % 100 != 0 || y % 400 == 0));
    m = 1; d = 1;
    { static const int md[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
      for (i = 0; i < 12; i++) {
          unsigned long dim = md[i];
          if (i == 1 && leap) dim = 29;
          if (z >= dim) { z -= dim; } else { m = i + 1; d = z + 1; break; }
      }
    }

    { static const char *wn = "SunMonTueWedThuFriSat";
      static const char *mn = "JanFebMarAprMayJunJulAugSepOctNovDec";
      int wd = (t + 4) % 7;
      char tmp[80];
      for (i = 0; i < 3; i++) tmp[di++] = wn[wd * 3 + i];
      tmp[di++] = ','; tmp[di++] = ' ';
      utoa_pad2(d, tmp, &di);
      tmp[di++] = ' ';
      for (i = 0; i < 3; i++) tmp[di++] = mn[(m-1)*3 + i];
      tmp[di++] = ' ';
      { char ny[8]; int ni = 0; unsigned long vy = y;
        while (vy) { ny[ni++] = '0' + (vy % 10); vy /= 10; }
        for (int j = ni-1; j >= 0; j--) tmp[di++] = ny[j]; }
      tmp[di++] = ' ';
      utoa_pad2(hh, tmp, &di); tmp[di++] = ':';
      utoa_pad2(mm, tmp, &di); tmp[di++] = ':';
      utoa_pad2(ss, tmp, &di);
      tmp[di++] = ' '; tmp[di++] = '+'; tmp[di++] = '0';
      tmp[di++] = '8'; tmp[di++] = '0'; tmp[di++] = '0';
      tmp[di] = 0;
      for (i = 0; tmp[i] && i < bufsz - 1; i++) buf[i] = tmp[i];
      buf[i] = 0;
    }
}

/* ---------- Message-ID generator ---------- */
static void build_msgid(char *buf, int bufsz) {
    int di = 0;
    buf[di++] = '<';
    unsigned long high = 0;
    unsigned long low = GetClockCounter(&high);
    unsigned long rid = (low ^ high) ^ 0xDEADBEEF;
    static const char *hex = "0123456789ABCDEF";
    for (int i = 28; i >= 0 && di < bufsz - 2; i -= 4)
        buf[di++] = hex[(rid >> i) & 0xF];
    buf[di++] = '.';
    for (int i = 28; i >= 0 && di < bufsz - 2; i -= 4)
        buf[di++] = hex[(low >> i) & 0xF];
    if (di < bufsz - 2) buf[di++] = '@';
    { const char *dom = "hellox.os";
      while (*dom && di < bufsz - 2) buf[di++] = *dom++; }
    buf[di++] = '>'; buf[di] = 0;
}

/* ---------- MIME boundary ---------- */
static void make_boundary(char *b, int bsz) {
    unsigned long high = 0;
    unsigned long low = GetClockCounter(&high);
    unsigned long r = low ^ high;
    static const char *hex = "0123456789ABCDEF";
    int di = 0;
    const char *pfx = "=_HelloX_MIME_";
    while (*pfx && di < bsz - 17) b[di++] = *pfx++;
    for (int i = 28; i >= 0 && di < bsz - 2; i -= 4)
        b[di++] = hex[(r >> i) & 0xF];
    b[di] = 0;
}

static void write_boundary(DynBuf *b, const char *boundary, int is_last) {
    db_putc(b, '-'); db_putc(b, '-');
    db_puts(b, boundary);
    if (is_last) { db_putc(b, '-'); db_putc(b, '-'); }
    db_puts(b, "\r\n");
}

/* ---------- File I/O ---------- */
#define MAX_ATTACHMENTS 8
#define MAX_FILE_BUF (512 * 1024)

static unsigned char *read_file(const char *path, int *out_len) {
    HANDLE h = CreateFile((char*)path, 0, 0, NULL);
    if (!h || h == INVALID_HANDLE_VALUE) { print("  [FAIL] Cannot open\n"); return NULL; }
    DWORD size_high = 0;
    DWORD size_low = GetFileSize(h, &size_high);
    if (size_low == 0 || size_low == 0xFFFFFFFF) {
        print("  [FAIL] File empty\n"); CloseFile(h); return NULL;
    }
    if ((int)size_low > MAX_FILE_BUF) {
        print("  [FAIL] File >512KB\n"); CloseFile(h); return NULL;
    }
    unsigned char *buf = (unsigned char*)malloc((int)size_low);
    if (!buf) { print("  [FAIL] OOM\n"); CloseFile(h); return NULL; }
    DWORD read_bytes = 0;
    if (!ReadFile(h, size_low, (void*)buf, &read_bytes) || read_bytes != size_low) {
        print("  [FAIL] Read error\n"); free(buf); CloseFile(h); return NULL;
    }
    CloseFile(h);
    *out_len = (int)read_bytes;
    return buf;
}

static int ext_match(const char *fn, const char *ext) {
    const char *dot = NULL;
    for (const char *p = fn; *p; p++) if (*p == '.') dot = p;
    if (!dot) return 0;
    const char *a = dot + 1;
    while (*a && *ext) {
        char ca = *a, ce = *ext;
        if (ca >= 'A' && ca <= 'Z') ca += 32;
        if (ce >= 'A' && ce <= 'Z') ce += 32;
        if (ca != ce) return 0;
        a++; ext++;
    }
    return (*a == *ext) ? 1 : 0;
}

static const char *mime_type(const char *fn) {
    if (ext_match(fn, "txt") || ext_match(fn, "c") || ext_match(fn, "h") ||
        ext_match(fn, "cpp") || ext_match(fn, "s")) return "text/plain; charset=\"utf-8\"";
    if (ext_match(fn, "html") || ext_match(fn, "htm")) return "text/html; charset=\"utf-8\"";
    if (ext_match(fn, "jpg") || ext_match(fn, "jpeg")) return "image/jpeg";
    if (ext_match(fn, "png")) return "image/png";
    if (ext_match(fn, "gif")) return "image/gif";
    if (ext_match(fn, "pdf")) return "application/pdf";
    if (ext_match(fn, "zip")) return "application/zip";
    if (ext_match(fn, "doc") || ext_match(fn, "docx")) return "application/msword";
    if (ext_match(fn, "xls") || ext_match(fn, "xlsx")) return "application/vnd.ms-excel";
    if (ext_match(fn, "ppt") || ext_match(fn, "pptx")) return "application/vnd.ms-powerpoint";
    if (ext_match(fn, "md")) return "text/markdown";
    return "application/octet-stream";
}

static const char *bn(const char *path) {
    const char *last = path;
    for (const char *p = path; *p; p++)
        if (*p == '\\' || *p == '/') last = p + 1;
    return last;
}

/* ---------- libcurl read callback ---------- */
struct WriteThis {
    const char *readptr;
    size_t sizeleft;
};

static size_t read_callback(char *ptr, size_t size, size_t nmemb, void *userp) {
    struct WriteThis *wt = (struct WriteThis *)userp;
    size_t to_copy = size * nmemb;
    if (wt->sizeleft == 0) return 0;
    if (to_copy > wt->sizeleft) to_copy = wt->sizeleft;
    for (int i = 0; i < (int)to_copy; i++) ptr[i] = wt->readptr[i];
    wt->readptr += to_copy;
    wt->sizeleft -= to_copy;
    return to_copy;
}

/* ---------- libcurl debug callback ---------- */
static int debug_cb(CURL *h, curl_infotype type, char *data, size_t size, void *ctx) {
    (void)h; (void)ctx;
    const char *label;
    if (type == CURLINFO_TEXT)          label = "* ";
    else if (type == CURLINFO_HEADER_IN)   label = "< ";
    else if (type == CURLINFO_HEADER_OUT)  label = "> ";
    else if (type == CURLINFO_DATA_IN)  { print("<DATA "); pint((long long)size); print(" bytes>\n"); return 0; }
    else if (type == CURLINFO_DATA_OUT) { print(">DATA "); pint((long long)size); print(" bytes>\n"); return 0; }
    else return 0;

    print(label);
    int show = (int)size;
    if (show > 200) show = 200;
    for (int i = 0; i < show; i++) {
        unsigned char c = (unsigned char)data[i];
        if (c >= 32 && c < 127) pchar(c);
        else if (c == '\r') {}
        else if (c == '\n') pchar('\n');
        else pchar('.');
    }
    if (show < (int)size) { print("...("); pint((long long)size); print("bytes)"); }
    pchar('\n');
    return 0;
}

/* ---------- Recipient list builder ---------- */
static struct curl_slist *add_recipients(struct curl_slist *list, const char *addrs, int *fail) {
    if (!addrs || !*addrs) return list;
    const char *p = addrs;
    while (*p) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        const char *start = p;
        while (*p && *p != ',') p++;
        char addr[128];
        int ai = 0;
        const char *r = start;
        while (r < p && ai < 126) addr[ai++] = *r++;
        addr[ai] = '\0';
        while (ai > 0 && (addr[ai-1] == ' ' || addr[ai-1] == '\t')) { ai--; addr[ai] = '\0'; }
        if (ai > 0) {
            print("  -> "); print(addr); pchar('\n');
            list = curl_slist_append(list, addr);
            if (!list) { *fail = 1; return NULL; }
        }
        if (*p == ',') p++;
    }
    return list;
}

/* ---------- URL builder ---------- */
static void build_smtp_url(char *url, int url_len, const char *server, int port) {
    int pos = 0;
    const char *prefix = "smtp://";
    while (*prefix && pos < url_len - 1) url[pos++] = *prefix++;
    const char *s = server;
    while (*s && pos < url_len - 1) url[pos++] = *s++;
    url[pos++] = ':';
    if (port <= 0) port = 25;
    { char tmp[12]; int ti = 0; int pp = port;
      while (pp > 0) { tmp[ti++] = '0' + (pp % 10); pp /= 10; }
      for (int j = ti - 1; j >= 0 && pos < url_len - 1; j--) url[pos++] = tmp[j]; }
    url[pos] = '\0';
}

/* ===================================================================== */
/* MAIN                                                                */
/* ===================================================================== */
int _hx_main(int argc, char *argv[])
{
    print("[EMAIL] HelloX SMTP via libcurl\n");

    /* ---- Parse arguments (with compile-time defaults) ---- */
    const char *server   = (argc > 1) ? argv[1] : DEFAULT_SMTP_SERVER;
    int         port     = DEFAULT_SMTP_PORT;
    const char *username = (argc > 3) ? argv[3] : DEFAULT_SMTP_USER;
    const char *password = (argc > 4) ? argv[4] : DEFAULT_SMTP_PASS;
    const char *from     = (argc > 5) ? argv[5] : DEFAULT_MAIL_FROM;
    const char *to_all   = (argc > 6) ? argv[6] : DEFAULT_MAIL_TO;
    const char *cc_all   = (argc > 7) ? argv[7] : NULL;
    const char *subject  = (argc > 8) ? argv[8] : DEFAULT_MAIL_SUBJECT;
    const char *body_file = NULL;
    
    /* If no arguments at all, use default body file */
    if (argc <= 1) {
        body_file = DEFAULT_BODY_FILE;
    }

    if (argc > 2) {
        port = 0;
        const char *p = argv[2];
        while (*p) { port = port * 10 + (*p - '0'); p++; }
    }

    /* Parse attachments and -b bodyfile from arg 9 onward */
    int num_att = 0;
    const char *att_paths[MAX_ATTACHMENTS];
    if (argc > 9) {
        for (int i = 9; i < argc; i++) {
            if (argv[i][0] == '-' && argv[i][1] == 'b' && argv[i][2] == '\0') {
                if (i + 1 < argc) { body_file = argv[++i]; continue; }
            }
            if (num_att < MAX_ATTACHMENTS)
                att_paths[num_att++] = argv[i];
        }
    }

    if (!server || !username || !password || !from || !to_all) {
        print("Usage: EMAIL <srv> <port> <user> <pass> <from> <to[,to2]>\n"
              "                [cc1[,cc2]] [subject] [-b bodyfile] [att1 ...]\n");
        return 1;
    }

    if (!subject)
        subject = "Test from HelloX OS via libcurl";

    print("Server: "); print(server); pchar(':'); pint(port); pchar('\n');
    print("User: "); print(username); pchar('\n');
    print("From: "); print(from); pchar('\n');
    print("To: "); print(to_all); pchar('\n');
    if (cc_all) { print("Cc: "); print(cc_all); pchar('\n'); }
    print("Subject: "); print(subject); pchar('\n');
    if (body_file) { print("BodyFile: "); print(body_file); pchar('\n'); }
    print("Attachments: "); pint(num_att); pchar('\n');
    for (int i = 0; i < num_att; i++) { print("  ["); pint(i+1); print("] "); print(att_paths[i]); pchar('\n'); }

    /* ================================================================
     * Read attachments
     * ================================================================ */
    struct {
        unsigned char *data; int len;
        const char *name; const char *mime;
    } att[MAX_ATTACHMENTS];
    int att_count = 0;

    for (int i = 0; i < num_att; i++) {
        print("[READ] "); print(att_paths[i]); print("...\n");
        int flen = 0;
        unsigned char *fdata = read_file(att_paths[i], &flen);
        if (!fdata) { print("  [SKIP]\n"); continue; }
        att[att_count].data = fdata;
        att[att_count].len  = flen;
        att[att_count].name = bn(att_paths[i]);
        att[att_count].mime = mime_type(att_paths[i]);
        att_count++;
        print("  [OK] "); pint(flen); print(" bytes, "); print(att[att_count-1].mime); pchar('\n');
    }

    /* ================================================================
     * Read body text from file (if -b specified)
     * ================================================================ */
    char *body_from_file = NULL;
    int body_file_len = 0;
    if (body_file) {
        print("[READ] Body from: "); print(body_file); print("...\n");
        body_from_file = (char*)read_file(body_file, &body_file_len);
        if (body_from_file) {
            print("  [OK] "); pint(body_file_len); print(" bytes\n");
        } else {
            print("  [SKIP] Falling back to default body\n");
        }
    }

    /* ================================================================
     * Build MIME payload
     * ================================================================ */
    char date_str[64];
    build_date(date_str, sizeof(date_str));
    char msgid[96];
    build_msgid(msgid, sizeof(msgid));
    char boundary[48];
    make_boundary(boundary, sizeof(boundary));
    int has_att = (att_count > 0);

    DynBuf pl;
    if (db_init(&pl, 16384) < 0) { print("FAIL: OOM\n"); goto cleanup; }

    /* Headers */
    db_puts(&pl, "Date: "); db_puts(&pl, date_str); db_puts(&pl, "\r\n");
    db_puts(&pl, "Message-ID: "); db_puts(&pl, msgid); db_puts(&pl, "\r\n");
    db_puts(&pl, "MIME-Version: 1.0\r\n");
    if (has_att) {
        db_puts(&pl, "Content-Type: multipart/mixed; boundary=\"");
        db_puts(&pl, boundary); db_puts(&pl, "\"\r\n");
    } else {
        db_puts(&pl, "Content-Type: text/plain; charset=\"utf-8\"\r\n");
        db_puts(&pl, "Content-Transfer-Encoding: base64\r\n");
    }
    db_puts(&pl, "To: "); db_puts(&pl, to_all); db_puts(&pl, "\r\n");
    if (cc_all) { db_puts(&pl, "Cc: "); db_puts(&pl, cc_all); db_puts(&pl, "\r\n"); }
    db_puts(&pl, "From: \"HelloX OS\" <"); db_puts(&pl, from); db_puts(&pl, ">\r\n");
    db_puts(&pl, "Subject: "); db_puts(&pl, subject); db_puts(&pl, "\r\n");

    /* End of headers */
    db_puts(&pl, "\r\n");

    /* Body text — use file content if provided via -b, else default */
    const char *body_text;
    int body_len;
    if (body_from_file) {
        body_text = body_from_file;
        body_len = body_file_len;
    } else {
        body_text =
            "Dear Colleagues,\r\n"
            "\r\n"
            "This is a test email sent from HelloX OS via libcurl.\r\n"
            "\r\n"
            "libcurl 8.12.0 successfully ported to HelloX.\r\n"
            "SMTP protocol verified with MIME attachment support.\r\n"
            "\r\n"
            "Best Regards,\r\n"
            "HelloX OS";
        body_len = 0;
        { const char *bp = body_text; while (*bp) { body_len++; bp++; } }
    }

    if (has_att) {
        write_boundary(&pl, boundary, 0);
        db_puts(&pl, "Content-Type: text/plain; charset=\"utf-8\"\r\n");
        db_puts(&pl, "Content-Transfer-Encoding: base64\r\n\r\n");
        db_append_b64(&pl, (const unsigned char*)body_text, body_len);
        for (int a = 0; a < att_count; a++) {
            write_boundary(&pl, boundary, 0);
            db_puts(&pl, "Content-Type: "); db_puts(&pl, att[a].mime); db_puts(&pl, "\r\n");
            db_puts(&pl, "Content-Disposition: attachment; filename=\"");
            db_puts(&pl, att[a].name); db_puts(&pl, "\"\r\n");
            db_puts(&pl, "Content-Transfer-Encoding: base64\r\n\r\n");
            db_append_b64(&pl, att[a].data, att[a].len);
        }
        write_boundary(&pl, boundary, 1);
    } else {
        db_append_b64(&pl, (const unsigned char*)body_text, body_len);
    }

    print("Payload: "); pint(pl.len); print(" bytes\n");

    /* ================================================================
     * libcurl SMTP send
     * ================================================================ */
    char url[128];
    build_smtp_url(url, sizeof(url), server, port);
    print("URL: "); print(url); pchar('\n');

    struct WriteThis wt;
    wt.readptr = pl.data;
    wt.sizeleft = pl.len;

    print("curl_easy_init()...\n");
    CURL *curl = curl_easy_init();
    if (!curl) {
        print("FAIL: curl_easy_init\n");
        db_free(&pl);
        for (int i = 0; i < att_count; i++) free(att[i].data);
        return 1;
    }
    print("OK\n");

    print("Building recipients list...\n");
    struct curl_slist *recipients = NULL;
    int fail = 0;
    recipients = add_recipients(recipients, to_all, &fail);
    if (!fail && cc_all) recipients = add_recipients(recipients, cc_all, &fail);
    if (fail || !recipients) {
        print("FAIL: no recipients\n");
        curl_easy_cleanup(curl);
        db_free(&pl);
        for (int i = 0; i < att_count; i++) free(att[i].data);
        return 1;
    }

    print("Configuring curl...\n");
    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_MAIL_FROM, from);
    curl_easy_setopt(curl, CURLOPT_MAIL_RCPT, recipients);
    curl_easy_setopt(curl, CURLOPT_USERNAME, username);
    curl_easy_setopt(curl, CURLOPT_PASSWORD, password);
    curl_easy_setopt(curl, CURLOPT_USE_SSL, (long)CURLUSESSL_NONE);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
    /* IMPORTANT: Do NOT use SASL_IR — 163.com rejects AUTH with initial response */
    curl_easy_setopt(curl, CURLOPT_SASL_IR, 0L);
    curl_easy_setopt(curl, CURLOPT_READFUNCTION, read_callback);
    curl_easy_setopt(curl, CURLOPT_READDATA, &wt);
    curl_easy_setopt(curl, CURLOPT_UPLOAD, 1L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 60L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
    curl_easy_setopt(curl, CURLOPT_VERBOSE, 1L);
    curl_easy_setopt(curl, CURLOPT_DEBUGFUNCTION, debug_cb);

    print("\n--- curl_easy_perform (SMTP send) ---\n");
    print("[BEFORE]\n");
    CURLcode res = curl_easy_perform(curl);
    print("\n[AFTER] res="); pint((int)res); print(" = ");
    const char *errmsg = curl_easy_strerror(res);
    if (errmsg) { while(*errmsg) { pchar(*errmsg); errmsg++; } }
    print("\n--- perform END ---\n");

cleanup:
    db_free(&pl);
    for (int i = 0; i < att_count; i++) free(att[i].data);
    if (body_from_file) free(body_from_file);

    print("[EMAIL] Done\n");
    return (res == CURLE_OK) ? 0 : 1;
}
