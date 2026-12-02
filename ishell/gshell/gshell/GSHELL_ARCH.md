# GShell — HelloX 图形终端架构文档

> 版本：v190（2026-05-16）
> 文件位置：`v190/gshell/`
> 目标：理解源码结构、函数调用关系、初始化/事件/渲染流程，以便修改和扩展

---

## 目录

1. [概述](#1-概述)
2. [文件清单与职责](#2-文件清单与职责)
3. [屏幕布局与坐标系](#3-屏幕布局与坐标系)
4. [数据结构](#4-数据结构)
5. [初始化流程](#5-初始化流程)
6. [主循环与消息处理](#6-主循环与消息处理)
7. [键盘输入处理](#7-键盘输入处理)
8. [鼠标输入处理](#8-鼠标输入处理)
9. [终端缓冲区 (Terminal)](#9-终端缓冲区-terminal)
10. [渲染系统](#10-渲染系统)
11. [窗口系统 (Window)](#11-窗口系统-window)
12. [光标管理](#12-光标管理)
13. [字体渲染](#13-字体渲染)
14. [构建系统](#14-构建系统)
15. [常见修改场景](#15-常见修改场景)

---

## 1. 概述

GShell 是运行在 HelloX 操作系统上的图形化终端模拟器。它通过 VBE 切换到 1024×768 的图形模式，在 framebuffer 上直接绘制窗口边框、终端文本和滚动条。

**核心特性：**

- VBE 模式 0x118（1024×768，24bpp BGR）
- TTF 字体渲染（stb_truetype 引擎）
- 80 列 × 约 46 行终端
- 1024 行循环缓冲区
- 滚动条（鼠标交互）
- 提示符保护（不可删除）
- 按键消息双通道（AKDOWN / VKDOWN）
- 增量行刷新（输入时仅刷新光标后的部分，减少闪烁）

**架构概览：**

```
main()
  ├─ render_init()          → framebuffer 初始化
  ├─ term_init()            → 终端缓冲区初始化
  ├─ win_init()             → 窗口系统初始化
  ├─ win_draw_frame()       → 绘制窗口边框
  ├─ draw_initial_content() → 绘制初始终端内容
  ├─ draw_cursor()          → 绘制光标
  ├─ win_draw_scrollbar()   → 绘制滚动条
  └─ 消息循环
       ├─ AKDOWN/VKDOWN → process_key()  + 渲染更新
       └─ LBUTTONDOWN   → process_mouse() + 全量重绘
```

---

## 2. 文件清单与职责

| 文件 | 职责 |
|---|---|
| `gshell.c` | 主入口，消息循环，渲染编排，颜色/布局配置 |
| `gshell.h` | 全局常量、数据结构、extern 声明 |
| `terminal.c` / `terminal.h` | 终端环形缓冲区，字符写入，光标追踪 |
| `render.c` / `render.h` | framebuffer 初始化，像素/矩形/线条绘制 |
| `window.c` / `window.h` | 窗口边框、标题栏、滚动条绘制与交互 |
| `font.h` | 字体度量常量（CHAR_WIDTH 等） |
| `ttf_font.c` / `ttf_font.h` | TTF 字体加载，stb_truetype 接口封装 |
| `ttf_render.c` | 字体绘制函数（font_draw_text 等） |
| `font_test.c` | 字体测试（绘制测试文本） |
| `gshell_stubs.c` | 空壳 stub 函数 |
| `hellox.ld` | 链接脚本（PE32, i386, entry=_hx_main） |
| `Makefile` | 构建规则 |

---

## 3. 屏幕布局与坐标系

```
0                    1024
 ├──────────────────────┤
0│   Title Bar (20px)    │
 ├──────────────────────┤ 20
 │  ┌──┐                │
 │  │  │   Content       │
 │  │  │   Area          │  ← WINDOW_BORDER=2
 │  │  │                 │  ← CONTENT_X=2, CONTENT_Y=22
 │  │  │              ┌──┤
 │  │  │    Scrollbar │  │  ← SCROLLBAR_W=16
 │  │  │              └──┤
 │  └──┘                │
 │                      │
768├──────────────────────┘
```

**关键常量（gshell.h）：**

```
SCREEN_WIDTH    = 1024         屏幕宽度
SCREEN_HEIGHT   = 768          屏幕高度
SCREEN_BPP      = 24           每像素位
SCREEN_PITCH    = 3072         (1024 × 3 字节)

WINDOW_TITLE_H  = 20           标题栏高度
WINDOW_BORDER   = 2            边框宽度
SCROLLBAR_W     = 16           滚动条宽度

CONTENT_X       = 2            内容区左上 X
CONTENT_Y       = 22           内容区左上 Y (20 + 2)
CONTENT_W       = 1002         内容区宽度  (1024 - 16 - 6)
CONTENT_H       = 744          内容区高度  (768 - 22 - 2)

CHAR_WIDTH      = 12           字符像素宽度
CHAR_HEIGHT     = 24           字符像素高度
CHAR_STEP_X     = 14           字符横向步进
CHAR_STEP_Y     = 28           字符纵向步进

TERM_COLS       = 80           终端列数
TERM_ROWS_VIS   ~= 46          可见行数  ((768-30)/28)
TERM_BUF_LINES  = 1024         缓冲区总行数
```

**像素坐标函数（render.c）：**

```c
term_col_to_x(col)  // 列号 → 像素 X（含居中偏移）
term_row_to_y(row)  // 行号 → 像素 Y（含居中偏移）

= CONTENT_X + col * CHAR_STEP_X + (CHAR_STEP_X - CHAR_WIDTH) / 2
= CONTENT_Y + row * CHAR_STEP_Y + (CHAR_STEP_Y - CHAR_HEIGHT) / 2
```

---

## 4. 数据结构

### 终端单元 `term_cell_t`（gshell.h）

```c
typedef struct {
    unsigned char ch;   // 字符编码（0 = 空）
    unsigned char attr; // 属性（预留）
} term_cell_t;
```

### 显示状态 `display_t`（gshell.h）

```c
typedef struct {
    unsigned char* fb;  // framebuffer 指针
    int width, height;  // 屏幕尺寸
    int pitch;          // 每行字节数
    int bpp;            // 每像素位数
} display_t;
```

### 终端缓冲区内部状态（terminal.c, static）

```c
static term_cell_t* g_buffer;       // [TERM_BUF_LINES][TERM_COLS]
static int g_head;                   // 最旧行索引（循环缓冲区头）
static int g_tail;                   // 当前写入行索引
static int g_buf_len;                // 缓冲区总行数（≤ 1024）
static int g_cursor_x;              // 当前列
static int g_scroll_offset;         // 滚动偏移（0=最新）
static int g_prompt_len;            // 提示符长度（保护，不可删除）
```

### 颜色定义（gshell.h）

所有颜色以 `R, G, B` 三元组宏定义：

```c
#define COLOR_BLACK   0x00, 0x00, 0x00
#define COLOR_WHITE   0xFF, 0xFF, 0xFF
#define COLOR_INPUT   0xCC, 0xCC, 0xCC   // 浅灰文字
#define COLOR_PROMPT  0x44, 0xBB, 0x44   // 绿色提示符
#define COLOR_CURSOR  0x44, 0xFF, 0x44   // 亮绿光标
#define COLOR_TITLE_BG   0x22, 0x09, 0x2D
#define COLOR_TITLE_FG   0xCC, 0xCC, 0xCC
#define COLOR_BORDER     0x3A, 0x15, 0x35
```

---

## 5. 初始化流程

```
main()
  │
  ├── 1. PrintLine("gshell: started!")       ← 文字模式日志
  │
  ├── 2. render_init()                        ← 切换到图形模式
  │      ├── SwitchToGraphic(&vbe_info)       ← 调用内核 VBE BIOS
  │      ├── 填充 g_display（width/height/pitch/bpp/fb）
  │      └── return 0 / -1
  │
  ├── 3. term_init()                          ← 终端缓冲区初始化
  │      ├── _hx_malloc(1024 × 80 × 2)       ← 分配缓冲区
  │      ├── 清零所有 cell
  │      ├── g_head = 0, g_tail = 0
  │      ├── g_buf_len = 1, g_cursor_x = 0
  │      └── g_prompt_len = 0
  │
  ├── 4. win_init()                           ← 空操作（无动态资源）
  │
  ├── 5. win_draw_frame()                     ← 绘制窗口框架
  │      ├── fill_rect(全屏, 黑色背景)
  │      ├── draw_rect(边框矩形)
  │      ├── fill_rect(标题栏背景)
  │      ├── draw_hline(标题栏底线)
  │      ├── fill_rect(滚动条背景)
  │      └── draw_rect(滚动条边框)
  │
  ├── 6. win_draw_title("[system-view]")
  │      └── draw_string(标题文本)
  │
  ├── 7. draw_initial_content()               ← 绘制终端初始行
  │      └── for 每行: clear_row_fb → draw_row
  │
  ├── 8. draw_cursor()                        ← 绘制光标（绿色下划线）
  │
  ├── 9. win_draw_scrollbar(0, 1)             ← 绘制滚动条滑块
  │
  ├── 10. font_test_init/render 或 错误提示
  │
  └── 11. 进入消息循环
```

注意：初始化流程中**没有打印 prompt**（`term_puts(PROMPT)` 只在每次回车后才被调用）。初始内容为空，按回车后开始显示提示符。

---

## 6. 主循环与消息处理

```
while (!g_exit) {
    GetMessage(&msg);      ← 阻塞，等待消息

    switch (msg.command) {
    case KERNEL_MESSAGE_AKDOWN:     ← ASCII 键码消息
    case KERNEL_MESSAGE_VKDOWN:     ← 虚拟键码消息
        → 按键处理（详见第 7 节）
        break;

    case KERNEL_MESSAGE_LBUTTONDOWN: ← 鼠标左键点击
        → 鼠标处理（详见第 8 节）
        break;

    default: break;
    }
}
```

HelloX 消息系统：每个键盘事件可能发送**两条消息**（AKDOWN + VKDOWN），需要在 process_key 中分别处理。

---

## 7. 键盘输入处理

### 7.1 处理流程

```
收到 AKDOWN / VKDOWN 消息
  │
  ├─ 1. 保存旧光标位置
  │      cc_before = term_get_cursor_col()
  │      cr_before = term_get_cursor_row()
  │
  ├─ 2. 快照旧光标像素坐标
  │      └─ 遍历 term_get_visible_row(cr_before) 中 col 0..cc_before-1
  │         累加 ttf_get_char_advance() 计算像素 X
  │         保存 old_cursor_px, old_cursor_py
  │
  ├─ 3. process_key(&msg)      ← 修改终端缓冲区
  │
  ├─ 4. 根据按键类型刷新界面
  │      ├─ Newline  (vk=13/10)  → 全行重绘
  │      ├─ Backspace (vk=8/127) → 全行重绘 + 擦除旧光标
  │      └─ 普通字符             → 部分刷新 + 擦除旧光标
  │
  └─ 5. draw_cursor() + win_draw_scrollbar()
```

### 7.2 process_key() 函数详解

```c
static void process_key(MSG* msg) {
    unsigned short vk = (unsigned short)(msg->lParam & 0xFFFF);

    if (msg->command == KERNEL_MESSAGE_AKDOWN) {
        // ── AKDOWN 分支 ──
        if (vk >= 32 && vk <= 126) {
            // 可打印 ASCII 字符
            term_putchar(ch);       // 写入缓冲区
            g_input_buf[] += ch;    // 保存到输入缓存
        } else switch (vk) {
        case 13: case 10:           // 回车 / 换行
            term_newline();         // 换行
            term_puts(PROMPT);      // 打印提示符 "[system-view] "
            term_mark_prompt();     // 记录提示符长度
            break;
        case 8: case 127:           // 退格 / DEL
            term_backspace();       // 删除前一个字符
            g_input_len--;          // 更新输入缓存
            break;
        case 27: g_exit = 1; break; // ESC → 退出
        }
    } else if (msg->command == KERNEL_MESSAGE_VKDOWN) {
        // ── VKDOWN 分支 ──
        switch (vk) {
        case VK_ESC:    g_exit = 1; break;
        case VK_RETURN:
            // 同 AKDOWN 的回车处理
            break;
        case VK_BACKSPACE:
            // 同 AKDOWN 的退格处理
            break;
        }
    }
}
```

注意：
- HelloX 可能对一个按键同时发出 AKDOWN 和 VKDOWN，因此 `process_key` 中两个分支都需要处理
- PROMPT = `[system-view] `（14 个字符）
- `term_mark_prompt()` 记录当前光标位置到 `g_prompt_len`，之后 backspace 不能删除提示符范围内的字符

### 7.3 界面刷新策略

**换行（Newline）：**
```c
if (term_get_total_lines() > TERM_ROWS_VIS)
    scroll_fb_up();            // framebuffer 上滚
clear_row_fb(cr);              // 清除当前行
draw_row(cr);                  // 重绘当前行
if (cr > 0) {
    clear_row_fb(cr - 1);      // 也清除前一行（可能有旧光标残留)
    draw_row(cr - 1);
}
```

**退格（Backspace）：**
```c
clear_row_fb(cr);                  // 全行清除
draw_row(cr);                      // 全行重绘
if (old_cursor_px >= 0)
    fill_rect(old_cursor_px, ...); // 擦除旧光标绿线
```
退格走全行刷新是为了保证不会因为部分刷新逻辑错误导致残留。

**普通字符：**
```c
if (old_cursor_px >= 0)
    fill_rect(old_cursor_px, ...); // 擦除旧光标绿线（在文字基线下方 2px）
draw_row_from(cr, cc_before);      // 从旧光标列开始部分刷新
```
普通字符走部分刷新以减少闪烁。

---

## 8. 鼠标输入处理

```
case KERNEL_MESSAGE_LBUTTONDOWN:
    mx = msg.lParam & 0xFFFF           // 鼠标 X
    my = (msg.lParam >> 16) & 0xFFFF   // 鼠标 Y
    win_handle_scrollbar_click(mx, my, total_lines)
        ↓ 如果点击在滚动条区域
    term_scroll_to(new_offset)
        ↓ 然后全量重绘
    for 所有可见行: clear_row_fb(r) + draw_row(r)
    win_draw_scrollbar(...)
```

**滚动条点击计算（win_handle_scrollbar_click）：**
- 判断点击是否在滚动条矩形内
- 计算相对位置比例：`rel_y / SCROLLBAR_H`
- 换算为滚动偏移：`(rel_y × (total - visible)) / SCROLLBAR_H`

---

## 9. 终端缓冲区 (Terminal)

### 9.1 环形缓冲区结构

```
g_buffer: [0] [1] [2] ... [1023]   ← 每行 80 个 term_cell_t
           ↑               ↑
         g_head          g_tail（当前写入行）
```

- 循环缓冲区，1024 行
- `g_tail` 指向当前正在输入的行
- `g_head` 指向最旧的行（当缓冲区满时被覆写）
- `g_buf_len` 记录确切的已用行数

### 9.2 可见行映射

```c
visible_to_buf(vis_row)
    → 可见行 0（最旧）= g_tail - num_vis + 1
    → 可见行 N      = g_tail - num_vis + 1 + N
    → 最后一行（最新）= g_tail
```

光标总是在最末行（`g_tail`）。

### 9.3 字符写入 (term_putchar)

| 字符 | 行为 |
|---|---|
| `\r` | `g_cursor_x = 0`（回车） |
| `\n` | 换行：`g_tail++`，清空新行，必要时 `g_head++` |
| `\b` / 127 | 如果 `g_cursor_x > g_prompt_len`，光标左移并清空该 cell |
| 可打印字符 | 写入 `g_cursor_x` 位置，光标右移 |

### 9.4 提示符保护

```c
if (g_cursor_x > g_prompt_len) {
    g_cursor_x--;
    cell->ch = 0;
}
```

- `term_mark_prompt()` 记录输入 prompt 后的光标位置
- 退格不能删除 prompt 的字符（但能删除之后输入的内容）

---

## 10. 渲染系统

### 10.1 framebuffer 初始化

`render_init()` 通过 `SwitchToGraphic()` 调用 VBE BIOS 设置模式 0x118（1024×768，24bpp）。framebuffer 地址从 VBE 信息中获得（通常为 `0xE0000000`）。

BGR 像素顺序（VirtualBox VBE 要求）：
```c
p[0] = B; p[1] = G; p[2] = R;
```

### 10.2 基本绘图函数（render.c）

| 函数 | 说明 |
|---|---|
| `put_pixel(x, y, r, g, b)` | 单像素（带边界检查） |
| `fill_rect(x, y, w, h, r, g, b)` | 填充矩形（带边界裁剪） |
| `draw_hline` | 水平线（= fill_rect with h=1） |
| `draw_vline` | 垂直线（= fill_rect with w=1） |
| `draw_rect` | 矩形边框（四条线） |

**fill_rect 边界安全：**
```c
x1 = max(0, x)
x2 = min(g_display.width, x + w)
// 类似地对 y 裁剪
```

### 10.3 行刷新函数（gshell.c）

**`clear_row_fb(vis_row)`** — 整行清除为黑色：
```c
fill_rect(CONTENT_X, pix_y, CONTENT_W, CHAR_STEP_Y, COLOR_BLACK)
```
清除宽度精确等于 `CONTENT_W`（1002px），不会擦到边框。

**`draw_row(vis_row)`** — 整行绘制：
```c
cells = term_get_visible_row(vis_row)
buf = build_line_string(cells)   // 将 cell 数组转 UTF-8 字符串
font_draw_text(CONTENT_X, pix_y, buf, COLOR_INPUT, COLOR_BLACK)
```

**`draw_row_from(vis_row, start_col)`** — 从指定列开始部分刷新：
```c
// 1. 清除 start_col → 行尾（限制在 CONTENT_W 内）
px = CONTENT_X + start_col * CHAR_STEP_X;
row_w = min((80 - start_col) * 14, CONTENT_X + CONTENT_W - px)
fill_rect(px, pix_y, row_w, CHAR_STEP_Y, COLOR_BLACK)

// 2. 从行首重绘整行
buf = build_line_string(cells)
font_draw_text(CONTENT_X, pix_y, buf, COLOR_INPUT, COLOR_BLACK)
```

**`build_line_string()`** — 将 term_cell_t 数组转换为 C 字符串：
- 从 col 0 开始，遇到 `ch == 0` 就停止
- 正确处理 UTF-8 多字节序列（CJK 字符）

**`scroll_fb_up()`** — 帧缓冲区上滚一行：
```c
memmove(fb, fb + CHAR_STEP_Y * pitch, (TERM_ROWS_VIS - 1) * CHAR_STEP_Y * pitch)
clear_row_fb(last_row)
```
使用 `memmove` 直接移动像素数据，比逐行重绘快得多。

### 10.4 全行 vs 部分刷新场景

| 触发条件 | 刷新方式 | 原因 |
|---|---|---|
| 初始绘制 | `draw_initial_content()`: 全行 | 首次 |
| 换行 | `clear_row_fb` + `draw_row`: 全行 | 行内容变化大 |
| 退格 | `clear_row_fb` + `draw_row`: 全行 | 避免部分刷新残留 |
| 输入字符 | `draw_row_from(cc_before)`: 部分 | 减少闪烁 |
| 鼠标点击滚动条 | 全量重绘所有行 | 行内容可能大幅变化 |

---

## 11. 窗口系统 (Window)

### 11.1 框架绘制 (win_draw_frame)

绘制顺序（Z-order 从底到顶）：
1. 全屏黑色背景
2. 紫色边框矩形（内容区域四周）
3. 紫色标题栏背景
4. 标题栏下边线
5. 滚动条深色背景
6. 滚动条边框

### 11.2 滚动条 (win_draw_scrollbar)

```
滚动条区域: x=1006, y=22, w=16, h=744
滑块高度:   max(8, 744 × 可见行数 / 总行数)
滑块 Y 位置: SCROLLBAR_Y + (偏移 × (SCROLLBAR_H - 滑块高) / (总行数 - 可见行数))
```

当 `总行数 ≤ 可见行数` 时隐藏滑块。

### 11.3 滚动交互

点击滚动条 → `win_handle_scrollbar_click()` → 返回新偏移 → `term_scroll_to()` 设置 → 全量重绘。

注意：当前版本 `term_scroll_to()` 设置 `g_scroll_offset`，但 **`visible_to_buf()` 未使用 `g_scroll_offset`**，滚动功能在 v190 中暂不生效。光标行 `term_get_cursor_row()` 仍返回最末行。

---

## 12. 光标管理

### 12.1 光标样式

绿色下划线（2px 高，位于字符基线下方 2px）：

```c
fill_rect(px, py + 2, CHAR_WIDTH, 2, COLOR_CURSOR);
```

### 12.2 光标像素位置计算 (draw_cursor)

```c
px = CONTENT_X + (CHAR_STEP_X - CHAR_WIDTH) / 2;  // 起始 X
py = term_row_to_y(cr) + ttf_get_baseline();        // 基线 Y

// 遍历 col 0..cc-1 累加每个字符的 advance
for (col = 0; col < cc; col++) {
    px += ttf_get_char_advance(cells[col].ch);
    // 对 CJK (3-byte UTF-8) 特殊处理
}
```

### 12.3 旧光标擦除

旧光标绿线位于文字基线下方 2px，而 `draw_row_from` 的清除操作只覆盖 `CHAR_STEP_Y` 高度的矩形区域。当光标列有字符时，文字覆盖了绿线位置；但**当光标位于空列（字符清 0 后的位置）时，绿线不会被文字覆盖，就会残留在屏幕上**。

解决方案：在 `process_key` **之前**快照旧光标像素坐标，然后在渲染时用 `fill_rect(old_px, old_py + 2, ...)` 将其擦除为黑色。

关键：快照必须在 `process_key` 之前，因为 backspace 会清除 cell，导致后续遍历无法正确计算出像素位置。

---

## 13. 字体渲染

### 13.1 TTF 引擎

使用 **stb_truetype.h**（单头文件 TTF 解析库）：
- `ttf_font.c` — 封装加载和度量函数
- `ttf_render.c` — 封装绘制函数（`font_draw_text`）

### 13.2 关键函数

```c
// ttf_font.h / ttf_font.c
int ttf_get_baseline(void);           // 字体基线偏移
int ttf_get_char_advance(int cp);     // 字符宽度 advance

// ttf_render.c
void font_draw_text(x, y, str, fg_r, fg_g, fg_b, bg_r, bg_g, bg_b);
    // 绘制 UTF-8 字符串（混合 ASCII + CJK）
    // 支持 ttf_get_char_advance 进行等宽/比例混合排版
```

### 13.3 字体度量常量（font.h）

```c
CHAR_WIDTH   = 12    // 近似 ASCII 宽度
CHAR_HEIGHT  = 24    // 字符高度
CHAR_STEP_X  = 14    // 水平步进（宽 + 间距）
CHAR_STEP_Y  = 28    // 垂直步进（高 + 间距）
```

这些常量用于**屏幕布局计算**（行距、列距），而实际渲染的字符宽度由 TTF 引擎的 `advance` 决定。两者可能略有差异，这会导致光标位置与文字位置之间出现亚像素偏移。

---

## 14. 构建系统

### 14.1 编译命令

```bash
cd v190/gshell/gshell
make              # 完整构建
make clean && make   # 清理后构建
```

### 14.2 工具链

- 编译器：clang (freestanding, 32-bit)
- 链接器：GNU ld (i386pe 格式)
- 输出：`gshell.exe`（PE32 格式）
- 入口：`_hx_main` → C 库初始化 → `main()`

### 14.3 编译选项

```
-m32 -ffreestanding -nostdlib -nostdinc -fno-builtin
-fno-stack-protector -fno-pic -fno-PIE
```

没有标准库链接，所有 C 库函数由 `../` 下的 HelloX 专用实现提供（string.c, memory.c, stdio.c 等）。

### 14.4 链接脚本（hellox.ld）

- 加载地址：`0x00400000`
- 段排列：.text → .rdata → .data → .bss → .reloc
- 输出格式：`pei-i386`

---

## 15. 常见修改场景

### 15.1 修改屏幕分辨率

1. 修改 `gshell.h` 中的 `SCREEN_WIDTH` / `SCREEN_HEIGHT`
2. 修改 `render_init()` 中的 `GraphicNum`（VBE 模式号，0x118 = 1024×768）
3. 重新计算 `CONTENT_W`, `CONTENT_H`, `TERM_ROWS_VIS`

### 15.2 修改终端列数/行数

1. 修改 `TERM_COLS` / `CHAR_STEP_X` / `CHAR_STEP_Y`
2. 调整 `CONTENT_W` 确保 `TERM_COLS * CHAR_STEP_X ≤ CONTENT_W`
3. `TERM_ROWS_VIS` 自动计算

### 15.3 修改提示符

- 修改 `gshell.h` 中 `#define PROMPT "[system-view] "`
- 注意 `term_mark_prompt()` 自动记录长度，无需手动调整

### 15.4 修改颜色主题

- 编辑 `gshell.h` 中的 `COLOR_*` 宏定义
- 每个颜色定义为 3 个单独宏（`COLOR_X_R`, `COLOR_X_G`, `COLOR_X_B`）和一个三元组宏（`COLOR_X r, g, b`）

### 15.5 添加新按键处理

1. 在 `process_key()` 的 AKDOWN 和 VKDOWN 分支中添加 `case` 
2. 在消息循环的渲染部分增加对应的刷新逻辑

### 15.6 开启命令历史

- 可在 `process_key` 中添加 `VK_UPARROW` / `VK_DOWNARROW` 处理
- `g_input_buf` 当前仅作为单行输入缓存

### 15.7 修复滚动条

当前 `term_scroll_to` 设置了 `g_scroll_offset`，但 `visible_to_buf()` 未使用它。如需启用：
```c
static int visible_to_buf(int vis_row) {
    // 在计算时加入 g_scroll_offset
    int base = g_tail - g_scroll_offset - num_vis + 1 + vis_row;
    return base % TERM_BUF_LINES;
}
```
并确保鼠标点击刷新时正确重绘。

---

## 16. 颜色系统详解

### 16.1 颜色定义位置

所有颜色常量在 **`gshell.h`** 中定义，位于 `// Ubuntu terminal color scheme` 注释之后。

每条颜色有两种宏形式：

| 形式 | 用途 | 示例 |
|---|---|---|
| 三元组宏 | 传递给 `fill_rect()` 等函数 | `COLOR_BLACK` → `0x00, 0x00, 0x00` |
| 单通道宏 | 单独传递 R/G/B | `COLOR_BLACK_R` / `COLOR_BLACK_G` / `COLOR_BLACK_B` |

### 16.2 颜色完整清单

| 宏名 | 值 (R,G,B) | 用途 | 对应位置 |
|---|---|---|---|
| `COLOR_BLACK` | 0, 0, 0 | 终端文字背景色 | 所有文字区域的底色 |
| `COLOR_WHITE` | 255, 255, 255 | 预留 | 未用 |
| `COLOR_GREEN` | 0, 255, 0 | 预留（原始光标色） | 原光标，已被 COLOR_CURSOR 取代 |
| `COLOR_DARK` | 0, 0, 0 | 全屏背景 | `win_draw_frame()` 中 `fill_rect(0,0,全屏)` |
| `COLOR_TITLE_BG` | 45, 9, 34 (0x2D,0x09,0x22) | 标题栏背景 | `win_draw_frame()` → `fill_rect(标题栏)` |
| `COLOR_TITLE_FG` | 204, 204, 204 (0xCC) | 标题栏文字色 | `win_draw_title()` → `draw_string()` |
| `COLOR_BORDER` | 53, 21, 42 (0x35,0x15,0x2A) | 窗口边框 | `win_draw_frame()` → `draw_rect()` / `draw_hline()` |
| `COLOR_SCROLL_BG` | 18, 5, 16 (0x12,0x05,0x10) | 滚动条背景 | `win_draw_frame()` / `win_draw_scrollbar()` |
| `COLOR_SCROLL_BAR` | 58, 24, 68 (0x3A,0x18,0x44) | 滚动条滑块 | `win_draw_scrollbar()` → `fill_rect(滑块)` |
| `COLOR_CURSOR` | 68, 255, 68 (0x44,0xFF,0x44) | 光标下划线 | `draw_cursor()` → `fill_rect(绿线)` |
| `COLOR_PROMPT` | 68, 187, 68 (0x44,0xBB,0x44) | 提示符 "[system-view] " | `draw_row()` / `draw_row_from()` 中 `font_draw_text()` 的 fg 参数 |
| `COLOR_INPUT` | 204, 204, 204 (0xCC) | 用户输入的文字 | 同上 |
| `COLOR_STATUS` | 102, 102, 102 | 预留（状态栏文字） | 未在代码中使用 |

### 16.3 各元素颜色对应表

| 界面元素 | 颜色宏 | 在哪个文件中使用 | 调用函数 |
|---|---|---|---|
| 全屏背景 | `COLOR_DARK` | `window.c` | `win_draw_frame()` |
| 标题栏背景 | `COLOR_TITLE_BG` | `window.c` | `win_draw_frame()` |
| 标题栏文字 | `COLOR_TITLE_FG` | `window.c` | `win_draw_title()` |
| 窗口边框 | `COLOR_BORDER` | `window.c` | `win_draw_frame()` |
| 终端文字背景 | `COLOR_BLACK` | `gshell.c` | `clear_row_fb()`, `draw_row()`, `draw_row_from()` |
| 提示符文字 | `COLOR_PROMPT` | `gshell.c` | `font_draw_text()` 的 fg 参数 |
| 输入文字 | `COLOR_INPUT` | `gshell.c` | `font_draw_text()` 的 fg 参数 |
| 光标下划线 | `COLOR_CURSOR` | `gshell.c` | `draw_cursor()` |
| 滚动条背景 | `COLOR_SCROLL_BG` | `window.c` | `win_draw_frame()`, `win_draw_scrollbar()` |
| 滚动条滑块 | `COLOR_SCROLL_BAR` | `window.c` | `win_draw_scrollbar()` |

### 16.4 如何修改颜色

**修改单个颜色：** 在 `gshell.h` 中找到对应的三元组宏和三个单通道宏，修改 R/G/B 值。

示例：将终端文字从灰色改为白色
```c
// 修改前
#define COLOR_INPUT         0xCC, 0xCC, 0xCC
#define COLOR_INPUT_R       0xCC
#define COLOR_INPUT_G       0xCC
#define COLOR_INPUT_B       0xCC

// 修改后
#define COLOR_INPUT         0xFF, 0xFF, 0xFF
#define COLOR_INPUT_R       0xFF
#define COLOR_INPUT_G       0xFF
#define COLOR_INPUT_B       0xFF
```

注意：**三元组和单通道宏必须同时修改**，因为代码中两种形式都在使用。

**全局主题切换：** 可以添加一组新的 `COLOR_*` 宏并用 `#ifdef THEME_DARK` 条件编译。需要统一替换 `gshell.c` 和 `window.c` 中对颜色的引用。

### 16.5 颜色在 BGR 像素顺序下的表现

framebuffer 的像素顺序是 **BGR**（Linux 内核 fbdev 和 VirtualBox VBE 的默认格式）。`fill_rect()` 和 `put_pixel()` 的实现是：

```c
p[0] = b; p[1] = g; p[2] = r;  // BGR 写入
```

宏定义中写的 `COLOR_TITLE_BG 0x22, 0x09, 0x2D` 会被展开为：
```c
fill_rect(x, y, w, h, 0x22 /* R */, 0x09 /* G */, 0x2D /* B */);
```

而内部写入时为：
```c
p[0] = 0x2D; p[1] = 0x09; p[2] = 0x22;  // 实际像素得到 B=0x2D, G=0x09, R=0x22 → 深紫色
```

对人眼来说看起来正确。如果需要修改颜色，**直接用 RGB 值定义宏即可**，`put_pixel`/`fill_rect` 内部会正确处理 BGR 顺序转换。

### 16.6 颜色格式的补充说明

`gshell.h` 中还定义了 `gs_color_t` 结构体和 `GS_COLOR` 宏：

```c
typedef struct {
    unsigned char b, g, r, a;  // 注意 B,G,R,A 顺序
} gs_color_t;

#define GS_COLOR(r, g, b) {(unsigned char)(b), (unsigned char)(g), (unsigned char)(r), 255}
```

该结构体可用于打包颜色值传递，但当前代码中尚未使用。所有颜色目前仍然通过 `R, G, B` 三个单独参数传递。

---

## 附录：函数调用关系图

```
初始化:
  main()
    ├─ render_init()
    │     ├─ memset(VBE info)
    │     ├─ SwitchToGraphic()     ← 内核调用
    │     └─ 填充 g_display
    ├─ term_init()
    │     ├─ _hx_malloc(1024*80*2)
    │     └─ 清零缓冲区
    ├─ win_init()
    ├─ win_draw_frame()
    │     ├─ fill_rect() x3
    │     ├─ draw_rect() x2
    │     └─ draw_hline() x2
    ├─ win_draw_title()
    │     └─ draw_string()
    ├─ draw_initial_content()
    │     └─ [for rows: clear_row_fb() + draw_row()]
    │           ├─ fill_rect()        ← clear_row_fb
    │           ├─ build_line_string()
    │           └─ font_draw_text()   ← draw_row
    ├─ draw_cursor()
    │     ├─ ttf_get_baseline()
    │     ├─ ttf_get_char_advance() x N
    │     └─ fill_rect()
    └─ win_draw_scrollbar()
          └─ fill_rect() x2

消息循环:
  GetMessage(&msg)
    │
    ├─ AKDOWN / VKDOWN:
    │   ├─ term_get_cursor_col()      ← cc_before
    │   ├─ term_get_cursor_row()      ← cr_before
    │   ├─ term_get_visible_row()     ← 快照旧光标位置
    │   │     └─ visible_to_buf() → term_get_cell()
    │   ├─ ttf_get_char_advance() x N ← 计算像素 X
    │   ├─ process_key(&msg)
    │   │     ├─ term_putchar()
    │   │     ├─ term_newline()
    │   │     ├─ term_puts() / term_mark_prompt()
    │   │     └─ term_backspace()
    │   ├─ [Newline] scroll_fb_up()
    │   │     └─ memmove() + clear_row_fb()
    │   ├─ clear_row_fb() + draw_row()      ← backspace/newline
    │   ├─ fill_rect()                       ← 擦除旧光标
    │   ├─ draw_row_from()                   ← 部分刷新（普通字符）
    │   │     ├─ fill_rect()                 ← 清除部分
    │   │     ├─ build_line_string()
    │   │     └─ font_draw_text()            ← 重绘
    │   ├─ draw_cursor()                     ← 新光标
    │   └─ win_draw_scrollbar()
    │
    └─ LBUTTONDOWN:
        ├─ process_mouse()
        │     └─ win_handle_scrollbar_click()
        │           → term_scroll_to()
        └─ [for all rows: clear_row_fb() + draw_row()]
            + win_draw_scrollbar()
```
