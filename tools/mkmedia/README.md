# mkmedia — HelloX 启动 U 盘 / VHD 制作工具

`mkmedia` 用于生成可引导 HelloX OS 的介质，支持：

- **固定 VHD**（Hyper-V / VirtualBox / QEMU 等）
- **raw 镜像**（`.img`，QEMU 等）
- **物理 U 盘**（Windows 与 Linux，直接写盘）

它只读取 `v191/bin/` 下的构建产物（`bootsect`、`bin/import/`），**不修改内核、引导器或文件系统代码**。

## 磁盘布局

```
LBA 0            : bootsect (fat32bs: MBR 代码 + 分区表, 活动分区 0x0C)
LBA 1 .. P-1     : 保留间隙（清零；P 默认为 2048 = 1MiB 对齐）
LBA P            : FAT32 分区
  P              : VBR/BPB
  P+1            : FSInfo
  P+6            : 备份引导扇区
  P+7            : 备份 FSInfo
  P+32 ...       : FAT1 / FAT2
  data ...       : 数据区，根目录簇 2
根目录           : OSLOADR.BIN / OSKERNL.BIN / USRAGENT.BIN + bin/import 全部内容
```

FAT32 几何按容量自动计算（簇大小、FAT 大小），保证簇数满足 FAT32 规范；
例如 256MB 会选用 2KB 簇。

## 构建

Linux:
```bash
cd v191/tools/mkmedia
./scripts/build_linux.sh        # 产物: build/mkmedia
```

Windows（Visual Studio）:
```bat
cd v191\tools\mkmedia
scripts\build_windows.bat       :: 产物: build-win\Release\mkmedia.exe
```

> Windows 下写物理 U 盘需要**以管理员身份**运行。

## 使用

以下命令建议在 `v191/` 目录下执行（默认路径为 `bin/import` 与 `bin/bootsect`）。

### 生成 256MB VHD
```bash
tools/mkmedia/build/mkmedia vhd --out bin/vdisk.vhd --size 256M --verify
```

### 生成 raw 镜像（QEMU）
```bash
tools/mkmedia/build/mkmedia raw --out bin/hellox.img --size 256M --verify
qemu-system-i386 -m 512 -hda bin/hellox.img -boot c -display none -serial stdio
```

### 写物理 U 盘（Linux）
```bash
# 先确认设备；需要 root，且设备未挂载
tools/mkmedia/build/mkmedia list
sudo tools/mkmedia/build/mkmedia usb --disk /dev/sdX --src bin/import --bootsect bin/bootsect
```

### 写物理 U 盘（Windows）
```bat
:: 以管理员身份运行；--disk N 表示 PhysicalDriveN
tools\mkmedia\build-win\Release\mkmedia.exe list
tools\mkmedia\build-win\Release\mkmedia.exe usb --disk 2
```

### 校验 / 浏览镜像
```bash
tools/mkmedia/build/mkmedia verify bin/vdisk.vhd --src bin/import
tools/mkmedia/build/mkmedia ls bin/vdisk.vhd
```

## 参数

| 参数 | 说明 |
|---|---|
| `--out <file>` | VHD/raw 输出文件 |
| `--size <n>` | 虚拟磁盘大小，支持 `K/M/G`（默认 256M） |
| `--disk <N\|/dev/sdX>` | 物理盘（Windows 为 PhysicalDriveN 的 N，Linux 为设备路径） |
| `--src <dir>` | 导入源目录（默认 `bin/import`） |
| `--bootsect <file>` | 引导扇区（默认 `bin/bootsect`） |
| `--part-offset <sectors>` | 分区起始 LBA（默认 2048 = 1MiB 对齐） |
| `--label <name>` | FAT32 卷标（默认 `HX_SYSTEM`） |
| `--volume-id <hex>` | 卷序列号（0 自动生成） |
| `--force` | 允许非可移动盘 / 跳过交互确认 |
| `--dry-run` | 只解析与打印计划，不写盘 |
| `--verify` | 创建后回读校验（结构 + 与源文件大小/CRC 比对） |
| `--reproducible` | 固定时间戳/ID，便于发布镜像可复现 |
| `--raw-loader` | 额外在 LBA2 写 raw `osloadr.bin`（旧路径兼容，默认关） |
| `--log <file>` | 追加日志到文件 |

## 依赖的构建产物

制作发布介质前，请先用内核构建流程刷新以下文件：

- `bin/bootsect`：由 `kernel/arch/x86/fat32bs.asm` 汇编生成
- `bin/import/osloadr.bin`、`bin/import/oskernl.bin`、`bin/import/usragent.bin`
  （由 `batch.bat` 等流程生成）
- `bin/import/` 其余需要随盘发布的文件/目录（会**原样导入**）

> 注意：仓库里现有的 `bin/import/oskernl.bin` 可能是较早版本的构建产物（启动时显示
> “Version 1.900”），发布前请用 V1.91 的构建产物替换。

## 校验与测试

- `mkmedia verify` 会检查 MBR/分区表、BPB、FSInfo、FAT 镜像一致性、必需的系统文件，
  并递归比对源目录中每个文件的**大小与 CRC32**。
- 也可用系统工具独立校验：
  ```bash
  dd if=bin/vdisk.vhd of=/tmp/part.img bs=512 skip=2048 count=522240
  fsck.fat -n /tmp/part.img
  ```
- QEMU 启动（VHD 需显式指定 `format=vpc`）：
  ```bash
  qemu-system-i386 -m 512 -drive file=bin/vdisk.vhd,format=vpc,if=ide -boot c \
                   -display none -serial stdio
  ```

## 限制与注意事项

- 仅支持 **BIOS/CSM 引导**（`fat32bs` 是 16 位 BIOS 引导代码）；UEFI-only 机器需另加 UEFI 引导。
- 物理盘逻辑扇区必须为 **512 字节**；4Kn 设备会被拒绝。
- FAT32 限制：单文件 ≤ 4GB（减 1），卷 ≤ ~2TB。
- 写物理盘需要管理员/root，且目标卷未挂载；Linux 会拒绝根盘与非可移动盘（除非 `--force`）。
- VHD 为**固定**类型；QEMU 自动探测可能把它识别为 raw，请用 `format=vpc` 或 `qemu-img -f vpc`。
- `bin/import` 按目录原样导入，不做内容筛选。
