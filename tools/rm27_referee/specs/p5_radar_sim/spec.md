# P5：雷达端数据模拟器 + 多机通信工具规格（V2）

## 1. 总体架构

```
真实雷达/无线电                        雷达模拟器
  /robot_position                      /robot_position
  /radio_hp        ── ROS2 网络 ──     /radio_hp
  /radio_fire                          /radio_fire
  /radio_buff                          /radio_buff
  /radio_state                         /radio_state
  /Radar2Sentry                        /Radar2Sentry
  /match_info                          /match_info
        │                                    │
        └────────────┬───────────────────────┘
                     ▼
              多机通信工具（rm27_comm_node）
              订阅上述话题 → 按规则组帧 → 写串口
                     │
                     ├── radar_serial  → 雷达串口
                     └── sentry_serial → 哨兵串口
```

- 模拟器和真实雷达使用完全相同的话题名与消息类型。多机通信工具不需要区分数据来源，只订阅话题。
- 开模拟器时话题由模拟器发布；开真实雷达时话题由真实无线电/雷达程序发布。
- 模拟器只发布话题，不写串口，不生成服务器下行帧。
- 多机通信工具负责“话题 → 协议帧 → 串口”，并统计数据量、延迟、丢包。

## 2. 两个 UI 的职责

### 2.1 模拟器端 UI（sim_ui）

- 选择模拟器要发布哪些话题、各话题频率。
- 编辑对方/己方四台机器人的血量、发弹量、位置、主状态、增益效果。
- 选择“效果预设”并应用到指定槽位，例如“对方 3 号无敌不虚弱”。
- 点击“应用”后通过服务把配置下发给模拟器节点，不重启节点。
- 显示模拟器运行状态与各话题发布计数。

### 2.2 多机通信端 UI（comm_ui）

- 保留现有帧列表、结构化解码、链路状态、手动发送面板。
- 新增“订阅转发”面板：
  - 链路下拉显示节点在 `/referee/link_status` 中上报的实际 `device` 与 `connected`；
    未连接或超过 3 秒未上报时标红，便于区分“节点未运行”和“串口未打开”。
  - 展示可订阅的源话题、消息类型、当前源频率、最新值摘要。
  - 每条规则可选择：源话题、目标命令、目标链路、接收方槽位、转发频率、启用/停用。
  - “应用规则”下发给对应链路的通信节点。
  - 展示每个链路的串口效果指标：发送帧数/字节、发送速率、接收帧数、CRC 错误、长度错误、每规则转发延迟、源数据年龄、丢帧数。
- 手动发送面板保留，作为高级调试入口。

## 3. 协议字段

来源：`/home/wys/LIDAR_PROJECT/rule/2027 通信协议 V1.0.0.pdf`。

| 命令 | 长度 | 字段 |
| --- | --- | --- |
| 0x0A01 | 24 B | 重装 x/y @0/2，保留 @4/6，3 号 x/y @8/10，4 号 x/y @12/14，保留 @16/18，哨兵 x/y @20/22，u16 cm |
| 0x0A02 | 12 B | 重装 hp @0，保留 @2，3 号 hp @4，4 号 hp @6，保留 @8，哨兵 hp @10，u16 |
| 0x0A03 | 10 B | 重装 @0，3 号 @2，4 号 @4，保留 @6，哨兵 @8，u16 |
| 0x0A04 | 12 B | 剩余金币 @0 u16，累计金币 @2 u16，增益点位域 @4 u32，跨越/阵地控制位域 @8 u32 |
| 0x0A05 | 47 B | 沿用现有 `OpponentBuffStatus` |
| 0x0A06 | 6 B | 6 个 ASCII 字母或数字 |

0x0A04 两个 u32 位域按协议原样保存，不做二次拆位。

## 4. 代码改动清单

### 4.1 协议库 `src/rm27_protocol`

`include/rm27_protocol/commands.hpp` 新增：

- `constexpr size_t kOpponentSlotCount = 4;`
- `struct OpponentPosition { SlotPosition opponent[4]; };`
- `struct OpponentHp { uint16_t hp[4]; };`
- `struct OpponentAmmo { uint16_t allowed_ammo[4]; };`
- `struct OpponentMacroStatus { uint16_t remaining_coin; uint16_t total_coin; uint32_t buff_status; uint32_t crossing_status; };`
- `struct OpponentWaveKey { uint8_t key[6]; };`
- 对应 `PackXxx` / `UnpackXxx`。

`src/commands.cpp`：

- 按第 3 节偏移组包/解包，保留位写 0，小端。
- `PackOpponentWaveKey` 校验 ASCII 字母数字。

`test/test_commands.cpp`：

- 新增 5 个命令的偏移、保留位、往返、非法密钥测试。

### 4.2 接口包 `src/rm27_referee_interfaces`

新增消息：

- `OpponentPosition.msg`：`uint16[4] x_cm`、`uint16[4] y_cm`
- `OpponentHp.msg`：`uint16[4] hp`
- `OpponentAmmo.msg`：`uint16[4] allowed_ammo`
- `OpponentMacroStatus.msg`：`uint16 remaining_coin`、`uint16 total_coin`、`uint32 buff_status`、`uint32 crossing_status`
- `OpponentWaveKey.msg`：`uint8[6] key`

新增服务：

- `ApplySimConfig.srv`：`string config_json` → `bool accepted`、`string message`
- `ApplyForwardRules.srv`：`string rules_json` → `bool accepted`、`string message`

### 4.3 模拟器 `src/rm27_referee_sim`

删除：

- `src/referee_sim_node.cpp`
- `launch/referee_sim.launch.py`

新增：

- `src/radar_sim_node.cpp`
- `launch/radar_sim.launch.py`

节点名：`radar_sim_node`；可执行文件：`radar_sim_node`。

发布话题：

| 话题 | 类型 | 说明 |
| --- | --- | --- |
| `/robot_position` | `radio_interface/Position` | 对方位置 cm，槽 0~3 有效，4~5 为 0 |
| `/radio_hp` | `radio_interface/Hp` | 对方血量，槽 0~3 有效 |
| `/radio_fire` | `radio_interface/Fire` | 对方发弹量，[0]重装 [1]3号 [2]4号 [3]=0 [4]哨兵 |
| `/radio_buff` | `radio_interface/Buff` | 对方增益，[0]重装 [1]3号 [2]4号 [3]哨兵 [4]=0 |
| `/radio_state` | `radio_interface/State` | 27 宏观状态近似映射 |
| `/match_info` | `vision_interface/MatchInfo` | 己方颜色、时间、己方血量 |
| `/Radar2Sentry` | `vision_interface/Radar2Sentry` | 敌我 4 槽位置，m |
| `/referee/opponent_position` | `OpponentPosition` | 0x0A01 精确 |
| `/referee/opponent_hp` | `OpponentHp` | 0x0A02 精确 |
| `/referee/opponent_ammo` | `OpponentAmmo` | 0x0A03 精确 |
| `/referee/opponent_macro_status` | `OpponentMacroStatus` | 0x0A04 精确 |
| `/referee/opponent_wave_key` | `OpponentWaveKey` | 0x0A06 精确 |
| `/EnemyBuffStatus` | `EnemyBuffStatus` | 0x0A05，`valid` 全 1 |
| `/radar_sim/status` | `std_msgs/String` JSON | 1 Hz 运行状态 |

服务：

- `/radar_sim/apply_config`：接收 JSON，应用话题开关、频率、槽位数据、效果预设。

参数：

| 参数 | 默认 | 说明 |
| --- | --- | --- |
| `config_dir` | 空 | 空时用 `rm27_referee_node` 安装配置目录 |
| `scenario` | `radar_full_match` | 场景名或绝对路径 |
| `scenario_dir` | 空 | 默认 `<config_dir>/scenarios` |
| `rate_scale` | 1.0 | 频率倍率 |

配置 JSON 结构：

```json
{
  "running": true,
  "scenario": "radar_full_match",
  "rates": {"robot_position": 10.0, "radio_buff": 10.0, "radar2sentry": 5.0},
  "topics": {"robot_position": true, "radio_buff": true},
  "ally": [{"slot":0,"hp":400,"max_hp":400,"position":[2.0,2.0],"speed_mps":0.8,"path":[[2,2],[5,2]]}],
  "opponent": [{"slot":1,"hp":350,"ammo":100,"main_state":2,"position":[21,12],"speed_mps":1.0,"path":[[21,12],[24,12]],
                "buff":{"health_regen_percent":10,"cooling_boost":20,"defense_boost_percent":30,"defense_debuff_percent":0,"attack_boost_percent":15}}],
  "macro": {"remaining_coin":300,"total_coin":1200,"buff_status":1,"crossing_status":0},
  "wave_key": "A1B2C3"
}
```

未出现的字段保持当前值；`rates` 和 `topics` 中的键使用英文话题短名。

### 4.4 多机通信工具 `src/rm27_referee_node`

保留包名，可执行文件由 `referee_serial_node` 改为 `rm27_comm_node`（源文件可保留原名或重命名）。

职责：

- 每条链路一个进程实例，参数 `link` 选择 `radar_serial` / `sentry_serial`。
- 订阅固定源话题集合，缓存最新消息及接收时间。
- 按转发规则周期组帧并写串口。
- 保留现有串口读监听、`/referee/frame`、`/referee/link_status`、手动 `send_raw_frame` 服务。
- 新增 `/referee/<link>/apply_forward_rules` 服务。
- `/referee/link_status` 扩展每规则统计与链路统计。

支持的源规则：

| 源话题 | 消息类型 | 目标命令 | 转换 |
| --- | --- | --- | --- |
| `/Radar2Sentry` | `vision_interface/Radar2Sentry` | 0x0305 | 6 槽取 0~3，m→cm |
| `/robot_position` | `radio_interface/Position` | 0x0A01 | 6 槽取 0~3 |
| `/radio_hp` | `radio_interface/Hp` | 0x0A02 | 6 槽取 0~3 |
| `/radio_fire` | `radio_interface/Fire` | 0x0A03 | `[0],[1],[2],[4]` |
| `/radio_buff` | `radio_interface/Buff` | 0x0A05 | `[0]~[3]` |
| `/radio_buff` | `radio_interface/Buff` | 0x0301 + 0x02A0 | 先组 0x0A05，再包 0x0301 |
| `/radio_state` | `radio_interface/State` | 0x0A04 | 旧字段近似还原位域，标注 lossy |
| `/EnemyBuffStatus` | `EnemyBuffStatus` | 0x0A05 | 直接组包 |
| `/EnemyBuffStatus` | `EnemyBuffStatus` | 0x0301 + 0x02A0 | 包 0x0301 |
| `/referee/opponent_position` | `OpponentPosition` | 0x0A01 | 精确 |
| `/referee/opponent_hp` | `OpponentHp` | 0x0A02 | 精确 |
| `/referee/opponent_ammo` | `OpponentAmmo` | 0x0A03 | 精确 |
| `/referee/opponent_macro_status` | `OpponentMacroStatus` | 0x0A04 | 精确 |
| `/referee/opponent_wave_key` | `OpponentWaveKey` | 0x0A06 | 精确 |

规则 JSON：

```json
{
  "rules": [
    {"name":"radar_map","source":"/Radar2Sentry","cmd_id":773,"receiver_slot":3,"enabled":true,"rate_hz":5.0},
    {"name":"enemy_buff","source":"/EnemyBuffStatus","cmd_id":2561,"sub_id":672,"receiver_slot":3,"enabled":true,"rate_hz":10.0}
  ]
}
```

- `cmd_id` 用十进制，便于 UI 直接传。
- `sub_id` 仅 0x0301 使用。
- `receiver_slot` 0~3 映射为己方机器人 ID；0x0305 不需要。
- 未指定 `link`，由节点实例自身链路决定。

统计 JSON 扩展字段：

```json
{
  "rules": [
    {"name":"radar_map","source":"/Radar2Sentry","cmd_id":773,"enabled":true,"rate_hz":5.0,
     "source_hz":5.0,"forward_hz":5.0,"source_age_ms":12.3,"latency_ms":0.4,
     "received":120,"forwarded":120,"dropped":0}
  ],
  "tx_bytes":12345,"tx_rate_bps":9600,"rx_bytes":456,"rx_rate_bps":320,
  "forward_latency_ms_avg":0.4,"forward_latency_ms_max":1.8
}
```

指标定义：

- `source_hz`：源话题最近 1 秒到达频率。
- `source_age_ms`：距离最近一次源消息的时间。
- `latency_ms`：从节点收到最新源消息到串口写完成的时间。
- `received`：源消息累计数。
- `forwarded`：实际发出帧数。
- `dropped`：因限频或串口未打开未转发的源消息数。
- 链路级：`tx_frames/tx_bytes/tx_rate_bps/rx_frames/rx_bytes/rx_rate_bps/crc_errors/length_errors/connected`。

### 4.5 UI `src/rm27_referee_ui`

同一包内两个可执行文件：

- `sim_ui`：模拟器端控制界面。
- `comm_ui`：多机通信端监控界面。

`sim_ui` 布局：

- 顶部：场景名、运行/暂停、应用配置按钮、状态标签。
- 中左：话题开关表（话题、类型、频率、启用、已发布数）。
- 中右：对方四槽数据表（血量、发弹量、主状态、回血、冷却、防御、负防御、攻击）。
- 下部：己方四槽血量表；效果预设下拉 + 目标槽位 + “应用效果”按钮。
- 技术实现：Qt 表格 + 定时从 `/radar_sim/status` 刷新；点击应用时把表格内容组装成 JSON 调 `/radar_sim/apply_config`。

`comm_ui`：

- 保留现有帧列表、解码详情、链路状态、手动发送面板。
- 新增“订阅转发”dock：
  - 规则表：规则名、源话题、目标命令、链路、接收槽位、频率、启用。
  - 统计表：source_hz、forward_hz、source_age_ms、latency_ms、received、forwarded、dropped。
  - 链路指标标签：connected、实际 device、tx/rx 帧与速率、CRC/长度错误。
  - 链路下拉显示节点实际上报的 device 与 connected，未连接或 3 秒未上报时标红。
  - “应用规则”按钮：按当前链路调用 `/referee/<link>/apply_forward_rules`。
- 规则来源：`config/comm_rules.yaml` 提供默认值；UI 启动时加载并可编辑。

### 4.6 配置文件

删除：

- `config/scenarios/full_match.yaml`
- `config/scenarios/invincible_test.yaml`

新增：

- `config/scenarios/radar_full_match.yaml`
- `config/scenarios/radar_invincible.yaml`
- `config/comm_rules.yaml`

场景 YAML 结构：

```yaml
name: radar_full_match
description: "雷达端完整比赛模拟"
self_color: 2
match:
  match_time: 300
  large_energy_status: 0
publish:
  robot_position: 10.0
  radio_hp: 10.0
  radio_fire: 10.0
  radio_buff: 10.0
  radio_state: 10.0
  match_info: 1.0
  radar2sentry: 5.0
  precise_27: 10.0
  wave_key: 1.0
ally:
  - {slot: 0, hp: 400, max_hp: 400, path: [[2,2],[5,2],[5,5],[2,5]], speed_mps: 0.8}
opponent:
  - {slot: 0, hp: 400, ammo: 100, main_state: 0, path: [[24,12],[21,12],[21,9],[24,9]], speed_mps: 1.0,
     buff: {health_regen_percent: 0, cooling_boost: 0, defense_boost_percent: 0, defense_debuff_percent: 0, attack_boost_percent: 0}}
macro: {remaining_coin: 300, total_coin: 1200, buff_status: 1, crossing_status: 0}
wave_key: "A1B2C3"
```

`comm_rules.yaml`：

```yaml
links:
  radar_serial:
    rules:
      - {name: radar_map, source: /Radar2Sentry, cmd_id: 0x0305, enabled: true, rate_hz: 5.0}
      - {name: enemy_buff, source: /EnemyBuffStatus, cmd_id: 0x0301, sub_id: 0x02A0, receiver_slot: 3, enabled: true, rate_hz: 10.0}
  sentry_serial:
    rules: []
```

## 5. 数据生成规则

- 路径点按顺序匀速插值，末点回环；`speed_mps <= 0` 时固定起点；无 `path` 时用 `home`；都没有则视为未发送。
- 位置在 `radio_interface` 和精确 27 消息中用 cm，在 `/Radar2Sentry` 中用 m。
- `/radio_state` 近似映射：
  - `remaining_coin`、`total_coin` 直接取。
  - `supply_area_occupied` = bit0；`central_highland_status` = bit14-15；`trapezoid_highland_occupied` = bit13；`front_sentry_gain_status` = min(bit18-20,3)；`base_gain_occupied` = bit7-9 非 0。
  - 通道检测位按 4.3 节映射，其余 0。
- `/match_info`：`self_color`、`match_time` 取场景；`robot_hp[0..3]` 填己方血量；其余 0。实现时对照 `resolve.cpp` 的实际索引再确认。
- 效果预设：修改对方指定槽位的 `main_state` 和 `buff`，立即反映到 `/radio_buff`、`/EnemyBuffStatus`、`/referee/...` 没有对应消息时只影响相关话题。

## 6. 验证步骤

1. 构建全部包：`colcon build --continue-on-error`。
2. 协议单测：`colcon test --packages-select rm27_protocol`，全部通过。
3. 启动模拟器：
   - 13 个话题存在且频率正确。
   - `sim_ui` 修改对方 3 号血量/主状态后，`ros2 topic echo` 能看到变化。
4. 启动通信节点 + pty 虚拟串口：
   - 开启 `/Radar2Sentry → 0x0305` 规则，确认 0x0305 帧内容正确。
   - 开启 `/EnemyBuffStatus → 0x0301/0x02A0` 规则，确认转发帧内容正确。
   - 停用规则后不再发送。
5. 启动 `comm_ui`：
   - 规则表能加载默认规则并应用。
   - 统计面板显示 source_hz、forward_hz、latency_ms、dropped、tx/rx 速率、CRC 错误。
6. 确认未修改雷达主工程 `src/`。

## 7. 验收标准

- 旧服务器模拟器与旧场景文件已删除。
- 模拟器发布真实雷达同名话题 + 27 精确话题，可被远端笔记本通过 ROS2 网络直接订阅。
- 两个 UI 均可运行，分别完成“选择模拟数据”和“选择订阅数据转发链路 + 查看串口效果”。
- 多机通信工具可在模拟数据和真实雷达数据之间无缝切换，只改话题来源。
- 协议单测通过，构建无错误。
- 雷达主工程 `src/` 零改动。

## 8. 待真机确认

- CRC8 覆盖范围。
- 0x020E/0x0A05 坐标单位。
- 真实无线电程序的 `/radio_hp` 等话题槽位含义是否与 27 赛季四槽约定一致；若不一致，通过 `comm_rules.yaml` 的槽位映射调整。
