# Blue Editor v1.2 — HelloX 文本编辑器技术文档

## 概述

Blue Editor 是一个运行在 HelloX OS 上的全屏文本编辑器（80x25 字符终端）。
用 C 语言编写，编译为 PE32 可执行文件，通过 `loadapp c:\\edit.exe` 加载。

**核心设计原则**：
- 不使用 `malloc`——所有内存均为静态分配（80KB 文本缓存 + 屏幕双缓冲）
- 所有系统调用通过内联汇编直接触发 `int 0x7F`，不依赖 C 库运行时
- 在 VGA 控制台和串口终端上均可工作
- 编译为裸机 PE（`-ffreestanding -nostdlib`）

## 文件结构

```
~/hellox/hellox_lib/edit/
├── Makefile               ← 构建脚本
├── hellox.ld              ← PE 链接脚本（入口 _hx_main）
├── hellox.h               ← HelloX API 头文件（903 行）
├── hellox.c               ← HelloX API 实现（系统调用封装）（2186 行）
├── main.c                 ← 编辑器主代码（638 行，所有功能在此文件中）
└── (sys/, __hxcomm.h 等)  ← hellox.h 依赖的辅助头文件
```

## 构建

```bash
cd ~/hellox/hellox_lib/edit
make clean && make    # 编译出 edit.exe
```

构建工具链：`clang`（编译）+ `ld -m i386pe`（链接）。
编译出的 `edit.exe` 通过 Python 脚本写入 VHD 的 FAT32 分区。

## 代码架构（main.c 的 638 行）

整个编辑器代码全部在 `main.c` 中，分为以下模块：

### 1. 常量定义（第 20-30 行）

```c
#define MAX_LINES      1000    // 最大行数
#define MAX_LINE_LEN   256     // 每行最大字符数
#define BUF_SIZE       (80 * 1024)  // 80KB 文本缓存
#define COLS           80      // 屏幕列数
#define ROWS           25      // 屏幕行数
#define EDIT_ROWS      (ROWS - 1)  // 编辑区行数（留一行给状态栏）
#define TAB_SIZE       4       // Tab 转空格数
```

### 2. 编辑器全局状态（第 33-48 行）

```c
static char tb[BUF_SIZE];          // 文本缓冲（一维字符数组）
static int  ls[MAX_LINES];         // 每行在 tb 中的起始偏移
static int  ll[MAX_LINES];         // 每行长度
static int  nl;                     // 当前总行数
static int  cr, cc;                 // 光标行、列（0-based）
static int  sr;                     // 滚动偏移（首个可见行）
static int  mod;                    // 修改标记
static char fn[MAX_FILE_NAME_LEN]; // 当前文件名
static int  hf;                     // 是否有关联文件
static int  run;                    // 运行标志（0 时退出）
```

**文本缓冲的工作方式**：
所有文本存储在一个 80KB 的连续数组 `tb[]` 中。`ls[行号]` 给出该行在 `tb[]` 中的起始位置，`ll[行号]` 给出该行的字符数。
插入/删除字符时，后续所有文本在 `tb[]` 中整体移动，同时后续行的 `ls[]` 偏移相应增减。

### 3. 转义序列状态机（第 50-56 行）

编辑器通过 `GetMessage()` 接收键盘输入，每次只收到一个字符。方向键、功能键等在串口终端上以 ESC 序列发送（如 `ESC [ A` 表示上箭头）。编辑器用状态机跨多次 `GetMessage` 调用拼装完整的 ESC 序列。

```c
#define ESC_NONE    0   // 不在转义序列中
#define ESC_GOT     1   // 收到了 ESC(27)，等待下一个字符
#define ESC_CSI     2   // 收到了 ESC [，等待终止符
#define ESC_SS3     3   // 收到了 ESC O，等待终止符
```

支持以下序列：
- `ESC [ A/B/C/D` → 上/下/右/左箭头
- `ESC [ H/F` → Home/End
- `ESC [ 5~/6~` → PageUp/PageDown
- `ESC [ 2~/3~` → Insert/Delete
- `ESC [ 11~..24~` → F1..F12
- `ESC O P/Q/R/S` → F1..F4

### 4. 系统调用封装（第 59-95 行）

三个内联汇编函数直接调用 HelloX 系统中断 `int 0x7F`：

```c
static void pch(char ch)
```
打印单个字符到光标位置（syscall 0x2E）。属性固定为 0x07（白字黑底）。

```c
static void setcur(int x, int y)
```
设置硬件光标位置（syscall 0x3C）。

```c
static void pch_at(int x, int y, char ch, int attr)
```
在指定位置用指定颜色打印字符（syscall 0x2E）。

**颜色属性**：
- `0x07` = 白字黑底（普通文本）
- `0x70` = 黑字白底（光标行反色）
- `0x0F` = 亮白字黑底（光标位置高亮）
- `0x1E` = 黄字蓝底（状态栏）
- `0x2A` = 绿字绿底（保存提示）

### 5. 缓冲操作（第 97-160 行）

```c
static void bi(void)              // 编辑器初始化
static void ins(int r, int c, char ch)  // 在(r,c)插入字符
static void del(int r, int c)          // 删除(r,c)处的字符
static void split(int r, int c)        // 在(r,c)处拆分行
static void join(int r)                // 将第 r 行与其下一行合并
```

### 6. 文件 I/O（第 162-248 行）

```c
static int fload(const char* name)  // 从文件加载到缓冲
static int fsave(void)              // 将缓冲写回文件
```

使用 HelloX 文件 API：
- `CreateFile(path, access_mode, share_mode, NULL)` — 打开文件
- `GetFileSize(hFile, NULL)` — 获取文件大小
- `ReadFile(hFile, size, buf, &read)` — 读取文件
- `WriteFile(hFile, size, buf, &written)` — 写入文件
- `CloseFile(hFile)` — 关闭文件

文件保存时，每行以 `\r\n` 结尾。

### 7. 屏幕渲染（第 250-370 行）

双缓冲渲染系统：

```c
static char sc[2000];   // 当前帧的屏幕字符（80×25）
static int  sa[2000];   // 当前帧的颜色属性
static int  psc[2000];  // 上一帧的字符（用于对比）
static int  psa[2000];  // 上一帧的属性（用于对比）
```

**渲染流程**：
1. `render()` 将所有内容绘制到 `sc[]`/`sa[]` 缓冲区
2. `scr_flush()` 将缓冲区与上一帧 `psc[]`/`psa[]` 逐格对比
3. 只有发生变化的格子才通过 `setcur()` + `pch_at()` 刷新到屏幕
4. 更新 `psc[]`/`psa[]` 为当前帧

**渲染内容**：
- **编辑区**（0-23 行）：每行最多 80 个字符，超过部分截断。控制字符显示为点号。当前行反色显示，光标位置亮白显示。
- **状态栏**（第 24 行）：文件名、修改标记 `*`、光标位置 `行:列`、右侧快捷键提示。

### 8. 键盘处理（第 372-550 行）

```c
static void hkey(cmd, wp, lp)  // 处理一个键盘消息
```

处理流程：
1. 如果是 `VKDOWN` 消息（PS/2 键盘直接产生的虚键码），直接调度到 `do_vkey()`
2. 如果是 `AKDOWN` 消息（ASCII 键或串口输入的字符）：
   - 先喂给 ESC 序列状态机 `feed_escape()`
   - 如果未被状态机消费，作为普通字符处理
3. 普通字符处理：
   - `Enter(13)` → 拆分当前行
   - `Backspace(8)` → 删除前一个字符，或合并到上一行
   - `Tab(9)` → 插入 4 个空格
   - `Ctrl+W(23)` → 保存
   - `Ctrl+X(24)` → 退出（自动保存）
   - `0x20-0x7E` → 可打印字符，直接插入

### 9. 入口函数（第 552-596 行）

```c
int _hx_main(int argc, char* argv[])
```

HelloX PE 应用的入口约定为 `_hx_main`（在链接脚本中指定）。
参数：
- `argc`：参数个数（包括程序名自身）
- `argv`：参数字符串数组，`argv[0]` 为完整路径

启动流程：
1. 调用 `bi()` 初始化编辑器状态
2. 清屏
3. 如果 `argc > 1`，尝试从 `argv[1]` 加载文件；若文件不存在，将 `argv[1]` 作为新文件名
4. 进入主循环 `while(run) { GetMessage → hkey → ensure → render }`
5. 退出时自动保存（如果有修改）

## 使用 HelloX 系统调用的方式

所有系统调用通过 `int 0x7F` 发出。调用规约为：

| 寄存器 | 用途 |
|--------|------|
| EAX | 系统调用号 |
| EDI | 参数 1 |
| ESI | 参数 2 |
| EDX | 参数 3 |
| ECX | 参数 4 |
| EBX | 参数 5 |
| EBP | 返回值地址指针 |

编辑器直接使用的系统调用：

| 系统调用 | 号 | C 封装 | 参数 |
|---------|---|--------|------|
| PrintChar | 0x2E | `pch(ch)` / `pch_at(x,y,ch,attr)` | EDI = char + (attr<<8) |
| GetMessage | 0x07 | `GetMessage(&msg)` | EDI = &MSG，返回 MSG.command/wParam/lParam |
| SetCursorPos | 0x3C | `setcur(x,y)` | EDI = x, ESI = y |
| CreateFile | 0x101 | `CreateFile()` | 在 hellox.c 中封装 |
| ReadFile | 0x102 | `ReadFile()` | 在 hellox.c 中封装 |
| WriteFile | 0x103 | `WriteFile()` | 在 hellox.c 中封装 |
| CloseFile | 0x104 | `CloseFile()` | 在 hellox.c 中封装 |
| GetFileSize | 0x10B | `GetFileSize()` | 在 hellox.c 中封装 |

### MSG 结构

```c
typedef struct {
    unsigned short command;  // 消息类型
    unsigned short wParam;   // 虚键码（VKDOWN 时）
    unsigned long  lParam;   // ASCII 码（AKDOWN 时）
} MSG;
```

消息类型常量：
- `KERNEL_MESSAGE_AKDOWN = 1` — ASCII 键按下，字符在 `lParam` 低 8 位
- `KERNEL_MESSAGE_VKDOWN = 203` — 虚键按下，键码在 `wParam` 低 8 位

## 可修改的配置常量

```c
#define MAX_LINES      1000     // ↗ 增加可编辑更长文件
#define MAX_LINE_LEN   256      // ↗ 增加可编辑更宽行
#define BUF_SIZE       (80 * 1024)  // ↗ 增加可编辑更大文件
#define TAB_SIZE       4        // 修改 Tab 转空格数
#define COLS           80       // 如果终端列数不同
#define ROWS           25       // 如果终端行数不同
```

## 常见扩展场景

### 1. 添加新的快捷键

在 `Enter` / `Backspace` / `Tab` 等 case 之后添加：

```c
case 21:  /* Ctrl+U (21) — 将当前行转为大写 */
    {
        int j;
        for (j = 0; j < ll[cr]; j++) {
            char c = tb[ls[cr] + j];
            if (c >= 'a' && c <= 'z')
                tb[ls[cr] + j] = c - 0x20;
        }
        render();
    }
    break;
```

### 2. 添加查找功能

在主循环中添加一个"查找模式"：
1. 用户按某个键（如 Ctrl+F）进入查找模式
2. 在状态栏显示 "Find: "
3. 收集用户输入的查找字符串
4. 遍历 `tb[]` 匹配查找字符串
5. 将光标移动到匹配位置

### 3. 添加撤销功能

需要添加"历史"栈，记录每次插入/删除操作的变化：
```c
#define MAX_UNDO 100
static struct {
    int type;       // 0=insert, 1=delete, 2=split, 3=join
    int row, col;
    char ch;
} undo_stack[MAX_UNDO];
static int undo_ptr;
```

每次 `ins()`/`del()`/`split()`/`join()` 时，将操作记录压入栈中。
按 Ctrl+Z 时弹出栈顶并逆向执行。

### 4. 支持中文（UTF-8）

当前编辑器只支持 ASCII。要支持 UTF-8 需要：
1. 将 `MAX_LINE_LEN` 改为字节数而非字符数
2. 正确处理多字节 UTF-8 序列（1-4 字节）
3. 将屏幕列的显示宽度计算改为 UTF-8 感知
4. 光标移动时按字符边界而非字节边界

## 已知限制

1. **屏幕刷新可能较慢**：每次按键都调用 `render()` 全屏刷新。对于串口终端，每帧发送多达 2000 个字符。优化方向：改为增量刷新（只刷新变化的行）。
2. **不支持大文件**：80KB 缓冲约等于 1000 行 × 80 列。
3. **不支持多级撤销**：修改不可逆（除了手动反向编辑）。
4. **不支持二进制文件**：控制字符（< 0x20）显示为点号。
5. **无行号显示**：可以在编辑区左侧添加列显示行号。
