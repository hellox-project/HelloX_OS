# GShell 命令子系统设计文档

> 版本：v1（2026-05-17）
> 目标：为 gshell 添加常用 shell 命令，以命令表 + 独立源文件方式实现

---

## 1. 设计原则

1. **不修改/最小修改已有代码**——只有 `gshell.c` 的 Enter 处理需做一处极小改动
2. **命令表驱动**——所有命令注册在一个集中表格中，方便增删
3. **单文件单命令**——每个命令（或相关命令组）放在独立 `.c` 文件中
4. **终端输出复用 `term_puts`**——无需引入额外渲染层
5. **格式化输出用 `sprintf` + `term_puts`**——`printf` 输出到串口/文本控制台，不适合图形模式

---

## 2. 新增文件清单

| 文件 | 用途 |
|---|---|
| `cmd.h` | 命令表结构、调度器声明 |
| `cmd.c` | 命令表实现、调度器、`help` 命令 |
| `cmd_fs.c` | 文件系统命令（`ls`, `cd`, `pwd`, `mkdir`, `rm`, `cat`, `touch`） |
| `cmd_sys.c` | 系统命令（`version`, `sysinfo`, `date`） |
| `cmd_misc.c` | 杂项命令（`clear`, `echo`） |

总计入：**5 个新文件**

---

## 3. C 库 vs 原生 API 的选择

优先使用 HelloX C 库提供的函数；没有时才直接调用 `hellox.h` 中的 API 声明。

| 功能 | C 库函数 | 说明 |
|---|---|---|
| 字符串处理 | `strcmp`, `strlen`, `strcpy`, `strcat`, `strchr`, `strstr`, `strtok` | `<string.h>` |
| 格式化输出 | `_hx_sprintf` / `sprintf` | `<stdio.h>`，输出到缓冲区后再 `term_puts` |
| 内存分配 | `malloc`, `free` | `<stdlib.h>` |
| 数字转换 | `atoi` | `<stdlib.h>` |
| 文件打开/读/写/关闭 | `open`, `read`, `write`, `close`, `lseek` | `<io.h>`，内部调用 `CreateFile` / `ReadFile` etc. |
| 文件流 | `fopen`, `fread`, `fwrite`, `fclose` | `<io.h>` |
| 文件创建/删除 | `creat`, `unlink` | `<io.h>` |
| 目录创建/删除 | `mkdir`, `rmdir` | `<io.h>` |
| 目录遍历 | **无** | 直接调 `FindFirstFile` / `FindNextFile` / `FindClose` |
| 路径操作 | `chdir`, `getcwd` | `<io.h>`，通过环境变量实现 |
| 系统信息 | **无** | 直接调 `GetSystemInfo()` (hellox.h) |
| 日期时间 | **无** | 直接调 `GetSystemTime()` (hellox.h) |
| 文件属性 | **无** | 直接调 `GetFileAttributes()` (hellox.h) |

---

## 4. 核心数据结构

```c
// cmd.h

// 命令处理函数原型
typedef int (*cmd_handler_t)(int argc, char* argv[]);

// 命令表条目
typedef struct {
    const char* name;         // 命令名
    cmd_handler_t handler;    // 处理函数
    const char* help;         // 一行帮助说明
} cmd_entry_t;

// 命令表（在 cmd.c 中定义，外部不可修改）
extern const cmd_entry_t g_cmd_table[];
extern const int g_cmd_count;

// 调度器
int cmd_dispatch(const char* input);
```

---

## 4. 命令列表

| 命令 | 函数 | 功能 | 源文件 |
|---|---|---|---|
| `help` | `cmd_help()` | 列出所有命令 | `cmd.c` |
| `ls [path]` | `cmd_ls()` | 列出目录内容 | `cmd_fs.c` |
| `cd <path>` | `cmd_cd()` | 切换当前目录 | `cmd_fs.c` |
| `pwd` | `cmd_pwd()` | 显示当前路径 | `cmd_fs.c` |
| `mkdir <path>` | `cmd_mkdir()` | 创建目录 | `cmd_fs.c` |
| `rm <path>` | `cmd_rm()` | 删除文件或目录 | `cmd_fs.c` |
| `cat <file>` | `cmd_cat()` | 显示文件内容 | `cmd_fs.c` |
| `touch <file>` | `cmd_touch()` | 创建空文件 | `cmd_fs.c` |
| `version` | `cmd_version()` | 显示 HelloX 版本 | `cmd_sys.c` |
| `sysinfo` | `cmd_sysinfo()` | 显示系统信息 | `cmd_sys.c` |
| `date` | `cmd_date()` | 显示当前日期时间 | `cmd_sys.c` |
| `clear` | `cmd_clear()` | 清屏（重置终端） | `cmd_misc.c` |
| `echo <text>` | `cmd_echo()` | 回显文本 | `cmd_misc.c` |

---

## 5. 调度器逻辑

```c
int cmd_dispatch(const char* input) {
    // 1. 跳过前导空格，空输入直接返回 0
    // 2. 复制 input 到临时缓冲区
    // 3. 用 strtok 分割为 argv[] (argc 最大 16)
    // 4. 在 g_cmd_table 中二分/线性查找 argv[0]
    // 5. 如果找到, 调用 handler(argc, argv)
    // 6. 如果没找到, term_puts("unknown command")
    // 7. 返回 0 (成功) 或 -1 (失败)
}
```

---

## 6. 与已有代码的集成（必须修改 gshell.c）

**改动位置：** `process_key()` 的 VKDOWN(VK_RETURN) 分支

**当前代码：**
```c
case VK_RETURN:
    term_newline();
    g_input_len = 0; g_input_buf[0] = '\0';
    term_puts(PROMPT);
    term_mark_prompt();
    break;
```

**改为：**
```c
case VK_RETURN:
    term_newline();
    if (g_input_len > 0) {
        cmd_dispatch(g_input_buf);
    }
    g_input_len = 0; g_input_buf[0] = '\0';
    term_puts(PROMPT);
    term_mark_prompt();
    break;
```

**同时保留 AKDOWN 的 Enter 处理为 `// no-op, skip`**——因为 AKDOWN(13) 会先于 VKDOWN 到达，我们只在 VKDOWN 中处理命令，避免重复调度。AKDOWN 分支仅做 `term_newline()` 不做输入路由（或直接移除 AKDOWN 的 Enter 处理）。

---

## 7. 命令输出方式

所有命令通过 `term_puts()` 输出到终端缓冲区。

格式化辅助宏（在 `cmd.h` 中定义）：
```c
// 格式化字符串到缓冲区，然后 term_puts
#define cmd_printf(fmt, ...) do { \
    char _buf[256]; \
    _hx_sprintf(_buf, fmt, ##__VA_ARGS__); \
    term_puts(_buf); \
} while(0)
```

注意：输出由终端缓冲区管理，自动换行由 `term_newline()` 完成。每行输出后需手动 `term_puts("\n")` 或调用 `cmd_printf("...\n")`。

---

## 8. 构建系统集成

在 `Makefile` 中新增 4 个 `.o` 文件目标：

```makefile
# 在 SRCS_GSHELL 后追加
SRCS_GSHELL := ... cmd.c cmd_fs.c cmd_sys.c cmd_misc.c
OBJS_GSHELL := $(SRCS_GSHELL:.c=.o)
```

已存在的编译规则 `%.o: %.c gshell.h render.h terminal.h window.h font.h` 会自动覆盖新文件。

---

## 9. 关键边界情况

1. **AKDOWN/VKDOWN 双消息**——Enter 会收到两条消息，只在 VKDOWN 分支路由命令
2. **空输入**——直接提示，不查表
3. **未知命令**——`term_puts("unknown command: xxx")`
4. **参数溢出**——argv 最多 16 项，超出截断
5. **文件名含空格**——先用简单方式，不支持引号转义
6. **cat 大文件**——一次最多读 4KB，缓冲输出
7. **终端缓冲区满**——已有环形缓冲区保护

---

## 10. 后续扩展方式

添加新命令只需：

1. 创建 `cmd_xxx.c`，实现 `int cmd_xxx(int argc, char* argv[])`
2. 在 `cmd.c` 的命令表中添加条目
3. 修改 `Makefile` 的 `SRCS_GSHELL`

无需修改任何已有命令文件。

---

## 11. 计划实现的命令详细设计

### 11.1 `ls [path]`

```
ls              → 列出当前目录
ls /            → 列出根目录
ls /system      → 列出指定目录
```

使用 `FindFirstFile` / `FindNextFile`（hellox.h 原生 API）遍历目录。
C 库无 `opendir`/`readdir`（dirent.h 是 Win32 专有库，不适用于 HelloX）。
输出格式：`<DIR>  filename` 或 `<FILE> filename    12345 bytes`

### 11.2 `cd <path>`

```
cd /system     → 切换目录
cd ..          → 返回上级
```

调用 `chdir()`（C 库 `<io.h>`），HelloX 实现通过环境变量保存当前路径。
默认路径初始值通过 `getcwd()` 获取。

### 11.3 `pwd`

调用 `getcwd()`（C 库 `<io.h>`）获取当前路径，`term_puts` 输出。

### 11.4 `mkdir <path>`

调用 `mkdir()`（C 库 `<io.h>`）。

### 11.5 `rm <path>`

先 `GetFileAttributes()`（hellox.h 原生 API）判断类型：
- 文件 → `unlink()`（C 库 `<io.h>`）
- 目录 → `rmdir()`（C 库 `<io.h>`）

### 11.6 `cat <file>`

`open()`（C 库 `<io.h>`）+ 循环 `read()`（每次 512 bytes）+ `term_puts` + `close()`。

### 11.7 `touch <file>`

用 `creat()`（C 库 `<io.h>`）创建空文件，然后 `close()`。

### 11.8 `version`

调用 `GetSystemInfo` 输出处理器架构信息 + 硬编码 HelloX v190 版本号。

### 11.9 `sysinfo`

调用 `GetSystemInfo()`（hellox.h 原生 API），输出：
- CPU 架构、处理器数量
- 页面大小、内存分配粒度
- 虚拟地址范围

### 11.10 `date`

调用 `GetSystemTime()` 输出日期时间。

### 11.11 `clear`

调用 `term_init()` 重置终端缓冲区（或实现 term_clear 函数），重绘全部可见行。

### 11.12 `echo <text>`

直接 `term_puts(argv[1..])` 回显。

---

## 12. 评审要点

1. 命令表的设计是否足够简洁？
2. 每个命令单独文件是否合理，还是按功能分组？
3. 与 gshell.c 的集成方式是否最小侵入？
4. 是否需要额外支持 `term_printf` 或直接在 `terminal.h` 中暴露格式化输出？
5. 是否需要支持 `<TAB>` 自动补全？（本次暂不实现）
6. `cat` 文件的输出是否需要分页？（本次暂不实现）

---

*等待评审通过后开始编码实现。*
