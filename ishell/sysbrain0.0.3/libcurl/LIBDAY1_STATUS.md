# Day 1: libcurl Core Library — 编译成功 (2026-05-23)

## 成果
- 29/30 个 libcurl 核心工具 .o 文件编译通过（spare: curl_trc.c — 依赖太多协议头，留到 Phase 2）
- 1 个 stub_strerror.o（提供 HelloX 缺的 strerror() 实现）
- 1 个 curl_test.o（测试入口，编译通过，无 errors）
- 总计 31 个 .o 文件

## 关键文件创建/修改

### 配置文件
- `libcurl/hx_curl_config.h` — 主配置头 (~230 行)
- `libcurl/lib/curl_config.h` — 重定向到 hx_curl_config.h
- `libcurl/lib/curl_setup_once.h` — HelloX 定制版（含 ssize_t、FILE 等补丁）

### 系统头补丁
- `sys/assert.h` — HelloX 缺 assert.h，提供 stub
- `libcurl/lib/stub_strerror.c` — strerror() 实现（常见错误码映射）

### 修改的 libcurl 头文件
- `include/curl/curl.h` — 添加 `__helloX__` 条件保护 sys/socket.h, sys/time.h, websockets.h 包含
- `include/curl/system.h` — 添加 `__helloX__` 分支
- `include/curl/stdcheaders.h` — 替换为 HelloX 空 stub

### 创建的协议 stub 头文件（~15 个）
- 所有被 `urldata.h` 硬包含但协议被禁用的头文件（http.h, smtp.h, ftp.h, imap.h 等）

### 复制的原版 libcurl 头文件
- multihandle.h, socketpair.h, cfilters.h, easyif.h, vtls/vtls.h
- progress.h, multiif.h, escape.h, doh.h
- select.h, nonblock.h, cf-socket.h, sockaddr.h

## 仍缺失的
- `curl_trc.c` —— 依赖太多协议头，留 Phase 2
- Engine 层（url.c, easy.c, multi.c 等）—— Day 2 目标
- HTTP 协议（http.c, http1.c 等）—— 需 http.h 内容完善后
- SMTP 协议（smtp.c）—— 需 smtp.h 内容完善后
- wolfSSL 后端（vtls/wolfssl.c）—— 需 user_settings.h 加 OPENSSL_EXTRA 后

## 下一步
Day 2: 编译 engine 层（url.c / easy.c / multi.c / transfer.c / sendf.c / setopt.c / getinfo.c / version.c）
需要先处理 urldata.h 中大量对外部函数的引用
