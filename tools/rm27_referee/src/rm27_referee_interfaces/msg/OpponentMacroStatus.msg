# 0x0A04 对方队伍宏观状态信息（12 B，雷达无线链路）
# 两个位域按协议原样保存，不拆位

uint16 remaining_coin          # 对方剩余经济（金币）
uint16 total_coin              # 对方累计经济（金币）
uint32 buff_status             # 增益状态位域
uint32 crossing_status         # 地形跨越状态位域
