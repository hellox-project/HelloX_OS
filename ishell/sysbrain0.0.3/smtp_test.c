/* smtp_test.c — SMTP email sender with DNS resolution for HelloX
 *
 * Features:
 * - DNS resolution (UDP query to DNS server)
 * - SMTP AUTH LOGIN support (username/password)
 * - Full EHLO/MAIL/RCPT/DATA/QUIT conversation
 *
 * Compile: clang -m32 -ffreestanding ... -DLWIP_POSIX_SOCKETS_IO_NAMES=1
 */

#include "hellox.h"
#include "string.h"
#include "sockets.h"

/* POSIX socket I/O names (close, read, write) */
#ifndef LWIP_POSIX_SOCKETS_IO_NAMES
#define close(s)       lwip_close(s)
#define read(a,b,c)    lwip_read(a,b,c)
#define write(a,b,c)   lwip_write(a,b,c)
#endif

#define BUFSZ 2048

/* ============================
 * Console I/O via syscall
 * ============================ */
static void print(const char *s) {
    while (*s) PrintChar(*s++);
}
static void print_int(int v) {
    char buf[16];
    int i = 0, neg = 0;
    if (v < 0) { neg = 1; v = -v; }
    if (v == 0) { PrintChar('0'); return; }
    while (v && i < 14) { buf[i++] = '0' + v % 10; v /= 10; }
    if (neg) buf[i++] = '-';
    while (i > 0) PrintChar(buf[--i]);
}
static void fail(int fd, const char *msg) {
    print("[FAIL] "); print(msg); PrintChar('\n');
    if (fd >= 0) close(fd);
    while (1);
}

/* ============================
 * Simple DNS resolver (UDP)
 * ============================ */

/* Build a DNS query for a hostname */
static int dns_build_query(const char *hostname, unsigned char *buf, int bufsz) {
    if (bufsz < 512) return -1;
    
    /* DNS header: 12 bytes */
    /* ID */
    buf[0] = 0x12; buf[1] = 0x34;
    /* Flags: standard query, recursion desired */
    buf[2] = 0x01; buf[3] = 0x00;
    /* QDCOUNT: 1 question */
    buf[4] = 0x00; buf[5] = 0x01;
    /* ANCOUNT = NSCOUNT = ARCOUNT = 0 */
    buf[6] = 0; buf[7] = 0;
    buf[8] = 0; buf[9] = 0;
    buf[10] = 0; buf[11] = 0;
    
    int pos = 12;
    
    /* Encode hostname as DNS labels */
    const char *p = hostname;
    while (*p) {
        const char *dot = p;
        while (*dot && *dot != '.') dot++;
        int label_len = dot - p;
        if (label_len > 63) return -1;
        buf[pos++] = label_len & 0x3F;
        for (int i = 0; i < label_len; i++)
            buf[pos++] = (unsigned char)p[i];
        p = *dot ? dot + 1 : dot;
    }
    buf[pos++] = 0; /* root label */
    
    /* QTYPE: A (1) */
    buf[pos++] = 0x00; buf[pos++] = 0x01;
    /* QCLASS: IN (1) */
    buf[pos++] = 0x00; buf[pos++] = 0x01;
    
    return pos;
}

/* Parse DNS response, extract first A record. Returns IPv4 in network byte order, or 0. */
static unsigned long dns_parse_response(const unsigned char *buf, int len) {
    if (len < 12) return 0;
    
    /* Check response flags - QR=1, RCODE=0 */
    if ((buf[2] & 0x80) == 0) return 0;
    if ((buf[3] & 0x0F) != 0) return 0;
    
    int qdcount = (buf[4] << 8) | buf[5];
    int ancount = (buf[6] << 8) | buf[7];
    
    if (ancount < 1) return 0;
    
    /* Skip questions */
    int pos = 12;
    for (int q = 0; q < qdcount; q++) {
        /* Skip labels */
        while (pos < len) {
            if (buf[pos] == 0) { pos++; break; }
            if ((buf[pos] & 0xC0) == 0xC0) { pos += 2; break; }
            pos += buf[pos] + 1;
        }
        /* Skip QTYPE and QCLASS */
        pos += 4;
    }
    
    /* Read answers */
    for (int a = 0; a < ancount; a++) {
        /* Skip answer name */
        while (pos < len) {
            if (buf[pos] == 0) { pos++; break; }
            if ((buf[pos] & 0xC0) == 0xC0) { pos += 2; break; }
            pos += buf[pos] + 1;
        }
        if (pos + 10 > len) return 0;
        
        int type = (buf[pos] << 8) | buf[pos+1];
        int klass = (buf[pos+2] << 8) | buf[pos+3];
        unsigned long ttl = ((unsigned long)buf[pos+4] << 24) |
                            ((unsigned long)buf[pos+5] << 16) |
                            ((unsigned long)buf[pos+6] << 8) |
                             buf[pos+7];
        int rdlength = (buf[pos+8] << 8) | buf[pos+9];
        pos += 10;
        
        (void)klass; (void)ttl;
        
        if (type == 1 && rdlength == 4 && pos + 4 <= len) {
            unsigned long addr = ((unsigned long)buf[pos] << 24) |
                                 ((unsigned long)buf[pos+1] << 16) |
                                 ((unsigned long)buf[pos+2] << 8) |
                                  buf[pos+3];
            return addr;
        }
        pos += rdlength;
    }
    return 0;
}

/* Resolve hostname via DNS. Returns 0 on failure. */
static unsigned long dns_resolve(const char *hostname, const char *dns_server) {
    unsigned char query[512];
    unsigned char response[512];
    int qlen = dns_build_query(hostname, query, sizeof(query));
    if (qlen < 0) return 0;
    
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return 0;
    
    /* Parse DNS server IP manually */
    unsigned long dns_ip = 0;
    {
        unsigned char segs[4] = {0,0,0,0};
        int idx = 0;
        const char *p = dns_server;
        while (*p && idx < 4) {
            unsigned char v = 0;
            while (*p >= '0' && *p <= '9') {
                v = v * 10 + (*p - '0');
                p++;
            }
            segs[idx++] = v;
            if (*p == '.') p++;
        }
        if (idx == 4)
            dns_ip = ((unsigned long)segs[0] << 24) |
                     ((unsigned long)segs[1] << 16) |
                     ((unsigned long)segs[2] << 8) |
                      segs[3];
        else {
            close(fd);
            return 0;
        }
    }
    
    struct sockaddr_in addr;
    addr.sin_family = AF_INET;
    addr.sin_port = 0x3500; /* port 53 in network byte order */
    addr.sin_addr.s_addr = dns_ip;
    
    /* Send DNS query */
    if (sendto(fd, (const char*)query, qlen, 0,
               (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        close(fd);
        return 0;
    }
    
    /* Receive response */
    struct sockaddr_in from;
    socklen_t fromlen = sizeof(from);
    int rlen = recvfrom(fd, (char*)response, sizeof(response), 0,
                        (struct sockaddr*)&from, &fromlen);
    close(fd);
    
    if (rlen < 12) return 0;
    
    return dns_parse_response(response, rlen);
}

/* ============================
 * SMTP helper functions
 * ============================ */

/* Receive SMTP response line */
static int smtp_recv(int fd, char *buf, int bufsz) {
    int pos = 0;
    while (pos < bufsz - 1) {
        char c;
        int n = recv(fd, &c, 1, 0);
        if (n <= 0) break;
        if (c == '\n') break;
        if (c != '\r') buf[pos++] = c;
    }
    buf[pos] = 0;
    return pos;
}

/* Extract 3-digit SMTP response code */
static int res_code(const char *buf) {
    if (buf[0] < '0' || buf[0] > '9') return -1;
    return (buf[0]-'0')*100 + (buf[1]-'0')*10 + (buf[2]-'0');
}

/* Send raw string */
static void sock_send(int fd, const char *s) {
    int len = 0;
    while (s[len]) len++;
    send(fd, s, len, 0);
}

/* Print hex byte */
static void prhex(unsigned char v) {
    const char *hex = "0123456789ABCDEF";
    PrintChar(hex[(v >> 4) & 0xF]);
    PrintChar(hex[v & 0xF]);
}

/* Base64 encode (for SMTP AUTH LOGIN) */
static void base64_encode(const unsigned char *in, int inlen, char *out, int outsz) {
    static const char b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    int opos = 0;
    for (int i = 0; i < inlen && opos + 4 < outsz; i += 3) {
        int remaining = inlen - i;
        unsigned int triple = ((unsigned int)in[i]) << 16;
        if (remaining > 1) triple |= ((unsigned int)in[i+1]) << 8;
        if (remaining > 2) triple |= in[i+2];
        
        out[opos++] = b64[(triple >> 18) & 0x3F];
        out[opos++] = b64[(triple >> 12) & 0x3F];
        
        if (remaining > 1)
            out[opos++] = b64[(triple >> 6) & 0x3F];
        else
            out[opos++] = '=';
        
        if (remaining > 2)
            out[opos++] = b64[triple & 0x3F];
        else
            out[opos++] = '=';
    }
    out[opos] = 0;
}

/* ============================
 * Main: SMTP send
 * ============================ */

int _hx_main(int argc, char *argv[])
{
    int fd = -1, code;
    char buf[BUFSZ];
    
    print("[SMTP] HelloX SMTP Client\n");
    
    /* Default parameters */
    const char *smtp_host  = "smtp.163.com";
    const char *smtp_ip_str = "220.181.12.14";  /* smtp.163.com IP (for test, skip DNS) */
    const char *dns_server = "8.8.8.8";
    int port = 25;
    const char *username = "";
    const char *password = "";
    const char *from = "sender@example.com";
    const char *to = "recipient@example.com";
    const char *subject = "Test from HelloX OS";
    const char *body = "This is a test email sent from HelloX OS via SMTP.";
    
    /* Parse arguments:
     * smtp_test.exe [smtp_host] [port] [dns_server] [ip_fallback] [user] [pwd] [to]
     */
    if (argc > 1) smtp_host = argv[1];
    if (argc > 2) {
        port = 0;
        const char *p = argv[2];
        while (*p) { port = port * 10 + (*p - '0'); p++; }
    }
    if (argc > 3) dns_server = argv[3];
    if (argc > 4) smtp_ip_str = argv[4];  /* fallback IP */
    if (argc > 5) username = argv[5];
    if (argc > 6) password = argv[6];
    if (argc > 7) to = argv[7];
    
    print("Host: "); print(smtp_host); PrintChar(':');
    print_int(port); PrintChar('\n');
    print("User: "); print(username); PrintChar('\n');
    print("From: "); print(from); PrintChar('\n');
    print("To: "); print(to); PrintChar('\n');
    
    /* === DNS resolution (try first, fallback to hardcoded IP) === */
    print("[DNS] Resolving "); print(smtp_host); print("...\n");
    unsigned long ip = 0;
    
    /* Try DNS query */
    ip = dns_resolve(smtp_host, dns_server);
    
    /* If DNS failed, use hardcoded IP */
    if (ip == 0) {
        print("[DNS] DNS failed, using hardcoded IP: ");
        print(smtp_ip_str); PrintChar('\n');
        /* Parse IP */
        unsigned char segs[4] = {0,0,0,0};
        int idx = 0;
        const char *p = smtp_ip_str;
        while (*p && idx < 4) {
            unsigned char v = 0;
            while (*p >= '0' && *p <= '9') { v = v * 10 + (*p - '0'); p++; }
            segs[idx++] = v;
            if (*p == '.') p++;
        }
        if (idx == 4)
            ip = ((unsigned long)segs[0] << 24) | ((unsigned long)segs[1] << 16) |
                 ((unsigned long)segs[2] << 8) | segs[3];
    }
    
    if (ip == 0) {
        print("[FAIL] Cannot resolve SMTP server\n");
        while (1);
    }
    
    print("[DNS] IP: ");
    prhex((ip >> 24) & 0xFF); PrintChar('.');
    prhex((ip >> 16) & 0xFF); PrintChar('.');
    prhex((ip >> 8) & 0xFF); PrintChar('.');
    prhex(ip & 0xFF); PrintChar('\n');
    
    /* === TCP connect === */
    fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) fail(-1, "socket() failed");
    
    struct sockaddr_in addr;
    addr.sin_family = AF_INET;
    addr.sin_port = ((port & 0xFF) << 8) | ((port >> 8) & 0xFF); /* network byte order */
    addr.sin_addr.s_addr = ip;
    
    print("[SMTP] Connecting...\n");
    if (connect(fd, (struct sockaddr*)&addr, sizeof(addr)) < 0)
        fail(fd, "connect() failed");
    print("[SMTP] Connected!\n");
    
    /* === SMTP conversation === */
    /* Banner */
    smtp_recv(fd, buf, BUFSZ);
    print("[S] "); print(buf); PrintChar('\n');
    code = res_code(buf);
    if (code != 220) fail(fd, "Expected 220 greeting");
    
    /* EHLO */
    sock_send(fd, "EHLO HelloX\r\n");
    print("[C] EHLO HelloX\n");
    smtp_recv(fd, buf, BUFSZ);
    print("[S] "); print(buf); PrintChar('\n');
    code = res_code(buf);
    if (code != 250) {
        /* Try HELO */
        sock_send(fd, "HELO HelloX\r\n");
        print("[C] HELO HelloX\n");
        smtp_recv(fd, buf, BUFSZ);
        print("[S] "); print(buf); PrintChar('\n');
        code = res_code(buf);
        if (code != 250) fail(fd, "EHLO/HELO failed");
    }
    
    /* AUTH LOGIN if credentials provided */
    if (*username && *password) {
        sock_send(fd, "AUTH LOGIN\r\n");
        print("[C] AUTH LOGIN\n");
        smtp_recv(fd, buf, BUFSZ);
        print("[S] "); print(buf); PrintChar('\n');
        code = res_code(buf);
        if (code == 334) {
            /* Send base64-encoded username */
            int ulen = 0;
            while (username[ulen]) ulen++;
            char b64buf[256];
            base64_encode((const unsigned char*)username, ulen, b64buf, sizeof(b64buf));
            sock_send(fd, b64buf);
            sock_send(fd, "\r\n");
            print("[C] <username>\n");
            smtp_recv(fd, buf, BUFSZ);
            print("[S] "); print(buf); PrintChar('\n');
            code = res_code(buf);
            
            if (code == 334) {
                /* Send password */
                int plen = 0;
                while (password[plen]) plen++;
                base64_encode((const unsigned char*)password, plen, b64buf, sizeof(b64buf));
                sock_send(fd, b64buf);
                sock_send(fd, "\r\n");
                print("[C] <password>\n");
                smtp_recv(fd, buf, BUFSZ);
                print("[S] "); print(buf); PrintChar('\n');
                code = res_code(buf);
                if (code != 235) {
                    print("[FAIL] AUTH failed\n");
                }
            }
        } else {
            print("[INFO] AUTH not supported, try anyway...\n");
        }
    }
    
    /* MAIL FROM */
    sock_send(fd, "MAIL FROM:<"); sock_send(fd, from); sock_send(fd, ">\r\n");
    print("[C] MAIL FROM:<"); print(from); print(">\n");
    smtp_recv(fd, buf, BUFSZ);
    print("[S] "); print(buf); PrintChar('\n');
    code = res_code(buf);
    if (code != 250) fail(fd, "MAIL FROM failed");
    
    /* RCPT TO */
    sock_send(fd, "RCPT TO:<"); sock_send(fd, to); sock_send(fd, ">\r\n");
    print("[C] RCPT TO:<"); print(to); print(">\n");
    smtp_recv(fd, buf, BUFSZ);
    print("[S] "); print(buf); PrintChar('\n');
    code = res_code(buf);
    if (code != 250 && code != 251) fail(fd, "RCPT TO failed");
    
    /* DATA */
    sock_send(fd, "DATA\r\n");
    print("[C] DATA\n");
    smtp_recv(fd, buf, BUFSZ);
    print("[S] "); print(buf); PrintChar('\n');
    code = res_code(buf);
    if (code != 354) fail(fd, "DATA command failed");
    
    /* Send headers + body */
    sock_send(fd, "From: "); sock_send(fd, from); sock_send(fd, "\r\n");
    sock_send(fd, "To: "); sock_send(fd, to); sock_send(fd, "\r\n");
    sock_send(fd, "Subject: "); sock_send(fd, subject); sock_send(fd, "\r\n");
    sock_send(fd, "X-Mailer: HelloX SMTP Client v0.1\r\n");
    sock_send(fd, "MIME-Version: 1.0\r\n");
    sock_send(fd, "Content-Type: text/plain; charset=UTF-8\r\n");
    sock_send(fd, "Content-Transfer-Encoding: 7bit\r\n");
    sock_send(fd, "\r\n");
    sock_send(fd, body); sock_send(fd, "\r\n");
    
    /* End DATA with . */
    sock_send(fd, ".\r\n");
    print("[C] .\n");
    smtp_recv(fd, buf, BUFSZ);
    print("[S] "); print(buf); PrintChar('\n');
    code = res_code(buf);
    if (code == 250) {
        print("[SUCCESS] Email sent!\n");
    } else {
        print("[WARN] Unexpected code: ");
        print_int(code); PrintChar('\n');
    }
    
    /* QUIT */
    sock_send(fd, "QUIT\r\n");
    print("[C] QUIT\n");
    smtp_recv(fd, buf, BUFSZ);
    print("[S] "); print(buf); PrintChar('\n');
    
    close(fd);
    print("[SMTP] Done.\n");
    return 0;
}
