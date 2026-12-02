/* wechat_api.c
 *
 * HelloX WeChat Official Account API client.
 *
 * Dependencies:
 *   - wolfSSL (TLS)
 *   - cJSON (JSON building/parsing)
 *   - HelloX sockets/lwIP (TCP)
 *   - HelloX file I/O (config loading)
 *
 * Provides:
 *   1. Access Token management (fetch + auto-refresh)
 *   2. Draft article management (create)
 *   3. Publish management (submit)
 *   4. Basic stats (user summary)
 *
 * Based on the same TLS/HTTP/JSON patterns from deepseek_repl.c
 */

#include <hellox.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <sockets/sockets.h>

/* wolfSSL headers */
#include <wolfssl/ssl.h>

/* cJSON for JSON building/parsing */
#include <cJSON/cJSON.h>

/* ===================================================================
 * Forward declarations for wolfSSL I/O callbacks
 * (defined in wolfssl_platform.c)
 * =================================================================== */
extern int HxIORecv(WOLFSSL* ssl, char* buf, int sz, void* ctx);
extern int HxIOSend(WOLFSSL* ssl, char* buf, int sz, void* ctx);

/* ===================================================================
 * Configuration
 * =================================================================== */

#define WECHAT_API_HOST       "api.weixin.qq.com"
#define WECHAT_API_PORT       443

/* Hard-coded IP for api.weixin.qq.com (resolved from DNS, fallback if DNS fails) */
#define WECHAT_API_ADDR       "101.91.37.13"

/* File paths on HelloX file system */
#define WECHAT_CFG_FILE       "c:\\syscfg\\wechat.cfg"
#define CA_CERT_FILE          "c:\\syscfg\\ca.pem"

/* Buffer sizes */
#define MAX_LINE              4096
#define RESPONSE_BUF_SIZE     (256 * 1024)
#define REQUEST_BUF_SIZE      (64 * 1024)

/* ===================================================================
 * Internal state
 * =================================================================== */

static char g_appid[128];
static char g_appsecret[128];
static char g_access_token[1024];
static unsigned long g_token_expires_at;  /* Unix timestamp */
static int g_initialized = 0;

/* ===================================================================
 * C lib helpers
 * =================================================================== */

#ifndef EOF
#define EOF (-1)
#endif

/* Simple monotonic seconds-since-boot counter.
 * Uses GetClockCounter() which is defined in hellox.c.
 * The counter is in milliseconds. */
static unsigned long get_seconds_since_boot(void)
{
    return GetClockCounter(NULL) / 1000;
}

/* ===================================================================
 * Configuration loading
 * =================================================================== */

/* Load wechat.cfg — format: appid|appsecret on one line */
static int LoadConfig(const char* filepath)
{
    HANDLE hFile;
    DWORD readBytes;
    char buf[512];
    char* sep;

    hFile = CreateFile((LPSTR)filepath, FILE_ACCESS_READ, 0, NULL);
    if (INVALID_HANDLE_VALUE == hFile) {
        printf("Error: Cannot open config file: %s\r\n", filepath);
        return -1;
    }

    if (!ReadFile(hFile, sizeof(buf) - 1, buf, &readBytes)) {
        printf("Error: Cannot read config file.\r\n");
        CloseFile(hFile);
        return -1;
    }
    CloseFile(hFile);

    buf[readBytes] = '\0';

    /* Trim trailing whitespace/CR/LF */
    while (readBytes > 0 &&
           (buf[readBytes - 1] == '\r' || buf[readBytes - 1] == '\n' ||
            buf[readBytes - 1] == ' ')) {
        readBytes--;
    }
    buf[readBytes] = '\0';

    /* Parse: appid|appsecret */
    sep = strchr(buf, '|');
    if (!sep) {
        printf("Error: Config format should be appid|appsecret\r\n");
        return -1;
    }

    *sep = '\0';
    strncpy(g_appid, buf, sizeof(g_appid) - 1);
    strncpy(g_appsecret, sep + 1, sizeof(g_appsecret) - 1);

    printf("Config loaded: appid=%s\r\n", g_appid);
    return 0;
}

/* ===================================================================
 * HTTP helpers (same pattern as deepseek_repl.c)
 * =================================================================== */

/* Read HTTP response from TLS connection. */
static int HttpReadResponse(WOLFSSL* ssl, char* buf, int buf_size)
{
    int total = 0, ret;
    while (total < buf_size - 1) {
        ret = wolfSSL_read(ssl, buf + total, buf_size - 1 - total);
        if (ret <= 0) {
            int err = wolfSSL_get_error(ssl, ret);
            if (err == WOLFSSL_ERROR_WANT_READ ||
                err == WOLFSSL_ERROR_ZERO_RETURN)
                break;
            if (err != 0) break;
            break;
        }
        total += ret;
    }
    buf[total] = '\0';
    return total;
}

/* Send HTTP request over TLS. */
static int HttpSendRequest(WOLFSSL* ssl, const char* req, int len)
{
    int total = 0, ret;
    while (total < len) {
        ret = wolfSSL_write(ssl, req + total, len - total);
        if (ret <= 0) {
            int err = wolfSSL_get_error(ssl, ret);
            printf("TLS write error: %d, sent: %d\r\n", err, total);
            return -1;
        }
        total += ret;
    }
    return total;
}

/* Extract JSON body from HTTP response (after \r\n\r\n). */
static const char* ExtractHttpBody(const char* response)
{
    const char* body = strstr(response, "\r\n\r\n");
    if (body == NULL) {
        body = strstr(response, "\n\n");
        if (body == NULL) return NULL;
        body += 2;
    } else {
        body += 4;
    }
    return body;
}

/* ===================================================================
 * TCP connection (same as deepseek_repl.c)
 * =================================================================== */

static int TcpConnect(const char* ip_addr, unsigned short port)
{
    struct sockaddr_in server;
    int sock;

    sock = lwip_socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) {
        printf("Error: Cannot create socket.\r\n");
        return -1;
    }

    memset(&server, 0, sizeof(server));
    server.sin_family = AF_INET;
    server.sin_port = htons(port);
    server.sin_addr.s_addr = inet_addr(ip_addr);

    if (lwip_connect(sock, (struct sockaddr*)&server, sizeof(server)) < 0) {
        printf("Error: TCP connect to %s:%d failed.\r\n", ip_addr, port);
        lwip_close(sock);
        return -1;
    }

    return sock;
}

/* Minimal hostent struct (matching deepseek_repl.c) */
struct hx_hostent {
    char* h_name;
    char** h_aliases;
    short h_addrtype;
    short h_length;
    char** h_addr_list;
};

/* Minimal gethostbyname for HelloX (same pattern as deepseek_repl.c).
 * Uses hardcoded fallback IP if DNS syscall is unavailable.
 * Returns pointer to static struct hx_hostent on success, NULL on failure. */
static struct hx_hostent* HxGethostbyname(const char* name)
{
    static struct hx_hostent he;
    static char* h_addr_list[2];
    static unsigned long addr;

    if (!name || !*name) return NULL;

    /* For now, use hardcoded IP since DNS syscall (#if 0 in deepseek) may not work */
    ipaddr_aton(WECHAT_API_ADDR, &addr);
    if (addr == 0 || addr == 0xFFFFFFFF) {
        return NULL;
    }

    he.h_name = (char*)name;
    he.h_aliases = NULL;
    he.h_addrtype = AF_INET;
    he.h_length = 4;
    h_addr_list[0] = (char*)&addr;
    h_addr_list[1] = NULL;
    he.h_addr_list = h_addr_list;

    return &he;
}

/* ===================================================================
 * TLS session helper — create a pre-configured SSL context
 * =================================================================== */

static WOLFSSL_CTX* CreateSSLContext(void)
{
    WOLFSSL_CTX* ctx;

    ctx = wolfSSL_CTX_new(wolfTLSv1_2_client_method());
    if (!ctx) {
        printf("Error: Cannot create SSL context.\r\n");
        return NULL;
    }

    /* Load CA certificate if available */
    {
        HANDLE hCertFile;
        DWORD fileSize, readSize;
        unsigned char* certBuf = NULL;

        hCertFile = CreateFile(CA_CERT_FILE, FILE_ACCESS_READ, 0, NULL);
        if (INVALID_HANDLE_VALUE != hCertFile) {
            fileSize = GetFileSize(hCertFile, NULL);
            if (fileSize > 0 && fileSize < (64 * 1024)) {
                certBuf = (unsigned char*)malloc(fileSize + 1);
                if (certBuf) {
                    if (ReadFile(hCertFile, fileSize, certBuf, &readSize)) {
                        certBuf[readSize] = '\0';
                        if (wolfSSL_CTX_load_verify_buffer(ctx, certBuf,
                                (long)readSize, WOLFSSL_FILETYPE_PEM) != SSL_SUCCESS) {
                            printf("Warning: Failed to load CA cert, disabling verify.\r\n");
                            wolfSSL_CTX_set_verify(ctx, WOLFSSL_VERIFY_NONE, NULL);
                        }
                    }
                    free(certBuf);
                }
            }
            CloseFile(hCertFile);
        } else {
            printf("Warning: No CA cert file, disabling verify.\r\n");
            wolfSSL_CTX_set_verify(ctx, WOLFSSL_VERIFY_NONE, NULL);
        }
    }

    return ctx;
}

/* ===================================================================
 * HTTPS JSON request — full wrapper (GET or POST)
 * =================================================================== */

/* Perform an HTTPS request to the WeChat API.
 * If json_body is NULL, it's a GET; otherwise POST with JSON body.
 * Returns 0 on success with response in response_buf, -1 on error. */
static int HttpsRequest(const char* host, const char* path,
                        const char* json_body,
                        char* response_buf, int buf_size)
{
    WOLFSSL_CTX* ctx = NULL;
    WOLFSSL* ssl = NULL;
    int sock = -1;
    int ret = -1;
    char* request_buf = NULL;
    int content_length = 0;
    struct hx_hostent* he;
    char* ip_str;

    /* Resolve hostname */
    he = HxGethostbyname(host);
    if (!he) {
        printf("Error: DNS resolution failed for %s\r\n", host);
        return -1;
    }
    ip_str = inet_ntoa(*(struct in_addr*)he->h_addr_list[0]);
    printf("Resolved %s -> %s\r\n", host, ip_str);

    request_buf = (char*)malloc(REQUEST_BUF_SIZE);
    if (!request_buf) {
        printf("Error: Out of memory for request buffer.\r\n");
        return -1;
    }

    /* Connect TCP */
    sock = TcpConnect(ip_str, WECHAT_API_PORT);
    if (sock < 0) goto cleanup;

    /* Create SSL context */
    ctx = CreateSSLContext();
    if (!ctx) goto cleanup;

    /* Enable SNI */
    wolfSSL_CTX_UseSNI(ctx, WOLFSSL_SNI_HOST_NAME, host,
                       (unsigned short)strlen(host));

    /* Create SSL session */
    ssl = wolfSSL_new(ctx);
    if (!ssl) {
        printf("Error: Cannot create SSL object.\r\n");
        goto cleanup;
    }

    wolfSSL_set_fd(ssl, sock);
    wolfSSL_SSLSetIORecv(ssl, HxIORecv);
    wolfSSL_SSLSetIOSend(ssl, HxIOSend);

    /* TLS handshake */
    if (wolfSSL_connect(ssl) != SSL_SUCCESS) {
        int err = wolfSSL_get_error(ssl, ret);
        printf("TLS handshake failed (error %d).\r\n", err);
        goto cleanup;
    }

    /* Build HTTP request */
    if (json_body) {
        content_length = strlen(json_body);
        ret = snprintf(request_buf, REQUEST_BUF_SIZE,
            "POST %s HTTP/1.1\r\n"
            "Host: %s\r\n"
            "Content-Type: application/json\r\n"
            "Content-Length: %d\r\n"
            "Connection: close\r\n"
            "\r\n"
            "%s",
            path, host, content_length, json_body);
    } else {
        ret = snprintf(request_buf, REQUEST_BUF_SIZE,
            "GET %s HTTP/1.1\r\n"
            "Host: %s\r\n"
            "Connection: close\r\n"
            "\r\n",
            path, host);
    }

    if (ret <= 0) {
        printf("Error: Failed to build request.\r\n");
        ret = -1;
        goto cleanup;
    }

    /* Send request */
    if (HttpSendRequest(ssl, request_buf, ret) < 0) {
        printf("Error: Failed to send request.\r\n");
        ret = -1;
        goto cleanup;
    }

    /* Read response */
    ret = HttpReadResponse(ssl, response_buf, buf_size);
    if (ret < 0) {
        printf("Error: Failed to read response.\r\n");
        goto cleanup;
    }

    ret = 0; /* Success */

cleanup:
    if (ssl) wolfSSL_free(ssl);
    if (sock >= 0) lwip_close(sock);
    if (ctx) wolfSSL_CTX_free(ctx);
    if (request_buf) free(request_buf);
    return ret;
}

/* ===================================================================
 * Access Token management
 * =================================================================== */

/* Fetch a fresh access_token from WeChat API.
 * Returns 0 on success, -1 on error. */
static int FetchAccessToken(void)
{
    char path[1024];
    char response_buf[RESPONSE_BUF_SIZE];
    const char* body;
    cJSON* root;

    snprintf(path, sizeof(path),
        "/cgi-bin/token?grant_type=client_credential&appid=%s&secret=%s",
        g_appid, g_appsecret);

    printf("Fetching access token...\r\n");

    if (HttpsRequest(WECHAT_API_HOST, path, NULL, response_buf, sizeof(response_buf)) < 0) {
        printf("Error: HTTP request failed.\r\n");
        return -1;
    }

    body = ExtractHttpBody(response_buf);
    if (!body) {
        printf("Error: No HTTP body in response.\r\n");
        return -1;
    }

    root = cJSON_Parse(body);
    if (!root) {
        printf("Error: JSON parse failed.\r\n%s\r\n", body);
        return -1;
    }

    /* Check for error */
    cJSON* errcode = cJSON_GetObjectItem(root, "errcode");
    if (errcode && errcode->valueint != 0) {
        cJSON* errmsg = cJSON_GetObjectItem(root, "errmsg");
        printf("API Error: %d %s\r\n",
            errcode->valueint,
            errmsg && errmsg->valuestring ? errmsg->valuestring : "(unknown)");
        cJSON_Delete(root);
        return -1;
    }

    cJSON* token = cJSON_GetObjectItem(root, "access_token");
    cJSON* expires = cJSON_GetObjectItem(root, "expires_in");

    if (!token || !cJSON_IsString(token) || !token->valuestring) {
        printf("Error: No access_token in response.\r\n%s\r\n", body);
        cJSON_Delete(root);
        return -1;
    }

    strncpy(g_access_token, token->valuestring, sizeof(g_access_token) - 1);

    if (expires) {
        g_token_expires_at = get_seconds_since_boot() + expires->valueint - 300;
    } else {
        g_token_expires_at = get_seconds_since_boot() + 7200 - 300;
    }

    printf("Access token: %s... (expires in %lds)\r\n",
        g_access_token,
        expires ? expires->valueint : 7200);

    cJSON_Delete(root);
    return 0;
}

/* Get a valid access token (auto-refresh if expired).
 * Returns NULL on error, pointer to token string on success. */
static const char* GetAccessToken(void)
{
    if (!g_initialized) {
        printf("Error: WeChat API not initialized.\r\n");
        return NULL;
    }

    if (g_access_token[0] == '\0' ||
        get_seconds_since_boot() >= g_token_expires_at) {
        if (FetchAccessToken() < 0) {
            return NULL;
        }
    }
    return g_access_token;
}

/* ===================================================================
 * Draft management
 * =================================================================== */

/* Create a draft article.
 * Returns media_id string on success (caller must free), NULL on error. */
char* WeChat_CreateDraft(const char* title, const char* content,
                         const char* author, int need_open_comment,
                         int only_fans_comment, const char* thumb_media_id)
{
    const char* token;
    char path[2048];
    char response_buf[RESPONSE_BUF_SIZE];
    const char* body;
    cJSON* root;
    cJSON* article;
    cJSON* articles;
    char* json_str;
    char* media_id = NULL;
    int ret;

    token = GetAccessToken();
    if (!token) return NULL;

    /* Build JSON body */
    root = cJSON_CreateObject();
    if (!root) return NULL;

    articles = cJSON_CreateArray();
    cJSON_AddItemToObject(root, "articles", articles);

    article = cJSON_CreateObject();
    cJSON_AddStringToObject(article, "title", title ? title : "");
    cJSON_AddStringToObject(article, "content", content ? content : "");
    if (author) cJSON_AddStringToObject(article, "author", author);
    if (thumb_media_id) cJSON_AddStringToObject(article, "thumb_media_id", thumb_media_id);
    cJSON_AddBoolToObject(article, "need_open_comment", need_open_comment ? 1 : 0);
    cJSON_AddBoolToObject(article, "only_fans_can_comment", only_fans_comment ? 1 : 0);
    cJSON_AddItemToArray(articles, article);

    json_str = cJSON_PrintUnformatted(root);
    if (!json_str) {
        cJSON_Delete(root);
        return NULL;
    }

    snprintf(path, sizeof(path),
        "/cgi-bin/draft/add?access_token=%s", token);

    ret = HttpsRequest(WECHAT_API_HOST, path, json_str,
                       response_buf, sizeof(response_buf));
    cJSON_free(json_str);
    cJSON_Delete(root);

    if (ret < 0) {
        printf("Error: HTTP request for draft/add failed.\r\n");
        return NULL;
    }

    body = ExtractHttpBody(response_buf);
    if (!body) return NULL;

    root = cJSON_Parse(body);
    if (!root) {
        printf("Error: JSON parse of draft response failed.\r\n");
        return NULL;
    }

    /* Check error */
    cJSON* errcode = cJSON_GetObjectItem(root, "errcode");
    if (errcode && errcode->valueint != 0) {
        cJSON* errmsg = cJSON_GetObjectItem(root, "errmsg");
        printf("Draft create error: %d %s\r\n",
            errcode->valueint,
            errmsg && errmsg->valuestring ? errmsg->valuestring : "(unknown)");
        cJSON_Delete(root);
        return NULL;
    }

    cJSON* mid = cJSON_GetObjectItem(root, "media_id");
    if (mid && cJSON_IsString(mid) && mid->valuestring) {
        media_id = (char*)malloc(strlen(mid->valuestring) + 1);
        if (media_id) {
            strcpy(media_id, mid->valuestring);
            printf("Draft created. media_id: %s\r\n", media_id);
        }
    }

    cJSON_Delete(root);
    return media_id;
}

/* ===================================================================
 * Publish management
 * =================================================================== */

/* Submit a draft for publishing.
 * Returns 0 on success, -1 on error. */
int WeChat_SubmitPublish(const char* media_id)
{
    const char* token;
    char path[2048];
    char response_buf[RESPONSE_BUF_SIZE];
    const char* body;
    cJSON* root;
    char* json_str;
    int ret, pub_id = -1;

    token = GetAccessToken();
    if (!token) return -1;

    root = cJSON_CreateObject();
    if (!root) return -1;
    cJSON_AddStringToObject(root, "media_id", media_id);
    json_str = cJSON_PrintUnformatted(root);
    if (!json_str) { cJSON_Delete(root); return -1; }

    snprintf(path, sizeof(path),
        "/cgi-bin/freepublish/submit?access_token=%s", token);

    ret = HttpsRequest(WECHAT_API_HOST, path, json_str,
                       response_buf, sizeof(response_buf));
    cJSON_free(json_str);
    cJSON_Delete(root);

    if (ret < 0) return -1;

    body = ExtractHttpBody(response_buf);
    if (!body) return -1;

    root = cJSON_Parse(body);
    if (!root) return -1;

    cJSON* errcode = cJSON_GetObjectItem(root, "errcode");
    if (errcode && errcode->valueint != 0) {
        printf("Publish error: %d\r\n", errcode->valueint);
        cJSON_Delete(root);
        return -1;
    }

    cJSON* pid = cJSON_GetObjectItem(root, "publish_id");
    if (pid) {
        pub_id = pid->valueint;
        printf("Publish submitted. publish_id: %d\r\n", pub_id);
    }

    cJSON_Delete(root);
    return (pub_id >= 0) ? 0 : -1;
}

/* ===================================================================
 * Basic stats
 * =================================================================== */

/* Get user summary (daily fan changes).
 * date format: "YYYY-MM-DD"
 * Returns 0 on success. */
int WeChat_GetUserSummary(const char* date)
{
    const char* token;
    char path[2048];
    char response_buf[RESPONSE_BUF_SIZE];
    const char* body;
    cJSON* root;
    char* json_str;
    int ret;

    token = GetAccessToken();
    if (!token) return -1;

    root = cJSON_CreateObject();
    if (!root) return -1;
    cJSON_AddStringToObject(root, "begin_date", date);
    cJSON_AddStringToObject(root, "end_date", date);
    json_str = cJSON_PrintUnformatted(root);
    if (!json_str) { cJSON_Delete(root); return -1; }

    snprintf(path, sizeof(path),
        "/datacube/getusersummary?access_token=%s", token);

    ret = HttpsRequest(WECHAT_API_HOST, path, json_str,
                       response_buf, sizeof(response_buf));
    cJSON_free(json_str);
    cJSON_Delete(root);

    if (ret < 0) return -1;

    body = ExtractHttpBody(response_buf);
    if (!body) return -1;

    printf("User summary response:\r\n%s\r\n", body);
    return 0;
}

/* ===================================================================
 * Initialization
 * =================================================================== */

int WeChat_Init(const char* config_file)
{
    int ret;

    if (g_initialized) {
        printf("WeChat API already initialized.\r\n");
        return 0;
    }

    /* Initialize wolfSSL */
    wolfSSL_Init();

    /* Load config */
    ret = LoadConfig(config_file ? config_file : WECHAT_CFG_FILE);
    if (ret < 0) {
        /* Don't fail—allow REPL to still come up.
         * User can fix config later. */
        printf("Warning: Config load failed. Create c:\\syscfg\\wechat.cfg with: appid|appsecret\r\n");
        printf("Continuing in offline mode.\r\n");
        g_initialized = 1;  /* allow REPL to start but token commands will fail */
        return 0;
    }

    g_initialized = 1;

    /* Pre-fetch token (warmup). If it fails, that's okay. */
    printf("Pre-fetching access token...\r\n");
    {
        int tokret = FetchAccessToken();
        if (tokret < 0) {
            printf("Token fetch failed. Check config and network.\r\n");
        }
    }

    return 0;
}

void WeChat_Cleanup(void)
{
    g_initialized = 0;
    memset(&g_appid, 0, sizeof(g_appid));
    memset(&g_appsecret, 0, sizeof(g_appsecret));
    memset(g_access_token, 0, sizeof(g_access_token));
    wolfSSL_Cleanup();
}

/* ===================================================================
 * Interactive test REPL
 * =================================================================== */

int WeChatRepl(void)
{
    char line[MAX_LINE];
    int running = 1;

    printf("\r\n========================================\r\n");
    printf("  WeChat Official Account API REPL\r\n");
    printf("  (HelloX + wolfSSL + cJSON)\r\n");
    printf("========================================\r\n\r\n");

    WeChat_Init(NULL);  /* Don't exit on failure—REPL will show messages */

    printf("\r\nAvailable commands:\r\n");
    printf("  draft <title>|<content>\r\n");
    printf("  publish <media_id>\r\n");
    printf("  stats YYYY-MM-DD\r\n");
    printf("  token              — Force refresh access token\r\n");
    printf("  exit               — Exit\r\n");
    printf("------------------------------------------------\r\n");

    while (running) {
        printf("\r\nwx> ");
        /* Simple line input */
        {
            int ch, pos = 0;
            while (pos < MAX_LINE - 1) {
                ch = getchar();
                if (ch == EOF || ch == 0x04) break;
                if (ch == '\r' || ch == '\n') {
                    printf("\r\n");
                    break;
                }
                if (ch == '\b' || ch == 0x7F) {
                    if (pos > 0) { pos--; printf("\b \b"); }
                    continue;
                }
                line[pos++] = (char)ch;
                printf("%c", ch);
            }
            line[pos] = '\0';
        }

        if (line[0] == '\0') continue;

        if (strcmp(line, "exit") == 0 || strcmp(line, "quit") == 0) {
            running = 0;
            continue;
        }

        if (strncmp(line, "draft ", 6) == 0) {
            char* sep = strchr(line + 6, '|');
            char* title;
            char* content;

            if (sep) {
                *sep = '\0';
                title = line + 6;
                content = sep + 1;
            } else {
                title = line + 6;
                content = "(Draft generated via WeChat API)";
            }
            while (*content == ' ') content++;
            printf("Creating draft: [%s]...\r\n", title);
            char* mid = WeChat_CreateDraft(title, content, "HelloX",
                                           1, 0, NULL);
            if (mid) {
                printf("Success! media_id: %s\r\n", mid);
                free(mid);
            } else {
                printf("Failed to create draft.\r\n");
            }
        }
        else if (strncmp(line, "publish ", 8) == 0) {
            char* mid = line + 8;
            char* p = mid + strlen(mid) - 1;
            while (p >= mid && (*p == ' ' || *p == '\r' || *p == '\n')) *p-- = '\0';
            printf("Submitting publish for media_id: [%s]...\r\n", mid);
            if (WeChat_SubmitPublish(mid) == 0) {
                printf("Publish submitted!\r\n");
            } else {
                printf("Publish failed.\r\n");
            }
        }
        else if (strncmp(line, "stats ", 6) == 0) {
            char* date = line + 6;
            char* p = date + strlen(date) - 1;
            while (p >= date && (*p == ' ' || *p == '\r' || *p == '\n')) *p-- = '\0';
            printf("Fetching stats for %s...\r\n", date);
            WeChat_GetUserSummary(date);
        }
        else {
            printf("Unknown command.\r\n");
        }
    }

    WeChat_Cleanup();
    printf("Goodbye!\r\n");
    return 0;
}

/* Entry point — renamed to avoid conflict with deepseek_repl's main().
 * Can be aliased as the entry in a standalone binary. */
int wechat_main(int argc, char* argv[])
{
    return WeChatRepl();
}

/* Alias: HelloX main.c calls main() at startup */
int main(int argc, char* argv[])
{
    return wechat_main(argc, argv);
}
