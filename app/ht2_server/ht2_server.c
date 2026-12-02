#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <assert.h>
#include <errno.h>
#include <time.h>
#include <stdint.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/time.h>
#include <netdb.h>
#include <fcntl.h>
#include <signal.h>
#include <linux/if.h>
#include <linux/if_tun.h>
#include <arpa/inet.h>
#include <netinet/in.h>

#include "aes.h"

/*
 * HT2 tunnel server (multi-client).
 *
 * Topology:
 *   Each client is a ROUTER that connects via the tunnel and has one or
 *   more downstream subnets behind it (e.g. client 192.168.254.2 fronts
 *   192.168.168.0/24 and 192.168.169.0/24). Therefore the inner source
 *   address of most packets is NOT the client's tunnel IP but a host of
 *   one of its downstream subnets.
 *
 * Design (server side only; clients stay unchanged):
 *   - A client session is identified by its UDP source endpoint (ip:port).
 *   - A dynamic ROUTE TABLE maps "destination subnet -> session", learned
 *     from the inner source addresses of received packets:
 *        * source inside the tunnel subnet (client tunnel IP) -> /32 route
 *        * any other (downstream) source              -> /24 route
 *     so return traffic for a downstream host is delivered to the correct
 *     client. (Assumes downstream subnets are /24; see DOWNSTREAM_PREFIX.)
 *   - Ingress (client -> server):
 *        decrypt -> find/create session by endpoint -> learn route for the
 *        inner source -> if the inner destination matches a route of
 *        ANOTHER client, re-encrypt and forward directly (user space);
 *        otherwise write to tun0 so the kernel routes/NATs it.
 *   - Egress (server/kernel -> client):
 *        read tun0 -> look up the inner destination in the route table ->
 *        encrypt and send to that client's endpoint.
 *
 * Kernel side:
 *   - tun0 is the tunnel gateway (192.168.254.1/16 by default).
 *   - A supernet route (SITE_SUPERNET, 192.168.0.0/16 by default) points
 *     all site addresses (tunnel IPs AND downstream subnets) to tun0, so
 *     the kernel hands return traffic to us. MASQUERADE covers the same
 *     supernet so downstream hosts can reach the Internet.
 *   - SITE_SUPERNET must cover ALL client downstream subnets.
 *
 * The PSK is loaded from a file (argv[1]); the built-in __key[] is only a
 * fallback for tests.
 */

/* Listening UDP port. */
#define PORT 45782
/* Tunnel MTU. */
#define MTU 1800
/* Working buffer size (must hold MTU + AES padding + HT2 header). */
#define BUF_SIZE 2048
/* Address to bind the UDP socket to. */
#define BIND_HOST "0.0.0.0"

/*
 * HT2 header layout. Must match the client's __HT2_HEADER exactly (32 bytes):
 *   ver(1) pad(1) session_id(2) seq_no(4) iv(16)
 *   flags(1) addr_family(1) reserved(2) client_addr(4)
 *
 * flags bit0 = ANNOUNCE: the Hello/announcement packet, which carries ONLY
 * the client's interface (VTI) IP in client_addr. Downstream subnets are
 * still learned from data packets, not advertised.
 */
#define HT2_HEADER_SIZE        32
#define HT2_OFF_PAD            1
#define HT2_OFF_IV             8
#define HT2_OFF_FLAGS          24
#define HT2_OFF_FAMILY         25
#define HT2_OFF_CLIENT_ADDR    28
#define HT2_FLAG_ANNOUNCE      0x01
#define HT2_FAMILY_IPV4        4

/* Tunnel interface and addressing. */
#define TUN_DEV_NAME     "tun0"
#define TUN_LOCAL_CIDR   "192.168.254.1/16"
/* Subnet that client tunnel IPs live in (used to pick /32 vs /24). */
#define TUNNEL_SUBNET    "192.168.254.0/16"
/* Supernet covering all downstream subnets + tunnel IPs (kernel route/NAT). */
#define SITE_SUPERNET    "192.168.0.0/16"
/* Prefix learned for downstream subnets. */
#define DOWNSTREAM_PREFIX 24

/* Maximal simultaneous clients / routes / idle timeout (seconds). */
#define MAX_CLIENTS      256
#define MAX_ROUTES       128
#define SESSION_TIMEOUT  300

/* Debug ciphering. */
#define DEBUG_CIPHERING 0

typedef struct ht2_session {
	int                     used;
	struct sockaddr_storage peer;   /* Current UDP return endpoint. */
	socklen_t               peerlen;
	uint32_t                tx_seq;
	time_t                  last_seen;
	unsigned long           rx_pkts;
	unsigned long           tx_pkts;
	unsigned long           fwd_pkts;
} ht2_session_t;

typedef struct ht2_route {
	int             used;
	int             family;     /* AF_INET / AF_INET6. */
	unsigned char   net[16];    /* Network address. */
	int             prefixlen;
	int             sess_idx;   /* Index into g_sessions. */
	time_t          last_seen;
} ht2_route_t;

/* Ciphering key, should load from key file. */
static unsigned char __key[32] = {0};

static ht2_session_t g_sessions[MAX_CLIENTS];
static ht2_route_t   g_routes[MAX_ROUTES];

/* Parsed tunnel subnet. */
static unsigned char g_tun_net[4] = { 192, 168, 254, 0 };
static int           g_tun_prefix = 16;

static int max(int a, int b) {
  return a > b ? a : b;
}

static time_t now_secs(void) {
  return time(NULL);
}

/* Fill an IV with random bytes. */
static void fill_random_iv(unsigned char* iv)
{
  for(int i = 0; i < 16; i++)
  {
    iv[i] = (unsigned char)rand();
  }
}

/* Load ciphering key. */
static int __load_cipher_key(const char* key_file_name, unsigned char* key)
{
  FILE* key_file = NULL;
  unsigned char key_content[32];
  int ret = -1;

  if(NULL == key_file_name)
  {
    return -1;
  }

  key_file = fopen(key_file_name, "rb");
  if(NULL == key_file)
  {
    printf("Can not open key file[%s].\r\n", key_file_name);
    goto __exit;
  }
  if(fread(key_content, 1, 32, key_file) != 32)
  {
    printf("Read key file fail.\r\n");
    goto __exit;
  }

  memcpy(key, key_content, 32);
  ret = 0;

__exit:
  if(key_file)
  {
    fclose(key_file);
  }
  return ret;
}

/* Parse "a.b.c.d/len" into g_tun_net/g_tun_prefix. */
static void setup_tunnel_subnet(void)
{
  char tmp[64];
  char* slash = NULL;
  struct in_addr a;

  snprintf(tmp, sizeof(tmp), "%s", TUNNEL_SUBNET);
  slash = strchr(tmp, '/');
  if (NULL != slash)
  {
    /* Manual decimal parse (avoids atoi/strtol and the GLIBC_2.38
     * __isoc23_strtol symbol). */
    int pfx = 0;
    char* q = slash + 1;
    *slash = 0;
    while ((*q >= '0') && (*q <= '9'))
    {
      pfx = (pfx * 10) + (*q - '0');
      q++;
    }
    if ((pfx > 0) && (pfx <= 32))
    {
      g_tun_prefix = pfx;
    }
  }
  if (1 == inet_pton(AF_INET, tmp, &a))
  {
    memcpy(g_tun_net, &a, 4);
  }
}

/*
 * Create TUN interface and return a fd.
 */
static int tun_alloc(void) {
  struct ifreq ifr;
  int fd, e;

  if ((fd = open("/dev/net/tun", O_RDWR)) < 0) {
    perror("Cannot open /dev/net/tun");
    return fd;
  }

  memset(&ifr, 0, sizeof(ifr));

  ifr.ifr_flags = IFF_TUN | IFF_NO_PI;
  strncpy(ifr.ifr_name, TUN_DEV_NAME, IFNAMSIZ);

  if ((e = ioctl(fd, TUNSETIFF, (void *) &ifr)) < 0) {
    perror("ioctl[TUNSETIFF]");
    close(fd);
    return e;
  }

  return fd;
}

/* Execute a command, abort on failure (used for mandatory steps). */
static void run(char *cmd) {
  printf("Execute `%s`\n", cmd);
  if (system(cmd)) {
    perror(cmd);
    exit(1);
  }
}

/* Execute a command, warn but continue on failure (idempotent steps). */
static void run_soft(char *cmd) {
  printf("Execute `%s`\n", cmd);
  if (system(cmd)) {
    perror(cmd);
  }
}

/*
 * Configure IP address and MTU of tunnel interface.
 */
static void ifconfig(void) {
  char cmd[1024];
  snprintf(cmd, sizeof(cmd), "ifconfig %s %s mtu %d up", TUN_DEV_NAME, TUN_LOCAL_CIDR, MTU);
  run(cmd);
}

/*
 * Setup kernel routing / forwarding / NAT.
 *   - SITE_SUPERNET is routed to tun0 so the kernel hands every site
 *     destination (client tunnel IPs + all downstream subnets) to us.
 *   - MASQUERADE for "site -> outside" so downstream hosts reach Internet.
 */
static void setup_route_table(void) {
  char cmd[1024];

  run_soft("sysctl -w net.ipv4.ip_forward=1");

  /* Route the whole site supernet to the tunnel (idempotent). */
  snprintf(cmd, sizeof(cmd), "ip route replace %s dev %s", SITE_SUPERNET, TUN_DEV_NAME);
  run_soft(cmd);

  /* NAT only traffic that leaves the site. */
  snprintf(cmd, sizeof(cmd),
    "iptables -t nat -C POSTROUTING -s %s ! -d %s -j MASQUERADE 2>/dev/null"
    " || iptables -t nat -A POSTROUTING -s %s ! -d %s -j MASQUERADE",
    SITE_SUPERNET, SITE_SUPERNET, SITE_SUPERNET, SITE_SUPERNET);
  run_soft(cmd);

  snprintf(cmd, sizeof(cmd),
    "iptables -C FORWARD -s %s -m state --state RELATED,ESTABLISHED -j ACCEPT 2>/dev/null"
    " || iptables -A FORWARD -s %s -m state --state RELATED,ESTABLISHED -j ACCEPT",
    SITE_SUPERNET, SITE_SUPERNET);
  run_soft(cmd);

  snprintf(cmd, sizeof(cmd),
    "iptables -C FORWARD -d %s -j ACCEPT 2>/dev/null"
    " || iptables -A FORWARD -d %s -j ACCEPT",
    SITE_SUPERNET, SITE_SUPERNET);
  run_soft(cmd);
}

/*
 * Cleanup route table / NAT rules.
 */
static void cleanup_route_table(void) {
  char cmd[1024];

  snprintf(cmd, sizeof(cmd),
    "iptables -t nat -D POSTROUTING -s %s ! -d %s -j MASQUERADE",
    SITE_SUPERNET, SITE_SUPERNET);
  run_soft(cmd);

  snprintf(cmd, sizeof(cmd),
    "iptables -D FORWARD -s %s -m state --state RELATED,ESTABLISHED -j ACCEPT",
    SITE_SUPERNET);
  run_soft(cmd);

  snprintf(cmd, sizeof(cmd), "iptables -D FORWARD -d %s -j ACCEPT", SITE_SUPERNET);
  run_soft(cmd);

  snprintf(cmd, sizeof(cmd), "ip route del %s", SITE_SUPERNET);
  run_soft(cmd);
}

/*
 * Bind UDP port. Uses a plain sockaddr_in (INADDR_ANY) instead of
 * getaddrinfo(), so there is no DNS/NSS dependency and static linking is
 * fully self-contained.
 */
static int udp_bind(void) {
  int sock, flags;
  struct sockaddr_in addr;

  if (-1 == (sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP))) {
    perror("Cannot create socket");
    return -1;
  }

  memset(&addr, 0, sizeof(addr));
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = htonl(INADDR_ANY);
  addr.sin_port = htons(PORT);

  if (0 != bind(sock, (struct sockaddr *)&addr, sizeof(addr))) {
    perror("Cannot bind");
    close(sock);
    return -1;
  }

  flags = fcntl(sock, F_GETFL, 0);
  if (flags != -1) {
    if (-1 != fcntl(sock, F_SETFL, flags | O_NONBLOCK))
      return sock;
  }
  perror("fcntl error");

  close(sock);
  return -1;
}

/*
 * Catch Ctrl-C and `kill`s, make sure route table gets
 * cleaned before this process exit. NOTE: SIGHUP is intentionally NOT
 * handled here - it is ignored (see below) so that closing the terminal
 * or logging out of SSH does NOT terminate the tunnel service.
 */
static void cleanup(int signo) {
  printf("Goodbye, cruel world....\n");
  if (signo == SIGINT || signo == SIGTERM || signo == SIGQUIT) {
    cleanup_route_table();
    unlink("/var/run/ht2_server.pid");
    exit(0);
  }
}

static void cleanup_when_sig_exit(void) {
  struct sigaction sa;
  struct sigaction ign;

  /* Ignore SIGHUP: a terminal/session hangup must not stop the service.
   * (nohup cannot help because installing a handler would override its
   * SIG_IGN, so we explicitly ignore SIGHUP ourselves.) */
  memset(&ign, 0, sizeof(ign));
  ign.sa_handler = SIG_IGN;
  sigemptyset(&ign.sa_mask);
  if (sigaction(SIGHUP, &ign, NULL) < 0) {
    perror("Cannot ignore SIGHUP");
  }

  sa.sa_handler = &cleanup;
  sa.sa_flags = SA_RESTART;
  sigfillset(&sa.sa_mask);

  if (sigaction(SIGINT, &sa, NULL) < 0) {
    perror("Cannot handle SIGINT");
  }
  if (sigaction(SIGTERM, &sa, NULL) < 0) {
    perror("Cannot handle SIGTERM");
  }
  if (sigaction(SIGQUIT, &sa, NULL) < 0) {
    perror("Cannot handle SIGQUIT");
  }
}

/*
 * Run in the background (detach from the controlling terminal). Used for
 * `ht2_server <key_file> -d` when the service is not supervised by systemd.
 * After this call the parent has exited; the daemon continues in a new
 * session, with stdio redirected to a log file.
 */
static void daemonize(void)
{
  pid_t pid;
  int fd;
  FILE* pf;

  pid = fork();
  if (pid < 0) {
    perror("fork");
    exit(1);
  }
  if (pid > 0) {
    /* Parent exits, child continues. */
    exit(0);
  }
  if (setsid() < 0) {
    perror("setsid");
    exit(1);
  }
  /* Second fork so the daemon can never re-acquire a controlling tty. */
  pid = fork();
  if (pid < 0) {
    perror("fork");
    exit(1);
  }
  if (pid > 0) {
    exit(0);
  }
  umask(0);
  if (0 != chdir("/")) {
    /* Not fatal; keep running from the current directory. */
  }

  /* Redirect stdio to a log file so printf() keeps working after logout. */
  fd = open("/var/log/ht2_server.log", O_WRONLY | O_CREAT | O_APPEND, 0644);
  if (fd < 0) {
    fd = open("/dev/null", O_RDWR);
  }
  if (fd >= 0) {
    dup2(fd, 0);
    dup2(fd, 1);
    dup2(fd, 2);
    if (fd > 2) {
      close(fd);
    }
  }

  /* Write a pid file for easy stopping: kill $(cat /var/run/ht2_server.pid) */
  pf = fopen("/var/run/ht2_server.pid", "w");
  if (pf) {
    fprintf(pf, "%d\n", (int)getpid());
    fclose(pf);
  }
}

/* helper routine to align a value to AES alignment. */
static int aes_align(int length)
{
  int align_len = 0;
  align_len = ((length + 15) & ~15);
  return align_len;
}

/*=========================================================================
 *  Address helper routines.
 *========================================================================*/
static int sockaddr_equal(const struct sockaddr* a, const struct sockaddr* b)
{
  if (a->sa_family != b->sa_family)
  {
    return 0;
  }
  if (AF_INET == a->sa_family)
  {
    const struct sockaddr_in* x = (const struct sockaddr_in*)a;
    const struct sockaddr_in* y = (const struct sockaddr_in*)b;
    return (x->sin_port == y->sin_port) &&
           (x->sin_addr.s_addr == y->sin_addr.s_addr);
  }
  if (AF_INET6 == a->sa_family)
  {
    const struct sockaddr_in6* x = (const struct sockaddr_in6*)a;
    const struct sockaddr_in6* y = (const struct sockaddr_in6*)b;
    return (x->sin6_port == y->sin6_port) &&
           (0 == memcmp(&x->sin6_addr, &y->sin6_addr, 16));
  }
  return 0;
}

static void peer_str(const struct sockaddr* sa, char* buf, int buflen)
{
  if (AF_INET == sa->sa_family)
  {
    const struct sockaddr_in* s = (const struct sockaddr_in*)sa;
    char ip[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &s->sin_addr, ip, sizeof(ip));
    snprintf(buf, buflen, "%s:%u", ip, (unsigned)ntohs(s->sin_port));
  }
  else if (AF_INET6 == sa->sa_family)
  {
    const struct sockaddr_in6* s = (const struct sockaddr_in6*)sa;
    char ip[INET6_ADDRSTRLEN];
    inet_ntop(AF_INET6, &s->sin6_addr, ip, sizeof(ip));
    snprintf(buf, buflen, "[%s]:%u", ip, (unsigned)ntohs(s->sin6_port));
  }
  else
  {
    snprintf(buf, buflen, "unknown");
  }
}

static void addr_str(int family, const unsigned char* addr, char* buf, int buflen)
{
  if (AF_INET == family)
  {
    inet_ntop(AF_INET, addr, buf, buflen);
  }
  else if (AF_INET6 == family)
  {
    inet_ntop(AF_INET6, addr, buf, buflen);
  }
  else
  {
    snprintf(buf, buflen, "unknown");
  }
}

/* Test whether an IPv4 address (network-order bytes) is inside the
 * configured tunnel subnet. */
static int in_tunnel_subnet(const unsigned char* ip)
{
  uint32_t a, n, m;
  if ((g_tun_prefix <= 0) || (g_tun_prefix > 32))
  {
    return 0;
  }
  memcpy(&a, ip, 4);
  memcpy(&n, g_tun_net, 4);
  a = ntohl(a);
  n = ntohl(n);
  m = (32 == g_tun_prefix) ? 0xFFFFFFFFu : (0xFFFFFFFFu << (32 - g_tun_prefix));
  return ((a & m) == (n & m)) ? 1 : 0;
}

static void mask_addr(int family, const unsigned char* addr, int prefix, unsigned char* net)
{
  int full = prefix / 8;
  int rem = prefix % 8;
  (void)family;
  memset(net, 0, 16);
  if (full > 0)
  {
    memcpy(net, addr, full);
  }
  if (rem)
  {
    net[full] = (unsigned char)(addr[full] & (0xFF << (8 - rem)));
  }
}

static int prefix_match(int family, const unsigned char* addr,
  const unsigned char* net, int prefix)
{
  int full = prefix / 8;
  int rem = prefix % 8;
  (void)family;
  if (full > 0 && 0 != memcmp(addr, net, full))
  {
    return 0;
  }
  if (rem)
  {
    unsigned char m = (unsigned char)(0xFF << (8 - rem));
    if ((addr[full] & m) != (net[full] & m))
    {
      return 0;
    }
  }
  return 1;
}

/*=========================================================================
 *  Session table (keyed by UDP endpoint).
 *========================================================================*/
static int session_find_ep(const struct sockaddr* peer)
{
  int i;
  for (i = 0; i < MAX_CLIENTS; i++)
  {
    if (g_sessions[i].used &&
        sockaddr_equal((const struct sockaddr*)&g_sessions[i].peer, peer))
    {
      return i;
    }
  }
  return -1;
}

static int session_create(const struct sockaddr* peer, socklen_t peerlen)
{
  int i;
  for (i = 0; i < MAX_CLIENTS; i++)
  {
    ht2_session_t* s = &g_sessions[i];
    if (!s->used)
    {
      char buf[128];
      memset(s, 0, sizeof(*s));
      s->used = 1;
      memcpy(&s->peer, peer, peerlen);
      s->peerlen = peerlen;
      s->tx_seq = (uint32_t)rand();
      s->last_seen = now_secs();
      peer_str(peer, buf, sizeof(buf));
      printf("New client session[%s], tx_seq start %u.\r\n", buf, s->tx_seq);
      return i;
    }
  }
  return -1;
}

/* Drop idle sessions and any routes that referenced them. */
static void session_age(void)
{
  int i, j;
  time_t now = now_secs();
  for (i = 0; i < MAX_CLIENTS; i++)
  {
    ht2_session_t* s = &g_sessions[i];
    if (s->used && (now - s->last_seen) > SESSION_TIMEOUT)
    {
      char buf[128];
      peer_str((const struct sockaddr*)&s->peer, buf, sizeof(buf));
      printf("Client session[%s] idle timeout, evicted.\r\n", buf);
      memset(s, 0, sizeof(*s));
      for (j = 0; j < MAX_ROUTES; j++)
      {
        if (g_routes[j].used && (g_routes[j].sess_idx == i))
        {
          memset(&g_routes[j], 0, sizeof(g_routes[j]));
        }
      }
    }
  }
}

/*=========================================================================
 *  Route table (destination subnet -> session), learned dynamically.
 *========================================================================*/
static void route_add(int family, const unsigned char* addr, int prefix, int sess_idx)
{
  int i;
  int addrlen = (AF_INET == family) ? 4 : 16;
  unsigned char net[16];

  if ((prefix < 0) || (prefix > (addrlen * 8)))
  {
    return;
  }
  mask_addr(family, addr, prefix, net);

  /* Update existing route. */
  for (i = 0; i < MAX_ROUTES; i++)
  {
    ht2_route_t* r = &g_routes[i];
    if (r->used && (r->family == family) && (r->prefixlen == prefix) &&
        (0 == memcmp(r->net, net, addrlen)))
    {
      r->sess_idx = sess_idx;
      r->last_seen = now_secs();
      return;
    }
  }

  /* Add new route. */
  for (i = 0; i < MAX_ROUTES; i++)
  {
    ht2_route_t* r = &g_routes[i];
    if (!r->used)
    {
      memset(r, 0, sizeof(*r));
      r->used = 1;
      r->family = family;
      r->prefixlen = prefix;
      memcpy(r->net, net, addrlen);
      r->sess_idx = sess_idx;
      r->last_seen = now_secs();
      return;
    }
  }
}

/*
 * Learn a route for an observed inner source address.
 *   - Source inside the tunnel subnet (a client's own tunnel IP): learn a
 *     /32 so return traffic to that exact address reaches the client.
 *   - Otherwise (a host in a downstream subnet): learn a DOWNSTREAM_PREFIX
 *     (/24 by default) route, so every host of that subnet can be reached
 *     through the same client without waiting for each host to send first.
 * Keeping downstream routes at /24 also keeps the table small.
 */
static void route_learn(int family, const unsigned char* src, int sess_idx)
{
  if (AF_INET == family)
  {
    if (in_tunnel_subnet(src))
    {
      route_add(AF_INET, src, 32, sess_idx);
    }
    else
    {
      route_add(AF_INET, src, DOWNSTREAM_PREFIX, sess_idx);
    }
  }
  else if (AF_INET6 == family)
  {
    route_add(AF_INET6, src, 128, sess_idx);
  }
}

/* Longest-prefix match for a destination; returns session index or -1. */
static int route_lookup(int family, const unsigned char* dst)
{
  int i;
  int best = -1;
  int best_prefix = -1;
  for (i = 0; i < MAX_ROUTES; i++)
  {
    ht2_route_t* r = &g_routes[i];
    if (!r->used || (r->family != family))
    {
      continue;
    }
    if (r->prefixlen <= best_prefix)
    {
      continue;
    }
    if (prefix_match(family, dst, r->net, r->prefixlen))
    {
      if (g_sessions[r->sess_idx].used)
      {
        best = r->sess_idx;
        best_prefix = r->prefixlen;
      }
    }
  }
  return best;
}

/*=========================================================================
 *  Inner IP header parsing (IPv4 / IPv6).
 *========================================================================*/
static int parse_ip(const unsigned char* p, int len, int* family,
  unsigned char* src, unsigned char* dst, int* addrlen)
{
  int ver = 0;
  if (len < 1)
  {
    return -1;
  }
  ver = (p[0] >> 4);
  if (4 == ver)
  {
    int ihl = 0;
    if (len < 20)
    {
      return -1;
    }
    ihl = (p[0] & 0x0F) * 4;
    if ((ihl < 20) || (len < ihl))
    {
      return -1;
    }
    memcpy(src, p + 12, 4);
    memcpy(dst, p + 16, 4);
    *family = AF_INET;
    *addrlen = 4;
    return 0;
  }
  else if (6 == ver)
  {
    if (len < 40)
    {
      return -1;
    }
    memcpy(src, p + 8, 16);
    memcpy(dst, p + 24, 16);
    *family = AF_INET6;
    *addrlen = 16;
    return 0;
  }
  return -1;
}

/*=========================================================================
 *  Ciphering (per-session sequence number, per-packet IV).
 *========================================================================*/
static int encrypt_packet(ht2_session_t* s, const char* plaintext, char* ciphertext, int len)
{
  int error = -1;
  mbedtls_aes_context ctx;
  unsigned char* payload = NULL;
  unsigned char iv[16];
  uint16_t align_len = 0;
  uint8_t padsz = 0;

  if (aes_align(len) + HT2_HEADER_SIZE > BUF_SIZE)
  {
    printf("packet too big[%d]\r\n", len);
    return -1;
  }

  align_len = aes_align(len);
  padsz = align_len - len;

  mbedtls_aes_init(&ctx);
  mbedtls_aes_setkey_enc(&ctx, __key, 256);
  fill_random_iv(iv);

  /* Setup ht2 header (32 bytes). */
  payload = (unsigned char*)ciphertext;
  *payload = 1;                          /* version. */
  payload += 1;
  *payload = padsz;                      /* pad size. */
  payload += 1;
  *(uint16_t*)payload = 0;               /* session id (kept 0 for compat). */
  payload += sizeof(uint16_t);
  *(uint32_t*)payload = s->tx_seq++;     /* seqno (native order, as before). */
  payload += sizeof(uint32_t);
  memcpy(payload, iv, 16);               /* iv. */
  payload += 16;
  /* Extended fields: data packets carry no announcement, zero them out. */
  memset(payload, 0, HT2_HEADER_SIZE - 24);   /* flags/family/reserved/client_addr. */
  payload += (HT2_HEADER_SIZE - 24);

  error = mbedtls_aes_crypt_cbc(&ctx,
    MBEDTLS_AES_ENCRYPT,
    align_len,
    iv,
    (unsigned char*)plaintext,
    payload);
  mbedtls_aes_free(&ctx);
  if(error < 0)
  {
    printf("Encrypt failed[%d]\r\n", error);
    return error;
  }

#if DEBUG_CIPHERING
  printf("encrypt packet: cipher_length[%d], seqno[%d], pad[%d]\r\n",
    align_len + HT2_HEADER_SIZE, s->tx_seq - 1, padsz);
#endif

  return (align_len + HT2_HEADER_SIZE);
}

static int decrypt_packet(const char* ciphertext, char* plaintext, int len)
{
  int cipher_txt_length = 0;
  int padsz = 0;
  int result = 0;
  mbedtls_aes_context ctx;
  unsigned char iv[16];
  unsigned char* payload = NULL;

  if (len < HT2_HEADER_SIZE)
  {
    return -1;
  }
  cipher_txt_length = len - HT2_HEADER_SIZE;
  if ((cipher_txt_length <= 0) || (cipher_txt_length % 16))
  {
    return -1;
  }

  payload = (unsigned char*)ciphertext;
  padsz = payload[HT2_OFF_PAD];
  /* Header: ver(1) pad(1) session(2) seqno(4) iv(16) ... => iv at offset 8. */
  memcpy(iv, payload + HT2_OFF_IV, 16);
  payload += HT2_HEADER_SIZE;

  if ((padsz < 0) || (padsz > 15) || (padsz >= cipher_txt_length))
  {
    return -1;
  }

  mbedtls_aes_init(&ctx);
  mbedtls_aes_setkey_dec(&ctx, __key, 256);
  result = mbedtls_aes_crypt_cbc(&ctx,
    MBEDTLS_AES_DECRYPT,
    cipher_txt_length,
    iv,
    payload,
    (unsigned char*)plaintext);
  mbedtls_aes_free(&ctx);
  if(result < 0)
  {
    return result;
  }

#if DEBUG_CIPHERING
  printf("Decrypt a packet: length[%d], pad[%d]....\r\n", cipher_txt_length, padsz);
#endif

  return (cipher_txt_length - padsz);
}

/*=========================================================================
 *  Main.
 *========================================================================*/
int main(int argc, char **argv) {
  int tun_fd = -1;
  int udp_fd = -1;
  struct sockaddr_storage peer;
  socklen_t peerlen = sizeof(peer);
  char tun_buf[BUF_SIZE];
  char udp_buf[BUF_SIZE];
  const char* key_file = NULL;
  int daemon_mode = 0;
  int i;

  for (i = 1; i < argc; i++)
  {
    if ((0 == strcmp(argv[i], "-d")) || (0 == strcmp(argv[i], "--daemon")))
    {
      daemon_mode = 1;
    }
    else if ((0 == strcmp(argv[i], "-h")) || (0 == strcmp(argv[i], "--help")))
    {
      printf("Usage: %s <key_file> [-d]\r\n", argv[0]);
      printf("  -d, --daemon   run in background (detach from terminal)\r\n");
      return 0;
    }
    else if (NULL == key_file)
    {
      key_file = argv[i];
    }
    else
    {
      printf("Usage: %s <key_file> [-d]\r\n", argv[0]);
      return 1;
    }
  }

  if (NULL == key_file)
  {
    printf("Usage: %s <key_file> [-d]\r\n", argv[0]);
    return 1;
  }

  /* Load ciphering key from file (the built-in key is only a fallback). */
  if(__load_cipher_key(key_file, __key) < 0)
  {
    printf("Can not load key from file[%s]\r\n", key_file);
    return 1;
  }

  /* Detach from the controlling terminal if requested, BEFORE creating the
   * tunnel/routes, so only the daemon child performs setup. */
  if (daemon_mode)
  {
    daemonize();
  }

  setup_tunnel_subnet();
  /* Install signal handling early so a logout/SIGHUP during setup does not
   * kill us, and INT/TERM still clean up. */
  cleanup_when_sig_exit();

  if ((tun_fd = tun_alloc()) < 0) {
    return 1;
  }

  ifconfig();
  setup_route_table();

  if ((udp_fd = udp_bind()) < 0) {
    return 1;
  }

  srand((unsigned int)(time(NULL) ^ getpid()));
  memset(g_sessions, 0, sizeof(g_sessions));
  memset(g_routes, 0, sizeof(g_routes));

  /*
   * tun_buf - memory buffer read from/write to tun dev - is always plain.
   * udp_buf - memory buffer read from/write to udp fd - is always encrypted.
   */
  memset(tun_buf, 0, sizeof(tun_buf));
  memset(udp_buf, 0, sizeof(udp_buf));

  printf("HT2 server listening on %s:%d, tunnel %s, site %s.\r\n",
    BIND_HOST, PORT, TUN_LOCAL_CIDR, SITE_SUPERNET);

  while (1) {
    fd_set readset;
    struct timeval tv;
    int sel, max_fd;

    FD_ZERO(&readset);
    FD_SET(tun_fd, &readset);
    FD_SET(udp_fd, &readset);
    max_fd = max(tun_fd, udp_fd) + 1;

    /* Timeout drives session aging. */
    tv.tv_sec = 1;
    tv.tv_usec = 0;

    sel = select(max_fd, &readset, NULL, NULL, &tv);
    if (sel < 0) {
      if (errno == EINTR) {
        continue;
      }
      perror("select error");
      break;
    }
    if (0 == sel) {
      session_age();
      continue;
    }

    /*-----------------------------------------------------------------
     *  Ingress: a datagram from some client router.
     *----------------------------------------------------------------*/
    if (FD_ISSET(udp_fd, &readset)) {
      int r, plen;
      peerlen = sizeof(peer);
      r = recvfrom(udp_fd, udp_buf, BUF_SIZE, 0,
        (struct sockaddr *)&peer, &peerlen);
      if (r < 0) {
        if (errno != EAGAIN && errno != EWOULDBLOCK) {
          perror("recvfrom udp_fd error");
        }
      }
      else if ((r >= HT2_HEADER_SIZE) &&
               (((unsigned char)udp_buf[HT2_OFF_FLAGS]) & HT2_FLAG_ANNOUNCE)) {
        /*
         * Hello / announcement: header-only packet that carries ONLY the
         * client's interface (VTI) IP. It keeps the session fresh and lets
         * the server reach the client itself even when it is idle.
         * Downstream subnets are still learned from data packets.
         */
        int family = (unsigned char)udp_buf[HT2_OFF_FAMILY];
        unsigned char caddr[16];
        int sidx;

        memset(caddr, 0, sizeof(caddr));
        memcpy(caddr, (unsigned char*)udp_buf + HT2_OFF_CLIENT_ADDR, 4);

        sidx = session_find_ep((struct sockaddr*)&peer);
        if (sidx < 0) {
          sidx = session_create((struct sockaddr*)&peer, peerlen);
        }
        if (sidx < 0) {
          printf("announce: session table full, dropped.\r\n");
        }
        else {
          ht2_session_t* s = &g_sessions[sidx];
          memcpy(&s->peer, &peer, peerlen);
          s->peerlen = peerlen;
          s->last_seen = now_secs();
          if ((HT2_FAMILY_IPV4 == family) &&
              (0 != (caddr[0] | caddr[1] | caddr[2] | caddr[3]))) {
            route_add(AF_INET, caddr, 32, sidx);
#if DEBUG_CIPHERING
            {
              char abuf[INET_ADDRSTRLEN];
              inet_ntop(AF_INET, caddr, abuf, sizeof(abuf));
              printf("announce: client interface %s refreshed.\r\n", abuf);
            }
#endif
          }
        }
      }
      else {
        plen = decrypt_packet(udp_buf, tun_buf, r);
        if (plen < 0) {
          /* Undecryptable/garbage datagram: drop silently. Enable
           * DEBUG_CIPHERING to print it while debugging. */
#if DEBUG_CIPHERING
          printf("decrypt failed[%d]\r\n", plen);
#endif
        }
        else if (plen > MTU) {
          printf("ingress: oversized inner packet dropped[%d].\r\n", plen);
        }
        else {
          int family = 0, addrlen = 0;
          unsigned char src[16], dst[16];
          if (0 != parse_ip((unsigned char*)tun_buf, plen, &family,
                  src, dst, &addrlen)) {
            printf("ingress: not an IP packet, dropped[%d].\r\n", plen);
          }
          else {
            /* Identify the sending client router by its UDP endpoint. */
            int sidx = session_find_ep((struct sockaddr*)&peer);
            if (sidx < 0) {
              sidx = session_create((struct sockaddr*)&peer, peerlen);
            }
            if (sidx < 0) {
              printf("ingress: session table full, dropped.\r\n");
            }
            else {
              ht2_session_t* s = &g_sessions[sidx];
              int didx = -1;

              /* Refresh endpoint + aging, learn route for the source. */
              memcpy(&s->peer, &peer, peerlen);
              s->peerlen = peerlen;
              s->last_seen = now_secs();
              s->rx_pkts++;
              route_learn(family, src, sidx);

              /* If the destination belongs to another client router,
               * forward it directly in user space; otherwise the kernel
               * routes/NATs it (Internet, server itself, ...). */
              didx = route_lookup(family, dst);
              if ((didx >= 0) && (didx != sidx)) {
                ht2_session_t* d = &g_sessions[didx];
                int clen = encrypt_packet(d, tun_buf, udp_buf, plen);
                if (clen > 0) {
                  int wr = sendto(udp_fd, udp_buf, clen, 0,
                    (const struct sockaddr *)&d->peer, d->peerlen);
                  if (wr < 0) {
                    perror("sendto (forward) error");
                  }
                  else {
                    d->tx_pkts++;
                    s->fwd_pkts++;
                  }
                }
              }
              else {
                if (write(tun_fd, tun_buf, plen) < 0) {
                  perror("write tun_fd error");
                }
              }
            }
          }
        }
      }
    }

    /*-----------------------------------------------------------------
     *  Egress: a packet the kernel wants to send out the tunnel.
     *----------------------------------------------------------------*/
    if (FD_ISSET(tun_fd, &readset)) {
      int r = read(tun_fd, tun_buf, MTU);
      if (r < 0) {
        if (errno != EAGAIN && errno != EWOULDBLOCK) {
          perror("read from tun_fd error");
        }
      }
      else if (r > 0) {
        int family = 0, addrlen = 0;
        unsigned char src[16], dst[16];
        if (0 != parse_ip((unsigned char*)tun_buf, r, &family,
                src, dst, &addrlen)) {
          printf("egress: not an IP packet, dropped[%d].\r\n", r);
        }
        else {
          int didx = route_lookup(family, dst);
          if (didx < 0) {
            /* Unknown destination: not yet learned, or spoofed. */
            char buf[INET6_ADDRSTRLEN];
            addr_str(family, dst, buf, sizeof(buf));
            printf("egress: no route for %s, dropped.\r\n", buf);
          }
          else {
            ht2_session_t* d = &g_sessions[didx];
            int clen = encrypt_packet(d, tun_buf, udp_buf, r);
            if (clen > 0) {
              int wr = sendto(udp_fd, udp_buf, clen, 0,
                (const struct sockaddr *)&d->peer, d->peerlen);
              if (wr < 0) {
                perror("sendto udp_fd error");
              }
              else {
                d->tx_pkts++;
              }
            }
          }
        }
      }
    }
  }

  close(tun_fd);
  close(udp_fd);

  cleanup_route_table();

  return 0;
}
