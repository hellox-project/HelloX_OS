# gshell 字体升级方案：stb_truetype + 外部 TTF 文件

## 目标

用 TrueType 字体渲染替代现有的 8×16 ASCII + HZK16 16×16 点阵字体方案，显著提升英文字符和中文字符的显示质量。

## 核心思路

1. **字体单独加载**——TTF 文件存储在文件系统中，GUI 启动时用 `CreateFile`/`ReadFile` 加载到内存
2. **使用 stb_truetype.h**——stb 单头文件 TTF 渲染引擎，输出 8bpp 灰度位图，渲染到 framebuffer
3. **FPU 初始化**——在 `main()` 入口处初始化 x87 FPU（stbtt 内部使用浮点运算）
4. **子集化字体**——用 `pyftsubset` 保留 GB2312 字符集 + ASCII，控制大小在 ~3MB
5. **字形缓存（可选）**——初次渲染后缓存位图加速后续渲染

## 文件变更清单

### 新增文件
| 文件 | 说明 |
|------|------|
| `gshell/stb_truetype.h` | stb 单头文件 TTF 渲染引擎（已下载，195K，未修改） |
| `gshell/ttf_font.c` | 封装 stbtt 的字体初始化、查找、渲染函数 |
| `gshell/ttf_font.h` | ttf_font.c 的头文件，对外 API |
| `gshell/ttf_render.c` | 基于 TTF 的 draw_char/draw_string 实现，替代 render.c 中对应函数 |

### 修改文件
| 文件 | 变更 |
|------|------|
| `gshell/font.h` | 保留字体度量常量，添加 TTF API 声明 |
| `gshell/gshell.c` | main() 添加 FPU 初始化、ttf_init() 调用 |
| `gshell/Makefile` | 添加 ttf_font.o ttf_render.o 编译 |
| `gshell/font_test.c` | 改为调用 TTF 渲染测试 |
| `gshell/render.c` | 替换 draw_char/draw_string 为 TTF 版本 |

### 移除/废弃
| 文件 | 说明 |
|------|------|
| `gshell/hzk16_embed.s` | 不再内嵌 HZK16 |
| `gshell/font_data.c` | 不再需要嵌入 ASCII 8×16 字体数据 |
| `gshell/u2g_table.h` | UTF-8→GB2312 转换表不再需要（stbtt 直接用 Unicode） |

## 字体文件选择

推荐：**Noto Sans SC 子集化版本**

- 选择 A) Noto Sans SC Regular（Google 官方，开源 SIL OFL）
- 选择 B) JetBrains Mono（英文超清）+ Noto Sans SC（仅中文 fallback）—— 需两个 TTF 文件
- **建议选 A**：一个 TTF 文件同时包含 ASCII 和 CJK，简化代码

子集化完成后将文件（命名为 `font.ttf`）放到 VHD 中。

## 详细实现方案

### 1. FPU 初始化

在 `gshell.c` 的 `main()` 开头添加：

```c
__asm__ volatile(
    "clts\n\t"              // 清除 CR0.TS
    "mov %%cr0, %%eax\n\t"
    "and $~0x0C, %%eax\n\t" // 清除 EM(bit 2) 和 TS(bit 3)
    "mov %%eax, %%cr0\n\t"
    "fninit\n\t"            // 初始化 x87 FPU
    :
    :
    : "eax");
```

### 2. ttf_font.h - 封装 API

```c
// 字体初始化：加载 TTF 文件
int ttf_init(const char* font_path);

// 获取字体度量
int ttf_get_font_height(void);
int ttf_get_char_advance(int codepoint);

// 渲染一个 Unicode 字符到位图
// 返回 0 成功，-1 失败
int ttf_render_glyph(int unicode_codepoint, int pixel_height,
                     unsigned char** out_bitmap,
                     int* out_w, int* out_h,
                     int* out_xoff, int* out_yoff);

// 渲染到已有的输出缓冲区
void ttf_render_to_buffer(int unicode_codepoint, int pixel_height,
                          unsigned char* output, int out_w, int out_h, int out_stride);

// 清理
void ttf_shutdown(void);
```

### 3. ttf_render.c - 替换 draw_char/draw_string

将 render.c 中的 `draw_char()` 和 `draw_string()` 替换为基于 TTF 的版本：

```c
void draw_char(int x, int y, unsigned char ch,
               unsigned char fg_r, unsigned char fg_g, unsigned char fg_b,
               unsigned char bg_r, unsigned char bg_g, unsigned char bg_b) {
    // 调用 ttf_render_glyph 获取位图
    // 将 8bpp 灰度位图混合到 framebuffer
}

void draw_string(int x, int y, const char* str, ...) {
    // 逐字符调用 draw_char（纯 ASCII 路径由调用者自行选择）
}

// draw_utf8_string 现在基于 stbtt 渲染
void draw_utf8_string(int x, int y, const char* str, ...) {
    // 解析 UTF-8，对每个 codepoint 调用 draw_char
}
```

### 4. gshell.h 字体度量

```c
// 临时固定值，后续可动态计算
#define CHAR_HEIGHT 24
#define CHAR_WIDTH  12   // 半角英文字符宽度
#define CHAR_SPACING_X 2
```

### 5. 字形缓存（可选的优化）

设计一个简单的 LRU 缓存：
- 缓存最近使用的 N 个字形（如 256 个）
- Key：unicode_codepoint + pixel_height
- Value：8bpp 位图 + 度量信息
- 命中直接写 framebuffer，miss 调用 stbtt 渲染

## 实现步骤

1. ✅ 下载 stb_truetype.h
2. 子集化 Noto Sans SC → `font.ttf`（在 Linux 上用 `pyftsubset`）
3. 新建 `ttf_font.c`/`ttf_font.h`：实现 TTF 加载和 stbtt 封装
4. 新建 `ttf_render.c`：实现基于 TTF 的字符渲染到 framebuffer
5. 修改 `gshell.c`：加 FPU 初始化、改 `font_test_*` 为 `ttf_test_*`
6. 修改 `Makefile`：添加新文件编译
7. 修改 `render.c`：替换 `draw_char`/`draw_string` 调用 TTF
8. 部署 font.ttf 到 VHD
9. 编译、测试

## 部署到 VHD

编写 `deploy_font.py` 脚本（参考 `~/hellox/v190/cc/deploy.py`），将 `font.ttf` 写入 hellox.vhd 文件系统。

## 风险

- **FPU 初始化**：如果 HelloX 内核在 context switch 时不保存 FPU 状态，多线程场景可能会出问题——但当前 GUI 是单线程，问题不大。
- **性能**：每次渲染都走 TTF rasterize，Pentium 可能有点慢。解决方案是字形缓存。
- **字体文件大小**：子集化后的 ~3MB 需要在 VHD 中有足够空间。
