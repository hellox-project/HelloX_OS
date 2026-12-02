// cmd_ping.c - ICMP ping via raw socket
// Uses SOCK_RAW + IPPROTO_ICMP (protocol 1).

#include "cmd.h"
#include "render.h"
#include "window.h"
#include "terminal.h"
#include <string.h>
#include "../sockets/sockets.h"
#include "../sockets/ip_addr.h"
#include "../sockets/hx_inet.h"

extern int g_screen_width;
extern int g_content_x, g_content_y, g_content_w, g_content_h;
extern int g_term_rows_vis;
extern void ishell_draw_row(int vis_row);

/* Render terminal content to screen and flush, so ping results appear in real time. */
static void ping_flush(void)
{
    int n, r, dirty_w;

    /* End current frame (flush previous drawing to screen) */
    dirty_w = g_screen_width - g_content_x;
    render_end_frame(g_content_x, g_content_y, dirty_w, g_content_h);

    /* Start new frame and draw terminal content */
    render_begin_frame();

    fill_rect(g_content_x, g_content_y, g_content_w, g_content_h,
              0, 0, 0);  /* black background */

    n = term_get_visible_rows();
    for (r = 0; r < n; r++)
        ishell_draw_row(r);

    win_draw_scrollbar(term_get_scroll_offset(), term_get_total_lines());

    /* Flush to screen, restart double-buffering for main loop */
    render_end_frame(g_content_x, g_content_y, dirty_w, g_content_h);
    render_begin_frame();
}

#define IPPROTO_ICMP    1
#define PING_TIMEOUT_MS 2000
#define PING_COUNT      4
#define PING_SIZE       32

// ICMP header structure (network byte order)
#pragma pack(push, 1)
typedef struct {
    unsigned char  type;
    unsigned char  code;
    unsigned short checksum;
    unsigned short id;
    unsigned short seq;
    unsigned char  data[PING_SIZE];
} icmp_packet_t;
#pragma pack(pop)

#define ICMP_ECHO      8
#define ICMP_ECHOREPLY 0

// Compute IP-style checksum (16-bit 1's complement sum)
static unsigned short icmp_checksum(void* buf, int len) {
    unsigned short* p = (unsigned short*)buf;
    unsigned long sum = 0;
    for (int i = 0; i < len / 2; i++)
        sum += p[i];
    if (len & 1)
        sum += ((unsigned char*)buf)[len - 1];
    while (sum >> 16)
        sum = (sum & 0xFFFF) + (sum >> 16);
    return (unsigned short)(~sum & 0xFFFF);
}

// Convert dot-notation IP string to binary (network byte order)
static int ip_aton(const char* ip_str, struct in_addr* addr) {
    struct ip_addr ipa;
    /* ipaddr_aton returns network byte order, no htonl needed */
    if (ipaddr_aton(ip_str, &ipa) == 0) return -1;
    addr->s_addr = ipa.addr;
    return 0;
}

int cmd_ping(int argc, char* argv[]) {
    int sock, n, seq, sent = 0, received = 0;
    struct sockaddr_in target;
    unsigned char send_buf[sizeof(icmp_packet_t)];
    unsigned char recv_buf[512];
    long total_time = 0;
    const char* target_str;

    if (argc < 2) {
        term_puts("Usage: ping <hostname|IP>\n");
        return -1;
    }
    target_str = argv[1];

    // Resolve target address
    memset(&target, 0, sizeof(target));
    target.sin_family = AF_INET;
    if (ip_aton(target_str, &target.sin_addr) != 0) {
        CMD_PRINTF("ping: cannot resolve '%s'\n", target_str);
        return -1;
    }

    // Create raw socket for ICMP
    sock = socket(AF_INET, SOCK_RAW, IPPROTO_ICMP);
    if (sock < 0) {
        CMD_PRINTF("ping: socket() failed (%d). Try as root/privileged.\n", sock);
        return -1;
    }

    CMD_PRINTF("PING %s (%d.%d.%d.%d)\n", target_str,
               ((unsigned char*)&target.sin_addr.s_addr)[0],
               ((unsigned char*)&target.sin_addr.s_addr)[1],
               ((unsigned char*)&target.sin_addr.s_addr)[2],
               ((unsigned char*)&target.sin_addr.s_addr)[3]);
    ping_flush();

    for (seq = 0; seq < PING_COUNT; seq++) {
        // Build ICMP echo request
        icmp_packet_t* pkt = (icmp_packet_t*)send_buf;
        memset(pkt, 0, sizeof(*pkt));
        pkt->type = ICMP_ECHO;
        pkt->code = 0;
        pkt->id   = htons(0x1234);
        pkt->seq  = htons((unsigned short)seq);
        // Fill data with pattern
        for (int i = 0; i < PING_SIZE; i++)
            pkt->data[i] = (unsigned char)(seq + i);
        pkt->checksum = icmp_checksum(pkt, sizeof(icmp_packet_t));

        // Record send time (use low bits of clock counter)
        unsigned long t1 = GetClockCounter(NULL);

        n = sendto(sock, (const char*)send_buf, sizeof(icmp_packet_t), 0,
                   (struct sockaddr*)&target, sizeof(target));
        if (n < 0) {
            CMD_PRINTF("  sendto failed\n");
            ping_flush();
            continue;
        }
        sent++;

        // Wait for reply with timeout
        {
            fd_set readfds;
            struct timeval tv;
            FD_ZERO(&readfds);
            FD_SET(sock, &readfds);
            tv.tv_sec = PING_TIMEOUT_MS / 1000;
            tv.tv_usec = (PING_TIMEOUT_MS % 1000) * 1000;
            n = select(sock + 1, &readfds, NULL, NULL, &tv);
            if (n <= 0) {
                CMD_PRINTF("  timeout (seq=%d)\n", seq);
                ping_flush();
                continue;
            }
        }

        // Receive
        struct sockaddr_in from;
        socklen_t from_len = sizeof(from);
        n = recvfrom(sock, (char*)recv_buf, sizeof(recv_buf), 0,
                     (struct sockaddr*)&from, &from_len);
        if (n <= 0) continue;

        unsigned long t2 = GetClockCounter(NULL);
        long rtt = (long)(t2 - t1);
        if (rtt < 0) rtt = 0;  // handle counter wrap
        total_time += rtt;

        // Parse ICMP from received data (skip IP header = 20 bytes)
        if (n < 20 + (int)sizeof(icmp_packet_t)) continue;
        icmp_packet_t* reply = (icmp_packet_t*)(recv_buf + 20);
        if (reply->type == ICMP_ECHOREPLY) {
            received++;
            CMD_PRINTF("  %d bytes from %s: seq=%d time=%ldms\n",
                       n - 20, target_str, seq, rtt);
            ping_flush();
        }

        /* 1-second interval between pings (like Linux ping) */
        if (seq < PING_COUNT - 1) {
            Sleep(1000);
        }
    }

    closesocket(sock);

    CMD_PRINTF("--- %s ping statistics ---\n", target_str);
    if (sent > 0) {
        CMD_PRINTF("%d packets transmitted, %d received, %d%% loss\n",
                   sent, received,
                   (sent - received) * 100 / sent);
        if (received > 0)
            CMD_PRINTF("rtt avg = %ldms\n", total_time / received);
    }
    return 0;
}
