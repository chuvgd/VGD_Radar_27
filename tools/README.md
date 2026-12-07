# RM27 裁判系统多兵种通信工具

本目录是 2027 赛季雷达端的多兵种通信工具链，独立于雷达主工程（`src/`）。
它只做三件事：

1. **编解码**：按 2027 通信协议生成/解析裁判系统串口帧；
2. **模拟**：在没有真实雷达和裁判系统时，用话题数据模拟雷达端输入；
3. **联调**：把雷达侧要发给哨兵的数据经虚拟串口送到哨兵侧，并在 UI 中查看。

主工程 `src/` 不参与编译，也不应被本工具修改。

---

## 1. 目录结构

```
tools/rm27_referee/
├── config/                  # 运行期配置（安装后复制到 share/rm27_referee_node/config）
│   ├── links.yaml           # 物理链路：串口设备、波特率
│   ├── roles.yaml           # 队色与机器人 ID
│   ├── protocol_limits.yaml # 每条命令的链路/长度/频率上限
│   ├── comm_rules.yaml      # 订阅转发规则（按链路分组）
│   ├── sources.yaml         # 旧话题的槽位映射
│   ├── topic_map.yaml       # 命令码 -> ROS 话题
│   └── scenarios/           # 模拟器场景
│       ├── radar_full_match.yaml
│       └── radar_invincible.yaml
├── scripts/
│   └── serial_bridge.py     # 虚拟串口桥（模拟裁判系统中转）
├── src/
│   ├── rm27_protocol/               # 帧格式、CRC、命令编解码、配置加载
│   ├── rm27_referee_interfaces/     # 自定义 msg/srv
│   ├── rm27_referee_node/           # rm27_comm_node：串口收发 + 转发规则 + 手动发送
│   ├── rm27_referee_sim/            # radar_sim_node：雷达端话题模拟器
│   └── rm27_referee_ui/             # comm_ui（监控/发送）、sim_ui（模拟器控制）
└── specs/                   # P5 阶段规格文档
```

---

## 2. 环境与编译

依赖：ROS 2 Jazzy、Qt5、yaml-cpp、nlohmann-json、socat。

```bash
source /opt/ros/jazzy/setup.bash
source /home/wys/LIDAR_PROJECT/VGD_Radar_27/install/setup.bash   # 主工程的 radio_interface / vision_interface

cd /home/wys/LIDAR_PROJECT/VGD_Radar_27/tools/rm27_referee
MAKEFLAGS="-j2" colcon build --parallel-workers 1                 # 16 GB 内存下建议 -j2
source install/setup.bash
```

> 三个 source 缺一不可：主工程 install 提供 `radio_interface` / `vision_interface`，
> 本工具 install 提供 `rm27_*` 五个包。

运行测试：

```bash
colcon test
colcon test-result --verbose
```

当前基线：**53 个用例全部通过**。

---

## 3. 配置说明

### 3.1 links.yaml

每台机器一个串口链路。台架默认使用虚拟串口：

| 链路名 | 设备（台架） | 设备（真机） |
|---|---|---|
| `radar_serial` | `/tmp/rm27_radar_a` | 雷达主控 User 口，如 `/dev/ttyUSB0` |
| `sentry_serial` | `/tmp/rm27_sentry_a` | 哨兵主控 User 口 |
| `radar_wireless` | 无设备（只编解码） | 无 |
| `video` | 无设备（本期不实现） | 无 |

真机端口临时覆盖：

```bash
ros2 run rm27_referee_node rm27_comm_node --ros-args \
  -p link:=radar_serial -p device:=/dev/ttyUSB0
```

### 3.2 roles.yaml

```yaml
team_color: red        # red / blue
team_color_source: manual
server_id: 0x8080      # 哨兵/雷达自主决策指令的接收者
```

红方雷达 ID 9、哨兵 7；蓝方雷达 109、哨兵 107。

### 3.3 protocol_limits.yaml

每条命令的 `allowed_links`、`max_data_bytes`、`max_rate_hz`。
发送和转发都会按此校验：频率超上限会被**自动裁剪**，并在返回消息中提示“已降频”。

### 3.4 comm_rules.yaml

按链路分组的转发规则，节点启动时自动加载：

```yaml
links:
  radar_serial:
    rules:
      - {name: radar_map, source: /Radar2Sentry, cmd_id: 0x0305, enabled: true, rate_hz: 5.0}
      - {name: enemy_buff, source: /EnemyBuffStatus, cmd_id: 0x0301,
         sub_id: 0x02A0, receiver_slot: 3, enabled: true, rate_hz: 10.0}
      - {name: radar_decision, source: /referee/radar_decision, cmd_id: 0x0301,
         sub_id: 0x0121, receiver_slot: -1, enabled: false, rate_hz: 1.0}
      - {name: macro_status, source: /referee/opponent_macro_status,
         cmd_id: 0x0A04, enabled: false, rate_hz: 10.0}
```

支持的 source → 命令：

| source | 目标命令 |
|---|---|
| `/Radar2Sentry` | 0x0305 |
| `/robot_position` | 0x0A01 |
| `/radio_hp` | 0x0A02 |
| `/radio_fire` | 0x0A03 |
| `/radio_buff`、`/EnemyBuffStatus` | 0x0A05 或 0x0301(+0x02A0) |
| `/radio_state` | 0x0A04（有损近似） |
| `/referee/opponent_position` | 0x0A01 |
| `/referee/opponent_hp` | 0x0A02 |
| `/referee/opponent_ammo` | 0x0A03 |
| `/referee/opponent_macro_status` | 0x0A04（精确） |
| `/referee/opponent_wave_key` | 0x0A06 |
| `/referee/radar_decision` | 0x0301(+0x0121，发往服务器 0x8080) |
| `/referee/radar_info` | 0x020E |

`receiver_slot`：0 重装、1 三号步兵、2 四号步兵、3 哨兵；`-1` 表示不需要。
0x0121 会强制发往服务器 `0x8080`，忽略 `receiver_slot`。

### 3.5 sources.yaml

旧话题（`/Radar2Sentry`、`/radio_hp`）沿用 2026 六槽布局，映射在 `slots` 中配置：

```yaml
radar_map:
  slots: [0, 2, 3, 5]   # 重装 / 3号 / 4号 / 哨兵
```

对应关系：`0 重装、1 保留、2 三号、3 四号、4 保留、5 哨兵`。

### 3.6 scenarios/*.yaml

模拟器场景：发布频率、双方四槽数据、宏观状态、波密钥、加固区域、雷达决策。

重点字段：

```yaml
macro: {remaining_coin: 300, total_coin: 1200, buff_status: 1, crossing_status: 0,
        fortify_center_x: 1200, fortify_center_y: 800, fortify_radius: 300}

radar_decision:            # 0x0121 雷达 -> 服务器
  radar_cmd: 0             # 双倍易伤请求计数（每次请求 +1）
  password_cmd: 0          # 0 无 / 1 更新己方密钥 / 2 验证对方密钥
  password: "A1B2C3"
  armor_fortify_cmd: 0     # 加固请求计数（每次请求 +1）
  fortify_center_x: 1200
  fortify_center_y: 800

radar_info:                # 0x020E 服务器 -> 雷达
  double_vulnerability_chances: 2
  own_encryption_level: 1
  can_change_password: 1
  fortify_chances: 1
  fortify_radius: 300
```

---

## 4. 台架联调：雷达发数据 → 哨兵

### 4.1 拓扑

```
radar_sim_node（话题）
      │
      ▼
rm27_comm_node(link=radar_serial)  ──► /tmp/rm27_radar_a
                                              │ socat
                                        /tmp/rm27_radar_b
                                              │ serial_bridge.py
                                        /tmp/rm27_sentry_b
                                              │ socat
rm27_comm_node(link=sentry_serial) ◄── /tmp/rm27_sentry_a
      │
      ▼
/referee/frame  ──► comm_ui 帧列表（TX/RX + 解码）
```

### 4.2 启动命令（6 个终端）

每个终端先执行：

```bash
source /opt/ros/jazzy/setup.bash
source /home/wys/LIDAR_PROJECT/VGD_Radar_27/install/setup.bash
source /home/wys/LIDAR_PROJECT/VGD_Radar_27/tools/rm27_referee/install/setup.bash
```

**终端 1：创建两条虚拟串口对**

```bash
rm -f /tmp/rm27_radar_a /tmp/rm27_radar_b /tmp/rm27_sentry_a /tmp/rm27_sentry_b
socat -d -d pty,raw,echo=0,link=/tmp/rm27_radar_a pty,raw,echo=0,link=/tmp/rm27_radar_b &
socat -d -d pty,raw,echo=0,link=/tmp/rm27_sentry_a pty,raw,echo=0,link=/tmp/rm27_sentry_b &
wait
```

**终端 2：虚拟串口桥**

```bash
cd /home/wys/LIDAR_PROJECT/VGD_Radar_27/tools/rm27_referee
python3 scripts/serial_bridge.py --left /tmp/rm27_radar_b --right /tmp/rm27_sentry_b
```

**终端 3：雷达模拟器**

```bash
ros2 run rm27_referee_sim radar_sim_node --ros-args -p scenario:=radar_full_match
```

**终端 4：雷达侧通信节点**

```bash
ros2 run rm27_referee_node rm27_comm_node --ros-args \
  -p link:=radar_serial -p device:=/tmp/rm27_radar_a -r __node:=comm_radar
```

**终端 5：哨兵侧通信节点**

```bash
ros2 run rm27_referee_node rm27_comm_node --ros-args \
  -p link:=sentry_serial -p device:=/tmp/rm27_sentry_a -r __node:=comm_sentry
```

**终端 6：监控 UI**

```bash
ros2 run rm27_referee_ui comm_ui
```

可选：模拟器控制 UI

```bash
ros2 run rm27_referee_ui sim_ui
```

### 4.3 正常现象

- 终端 2 每秒输出统计，`radar->sentry` 方向出现 `0x0301`、`0x0305`，`CRC 错误 0`；
- `comm_ui` 帧列表出现 `TX`（雷达节点发出）与对应的 `RX`（哨兵节点收到）；
- 选中 `RX` 行，右侧显示解码内容。

---

## 5. UI 使用

### 5.1 comm_ui

窗口分三块：

1. **左侧帧列表**：时间、方向（TX/RX）、链路、命令、seq、长度、CRC、收发 ID；
2. **右上解码详情**：选中帧后显示字段级解码；
3. **右侧「订阅转发」面板** + **底部「发送面板」**。

**选择要发送的数据（自动转发）**：

1. 「订阅转发」面板链路下拉选 `radar_serial`；
2. 表格加载 `comm_rules.yaml` 规则；
3. 勾选需要的行：
   - `radar_map` → 0x0305，双方小地图位置，5 Hz；
   - `enemy_buff` → 0x0301 子 ID 0x02A0，内容为 47 B 的 0x0A05，10 Hz；
   - `radar_decision` → 0x0121，默认关闭（会真实请求易伤/加固）；
   - `macro_status` → 0x0A04，默认关闭；
4. 点「应用规则」。

频率写超协议上限时，返回消息会提示：

```
已应用 1 条转发规则。已降频：too_fast 请求 50.0 Hz → 生效 5.0 Hz（协议上限）
```

统计表里该规则名会标红并显示 `（降频 50.0→5.0 Hz）`。

**手动单帧发送**：

底部「发送面板」选择链路、命令码、接收方，编辑 data 后点击发送。
支持取消周期发送（`cancel`）。0x0301 / 0x0308 的发送者/接收者 ID 会自动写入 data 头部。

### 5.2 sim_ui

- 话题开关与频率；
- 对方/己方四槽：血量、发弹量、主状态、增益、坐标；
- 宏：剩余金币、累计金币、`buff_status`、`crossing_status`、加固圆心/半径；
- 波密钥、效果预设；
- 点「应用配置」后通过 `/radar_sim/apply_config` 实时下发。

`radar_decision`（0x0121）和 `radar_info`（0x020E）目前通过场景 YAML 配置，UI 暂未提供编辑区。

---

## 6. 查看哨兵侧收到的数据

**不要直接 `cat` 虚拟串口**：`/tmp/rm27_sentry_a` 被哨兵节点占用，
`/tmp/rm27_sentry_b` 被桥接脚本占用。两个进程同时读同一个 pty 会分走字节，
导致丢帧、CRC 错误和桥接断开。

### 方式 A：看节点解出的帧（推荐）

```bash
ros2 topic echo /referee/frame | grep -A 7 "^direction: 0"
```

`direction: 0` 为 RX（哨兵侧收到）。链路统计：

```bash
ros2 topic echo /referee/link_status --field data
```

关注 `sentry_serial` 那条的 `rx_frames`、`crc_errors`、`length_errors`。
需要离线分析时：

```bash
ros2 bag record -o /tmp/sentry_frames /referee/frame
```

### 方式 B：socat 旁路打印原始字节

只给哨兵那对 socat 加 `-v -x`（不改其他终端）：

```bash
socat -v -x -d -d pty,raw,echo=0,link=/tmp/rm27_sentry_a pty,raw,echo=0,link=/tmp/rm27_sentry_b \
  2> /tmp/sentry_wire.log &
tail -f /tmp/sentry_wire.log
```

日志中是完整帧的十六进制（从 `a5` 开始），包含帧头、data 和 CRC。
注意 115200 下约 750 B/s，长时间抓包日志增长较快。

### 方式 C：停掉哨兵节点后直接读串口

```bash
# 先在终端 5 Ctrl-C
timeout 10 xxd /tmp/rm27_sentry_a
```

只适合短时间抽查，此时没有节点解码，且 pty 缓冲满后桥接会阻塞。

### 方式 D：给桥接脚本加原始字节落盘

`scripts/serial_bridge.py` 目前只统计帧数。需要“边转发边存原始字节”时，
可扩展 `--dump FILE` 参数，按时间戳写入转发到哨兵方向的原始字节，不影响转发流程。

---

## 7. 协议实现要点

### 7.1 帧格式

```
SOF(0xA5) + data_length(2 LE) + seq(1) + CRC8(1) + cmd_id(2 LE) + data(n) + CRC16(2 LE)
```

- 整帧长度 = data + 9，最大 127 字节，data 最大 118 字节；
- CRC8 位于偏移 4，覆盖前 4 字节；
- CRC16 为 CCITT-FALSE，覆盖 `[0, 7 + data_length)`。

### 7.2 雷达无线链路槽位（2027）

0x0A01 / 0x0A02 / 0x0A03 / 0x0305 的兵种槽位统一为：

```
0 重装(1号)  1 保留(原工程)  2 三号步兵  3 四号步兵  4 保留(原空中)  5 哨兵(7号)
```

保留位在发送时恒为 0，解析时忽略。不要压缩成连续 4 槽。

### 7.3 0x0A05 对方增益（47 B）

| 偏移 | 内容 |
|---|---|
| 0-6 | 对方重装：回血(1) + 冷却(2) + 防御(1) + 负防御(1) + 攻击(2) |
| 7-13 | 保留位（2026 为工程机器人） |
| 14-20 | 三号步兵 |
| 21-27 | 四号步兵 |
| 28-34 | 哨兵 |
| 35 | 哨兵姿态 |
| 36 | 重装主状态 |
| 37 | 保留位（2026 为工程主状态） |
| 38/39/40 | 三号/四号/哨兵主状态 |
| 41-42 | 加固圆心 x（mm） |
| 43-44 | 加固圆心 y（mm） |
| 45-46 | 加固半径（mm），0 = 暂无情报 |

增益块**不连续**，必须按绝对偏移读写。

### 7.4 0x0A04 对方宏观状态（12 B）

- 偏移 0/2：剩余金币、累计金币；
- 偏移 4 `buff_status`：bit0 补给区；bit1-3 R 堡垒；bit4-6 B 堡垒；bit7-9 R 基地；
  bit10-12 B 基地；bit13 制高点；bit14-15 R 中央高地；bit16-17 B 中央高地；
  bit18-20 R 前哨；bit21-23 B 前哨；
- 偏移 8 `crossing_status`：bit0-21 地形跨越检测；bit22-23 R 前哨阵地；
  bit24-25 B 前哨阵地；bit26-27 R 基地阵地；bit28-29 B 基地阵地。

旧话题 `/radio_state` 是离散语义，映射到 0x0A04 会丢 B 侧与阵地控制位。
精确验证请使用 `/referee/opponent_macro_status`。

### 7.5 0x0301 子内容 ID

| 子 ID | 长度 | 用途 |
|---|---|---|
| 0x0100~0x0104 | 2/15/30/75/105 | 选手端图层 |
| 0x0110 | 45 | 选手端字符 |
| 0x0120 | 4 | 哨兵自主决策 |
| 0x0121 | 13 | 雷达自主决策（发往 0x8080） |
| 0x0200~0x02FF | ≤112 | 机器人间自定义 |

本工具使用 `0x02A0` 把 0x0A05 的 47 字节转发给哨兵。

### 7.6 0x0121 / 0x020E

- **0x0121**（13 B，雷达 → 服务器）：`radar_cmd` 单调 +1 请求双倍易伤；
  `password_cmd` + 6 字节密钥；`armor_fortify_cmd` 单调 +1 请求加固；圆心 x/y（mm）。
- **0x020E**（8 B，服务器 → 雷达）：易伤机会数、是否正被易伤、加密等级、
  是否可改密钥、加固是否生效、剩余加固次数、圆心 x/y、半径。

台架通过 `/referee/radar_decision` 与 `/referee/radar_info` 模拟。

---

## 8. 停止与清理

```bash
pkill -x rm27_comm_node
pkill -x radar_sim_node
pkill -f serial_bridge.py
pkill -x socat
rm -f /tmp/rm27_radar_a /tmp/rm27_radar_b /tmp/rm27_sentry_a /tmp/rm27_sentry_b
```

---

## 9. 常见问题

| 现象 | 原因与处理 |
|---|---|
| UI 顶部“未连接” | socat 未先启动；节点每 2 秒自动重连 |
| 桥接统计一直为 0 | `--left/--right` 未指向 `_b` 结尾的两个端点 |
| 帧列表只有 TX 没有 RX | 哨兵节点未启动，或设备不是 `/tmp/rm27_sentry_a` |
| CRC 错误持续增长 | 有第二个进程在读同一 pty；检查是否 `cat` 了虚拟串口 |
| 出现多个同名节点 | 上次测试残留，`pgrep -x rm27_comm_node` 后 `pkill` |
| 应用规则提示“已降频” | 配置频率超过协议上限，已自动裁剪，属正常保护 |
| 手动发送被拒 | 该命令的 `allowed_links` 不含当前链路，或长度不符 |

---

## 10. 已知限制

- 图传链路（0x0310/0x0311）未实现；
- 0x0307（105 B，哨兵/半自动 → 操作手）未实现，雷达不使用；
- `/radio_state → 0x0A04` 为有损映射，精确路径用 `/referee/opponent_macro_status`；
- 0x0121、0x020E 转发规则默认关闭，避免台架误触发真实决策；
- 两个通信节点都发布 `/referee/frame`，帧消息不带节点名，只能靠 `direction` 区分收发。
