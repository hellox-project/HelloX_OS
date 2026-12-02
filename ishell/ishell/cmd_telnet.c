// cmd_telnet.c - Telnet client for HelloX Intent Shell (graphic mode)
//
// Interactive telnet client using TCP sockets.
// Handles telnet protocol IAC negotiation (rejects all options).
// Strips IAC sequences from received data.
// Usage: telnet <host> [port]
//        Default port: 23. Press ESC to exit.

#include "../gshell/gshell/cmd.h"
#include "../gshell/gshell/render.h"
#include "../gshell/gshell/terminal.h"
#include "../gshell/gshell/window.h"
#include "../gshell/sockets/sockets.h"
#include "../gshell/sockets/ip_addr.h"
#include "../gshell/sockets/hx_inet.h"
#include "../gshell/hellox.h"
#include <string.h>

/* Telnet protocol constants (RFC 854) */
#define IAC  255
#define DONT 254
#define DO   253
#define WONT 252
#define WILL 251
#define SB   250
#define SE   240

#define TELNET_PORT      23
#define RECV_BUF_SIZE    4096
#define SELECT_TIMEOUT_MS 80

#ifndef VK_ESC
#define VK_ESC 27
#endif

/* Externs */
extern int g_term_rows_vis;
extern int g_content_x, g_content_y, g_content_w, g_content_h;
extern int g_screen_width;
extern display_t g_display;
extern void ishell_draw_row(int vis_row);

/* Render terminal content to screen, using proper double-buffer flush.
   We flush the current back buffer, draw our content, flush again,
   then restart double-buffering so the main loop keeps working. */
static void telnet_render(void)
{
    /* Flush whatever the main loop drew before our handler ran */
    render_end_frame(g_content_x, g_content_y,
                     g_screen_width - g_content_x, g_content_h);
    /* Start fresh frame */
    render_begin_frame();

    fill_rect(g_content_x, g_content_y, g_content_w, g_content_h,
              COLOR_BLACK_R, COLOR_BLACK_G, COLOR_BLACK_B);

    int n = term_get_visible_rows();
    for (int r = 0; r < n; r++)
        ishell_draw_row(r);

    win_draw_scrollbar(term_get_scroll_offset(), term_get_total_lines());

    /* Flush our content to screen */
    render_end_frame(g_content_x, g_content_y,
                     g_screen_width - g_content_x, g_content_h);
    /* Restart double-buffering for the main loop */
    render_begin_frame();
}

/* IP string → binary (network byte order) */
static int ip_aton(const char* s, struct in_addr* addr)
{
    struct ip_addr ipa;
    /* ipaddr_aton returns network byte order, no htonl needed */
    if (ipaddr_aton(s, &ipa) == 0) return -1;
    addr->s_addr = ipa.addr;
    return 0;
}

/* Send one 3-byte IAC negotiation response */
static void iac_nego(int sock, unsigned char cmd, unsigned char opt)
{
    unsigned char r[3] = { IAC, cmd, opt };
    send(sock, (const char*)r, 3, 0);
}

/* Handle one IAC command. Returns bytes consumed (0 = incomplete). */
static int iac_handle(const unsigned char* d, int len, int pos, int sock)
{
    if (pos + 1 >= len) return 0;
    unsigned char cmd = d[pos + 1];

    switch (cmd) {
    case WILL: if (pos+2<len) iac_nego(sock,DONT,d[pos+2]); return 3;
    case WONT: if (pos+2<len) iac_nego(sock,DONT,d[pos+2]); return 3;
    case DO:   if (pos+2<len) iac_nego(sock,WONT,d[pos+2]); return 3;
    case DONT: if (pos+2<len) iac_nego(sock,WONT,d[pos+2]); return 3;
    case SB:
        for (int i=pos+2; i<len-1; i++)
            if (d[i]==IAC && d[i+1]==SE) return (i+2)-pos;
        return 0;
    case IAC: return 2;  /* IAC IAC → literal 0xFF */
    default:  return 2;
    }
}

/* Process received data byte-by-byte: strip IAC, convert CR→LF,
   output to terminal. Returns 0 normally, 1 if connection lost. */
static int process_rx(int sock, const char* raw, int len)
{
    int i = 0;
    while (i < len) {
        unsigned char c = (unsigned char)raw[i];

        if (c == IAC && i + 1 < len) {
            if ((unsigned char)raw[i+1] == IAC) {
                term_set_attr(ATTR_OUTPUT);
                term_putchar(IAC);
                i += 2;
            } else {
                int skip = iac_handle((const unsigned char*)raw, len, i, sock);
                if (skip == 0) return 0;
                i += skip;
            }
        } else if (c == '\r') {
            if (i+1 < len && raw[i+1] == '\n') i++;
            term_newline();
            i++;
        } else if (c == '\n') {
            term_newline();
            i++;
        } else {
            if (c >= 32 || c == '\t' || c == '\b') {
                term_set_attr(ATTR_OUTPUT);
                term_putchar(c);
            }
            i++;
        }
    }
    return 0;
}

/* Interactive session loop */
static int telnet_session(int sock)
{
    MSG msg;
    char rbuf[RECV_BUF_SIZE];
    int running = 1;

    term_set_attr(ATTR_OUTPUT);
    term_puts("Connected. Press ESC to exit.\n\n");
    telnet_render();

    while (running) {
        /* Poll socket */
        {
            fd_set rfds;
            struct timeval tv;
            FD_ZERO(&rfds);
            FD_SET(sock, &rfds);
            tv.tv_sec  = 0;
            tv.tv_usec = SELECT_TIMEOUT_MS * 1000;

            if (select(sock+1, &rfds, NULL, NULL, &tv) > 0
                && FD_ISSET(sock, &rfds))
            {
                int n = recv(sock, rbuf, sizeof(rbuf)-1, 0);
                if (n <= 0) {
                    term_puts("\nConnection closed by remote host.\n");
                    telnet_render();
                    break;
                }
                rbuf[n] = '\0';
                process_rx(sock, rbuf, n);
                telnet_render();
            }
        }

        /* Poll keyboard */
        while (PeekMessage(&msg)) {
            switch (msg.command) {
            case KERNEL_MESSAGE_AKDOWN: {
                unsigned short vk = (unsigned short)(msg.lParam & 0xFFFF);
                if (vk == VK_ESC) {
                    term_puts("\nSession terminated.\n");
                    telnet_render();
                    running = 0;
                } else if (vk == '\r' || vk == '\n') {
                    send(sock, "\r\n", 2, 0);
                } else if (vk >= 32 && vk <= 126) {
                    char c = (char)vk;
                    send(sock, &c, 1, 0);
                } else if (vk == '\b' || vk == 127) {
                    send(sock, "\b", 1, 0);
                } else if (vk == '\t') {
                    send(sock, "\t", 1, 0);
                }
                break;
            }
            case KERNEL_MESSAGE_VKDOWN:
                if ((unsigned short)(msg.lParam & 0xFFFF) == VK_ESC) {
                    term_puts("\nSession terminated.\n");
                    telnet_render();
                    running = 0;
                }
                break;
            }
            if (!running) break;
        }
    }
    return 0;
}

/* ---- telnet command handler ---- */
int cmd_telnet(int argc, char* argv[])
{
    const char* host;
    int port = TELNET_PORT;
    int sock;
    struct sockaddr_in addr;
    char rbuf[RECV_BUF_SIZE];

    if (argc < 2) {
        term_puts("Usage: telnet <host> [port]\n");
        return -1;
    }

    host = argv[1];
    if (argc >= 3) {
        port = 0;
        for (const char* p = argv[2]; *p; p++) {
            if (*p < '0' || *p > '9') {
                term_puts("telnet: invalid port\n");
                return -1;
            }
            port = port * 10 + (*p - '0');
        }
        if (port <= 0 || port > 65535) {
            term_puts("telnet: invalid port\n");
            return -1;
        }
    }

    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port   = htons((unsigned short)port);
    if (ip_aton(host, &addr.sin_addr) != 0) {
        CMD_PRINTF("telnet: cannot resolve '%s'\n", host);
        return -1;
    }

    sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (sock < 0) {
        CMD_PRINTF("telnet: socket() failed (%d)\n", sock);
        return -1;
    }

    CMD_PRINTF("Trying %s:%d...\n", host, port);

    if (connect(sock, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        CMD_PRINTF("telnet: connect failed\n");
        closesocket(sock);
        return -1;
    }

    /* Read initial banner / IAC negotiations (500ms) */
    {
        fd_set rfds;
        struct timeval tv;
        FD_ZERO(&rfds);
        FD_SET(sock, &rfds);
        tv.tv_sec  = 0;
        tv.tv_usec = 500000;
        if (select(sock+1, &rfds, NULL, NULL, &tv) > 0
            && FD_ISSET(sock, &rfds))
        {
            int n = recv(sock, rbuf, sizeof(rbuf)-1, 0);
            if (n > 0) {
                rbuf[n] = '\0';
                process_rx(sock, rbuf, n);
            }
        }
    }

    telnet_render();
    telnet_session(sock);
    closesocket(sock);
    return 0;
}
