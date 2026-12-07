# P5 任务清单（V2）

## 阶段 A：协议与接口

- [x] A1 `rm27_protocol` 新增 0x0A01/0x0A02/0x0A03/0x0A04/0x0A06 结构体与 Pack/Unpack。
- [x] A2 按 2027 协议偏移实现组包/解包，保留位写 0，0x0A06 校验 ASCII 字母数字。
- [x] A3 新增协议布局与往返单测。
- [x] A4 `rm27_referee_interfaces` 新增 5 个精确消息与 `ApplySimConfig.srv`、`ApplyForwardRules.srv`。

## 阶段 B：模拟器替换

- [x] B1 删除旧服务器模拟器源码与 launch。
- [x] B2 新增 `radar_sim_node.cpp`：场景解析、轨迹插值、13 个话题发布、状态 JSON、应用配置服务。
- [x] B3 更新 sim 包 CMake/package.xml：可执行文件 `radar_sim_node`，依赖 `vision_interface`、`yaml-cpp`。
- [x] B4 新增 `radar_sim.launch.py`。
- [x] B5 删除旧场景，新增 `radar_full_match.yaml`、`radar_invincible.yaml`、`comm_rules.yaml`。

## 阶段 C：多机通信节点

- [x] C1 重命名可执行文件为 `rm27_comm_node`，保留串口读写、帧发布、手动发送服务。
- [x] C2 新增订阅源集合与最新值缓存。
- [x] C3 新增规则解析、周期组帧发送、每规则统计。
- [x] C4 新增 `/referee/<link>/apply_forward_rules` 服务。
- [x] C5 扩展 `/referee/link_status`：规则统计、tx/rx 速率、延迟、丢帧、CRC/长度错误。

## 阶段 D：两个 UI

- [x] D1 `sim_ui`：话题开关表、对方/己方槽位数据表、效果预设、应用配置、状态刷新。
- [x] D2 `comm_ui`：保留现有监控/解码/手动发送，新增规则表、统计表、应用规则、链路指标。
- [x] D3 UI CMake 新增第二个可执行文件与 `yaml-cpp` 依赖。

## 阶段 E：构建与验证

- [x] E1 全量构建 5 个包。
- [x] E2 协议单测全部通过。
- [x] E3 模拟器话题频率与数据内容验证。
- [x] E4 `sim_ui` 修改数据后话题实时变化（通过 apply_config 验证）。
- [x] E5 pty 串口联调：0x0305 与 0x0301/0x02A0 转发正确，停用规则后停止。
- [x] E6 `comm_ui` 规则应用与统计指标显示正常。
- [x] E7 确认雷达主工程 `src/` 零改动。

## 验收

- [x] 模拟器仅发布话题，不写串口。
- [x] 通信工具可在模拟数据与真实雷达数据间切换。
- [x] 两个 UI 职责分离且均可运行。
- [x] 可观察数据量、延迟、丢包、CRC 错误。
