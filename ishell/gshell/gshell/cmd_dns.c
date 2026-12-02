// cmd_dns.c - DNS lookup (nslookup) for HelloX Graphic Shell
// Raw DNS query via UDP. Supports forward (A) and reverse (PTR) lookups.
// Debug: set CMD_NSLOOKUP_DEBUG to print per-step diagnostics.

#include "cmd.h"
#include <string.h>
#include "../sockets/sockets.h"
#include "../sockets/ip_addr.h"
#include "../sockets/hx_inet.h"

#define DNS_PORT          53
#define DNS_TIMEOUT_MS    3000
#define DNS_BUF_SIZE      512
#define DNS_TID           0x1234

// Enable debug: define to 1 for verbose output
#define CMD_NSLOOKUP_DEBUG  0

// Debug print macro (only prints when debug enabled)
#if CMD_NSLOOKUP_DEBUG
#define DBG_PRINTF CMD_PRINTF
#else
#define DBG_PRINTF(...) ((void)0)
#endif

static const char* g_dns_servers[] = {
    "114.114.114.114",
    "8.8.8.8",
    NULL
};

// ---- DNS protocol helpers (network byte order) ----

// Pack a domain name (e.g. "www.example.com") into DNS label format.
static int dns_pack_name(unsigned char* buf, const char* name) {
    int written = 0;
    while (*name) {
        const char* dot = name;
        while (*dot && *dot != '.') dot++;
        int len = (int)(dot - name);
        if (len > 63) len = 63;
        buf[written++] = (unsigned char)len;
        int i;
        for (i = 0; i < len; i++)
            buf[written++] = (unsigned char)name[i];
        name = (*dot == '.') ? dot + 1 : dot;
    }
    buf[written++] = 0;
    return written;
}

// Parse a DNS name from response packet, starting at offset.
static int dns_parse_name(const unsigned char* pkt, int pkt_len, int offset,
                          char* buf_out, int out_len) {
    int out_pos = 0;
    int first = 1;
    while (offset < pkt_len) {
        unsigned char b = pkt[offset];
        if (b == 0) {
            offset++;
            break;
        }
        if ((b & 0xC0) == 0xC0) {
            if (offset + 1 >= pkt_len) break;
            int ptr = ((b & 0x3F) << 8) | pkt[offset + 1];
            offset += 2;
            // Recursively resolve pointer
            if (buf_out)
                dns_parse_name(pkt, pkt_len, ptr, buf_out + out_pos, out_len - out_pos);
            break;
        }
        int len = b;
        offset++;
        if (offset + len > pkt_len) break;
        if (buf_out) {
            if (!first && out_pos < out_len - 1) buf_out[out_pos++] = '.';
            int i;
            for (i = 0; i < len && out_pos < out_len - 1; i++)
                buf_out[out_pos++] = (char)pkt[offset + i];
        }
        offset += len;
        first = 0;
    }
    if (buf_out) buf_out[out_pos] = '\0';
    return offset;
}

// Build a DNS query packet.
static int dns_build_query(unsigned char* buf, int buf_len,
                           const char* qname, int is_ptr) {
    if (buf_len < 12 + (int)strlen(qname) + 2 + 4 + 2) return -1;
    int p = 0;

    // Header
    buf[p++] = (unsigned char)(DNS_TID >> 8);
    buf[p++] = (unsigned char)(DNS_TID & 0xFF);
    buf[p++] = 0x01;  // flags high: standard query, recursion desired
    buf[p++] = 0x00;  // flags low
    buf[p++] = 0x00; buf[p++] = 0x01;  // QDCOUNT = 1
    buf[p++] = 0x00; buf[p++] = 0x00;  // ANCOUNT = 0
    buf[p++] = 0x00; buf[p++] = 0x00;  // NSCOUNT = 0
    buf[p++] = 0x00; buf[p++] = 0x00;  // ARCOUNT = 0

    // Question: QNAME
    int nlen = dns_pack_name(buf + p, qname);
    if (nlen <= 0 || p + nlen + 4 > buf_len) return -1;
    p += nlen;

    // QTYPE: A (1) or PTR (12)
    unsigned short qtype = is_ptr ? 12 : 1;
    buf[p++] = (unsigned char)(qtype >> 8);
    buf[p++] = (unsigned char)(qtype & 0xFF);
    buf[p++] = 0x00; buf[p++] = 0x01;  // QCLASS: IN

    return p;
}

// Try to resolve by sending raw DNS query to a server.
static int dns_resolve(const char* server_ip, const char* qname, int is_ptr,
                       char* result, int result_len) {
    unsigned char qbuf[DNS_BUF_SIZE];
    unsigned char rbuf[DNS_BUF_SIZE];
    int sock;
    struct sockaddr_in addr;
    int qlen, n;

    DBG_PRINTF("  resolving through %s...\n", server_ip);
    DBG_PRINTF("  query name: %s (ptr=%d)\n", qname, is_ptr);

    // Build query
    qlen = dns_build_query(qbuf, sizeof(qbuf), qname, is_ptr);
    if (qlen <= 0) {
        DBG_PRINTF("  FAIL: dns_build_query returned %d\n", qlen);
        return -1;
    }
    DBG_PRINTF("  query packet: %d bytes\n", qlen);

    // Create UDP socket
    sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0) {
        DBG_PRINTF("  FAIL: socket() returned %d\n", sock);
        return -1;
    }
    DBG_PRINTF("  socket=%d\n", sock);

    // Set up server address
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(DNS_PORT);

    // Convert server IP
    {
        struct ip_addr ipa;
        if (ipaddr_aton(server_ip, &ipa) == 0) {
            DBG_PRINTF("  FAIL: ipaddr_aton(%s) returned 0\n", server_ip);
            closesocket(sock);
            return -1;
        }
        /* ipaddr_aton returns network byte order, no htonl needed */
        addr.sin_addr.s_addr = ipa.addr;
        DBG_PRINTF("  server IP binary: 0x%08lX\n", (unsigned long)addr.sin_addr.s_addr);
    }

    // Send DNS query
    // lwIP sendto wrapper: lwip_sendto(s, data, size, flags, to, tolen)
    n = sendto(sock, (const char*)qbuf, qlen, 0,
               (struct sockaddr*)&addr, sizeof(addr));
    DBG_PRINTF("  sendto returned: %d\n", n);
    if (n < qlen) {
        DBG_PRINTF("  FAIL: sendto sent only %d of %d bytes\n", n, qlen);
        closesocket(sock);
        return -1;
    }

    // Wait for response with timeout via select()
    {
        fd_set readfds;
        struct timeval tv;
        FD_ZERO(&readfds);
        FD_SET(sock, &readfds);
        tv.tv_sec = DNS_TIMEOUT_MS / 1000;
        tv.tv_usec = (DNS_TIMEOUT_MS % 1000) * 1000;

        DBG_PRINTF("  select() timeout: %ld.%06lds\n",
                   (long)tv.tv_sec, (long)tv.tv_usec);
        n = select(sock + 1, &readfds, NULL, NULL, &tv);
        DBG_PRINTF("  select() returned: %d\n", n);
        if (n <= 0) {
            if (n == 0)
                DBG_PRINTF("  FAIL: select timed out\n");
            else
                DBG_PRINTF("  FAIL: select error\n");
            closesocket(sock);
            return -1;
        }
        DBG_PRINTF("  data ready to read\n");
    }

    // Receive response
    {
        struct sockaddr_in from;
        socklen_t from_len = sizeof(from);
        n = recvfrom(sock, (char*)rbuf, sizeof(rbuf), 0,
                     (struct sockaddr*)&from, &from_len);
        DBG_PRINTF("  recvfrom returned: %d bytes\n", n);
        if (n < 12) {
            DBG_PRINTF("  FAIL: response too small (%d bytes)\n", n);
            closesocket(sock);
            return -1;
        }
    }
    closesocket(sock);

    // Parse response header
    int resp_id = (rbuf[0] << 8) | rbuf[1];
    int resp_flags = (rbuf[2] << 8) | rbuf[3];
    int qdcount = (rbuf[4] << 8) | rbuf[5];
    int ancount = (rbuf[6] << 8) | rbuf[7];
    int rcode = rbuf[3] & 0x0F;

    DBG_PRINTF("  response: id=0x%04X flags=0x%04X "
               "qd=%d an=%d rcode=%d\n",
               resp_id, resp_flags, qdcount, ancount, rcode);

    // Validate
    if (resp_id != DNS_TID) {
        DBG_PRINTF("  FAIL: TID mismatch (expected 0x%04X, got 0x%04X)\n",
                   DNS_TID, resp_id);
        return -1;
    }
    if (!(resp_flags & 0x8000)) {
        DBG_PRINTF("  FAIL: not a response (QR bit not set)\n");
        return -1;
    }
    if (rcode != 0) {
        DBG_PRINTF("  FAIL: server returned error (RCODE=%d)\n", rcode);
        return -1;
    }
    if (ancount == 0) {
        DBG_PRINTF("  FAIL: no answer records\n");
        return -1;
    }

    // Skip header (12 bytes)
    int offset = 12;

    // Skip question section
    int qi;
    for (qi = 0; qi < qdcount && offset < n; qi++) {
        offset = dns_parse_name(rbuf, n, offset, NULL, 0);
        DBG_PRINTF("  skip question, offset now %d\n", offset);
        if (offset + 4 > n) {
            DBG_PRINTF("  FAIL: question overflow\n");
            return -1;
        }
        offset += 4;  // skip QTYPE + QCLASS
    }

    // Parse answer section
    for (qi = 0; qi < ancount && offset < n; qi++) {
        offset = dns_parse_name(rbuf, n, offset, NULL, 0);
        DBG_PRINTF("  answer[%d] starts at offset %d\n", qi, offset);
        if (offset + 10 > n) {
            DBG_PRINTF("  FAIL: answer header overflow\n");
            return -1;
        }

        unsigned short type  = (rbuf[offset] << 8) | rbuf[offset + 1];
        unsigned short cls   = (rbuf[offset+2] << 8) | rbuf[offset+3];
        unsigned long  ttl   = ((unsigned long)rbuf[offset+4] << 24) |
                               ((unsigned long)rbuf[offset+5] << 16) |
                               (rbuf[offset+6] << 8) | rbuf[offset+7];
        unsigned short rdlen = (rbuf[offset+8] << 8) | rbuf[offset+9];
        offset += 10;

        DBG_PRINTF("    type=%d class=%d ttl=%lu rdlen=%d\n",
                   type, cls, ttl, (unsigned long)rdlen);

        if (offset + rdlen > n) {
            DBG_PRINTF("  FAIL: rdata overflow (rdlen=%d, offset=%d, total=%d)\n",
                       rdlen, offset, n);
            return -1;
        }

        if (type == 1 && rdlen == 4) {
            // A record
            unsigned char a = rbuf[offset];
            unsigned char b = rbuf[offset + 1];
            unsigned char c = rbuf[offset + 2];
            unsigned char d = rbuf[offset + 3];
            cmd_sprintf(result, "%d.%d.%d.%d", a, b, c, d);
            DBG_PRINTF("    A record: %s\n", result);
            return 0;
        } else if (type == 12) {
            // PTR record
            dns_parse_name(rbuf, n, offset, result, result_len);
            DBG_PRINTF("    PTR record: %s\n", result);
            return 0;
        }
        offset += rdlen;
    }

    DBG_PRINTF("  FAIL: no matching A/PTR record found\n");
    return -1;
}

// ---- nslookup command ----
int cmd_nslookup(int argc, char* argv[]) {
    char qname[256];
    char result[256];
    int is_ptr = 0;
    int i;

    if (argc < 2) {
        term_puts("Usage: nslookup <hostname>\n");
        term_puts("       nslookup <IP-address>\n");
        return -1;
    }

    const char* query = argv[1];

    // Detect if argument is an IP address (digits and dots only)
    is_ptr = 1;
    for (const char* p = query; *p; p++) {
        if ((*p >= '0' && *p <= '9') || *p == '.') continue;
        is_ptr = 0;
        break;
    }

    if (is_ptr) {
        // Reverse lookup: "8.8.8.8" -> "8.8.8.8.in-addr.arpa" (with reversed octets)
        unsigned int octets[4];
        int parsed = 0;
        const char* p = query;
        while (*p && parsed < 4) {
            unsigned int val = 0;
            while (*p >= '0' && *p <= '9') {
                val = val * 10 + (*p - '0');
                p++;
            }
            octets[parsed++] = val;
            if (*p == '.') p++;
            else break;
        }
        if (parsed != 4) {
            term_puts("nslookup: invalid IP address\n");
            return -1;
        }
        // Build PTR name: d.c.b.a.in-addr.arpa
        cmd_sprintf(qname, "%d.%d.%d.%d.in-addr.arpa",
                    octets[3], octets[2], octets[1], octets[0]);
    } else {
        // Forward lookup: use domain name directly
        int j;
        for (j = 0; query[j] && j < (int)sizeof(qname) - 1; j++)
            qname[j] = query[j];
        qname[j] = '\0';
    }

    // Try each DNS server
    for (i = 0; g_dns_servers[i]; i++) {
        if (dns_resolve(g_dns_servers[i], qname, is_ptr, result, sizeof(result)) == 0) {
            CMD_PRINTF("  Server: %s\n", g_dns_servers[i]);
            if (is_ptr)
                CMD_PRINTF("  %s => %s\n", query, result);
            else
                CMD_PRINTF("  %s => %s\n", query, result);
            return 0;
        }
    }

    term_puts("nslookup: query failed (no response from DNS servers)\n");
    return -1;
}
