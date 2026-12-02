# HelloX POSIX 增强路线图（面向 CPython 移植）

> 本文档基于 cFS 移植过程实测发现的问题，以及移植 CPython 所需的 POSIX/Windows 接口，梳理 HelloX 的增强清单与实现思路，供后续逐项落地。
>
> 标注约定：
> - 【内核】= 需要修改 `kernel/`（系统调用/调度/驱动）
> - 【hxlib】= 只需修改 `hxlib/`（纯用户态，不改内核）
> - 优先级：P0 必修 / P1 核心 / P2 可选
> - 【cFS】= cFS 移植实测踩坑；【CPy】= CPython 移植需要

---

## 0. 总体策略

1. **走 CPython 的 Windows 代码路径**，而不是 POSIX 路径。理由：HelloX 的进程模型是类 Windows 的（`CreateProcess` + `GetProcessExitCode` + `CloseHandle` + `CreateEvent/Mutex/Semaphore`），而 CPython 本就有一套完整的 Windows 移植层（`PC/` 目录、`#ifdef MS_WINDOWS`、`Modules/_winapi.c`）。走这条路可以**彻底绕开 fork/execve 这两个最难的内核功能**。
2. **分阶段推进**：先 P0（让"解释器 + 纯 Python 脚本"跑起来），再 P1（文件/目录/时间完整），最后 P2（multiprocessing/subprocess/socket 等按需打开）。
3. **能用编译选项绕开的先绕开**：mmap、dlopen、multiprocessing 都可先 `configure` 关掉，跑通后再逐个打开。

---

## 1. 信号机制【内核】【CPy P0】

CPython 解释器主循环、`KeyboardInterrupt`、`signal` 模块都依赖信号。这是**最大门槛**，但好消息是 CPython 的模型不需要"真正的异步中断"。

### 实现思路

- **内核**：线程对象（`__KERNEL_THREAD_OBJECT`）增加
  - `pending_signals` 位图；
  - `signal_handlers[N_SIG]` 处理函数指针数组（默认 SIG_DFL/SIG_IGN）。
- **系统调用**：`kill(pid, sig)` / `raise(sig)` / `alarm(sec)` / `setitimer`。`kill` 只做两件事：设置目标线程的 pending 位 + 若在睡眠则唤醒。
- **递送模型**：CPython 在解释器主循环里周期性调用 `PyErr_CheckSignals()`，在那里检查 pending 位并回调 handler。因此 HelloX 只需"记 pending + 唤醒"，**不需要在中断上下文里调用户函数**——这大幅降低内核实现难度。
- **hxlib**：提供 `signal.h`（`signal/sigaction/sigprocmask/sigemptyset/sigaddset`），映射到上面的系统调用。
- **优先级**：先支持 `SIGINT/SIGTERM/SIGABRT/SIGALRM` 即可，覆盖 CPython 常用场景。

---

## 2. 进程管理（类 Windows 适配）【内核+hxlib】【CPy P2】

这是本次要重点说明的部分。

### 2.1 HelloX 已具备的类 Windows API（实测确认）

| HelloX API | 对应 Windows | 说明 |
|---|---|---|
| `CreateProcess(stack_size, priority, cmdline, reserved, procname)` | `CreateProcess` | 简化版，参数用 cmdline + procname，非 exe 路径 |
| `GetProcessExitCode(hProcess)` | `GetExitCodeProcess` | 获取进程退出码 |
| `CloseHandle(hProcess)` | `CloseHandle` | 关闭句柄 |
| `CreateEvent(bInitialStatus)` | `CreateEvent` | 事件 |
| `CreateMutex()` | `CreateMutex` | 互斥量 |
| `CreateSemaphore(max,curr)` | `CreateSemaphore` | 信号量 |
| `SetTimer(id,...)` | — | 定时器 |
| `VirtualQuery(...)` | `VirtualQuery` | 查询虚拟内存 |

### 2.2 缺失、需要补的关键 API

| 缺失 API | 作用 | 实现思路 |
|---|---|---|
| `WaitForSingleObject(h, timeout)` | **核心**，等待进程/事件/mutex/semaphore | 【内核】句柄对象加等待队列；进程结束、`SetEvent`、mutex 释放、sem 释放时唤醒等待线程。可复用现有 sleeping queue 机制 |
| `WaitForMultipleObjects` | 等待多个句柄 | 在 WaitForSingleObject 基础上扩展 |
| `TerminateProcess` / `ExitProcess` | 强制结束/正常退出 | 【内核】进程对象加终止标志 + 回收资源 |
| `CreatePipe` / 匿名管道 | subprocess 的 stdout/stderr 传递 | 【内核或 hxlib】用现有 mqueue 或新增环形缓冲管道，映射成句柄 |
| 环境变量传递 | 子进程继承 environ | 【hxlib】`CreateProcess` 增加 env 参数，或进程对象加 env 表 |
| 标准流句柄继承 | stdin/stdout/stderr 重定向 | 【内核+hxlib】进程对象加 std handle 表 |

### 2.3 CPython 如何复用（关键结论）

CPython 在 Windows 上的进程模型**正好就是这套 API**，所以：

1. 编译 CPython 时定义 `PY_PLATFORM_WINDOWS`（或让 `configure` 走 Windows 分支），让它走 `#ifdef MS_WINDOWS` 代码。
2. `Modules/_winapi.c`（Windows 专用模块）里的 `CreateProcess`、`WaitForSingleObject`、`GetExitCodeProcess`、`TerminateProcess` 等，直接映射到 HelloX 的 API（在 hxlib 层包一层同名函数即可）。
3. `multiprocessing` 用 **spawn**（Windows 默认方式）：父进程通过 `CreateProcess` 重新启动解释器 + 管道传参，**不需要 fork**。
4. `subprocess` 用 `CreateProcess` + 管道。
5. `os.fork` 保持不可用（Windows 上本来就没有），CPython 代码已按"无 fork"处理。

### 2.4 结论

**不需要实现 fork/execve**。只要补齐 `WaitForSingleObject`（这一个最关键）+ 管道 + 环境变量传递 + 标准流，CPython 的进程管理就能完整工作。这是选择"类 Windows"路线带来的最大收益。

---

## 3. 虚拟内存 mmap【内核】【CPy P2，可先禁用】

- CPython 的 pymalloc arena 默认用 mmap。可先 `--without-pymalloc` 或 `HAVE_MMAP=0`，退化成 malloc（hxlib 已有 ptmalloc）。
- 后续再修内核 VMM 缺陷（`DelVaFromTree` 空实现、`DoCommit` 的 `lpIndexMgr` 空指针），然后实现 `mmap/munmap/mprotect`。

---

## 4. select/poll 支持普通文件【hxlib 或内核】【cFS P0】

- 已踩坑：lwIP select 不支持 regular file（cFS 被迫 `OS_IMPL_REGULAR_FILE_FLAGS=0`）。
- 实现思路（推荐 hxlib 层，简单）：`select` 里对 regular file 的 `readfds` **直接判为可读**（普通文件读不阻塞，除非到 EOF，可近似忽略）；socket 走内核 lwIP select。这样 CPython 的 `select` 模块和 cFS 都受益。

---

## 5. POSIX 定时器【内核或 hxlib】【cFS P1】

- 现状：timebase 曾被迫用线程 `Sleep` 模拟。
- 实现思路（推荐 hxlib 层）：用已有的类 Windows `SetTimer`（内核已有）+ 消息队列，包装成 `setitimer`/`timer_create` 语义。

---

## 6. C 标准库 libc 增强【hxlib】【CPy P0~P1】

全部在 hxlib 层完成，**不需要改内核**。

| 模块 | 缺失项 | 实现思路 |
|---|---|---|
| stdio | **浮点格式化 `%f/%g/%e`**、`sscanf`、`fgets/fseek/ftell/fflush` | 浮点 printf 参考 musl/newlib 的纯软件实现（Python `str()/repr()` 的基础） |
| math | `sin/cos/tan/asin/exp/log/pow/fmod/frexp/ldexp/atan2` 补全 | x87 指令或纯软件，验证精度 |
| string/ctype | `strtod/strtol/strtok/memmove`、`isalpha/isdigit/tolower` | 大部分已有，补 `strtod`（浮点解析） |
| stdlib | `qsort/bsearch/atexit/abs` | 补全 |
| errno | TLS | 已修，**回归验证** |

---

## 7. 时间【内核+hxlib】【cFS+CPy P0】

- 内核已有 RTC（`GetSystemTime`）。
- hxlib：修复 `clock_gettime` 的 TSC 校准跳变（`ensure_init` 里 `g_tsc_monotonic` 的初始化竞态），补 `gettimeofday`、`clock_getres`。
- `localtime/gmtime/mktime/strftime`：纯软件（内置时区表 + 日期算法）。

---

## 8. 文件系统【内核+hxlib】【cFS P0 + CPy P1】

| 项 | 实现思路 |
|---|---|
| 长文件名 LFN | 【内核】修 FAT 驱动的 LFN 目录项解析/写入（已确认有 bug，导致 `FOUND.000` 丢失簇）。CPython 模块/包名普遍超 8.3，**必修** |
| 目录操作 `opendir/readdir/closedir/chdir/getcwd/mkdir/rmdir` | 【hxlib】已有 dirent/dirlist，核对补全 |
| `stat/fstat` 完整性（size/mode/mtime） | 【hxlib+内核】FAT 提供元数据 |
| `unlink/rename/access/chmod/utime` | 【hxlib】部分可先桩 |

---

## 9. 网络【内核+hxlib】【cFS P0 + CPy P2】

| 项 | 实现思路 |
|---|---|
| recvfrom/recv 语义 | 【内核】空轮询返回 `EAGAIN`（而非 `ETIMEDOUT`）；`fromlen` 接受 `>= sizeof(sockaddr)`。**内核层修复**，别再让上层打补丁 |
| socket 补全 | 【hxlib】`setsockopt/getsockopt/shutdown`；`getaddrinfo/getnameinfo` 可选 |

---

## 10. 环境变量 / 进程环境【hxlib】【CPy P0】

- `environ` 表、`getenv/setenv/unsetenv`、`argc/argv`。
- 【hxlib】维护进程级 env 表；启动时从 `CreateProcess` 的 cmdline/env 解析填充。`sys.path`、`os.environ` 初始化依赖。

---

## 11. 动态加载 dlopen【内核或 hxlib】【CPy P2，可先禁用】

- CPython `import` C 扩展需要 dlopen。
- 先**全部静态链接**扩展模块（`_socket/_math/_struct` 等编进 exe + 静态符号表，复用 cfs 的 `cfe_static_symbol_list` 思路）。
- 后续用 HelloX 的 PE 加载器（appldr）适配 dlopen/dlsym 语义。

---

## 12. 随机数【hxlib】【CPy P2】

- `rand/srandom` 或 `/dev/urandom` 等价物。可用 CPU TSC + RTC 作为种子源，提供 `os.urandom`。

---

## 13. 构建与工具链【CPy P1】

- 复用现有 `clang --target=i686-w64-windows-gnu + ld.lld`。
- CPython `configure` 用 `--host` + 大量 `ac_cv_*` 缓存（比如 `ac_cv_func_mmap=no`、`ac_cv_func_fork=no`、`ac_cv_func_dlopen=no`）。
- 建议参考 MicroPython 的 port 抽象方式做最小配置。

---

## 14. 优先级汇总与里程碑

### 里程碑 M1（P0，让解释器 + 纯脚本跑起来）
- 信号（内核 pending 模型）
- 浮点 stdio + math + strtod
- 时间校准修复 + localtime/gmtime
- 环境变量 environ
- 长文件名 LFN 修复
- recvfrom 语义修复
- errno TLS 回归

### 里程碑 M2（P1，文件/目录/时间完整）
- 目录操作 + stat 完整
- string/stdlib 补全
- 标准流句柄 + fd 语义
- select 普通文件
- 交叉编译打通

### 里程碑 M3（P2，按需打开模块）
- WaitForSingleObject + 管道 → subprocess
- CreateProcess spawn → multiprocessing
- socket 补全 → socket/ssl 模块
- mmap/dlopen（可选）

---

## 15. 一句总结

**走 CPython 的 Windows 分支，是最省力的路径**：HelloX 已有的 `CreateProcess/GetProcessExitCode/CreateEvent/Mutex/Semaphore` 是类 Windows 的，只要补上 `WaitForSingleObject` + 管道 + 环境变量 + 标准流，进程管理就完整；剩下的硬门槛集中在**信号**（内核 pending 模型即可）和**libc 浮点/数学**（纯 hxlib），以及**文件系统 LFN**（内核 FAT 修复）。fork/execve/mmap/dlopen 全部可以用编译选项绕开，后续再补。
