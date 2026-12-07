# P5 验收清单（V2）

## 协议与接口

- [x] `rm27_protocol` 提供 0x0A01/0x0A02/0x0A03/0x0A04/0x0A06 的 Pack/Unpack。
- [x] 0x0A01 长度 24 B，槽位偏移 0/8/12/20，保留位 4/6/16/18 写 0。
- [x] 0x0A02 长度 12 B，槽位偏移 0/4/6/10，保留位 2/8 写 0。
- [x] 0x0A03 长度 10 B，槽位偏移 0/2/4/8，保留位 6 写 0。
- [x] 0x0A04 长度 12 B，remaining/total 在 0/2，两个位域在 4/8。
- [x] 0x0A06 长度 6 B，非字母数字密钥被拒绝。
- [x] `rm27_referee_interfaces` 提供 5 个精确消息和 2 个应用配置服务。
- [x] 协议单测覆盖偏移、保留位、往返、非法密钥并全部通过（52 项 0 失败）。

## 模拟器

- [x] 旧 `referee_sim_node` 源码与 `referee_sim.launch.py` 已删除。
- [x] 旧 `full_match.yaml`、`invincible_test.yaml` 已删除。
- [x] `radar_sim_node` 只发布话题，不打开串口、不写串口。
- [x] 发布 7 个主工程同名话题 + 5 个 27 精确话题 + `/EnemyBuffStatus` + `/radar_sim/status`。
- [x] 提供 `/radar_sim/apply_config` 服务，配置可在线修改频率、话题开关、槽位数据与效果预设。
- [x] 场景 YAML 支持路径插值与回环，`speed_mps <= 0` 时固定在起点。
- [x] 新增 `radar_full_match.yaml`、`radar_invincible.yaml`。

## 多机通信工具

- [x] 可执行文件为 `rm27_comm_node`，保留串口读写、`/referee/frame`、`/referee/link_status`、手动发送服务。
- [x] 订阅固定源话题集合并缓存最新值与接收时间。
- [x] 支持规格 4.4 表中全部源话题到目标命令的映射。
- [x] 提供 `/referee/<link>/apply_forward_rules` 服务，规则 JSON 可在线应用。
- [x] 统计包含每规则 source_hz/forward_hz/source_age_ms/latency_ms/received/forwarded/dropped。
- [x] 统计包含链路级 tx/rx 帧与速率、CRC 错误、长度错误、连接状态。
- [x] `comm_rules.yaml` 提供默认规则。

## 两个 UI

- [x] `sim_ui` 可编辑话题开关、频率、对方/己方槽位数据与效果预设并应用。
- [x] `sim_ui` 显示模拟器状态与各话题发布计数。
- [x] `comm_ui` 保留帧列表、解码详情、链路状态、手动发送面板。
- [x] `comm_ui` 新增规则表、统计表、链路指标与应用规则按钮。
- [x] `comm_ui` 链路下拉显示节点实际上报的 device/connected，未连接或超时未上报标红；手动发送只列串口链路。
- [x] 两个可执行文件均可由 `ros2 run` 启动。

## 端到端

- [x] 5 个包全量构建无错误。
- [x] 模拟器话题存在且频率符合配置（实测 radio_buff 10 Hz、Radar2Sentry 5 Hz）。
- [x] 修改模拟器数据后话题内容实时变化（hp 400→777、wave_key→Z9Y8X7）。
- [x] pty 虚拟串口下 0x0305 与 0x0301/0x02A0 转发内容正确，停用规则后停止发送。
- [x] 通信工具可在模拟器与真实雷达话题之间切换且代码无需改动。
- [x] 雷达主工程 `src/` 零改动。
