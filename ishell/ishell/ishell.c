/* ishell.c - Intent Shell engine for HelloX
 *
 * Integrates gshell's command dispatcher with DeepSeek LLM.
 * When a user enters text not found in the command table:
 *
 *   1. Build a system prompt listing all available commands
 *   2. Append the user's input as the user message
 *   3. Send via HTTPS POST to DeepSeek Chat API
 *   4. Parse the response JSON for content
 *   5. Extract [ANSWER]...[/ANSWER] or [SHELL]...[/SHELL]
 *   6. For ANSWER: print text to terminal
 *   7. For SHELL: exec each command line via cmd_dispatch
 *
 * If the network or API key is unavailable, silently return ISHELL_NO_ACTION
 * so the caller can fall back to "unknown command".
 */

#include "ishell.h"
#include "../gshell/gshell/terminal.h"
#include "../gshell/gshell/cmd.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <hellox.h>
#include <sockets/sockets.h>
#include <wolfssl/ssl.h>
#include <cJSON/cJSON.h>

/* ===================================================================
 * Forward declarations for wolfSSL I/O callbacks
 * =================================================================== */
extern int HxIORecv(WOLFSSL* ssl, char* buf, int sz, void* ctx);
extern int HxIOSend(WOLFSSL* ssl, char* buf, int sz, void* ctx);

/* ===================================================================
 * Internal state
 * =================================================================== */

static int g_initialized = 0;
static char g_api_key[ISHELL_API_KEY_MAX];
static char* g_sysprompt = NULL;  /* cached system prompt */

/* ===================================================================
 * Cursor display helpers (draw to framebuffer while waiting)
 * Note: these display directly to the terminal framebuffer for
 * the "[sysbrain] thinking..." indicator.
 * =================================================================== */

/* Show "thinking" indicator. Uses term_puts since we're in terminal mode. */
static void show_thinking(void) {
    term_set_attr(ATTR_OUTPUT);
    term_puts("[sysbrain] thinking");
    term_newline();
}

/* Hide the thinking indicator by erasing the "thinking" line.
 * Called before outputting the actual response. */
static void hide_thinking(void) {
    term_backspace();
    term_puts("\r");
    /* Clear the "thinking" line by overwriting with spaces */
    term_set_attr(ATTR_OUTPUT);
    term_puts("                          \r");
    /* Move cursor back to the start of the line */
    // term_putchar('\r');  // Already done above... just clear.
}

/* ===================================================================
 * API Key loading
 * =================================================================== */

static int LoadApiKey(const char* filepath) {
    HANDLE hFile;
    DWORD read_bytes;

    hFile = CreateFile((LPSTR)filepath, FILE_ACCESS_READ, 0, NULL);
    if (INVALID_HANDLE_VALUE == hFile) {
        return -1;
    }

    if (!ReadFile(hFile, ISHELL_API_KEY_MAX - 1, g_api_key, &read_bytes)) {
        CloseFile(hFile);
        return -1;
    }
    CloseFile(hFile);

    /* Trim trailing whitespace/CR/LF */
    while (read_bytes > 0 &&
           (g_api_key[read_bytes - 1] == '\r' ||
            g_api_key[read_bytes - 1] == '\n' ||
            g_api_key[read_bytes - 1] == ' ')) {
        read_bytes--;
    }
    g_api_key[read_bytes] = '\0';

    if (read_bytes == 0) return -1;
    return 0;
}

/* ===================================================================
 * System prompt builder
 * =================================================================== */

/* Build the full system prompt by listing all available commands from
 * cmd.c and appending the suffix.
 * Caller must free the returned string. */
static const char* build_sysprompt(void) {
    char* buf;
    int len, i;

    /* Estimate size: prefix + all commands (~50 bytes each) + suffix */
    len = strlen(ISHELL_SYSPROMPT_PREFIX) +
          g_cmd_count * 60 +
          strlen(ISHELL_SYSPROMPT_SUFFIX) + 256;

    buf = (char*)malloc(len);
    if (!buf) return NULL;

    /* Build prompt */
    char* p = buf;
    const char* s = ISHELL_SYSPROMPT_PREFIX;
    while (*s) *p++ = *s++;

    for (i = 0; i < g_cmd_count; i++) {
        /* Format: "  cmd_name   - help_text\n" */
        char line[80];
        int n = snprintf(line, sizeof(line), "  %s  - %s\n",
                         g_cmd_table[i].name, g_cmd_table[i].help);
        if (n > 0) {
            char* lp = line;
            while (*lp) *p++ = *lp++;
        }
    }

    s = ISHELL_SYSPROMPT_SUFFIX;
    while (*s) *p++ = *s++;
    *p = '\0';

    return buf;
}

/* ===================================================================
 * TCP connect helper
 * =================================================================== */

static int TcpConnect(const char* host, unsigned short port) {
    struct sockaddr_in server;
    int sock;

    sock = lwip_socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) return -1;

    memset(&server, 0, sizeof(server));
    server.sin_family = AF_INET;
    server.sin_port = htons(port);
    server.sin_addr.s_addr = inet_addr(host);

    if (lwip_connect(sock, (struct sockaddr*)&server, sizeof(server)) < 0) {
        lwip_close(sock);
        return -1;
    }

    return sock;
}

/* ===================================================================
 * HTTP request building
 * =================================================================== */

static int BuildHttpRequest(char* request_buf, int buf_size,
                            const char* api_key,
                            const char* sysprompt,
                            const char* user_message) {
    cJSON* root;
    cJSON* messages;
    cJSON* sys_msg;
    cJSON* user_msg;
    char* json_str;
    int content_length;
    int written;

    root = cJSON_CreateObject();
    if (!root) return -1;

    cJSON_AddStringToObject(root, "model", "deepseek-chat");

    messages = cJSON_CreateArray();
    cJSON_AddItemToObject(root, "messages", messages);

    /* System message with command list */
    sys_msg = cJSON_CreateObject();
    cJSON_AddStringToObject(sys_msg, "role", "system");
    cJSON_AddStringToObject(sys_msg, "content", sysprompt);
    cJSON_AddItemToArray(messages, sys_msg);

    /* User message */
    user_msg = cJSON_CreateObject();
    cJSON_AddStringToObject(user_msg, "role", "user");
    cJSON_AddStringToObject(user_msg, "content", user_message);
    cJSON_AddItemToArray(messages, user_msg);

    /* No streaming */
    cJSON_AddBoolToObject(root, "stream", 0);

    json_str = cJSON_PrintUnformatted(root);
    if (!json_str) {
        cJSON_Delete(root);
        return -1;
    }

    content_length = strlen(json_str);

    written = snprintf(request_buf, buf_size,
        "POST %s HTTP/1.1\r\n"
        "Host: %s\r\n"
        "Content-Type: application/json\r\n"
        "Authorization: Bearer %s\r\n"
        "Content-Length: %d\r\n"
        "Connection: close\r\n"
        "\r\n"
        "%s",
        DEEPSEEK_API_PATH,
        DEEPSEEK_HOST,
        api_key,
        content_length,
        json_str);

    cJSON_free(json_str);
    cJSON_Delete(root);

    return written;
}

/* ===================================================================
 * TLS/HTTP send/recv helpers
 * =================================================================== */

static int SendHttpRequest(WOLFSSL* ssl, const char* request, int len) {
    int total_sent = 0;
    int ret;

    while (total_sent < len) {
        ret = wolfSSL_write(ssl, request + total_sent, len - total_sent);
        if (ret <= 0) return -1;
        total_sent += ret;
    }
    return total_sent;
}

static int ReadHttpResponse(WOLFSSL* ssl, char* response_buf, int buf_size) {
    int total_read = 0;
    int ret;

    while (total_read < buf_size - 1) {
        ret = wolfSSL_read(ssl, response_buf + total_read,
                           buf_size - 1 - total_read);
        if (ret <= 0) {
            int err = wolfSSL_get_error(ssl, ret);
            if (err == WOLFSSL_ERROR_WANT_READ ||
                err == WOLFSSL_ERROR_ZERO_RETURN)
                break;
            if (err != 0) break;
            break;
        }
        total_read += ret;
    }

    response_buf[total_read] = '\0';
    return total_read;
}

/* ===================================================================
 * HTTP body extraction
 * =================================================================== */

static const char* ExtractHttpBody(const char* response) {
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

/* Dechunk a chunked Transfer-Encoding body in-place. */
static char* DechunkBody(char* body) {
    char* src = body;
    char* dst = body;

    while (*src) {
        int size = 0;
        if (*src >= '0' && *src <= '9') size = *src - '0';
        else if (*src >= 'a' && *src <= 'f') size = *src - 'a' + 10;
        else if (*src >= 'A' && *src <= 'F') size = *src - 'A' + 10;
        else break;

        src++;
        while ((*src >= '0' && *src <= '9') ||
               (*src >= 'a' && *src <= 'f') ||
               (*src >= 'A' && *src <= 'F')) {
            size = (size << 4) | (*src >= '0' && *src <= '9' ? *src - '0' :
                   *src >= 'a' && *src <= 'f' ? *src - 'a' + 10 : *src - 'A' + 10);
            src++;
        }

        if (*src == '\r') src++;
        if (*src == '\n') src++;
        if (size == 0) break;

        for (int i = 0; i < size; i++) *dst++ = *src++;
        if (*src == '\r') src++;
        if (*src == '\n') src++;
    }
    *dst = '\0';
    return body;
}

/* ===================================================================
 * Parse DeepSeek response and extract assistant content
 * Returns malloc'd string with the content, or NULL on error.
 * Caller must free.
 * =================================================================== */

static char* ExtractAssistantContent(const char* body) {
    cJSON* root;
    cJSON* choices;
    cJSON* choice;
    cJSON* message;
    cJSON* content;
    char* result = NULL;

    root = cJSON_Parse(body);
    if (!root) return NULL;

    /* Check for error */
    cJSON* error = cJSON_GetObjectItem(root, "error");
    if (error) {
        cJSON* err_msg = cJSON_GetObjectItem(error, "message");
        if (err_msg && cJSON_IsString(err_msg)) {
            /* Print error to terminal later */
        }
        cJSON_Delete(root);
        return NULL;
    }

    choices = cJSON_GetObjectItem(root, "choices");
    if (!choices || !cJSON_IsArray(choices) || cJSON_GetArraySize(choices) == 0) {
        cJSON_Delete(root);
        return NULL;
    }

    choice = cJSON_GetArrayItem(choices, 0);
    if (!choice) { cJSON_Delete(root); return NULL; }

    /* Try message.content (non-streaming) */
    message = cJSON_GetObjectItem(choice, "message");
    if (message) {
        content = cJSON_GetObjectItem(message, "content");
        if (content && cJSON_IsString(content) && content->valuestring) {
            result = (char*)malloc(strlen(content->valuestring) + 1);
            if (result) strcpy(result, content->valuestring);
            cJSON_Delete(root);
            return result;
        }
    }

    /* Try delta.content (streaming fallback) */
    cJSON* delta = cJSON_GetObjectItem(choice, "delta");
    if (delta) {
        content = cJSON_GetObjectItem(delta, "content");
        if (content && cJSON_IsString(content) && content->valuestring) {
            result = (char*)malloc(strlen(content->valuestring) + 1);
            if (result) strcpy(result, content->valuestring);
            cJSON_Delete(root);
            return result;
        }
    }

    /* Try text field */
    content = cJSON_GetObjectItem(choice, "text");
    if (content && cJSON_IsString(content) && content->valuestring) {
        result = (char*)malloc(strlen(content->valuestring) + 1);
        if (result) strcpy(result, content->valuestring);
        cJSON_Delete(root);
        return result;
    }

    cJSON_Delete(root);
    return NULL;
}

/* ===================================================================
 * Response parsing: extract tags from LLM response
 * =================================================================== */

/* Find the first occurrence of a tag in content.
 * Returns the address after the tag, or NULL. */
static const char* find_tag(const char* content, const char* tag) {
    return strstr(content, tag);
}

/* Find the end tag and null-terminate at that point.
 * Returns pointer to the tag start (content after the end mark). */
static const char* extract_between(const char* content,
                                    const char* start_tag,
                                    const char* end_tag) {
    const char* start = strstr(content, start_tag);
    if (!start) return NULL;

    start += strlen(start_tag);
    /* Skip leading whitespace/newlines */
    while (*start == ' ' || *start == '\t' || *start == '\r' || *start == '\n')
        start++;

    const char* end = strstr(start, end_tag);
    if (!end) return NULL;

    /* We need a mutable copy. For now return the pointer and
     * let the caller handle the null termination. */
    return (char*)start;  /* caller will use the length = (end - start) */
}

/* ===================================================================
 * Execute a command line via cmd_dispatch
 * =================================================================== */

static void execute_shell_line(const char* line_start, int len) {
    char buf[256];
    int i;

    if (len <= 0 || len > 255) return;

    for (i = 0; i < len; i++) {
        buf[i] = line_start[i];
    }
    buf[len] = '\0';

    /* Skip leading/trailing whitespace */
    char* start = buf;
    char* end = buf + len - 1;

    while (*start == ' ' || *start == '\t') start++;
    while (end > start && (*end == ' ' || *end == '\t' || *end == '\r')) end--;
    *(end + 1) = '\0';

    if (*start == '\0') return;

    /* Print a mini prompt before the command so user sees what's happening */
    term_set_attr(ATTR_OUTPUT);
    term_puts("$ ");
    term_set_attr(ATTR_INPUT);
    term_puts(start);
    term_newline();

    /* Execute the command */
    term_set_attr(ATTR_OUTPUT);
    cmd_dispatch(start);
}

/* Execute all commands in a [SHELL] block.
 * The content is the text between [SHELL] and [/SHELL]. */
static void execute_shell_block(const char* content) {
    const char* end = strstr(content, ISHELL_TAG_SHELL_END);
    int len;
    const char* line_start, *p;

    if (!end) return;  /* no closing tag */

    len = (int)(end - content);

    /* Iterate line by line */
    line_start = content;
    p = content;

    while (p < content + len) {
        if (*p == '\n') {
            execute_shell_line(line_start, (int)(p - line_start));
            p++;
            line_start = p;
        } else {
            p++;
        }
    }

    /* Last line (if no trailing newline) */
    if (line_start < content + len) {
        execute_shell_line(line_start, (int)(content + len - line_start));
    }
}

/* Display an [ANSWER] block as terminal output.
 * Returns 0 if displayed, -1 if no answer tag found. */
static int display_answer_block(const char* assistant_content) {
    const char* start_tag = ISHELL_TAG_ANSWER_START;
    const char* start = strstr(assistant_content, start_tag);

    if (!start) return -1;

    start += strlen(start_tag);
    /* Skip leading whitespace/newlines */
    while (*start == ' ' || *start == '\t' || *start == '\r' || *start == '\n')
        start++;

    const char* end = strstr(start, ISHELL_TAG_ANSWER_END);
    if (!end) {
        /* No closing tag — show everything after start tag */
        term_set_attr(ATTR_OUTPUT);
        term_puts(start);
        term_newline();
        return 0;
    }

    /* Extract text between tags */
    int len = (int)(end - start);
    char* buf = (char*)malloc(len + 1);
    if (!buf) return -1;

    int i;
    for (i = 0; i < len; i++) buf[i] = start[i];
    buf[len] = '\0';

    term_set_attr(ATTR_OUTPUT);
    term_puts(buf);
    term_newline();

    free(buf);
    return 0;
}

/* ===================================================================
 * Check if a string looks like a raw command (not natural language)
 * Crude heuristic: starts with a known command name.
 * =================================================================== */

static int is_known_command(const char* input) {
    char first_word[64];
    const char* p = input;
    int i = 0;

    while (*p && *p != ' ' && *p != '\t' && i < 63) {
        first_word[i++] = *p++;
    }
    first_word[i] = '\0';
    if (i == 0) return 0;

    for (i = 0; i < g_cmd_count; i++) {
        if (strcmp(first_word, g_cmd_table[i].name) == 0) {
            return 1;
        }
    }
    return 0;
}

/* ===================================================================
 * Public API
 * =================================================================== */

int ishell_init(void) {
    if (g_initialized) return 0;

    /* Load API key */
    if (LoadApiKey(ISHELL_API_KEY_FILE) != 0) {
        g_initialized = -1;
        return -1;
    }

    /* Build system prompt */
    g_sysprompt = (char*)build_sysprompt();
    if (!g_sysprompt) {
        g_initialized = -1;
        return -1;
    }

    /* Initialize wolfSSL */
    wolfSSL_Init();

    g_initialized = 1;
    return 0;
}

int ishell_process(const char* input) {
    WOLFSSL_CTX* ctx = NULL;
    WOLFSSL* ssl = NULL;
    int sock = -1;
    char* request_buf = NULL;
    char* response_buf = NULL;
    char* assistant_content = NULL;
    int ret = ISHELL_FAIL;

    /* Skip if intent engine not initialized or network unavailable */
    if (g_initialized <= 0) {
        /* Try once to init */
        if (ishell_init() != 0) {
            return ISHELL_NO_ACTION;
        }
    }

    /* Skip empty input */
    if (!input || *input == '\0') return ISHELL_NO_ACTION;

    /* If it's a known command name, don't intercept */
    if (is_known_command(input)) {
        return ISHELL_NO_ACTION;
    }

    /* Allocate buffers */
    request_buf = (char*)malloc(ISHELL_REQ_BUF_SIZE);
    response_buf = (char*)malloc(ISHELL_RESPONSE_MAX);
    if (!request_buf || !response_buf) {
        if (request_buf) free(request_buf);
        if (response_buf) free(response_buf);
        return ISHELL_NO_ACTION;
    }

    /* Show thinking indicator */
    show_thinking();

    /* ---- TCP Connect ---- */
    sock = TcpConnect(DEEPSEEK_API_ADDR, DEEPSEEK_PORT);
    if (sock < 0) {
        hide_thinking();
        term_set_attr(ATTR_OUTPUT);
        term_puts("[sysbrain] network: cannot connect to deepseek\n");
        ret = ISHELL_FAIL;
        goto cleanup;
    }

    /* ---- TLS setup ---- */
    ctx = wolfSSL_CTX_new(wolfTLSv1_2_client_method());
    if (!ctx) {
        hide_thinking();
        term_set_attr(ATTR_OUTPUT);
        term_puts("[sysbrain] error: SSL context\n");
        ret = ISHELL_FAIL;
        goto cleanup;
    }

    /* Load CA cert if available */
    {
        HANDLE hCertFile;
        DWORD fileSize, readSize;
        unsigned char* certBuf = NULL;

        hCertFile = CreateFile(ISHELL_CA_CERT_FILE, FILE_ACCESS_READ, 0, NULL);
        if (INVALID_HANDLE_VALUE != hCertFile) {
            fileSize = GetFileSize(hCertFile, NULL);
            if (fileSize > 0 && fileSize < (64 * 1024)) {
                certBuf = (unsigned char*)malloc(fileSize + 1);
                if (certBuf) {
                    if (ReadFile(hCertFile, fileSize, certBuf, &readSize)) {
                        certBuf[readSize] = '\0';
                        if (wolfSSL_CTX_load_verify_buffer(ctx, certBuf,
                                (long)readSize, WOLFSSL_FILETYPE_PEM) != SSL_SUCCESS) {
                            wolfSSL_CTX_set_verify(ctx, WOLFSSL_VERIFY_NONE, NULL);
                        }
                    }
                    free(certBuf);
                }
            }
            CloseFile(hCertFile);
        } else {
            wolfSSL_CTX_set_verify(ctx, WOLFSSL_VERIFY_NONE, NULL);
        }
    }

    wolfSSL_CTX_UseSNI(ctx, WOLFSSL_SNI_HOST_NAME, DEEPSEEK_HOST,
                       (unsigned short)strlen(DEEPSEEK_HOST));

    ssl = wolfSSL_new(ctx);
    if (!ssl) {
        hide_thinking();
        term_set_attr(ATTR_OUTPUT);
        term_puts("[sysbrain] error: SSL session\n");
        ret = ISHELL_FAIL;
        goto cleanup;
    }

    wolfSSL_set_fd(ssl, sock);
    wolfSSL_SSLSetIORecv(ssl, HxIORecv);
    wolfSSL_SSLSetIOSend(ssl, HxIOSend);

    /* TLS handshake */
    if (wolfSSL_connect(ssl) != SSL_SUCCESS) {
        hide_thinking();
        term_set_attr(ATTR_OUTPUT);
        term_puts("[sysbrain] error: TLS handshake failed\n");
        ret = ISHELL_FAIL;
        goto cleanup;
    }

    /* ---- Build and send HTTP request ---- */
    ret = BuildHttpRequest(request_buf, ISHELL_REQ_BUF_SIZE,
                           g_api_key, g_sysprompt, input);
    if (ret <= 0) {
        hide_thinking();
        term_set_attr(ATTR_OUTPUT);
        term_puts("[sysbrain] error: request build\n");
        ret = ISHELL_FAIL;
        goto cleanup;
    }

    if (SendHttpRequest(ssl, request_buf, ret) < 0) {
        hide_thinking();
        term_set_attr(ATTR_OUTPUT);
        term_puts("[sysbrain] error: send request\n");
        ret = ISHELL_FAIL;
        goto cleanup;
    }

    /* ---- Receive response ---- */
    ret = ReadHttpResponse(ssl, response_buf, ISHELL_RESPONSE_MAX);
    if (ret <= 0) {
        hide_thinking();
        term_set_attr(ATTR_OUTPUT);
        term_puts("[sysbrain] error: empty response\n");
        ret = ISHELL_FAIL;
        goto cleanup;
    }

    /* Extract JSON body */
    const char* body = ExtractHttpBody(response_buf);
    if (!body) {
        hide_thinking();
        term_set_attr(ATTR_OUTPUT);
        term_puts("[sysbrain] error: no HTTP body\n");
        ret = ISHELL_FAIL;
        goto cleanup;
    }

    /* Dechunk if needed */
    body = DechunkBody((char*)body);

    /* Parse assistant content */
    assistant_content = ExtractAssistantContent(body);
    if (!assistant_content) {
        hide_thinking();
        term_set_attr(ATTR_OUTPUT);
        term_puts("[sysbrain] error: cannot parse response\n");
        /* Show raw body for debugging */
        if (body && *body) {
            term_puts("Raw response:\n");
            term_puts(body);
            term_newline();
        }
        ret = ISHELL_FAIL;
        goto cleanup;
    }

    /* ---- Now hide thinking and process the response ---- */
    hide_thinking();

    /* Try [ANSWER] first */
    if (display_answer_block(assistant_content) == 0) {
        ret = ISHELL_OK;
        goto cleanup_assistant;
    }

    /* Try [SHELL] */
    const char* shell_start = strstr(assistant_content, ISHELL_TAG_SHELL_START);
    if (shell_start) {
        shell_start += strlen(ISHELL_TAG_SHELL_START);
        execute_shell_block(shell_start);
        ret = ISHELL_OK;
        goto cleanup_assistant;
    }

    /* No recognized tags: treat the entire response as an ANSWER.
     * Remove any tags that might be partial. */
    {
        /* Skip leading whitespace */
        const char* p = assistant_content;
        while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;

        if (*p) {
            term_set_attr(ATTR_OUTPUT);
            term_puts(p);
            term_newline();
            ret = ISHELL_OK;
        } else {
            ret = ISHELL_FAIL;
        }
    }

cleanup_assistant:
    if (assistant_content) free(assistant_content);

cleanup:
    if (ssl) wolfSSL_free(ssl);
    if (sock >= 0) lwip_close(sock);
    if (ctx) wolfSSL_CTX_free(ctx);
    if (request_buf) free(request_buf);
    if (response_buf) free(response_buf);

    return ret;
}

void ishell_cleanup(void) {
    if (g_sysprompt) {
        free(g_sysprompt);
        g_sysprompt = NULL;
    }
    if (g_initialized > 0) {
        wolfSSL_Cleanup();
    }
    g_initialized = 0;
}
