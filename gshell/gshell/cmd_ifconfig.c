// cmd_ifconfig.c - ifconfig command for HelloX Graphic Shell
// Lists network interface information using GetGenifInfo API.

#include "cmd.h"
#include <string.h>
#include <stdlib.h>
#include "../sockets/genif.h"
#include "../sockets/ip_addr.h"
#include "../sockets/hx_inet.h"

// Convert __LINK_STATUS enum to string
static const char* link_status_str(enum __LINK_STATUS s) {
    switch (s) {
    case up:   return "UP";
    case down: return "DOWN";
    default:   return "UNKNOWN";
    }
}

// Convert __LINK_TYPE enum to string
static const char* link_type_str(enum __LINK_TYPE t) {
    switch (t) {
    case lt_ethernet:  return "Ethernet";
    case lt_loopback:  return "Loopback";
    case lt_vlanif:    return "VLAN";
    case lt_pppoe:     return "PPPoE";
    case lt_pppos:     return "PPPoS";
    case lt_tunnel:    return "Tunnel";
    default:           return "Unknown";
    }
}

// Convert __ETHERNET_SPEED enum to string
static const char* speed_str(enum __ETHERNET_SPEED s) {
    switch (s) {
    case _10M:  return "10Mbps";
    case _100M: return "100Mbps";
    case _1000M:return "1Gbps";
    case _10G:  return "10Gbps";
    case _40G:  return "40Gbps";
    case _80G:  return "80Gbps";
    case _100G: return "100Gbps";
    default:    return "?";
    }
}

// Format an ip_addr_t (from genif) into a dotted string.
// ip_addr_t stores address in HOST byte order via lwIP conventions.
static void fmt_ip(char* buf, int buf_len, ip_addr_t* ip) {
    if (!ip || ip->addr == 0) {
        cmd_sprintf(buf, "0.0.0.0");
        return;
    }
    // lwIP ip_addr stores octets as a.b.c.d in a u32.
    // On little-endian, bytes in memory are a, b, c, d (LSB first).
    unsigned char* b = (unsigned char*)&ip->addr;
    cmd_sprintf(buf, "%d.%d.%d.%d", b[0], b[1], b[2], b[3]);
}

// Format a hardware address (MAC) as hex string
static void fmt_mac(char* buf, int buf_len, const char* ha, int ha_len) {
    if (ha_len <= 0) {
        buf[0] = '\0';
        return;
    }
    int pos = 0, i;
    for (i = 0; i < ha_len && i < 8 && pos < buf_len - 4; i++) {
        if (i > 0) buf[pos++] = ':';
        unsigned char b = (unsigned char)ha[i];
        buf[pos++] = "0123456789ABCDEF"[b >> 4];
        buf[pos++] = "0123456789ABCDEF"[b & 0x0F];
    }
    buf[pos] = '\0';
}

// ---- ifconfig command ----
int cmd_ifconfig(int argc, char* argv[]) {
    unsigned long buf_req = 0;
    int genif_count, i;

    (void)argc; (void)argv;

    // Allocate buffer (up to ~15 interfaces = 4K) and query genif info.
    __GENERIC_NETIF* buffer = (__GENERIC_NETIF*)malloc(4096);
    if (!buffer) {
        term_puts("ifconfig: out of memory\n");
        return -1;
    }

    buf_req = 4096;
    genif_count = GetGenifInfo(buffer, &buf_req, 0);

    // Handle buffer-too-small: retry with required size
    if (genif_count == 0 && buf_req > 4096) {
        free(buffer);
        buffer = (__GENERIC_NETIF*)malloc(buf_req);
        if (!buffer) {
            term_puts("ifconfig: out of memory\n");
            return -1;
        }
        genif_count = GetGenifInfo(buffer, &buf_req, 0);
    }

    if (genif_count <= 0) {
        term_puts("ifconfig: no network interfaces\n");
        free(buffer);
        return 0;
    }

    // Iterate through packed genif structures
    __GENERIC_NETIF* p = buffer;
    for (i = 0; i < genif_count; i++) {
        char mac[32], ip_buf[20], mask_buf[20];
        int j;

        // Interface header
        CMD_PRINTF("%s: index=%lu", p->genif_name, p->if_index);
        CMD_PRINTF("  flags=%lu  mtu=%u\n",
                   (unsigned long)p->genif_flags, p->genif_mtu);

        // Link info
        CMD_PRINTF("  link: %s  %s  %s",
                   link_type_str(p->link_type),
                   link_status_str(p->link_status),
                   speed_str(p->link_speed));
        if (p->link_duplex == full)
            term_puts("  Full-Duplex");
        else
            term_puts("  Half-Duplex");
        term_puts("\n");

        // Hardware address
        fmt_mac(mac, sizeof(mac), p->genif_ha, p->ha_len);
        if (mac[0]) {
            CMD_PRINTF("  HWaddr %s", mac);
            if (p->vlan_id > 0)
                CMD_PRINTF("  vlan=%u", p->vlan_id);
            term_puts("\n");
        }

        // IPv4 addresses
        for (j = 0; j < GENIF_MAX_ADDRESS; j++) {
            if (p->ip_addr[j].addr == 0) continue;
            fmt_ip(ip_buf, sizeof(ip_buf), &p->ip_addr[j]);
            fmt_ip(mask_buf, sizeof(mask_buf), &p->ip_mask[j]);
            CMD_PRINTF("  inet %s  netmask %s", ip_buf, mask_buf);
            if (p->ip_gw[j].addr != 0) {
                char gw[20];
                fmt_ip(gw, sizeof(gw), &p->ip_gw[j]);
                CMD_PRINTF("  gw %s", gw);
            }
            term_puts("\n");
        }

        // Statistics
        CMD_PRINTF("  RX: %lu packets  %lu bytes  %lu errors\n",
                   p->stat.rx_pkt, p->stat.rx_bytes, p->stat.rx_err);
        CMD_PRINTF("  TX: %lu packets  %lu bytes  %lu errors\n",
                   p->stat.tx_pkt, p->stat.tx_bytes, p->stat.tx_err);

        term_puts("\n");

        // Advance to next genif (packed sequentially)
        p = (__GENERIC_NETIF*)((char*)p + sizeof(__GENERIC_NETIF));
    }

    // DNS server info from GetNetworkInfo
    {
        __SYSTEM_NETWORK_INFO netinfo;
        char dns_p[20], dns_s[20];
        ip_addr_t ip;

        memset(&netinfo, 0, sizeof(netinfo));
        /* Must set the version, since kernel will check it. */
        netinfo.version = 1;
        if(!GetNetworkInfo(&netinfo))
        {
            CMD_PRINTF("  Failed to get network info from kernel\n");
            goto __TERMINAL;
        }

        CMD_PRINTF("  Ver=%lu, gen_if_num=%lu\n", netinfo.version, netinfo.genif_num);
        ip.addr = netinfo.v4dns_p;
        fmt_ip(dns_p, sizeof(dns_p), &ip);
        ip.addr = netinfo.v4dns_s;
        fmt_ip(dns_s, sizeof(dns_s), &ip);
        CMD_PRINTF("  DNS: primary=%s  secondary=%s\n", dns_p, dns_s);
        if (netinfo.domain_name[0])
            CMD_PRINTF("  domain: %s\n", netinfo.domain_name);
    }

__TERMINAL:
    free(buffer);
    return 0;
}
