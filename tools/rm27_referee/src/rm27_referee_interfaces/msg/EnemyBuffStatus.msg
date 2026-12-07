# RM27 雷达无线链路 0x0A05 解析结果（对方四台地面机器人的增益与主要状态）
# 数组下标与槽位对应：0 = 重装(1号)，1 = 3号步兵，2 = 4号步兵，3 = 哨兵(7号)

uint8[4] main_state             # 主要状态：0 = 存活，1 = 战亡，2 = 无敌但不虚弱，3 = 无敌且虚弱
uint8[4] health_regen           # 回血增益（百分比，10 表示每秒恢复血量上限的 10%）
uint16[4] cooling_boost         # 射击热量冷却增益（直接值，单位 热量/s）
uint8[4] defense_boost          # 防御增益（百分比）
uint8[4] defense_debuff         # 负防御增益（百分比，30 表示 -30% 防御）
uint16[4] attack_boost          # 攻击增益（百分比）

uint8 sentry_posture            # 对方哨兵姿态：1 进攻，2 防御，3 移动，4 强化进攻，5 强化防御，6 强化移动
uint8[4] valid                  # 数据有效性：0 = 未知（尚未收到 0x0A05），1 = 有效

uint16 fortify_center_x         # 对方自定义装甲模块加固圆心 x，单位 mm
uint16 fortify_center_y         # 对方自定义装甲模块加固圆心 y，单位 mm
uint16 fortify_radius           # 加固半径，单位 mm；0 = 暂无加固情报
