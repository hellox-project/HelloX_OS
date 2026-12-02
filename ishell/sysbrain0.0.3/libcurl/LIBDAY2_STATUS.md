# Libcurl Port — Day 2 Status (2026-05-24)

## Status: ✅ All Engine Files Compile

### Build Statistics
- **Total .c files:** 64 (including vtls/vtls.c)
- **Total .o files:** 64
- **Warnings:** Multiple -Wno flags used (suppressed)
- **Build time:** ~several hours iterative

### Key Changes from Day 1

#### Config (hx_curl_config.h)
- Added `CURL_DISABLE_AWS`, `CURL_DISABLE_FORM_API`, `CURL_DISABLE_HSTS`
- Added `HAVE_CLOSESOCKET` for `sclose()` macro
- Removed duplicate `HAVE_SIGNAL` entries

#### curl_setup.h (HelloX section)
This was the major work — the `#ifdef __helloX__` block was extensively developed:

1. **bool/true/false** — `_Bool` type for C99 freestanding
2. **Libc headers** — `stdio.h`, `string.h`, `time.h`, `signal.h`, `unistd.h` (all via `-I.` from project root)
3. **FILE/EOF/fputc/fseek/stdout/stdin** — stubs since HelloX stdio.h is minimal
4. **sockets.h** — Full lwIP socket API for socket/connect/send/recv/etc.
5. **struct addrinfo, hostent** — POSIX network type definitions
6. **strerror, strpbrk** — Libc complement functions
7. **close()** — NOT macro'd; `HAVE_CLOSESOCKET` → `sclose(x) → closesocket(x)` instead
8. **fcntl** — mapped to lwip_fcntl with F_SETFL/F_GETFL
9. **Curl_ssh_init/ssh_cleanup** — variadic empty macros
10. **Curl_cookie_list/loadfiles** — empty macros
11. **fopen/fclose/ftell** — file I/O stubs for vtls pinned pubkey

#### Hostip stubs (hostip.h)
- Added CURLRESOLV_* constants for synchronous resolution

#### Fixes to original libcurl headers
- `urldata.h` — added `|| defined(__helloX__)` to force `struct Curl_async`
- `http_chunks.h` — added `struct Curl_easy;` forward decl, `#include "curl_setup.h"`
- `smtp.h` — already has proper extern handler declarations in original source

#### Created stub files
- `curl_hellox_stubs.h` — Curl_flush_cookies, Curl_wildcard_dtor, fwrite, fread stubs
- `curl_addrinfo.c` — empty stubs for addrinfo operations
- `hostip4.c` — empty stub for IPv4 resolver
- Various protocol header stubs (dict.h, telnet.h, gopher.h)

### Files that successfully compile
All 64 engine .c files including:
- Core: easy, multi, url, transfer, sendf, getinfo, version
- HTTP: http, http1, http_chunks, http_digest, http_proxy
- SMTP: smtp, curl_sasl
- Connection: cfilters, cf-socket, connect, cw-out
- Network: hostip, hostip4, hostsyn, hostasyn
- SSL: vtls/vtls
- Infra: strcase, strdup, strerror, stubs, bufq, dynbuf, hash, llist, etc.

### Known Issues
1. **DNS resolution** — `Curl_ipv4_resolve_r` returns NULL (stub)
2. **SSL/TLS backend** — vtls.c compiles but wolfSSL backend not yet wired
3. **No link test** — only -c compile tests, no linking yet
4. **Some curl-enabling macros** may still need adjustment
5. **`struct sockaddr`** defined in curl_setup.h does NOT match all platform assumptions of libcurl's internal code

### Next Steps (Day 3)
1. Write a Makefile or link script to generate `libcurl.a`
2. Create a simple HTTP GET test entrypoint
3. Wire wolfSSL backend when needed
4. Implement real DNS resolution via lwIP gethostbyname
