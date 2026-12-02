# 通信卫星星座路由 APP（rt_proto）设计方案 —— 星历驱动时间片快照路由

- 状态：设计稿 v2（星历为核心，动态路由 → 静态查表）
- 适用范围：cFS（Bootes）+ HelloX OS，静态链接单 `cfs.exe`
- 相关决策文档：`l0_arch_cfsport.md`、`mile_stone.md`

---

## 1. 目标与约束

新增 cFS 应用 `rt_proto`，核心思路：**用星历"预知未来"，把动态路由变成静态查表**。

1. 依据全网星历，预计算未来若干**时间片**内每颗卫星的邻居关系，为每个时间片生成一张路由表；
2. 卫星转发时，按**当前时间片**查表，得到目的 → 方向（东/南/西/北/下），映射到（下一跳 IP + 出接口）后安装进内核 FIB；
3. **保留在线修正能力**：本地 ISL 故障等不可预测因素，由本地健康检测发现，并在当前时间片拓扑上做**局部修正**，无需全网泛洪；
4. 周期性下传 HK/拓扑/路由遥测，地面图形化展示（含时间片推进动画、预测 vs 实际、修正路径高亮）。

约束（沿用移植决策）：

- 静态链接单 `cfs.exe`，APP 经 `es_start.scr` + `OS_STATIC_SYMBOL_TABLE` 注册；
- 不修改 hxlib，缺口补在 `adapt/`；APP 源码放 `cfs/apps/rt_proto/`；
- 网络 socket 已开启，ISL 直接用 OSAL socket；
- 内核路由表已预留 `IP_ROUTE_TYPE_OSPF`/`ROUTE_METRIC_OSPF`，但需内核侧新增用户态路由安装 syscall；
- 测试床 3 星起步，扩展到 N 星（设计面向 1 万星规模）。

## 2. 协议选型（修订）：星历驱动时间片快照路由

原 v1 的 SLSR（简化链路状态 + 全网泛洪 + 实时 SPF）在超大规模下不适用（泛洪流量 + 高频全局重算）。修订为**快照路由（snapshot routing）**，对应 IETF **TVR（Time-Variant Routing）** 思路与 CCSDS **接触图路由（Contact Graph Routing, CGR）** 思想：

- **离线预计算**：按星历把时间切成离散时间片，为每片算出全网邻接关系与路由表；
- **在线零计算**：转发只是"当前时间片查表 + 按方向出接口"，稳态不跑路由算法、不泛洪；
- **本地修正**：不可预测故障由本地检测 + 局部重算兜底，不做全网链路状态泛洪。

为什么可去掉实时泛洪：

- LEO 星座拓扑由星历**确定性可预测**，无需"发现"；
- 逐跳转发 + 故障相邻星本地修正即可保持无环，无需全网广播故障；
- 路由表体积小（见 §5），预计算存储代价远低于泛洪/重算代价。

## 3. 总体架构（数据流）

```
                        ┌────────────────── 离线（地面站）──────────────────┐
  全网星历(TLE/轨道参数) ──> 时间片划分 ──> 每片邻接矩阵 + 每星路由表(SPF)   │
                        │       └──> 各星"时间片路由表文件" 上传 /cf          │
                        └───────────────────────────────────────────────────┘

                        ┌────────────────── rt_proto APP（星上）────────────────┐
  CFE_TIME(MET) ────────┼─> 时间片时钟(rt_proto_time)  ──> 当前 slot index      │
                        │                                   │                   │
                        │                   时间片路由表(rt_proto_snapshot)      │
                        │                     dest ──> 方向(东南西北下)          │
                        │                                   │                   │
                        │                            方向→(下一跳IP,出接口genif)   │
                        │                                   │  diff              │
                        │                              FIB 安装(rt_proto_kernelif)│
                        │                                   v                   │
  ISL Hello/健康检测 ───┼─> 在线修正(rt_proto_correct) ── 内核 RoutingManager     │
   (不交换拓扑)        │      故障 → 本地SPF重算 → 覆盖该片路由 ──diff──> FIB    │
                        └───────────────────────────────────────────────────────┘
                                     │ HK/TOPO/ROUTE/ADJ 遥测
                                     v
                        SB → to_lab → UDP → 地面(可视化)
```

## 4. 应用内模块与目录结构

```
cfs/apps/rt_proto/
  fsw/
    mission_inc/ rt_proto_perfids.h
    platform_inc/ rt_proto_msgids.h        # 0x18xx 遥令 / 0x08xx 遥测
                  rt_proto_table.h         # 配置表 + 方向/端口映射表
                  rt_proto_internal.h      # 时间片/方向/路由表结构
    src/
      rt_proto_app.c/.h        # 入口 Main/Init/RunLoop、命令、HK
      rt_proto_events.h
      rt_proto_msg.h           # SB 消息(命令/遥测)
      rt_proto_version.h
      rt_proto_time.c/.h       # 时间片时钟：MET -> slot index、片边界事件
      rt_proto_ephemeris.c/.h  # 星历存取 + 位置/ISL可见性预测（v2 星上自治）
      rt_proto_snapshot.c/.h   # 时间片路由表：加载(地面预计算)/生成(星上)
      rt_proto_forward.c/.h    # dest->方向->(下一跳IP,genif)，FIB diff 安装
      rt_proto_correct.c/.h    # 健康检测 + 本地故障修正
      rt_proto_spf.c/.h        # Dijkstra（仅修正路径使用，稳态不跑）
      rt_proto_io.c/.h         # ISL UDP Hello/健康收发（无 LSA 泛洪）
      rt_proto_kernelif.c/.h   # 内核路由 syscall 封装(适配层)
    tables/
      rt_proto_config.c        # 节点级配置 (RT_PROTO_APP.Config)
      rt_proto_dir.c           # 方向/端口映射表 (RT_PROTO_APP.DirTable)
```

## 5. 关键数据结构

```c
/* 逻辑方向（与星座 ISL 几何对应：沿轨/交轨/馈电） */
typedef enum { RT_DIR_NONE=0, RT_DIR_EAST, RT_DIR_WEST, RT_DIR_NORTH,
               RT_DIR_SOUTH, RT_DIR_DOWN, RT_DIR_UP, RT_DIR_LOCAL } RtProto_Dir;

/* 方向 -> 物理端口映射（配置表，方向名与 genif/IP 对应） */
typedef struct {
    RtProto_Dir dir;
    char        genif_name[16];  /* 出接口(HelloX genif 名) */
    uint32      local_ip;        /* 本端 ISL IP */
    uint32      neighbor_ip;     /* 对端 ISL IP（可静态写死，v2 可自动发现） */
    uint16      cost;            /* 该链路度量 */
} RtProto_DirEntry_t;

/* 单个时间片的邻接视图：每个方向连到哪个节点 */
typedef struct {
    uint32 slot_index;
    uint32 slot_start_sec;      /* 该片起始 MET(秒) */
    uint16 slot_duration_sec;
    uint16 neighbor_node[RT_PROTO_NUM_DIR];   /* 0 = 无邻居 */
    uint8  link_state[RT_PROTO_NUM_DIR];      /* 预测 UP/DOWN，可被修正覆盖 */
} RtProto_SlotAdj_t;

/* 单个时间片的路由表：dest -> 方向（每星只存自己的下一跳方向） */
typedef struct {
    uint32 slot_index;
    uint8  dir[RT_PROTO_MAX_NODES];   /* 每目的节点一条，1 字节方向 */
} RtProto_SlotRoute_t;
```

存储量估算（10K 星）：单星单时间片路由表 = 10000 × 1B ≈ 10KB；1 个轨道周期 90min、30s/片 = 180 片 ≈ 1.8MB。可分块压缩、滑动窗口加载，星上无压力。

## 6. 时间片模型与快照生成

- 时间轴从 epoch（MET=0）起按 `T_slot`（默认 30s，可配）切片，`slot_index = MET / T_slot`；
- 预计算窗口：未来 `W` 片（默认 1 个轨道周期，或滑动窗口），星上环形缓冲 + 提前加载；
- 快照来源（可插拔）：
  - **A. 地面预计算上传（v1 主用）**：地面站用全网星历离线算好各星"时间片路由表文件"，上传 `/cf/rtproto_snapshots.dat`，星上只加载查表，**稳态零计算**；
  - **B. 星上自治（v2 增强）**：星上存全网星历，滚动计算未来窗口（抗毁/脱网自主），复用 `rt_proto_ephemeris` + `rt_proto_spf`。

## 7. 转发流程（稳态）

```
每个主循环周期：
  slot = MET / T_slot
  if (slot != 当前 slot) {            // 片边界
     从快照缓冲取 slot 的路由表
     for each 目的前缀:
        dir = route[dest]
        (next_hop_ip, genif) = DirTable[dir]
        生成新 FIB 条目
     diff(旧FIB, 新FIB) -> RtProto_KernelAdd/DelRoute
  }
```

转发动作本身由内核 IP 栈按已安装 FIB 完成；rt_proto 只在**片边界**或**修正**时更新 FIB，规律、可预测、低开销。

## 8. 在线修正（本地链路故障）

1. **健康检测**：每方向 ISL 周期发 Hello/keepalive（或读 PHY 链路状态），`dead_interval` 内未响应 → 判定该方向 down；
2. **本地修正**：
   - 将当前时间片该方向 `link_state` 覆盖为 down（保留预测值，供遥测对比）；
   - 在"当前片拓扑 − 故障链路"上跑一次**局部 SPF**（仅本星，Dijkstra，ms 级）→ 修正后的下一跳方向表；
   - diff 更新 FIB；
3. **无需全网泛洪**：逐跳转发下，只有故障相邻星需要本地修正即可保持无环（SPF 在修正拓扑上保证无环），下游星无需感知；
4. 修正计数、预测 vs 实际差异作为遥测上报。

> 可选增强（v2）：定向/有界故障通告——仅向受影响区域（如上游相邻星）通告故障，加速下游收敛，仍避免全网泛洪。

## 9. 内核 FIB 接口（内核侧前置改动）

内核已有 `RoutingManager.add_iproute(dest, mask, metric, nexthop, route_type, genif_name)` / `del_iproute(dest, mask)`，现仅 shell `iproute` 命令调用。需新增 syscall：

```c
/* kernel/syscall/SYSCALL_NET.C（新增） */
#define SYSCALL_ADDIPROUTE 0xXX
#define SYSCALL_DELIPROUTE 0xXX
/* handler 校验参数后直接调 RoutingManager.add_iproute(..., IP_ROUTE_TYPE_OSPF, genif_name) */
```

用户态封装放 `rt_proto_kernelif.c`（走 `adapt/` syscall 原语）：

```c
int32 RtProto_KernelAddRoute(uint32 dest, uint32 mask, int metric, uint32 nh, const char *genif);
int32 RtProto_KernelDelRoute(uint32 dest, uint32 mask);
```

FIB 安装触发点：① 时间片切换（规律）；② 本地故障修正（偶发）。均为 diff 安装。

## 10. 遥测与遥令设计

### 10.1 消息 ID（V1 方案，避开 0x1880–0x1885 / 0x0880–0x0884）

```
遥令 CMD : RT_PROTO_CMD_MID      0x1887
          RT_PROTO_SEND_HK_MID   0x1888
遥测 TLM : RT_PROTO_HK_TLM_MID   0x0887
          RT_PROTO_TOPO_TLM_MID  0x0888   ← 当前片邻接(预测+实际)
          RT_PROTO_ROUTE_TLM_MID 0x0889   ← 当前 FIB(方向/下一跳)
          RT_PROTO_ADJ_TLM_MID   0x088A   ← 各方向邻居+状态
```

命令码（FC）：`NOOP_CC=0`、`RESET_CTR_CC=1`、`ENABLE_CC=2`、`DISABLE_CC=3`、`FORCE_SLOT_CC=4`（手动切片，调试）、`SHOW_ROUTES_CC=5`、`SHOW_CORRECTIONS_CC=6`。

### 10.2 HK 遥测下传链路（同 v1，细化）

```
sch_lab 定时器(1s) ──读 schlabtb.tbl──> SB 发 RT_PROTO_SEND_HK_MID
        v
rt_proto 订阅 SEND_HK ──> ReportHousekeeping ──> TransmitMsg(HK_TLM 0x0887)
        v
SB ──> to_lab(已订阅 0x0887~0x088A, tolabsub.tbl) ──> OS_SocketSendTo
        v
UDP(CFG_GROUND_IP:CFG_GROUND_PORT, 默认 192.168.169.8:1235)
        v
RoutingService.py(1235) -> ZMQ ipc:///tmp/GroundSystem -> Yamcs / 可视化
```

表改动：`schlabtb.tbl` 加 HK 调度一行；`tolabsub.tbl` 加 `{0x0887,0x0888,0x0889,0x088A}` 四条订阅。

### 10.3 遥测包结构

```c
/* 当前时间片邻接：预测 vs 实际（修正覆盖） */
typedef struct {
    uint32 slot_index; uint32 slot_start_sec; uint16 slot_duration_sec; uint8 spare[2];
    struct { uint8 dir; uint16 neighbor_node; uint32 neighbor_ip;
             uint8 pred_state; uint8 actual_state; uint8 spare; } links[RT_PROTO_NUM_DIR];
} RT_PROTO_TopoTlm_t;

/* 当前 FIB：目的 -> 方向 -> 下一跳 */
typedef struct {
    uint32 slot_index; uint16 num_routes; uint8 spare[2];
    struct { uint32 dest_prefix; uint8 prefix_len; uint8 dir; uint8 corrected;
             uint16 next_hop_node; uint32 next_hop_ip; uint16 metric; } routes[RT_PROTO_MAX_FIB_ENTRIES];
} RT_PROTO_RouteTlm_t;

/* HK：时间片/修正统计 */
typedef struct {
    uint32 slot_index; uint16 secs_to_next_slot;
    uint8  cmd_ctr; uint8 err_ctr; uint8 correction_count; uint8 routing_enabled;
} RT_PROTO_HkTlm_t;
```

CCSDS 布局：6B 主头（stream_id=MID）+ 次头时间 + payload；地面按 stream_id 分派。

## 11. 图形化拓扑与路由展示（修订）

### 11.1 地面端架构（同 v1，`cfs/tools/topo_viewer/`）

- 数据源：ZMQ 订阅 `GroundSystem.*.TelemetryPackets.0x888/0x889/0x88a`（复用 RoutingService.py），或独立调试 UDP 直连 1235；
- 图模型：`networkx.DiGraph`；节点=卫星，边=ISL；地面用**同一星历**复算快照，与星上下传的 TOPO/ROUTE 交叉校验；
- 渲染：`pyvis`(交互 HTML) / `matplotlib`(实时窗口) / PyQt5(并入 GroundSystem，可选)。

### 11.2 新增展示能力（契合快照路由）

1. **时间片推进动画**：随 MET 推进按片刷新拓扑，展示 ISL 交接（某方向邻居切换）；
2. **预测 vs 实际对比**：边颜色区分"预测 UP/实际 UP"（绿）、"预测 UP/实际 DOWN"（红，即故障修正点）、"预测 DOWN"（灰）；
3. **修正路径高亮**：`corrected=1` 的路由条目在路径上特殊标注，直观看到本地修正绕过了故障链；
4. **方向视图**：按东/南/西/北/下方向给边加箭头/标签，体现"按方向转发"；
5. **逐跳路径**：点选源→目的，高亮 `dest → 方向 → 下一跳` 的完整链，标注每跳方向与总 metric。

## 12. 配置表设计

- `RT_PROTO_APP.Config`：`node_id`、`slot_duration_sec`、`snapshot_window`、`hello_interval`、`dead_interval`、`routing_enabled`、`snapshot_source`(file/onboard)；
- `RT_PROTO_APP.DirTable`：每方向一行 `{dir, genif_name, local_ip, neighbor_ip, cost}`，实现"方向 ↔ 物理端口"解耦；
- 星历/快照文件：`/cf/rtproto_eph.dat`（星历，v2）、`/cf/rtproto_snapshots.dat`（预计算时间片路由表，v1）。

表生成：`cfs/tools/elf2cfetbl` 生成 `.tbl` 上传 `/cf`；快照文件由地面离线工具（新增 `cfs/tools/snapshot_gen/`）生成。

## 13. 构建集成（改动清单）

1. `config/cfe_static_symbol_list.c`：`extern void RT_PROTO_AppMain(void);` + 条目 `{"RT_PROTO_AppMain", RT_PROTO_AppMain, "RT_PROTO_APP"}`；
2. `config/satcfg/es_start.scr`：`CFE_APP, rt_proto, RT_PROTO_AppMain, RT_PROTO_APP, 90, 32768, 0x0, 0;`；
3. 新增 `rt_proto_*` 源/头（Makefile 自动 glob）；
4. 上传配置表 `.tbl` 与快照文件到 `/cf`；
5. 修改 `schlabtb.tbl`、`tolabsub.tbl`；
6. 新增地面工具：`cfs/tools/snapshot_gen/`（星历→时间片路由表离线生成）、`cfs/tools/topo_viewer/`（可视化）。

## 14. 分阶段实施计划（里程碑，可回滚）

- **阶段 0（前置/并行）**：内核 `SYSCALL_ADDIPROUTE/DELIPROUTE`；`adapt` syscall 封装；`rt_proto_kernelif` 用 `iproute add` 打通一条静态路由验证通道。
- **阶段 1**：APP 骨架 + 注册启动（Main/Init/RunLoop/HK/NOOP），HK 经 to_lab 下传，地面解析 0x0887。
- **阶段 2**：时间片时钟 + 快照表加载，3 星用静态/手写快照表，片边界 diff 安装 FIB（`iproute list` 验证）。
- **阶段 3**：ISL Hello 健康检测 + 本地故障修正（拉链 → 覆盖 → 局部 SPF → FIB 更新）。
- **阶段 4**：地面 `snapshot_gen` 离线生成快照表 + `topo_viewer` 展示拓扑/路径/修正，预测 vs 实际对比。
- **阶段 5**：链路中断/恢复收敛测试 + 时间片推进动画验证，遥测/报告收尾，git 分段提交。

## 15. 测试方案

- **单元**：时间片计算、Dijkstra、快照生成器逻辑；
- **集成**：VirtualBox 3 个 HelloX VM（`cfs_sata/b/c.exe`），各配 `node_id`/`DirTable`/快照表，FTP 上传后 `loadapp c:\ftp\cfs.exe &`；
- **验证点**：
  1. 片边界切换后 `iproute list` 出现与快照表一致的路由；
  2. 拉断一条 ISL → 该方向实际状态变 DOWN（TOPO 红）→ 修正路径高亮 → FIB 绕过故障链；
  3. 地面 `topo_viewer` 时间片动画正确推进，预测 vs 实际一致；地面复算快照与星上 ROUTE 一致；
  4. 故障恢复 → 修正撤销 → 回到预测路由。

---

## 附：待确认项

1. 内核 syscall（`ADDIPROUTE/DELIPROUTE`）由 Garry 内核侧实现，还是仅出需求？
2. 时间片粒度 `T_slot` 与预计算窗口 `W`（建议 30s × 1 轨道周期）；星历用 TLE 还是简化圆轨道参数？
3. 方向集合是否固定为 东/南/西/北/下（沿轨×2 + 交轨×2 + 馈电），每星 ISL 端口数取多少？
4. 快照表 v1 是否只走"地面预计算上传"，星上自治（v2）何时要？
5. 每星网段划分（FIB 目的前缀）：单星 /24 还是聚合？
