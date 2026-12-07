# 0x0121 雷达自主决策指令（13 B），雷达 -> 裁判系统服务器（0x8080）
# 通过 0x0301 子内容 ID 0x0121 发送

uint8 radar_cmd          # 双倍易伤请求计数：单调递增，每次 +1 表示请求触发一次
uint8 password_cmd       # 密钥指令：0 无，1 更新己方密钥，2 验证对方密钥
uint8[6] password        # 密钥值：每个字节为 ASCII 字母或数字

uint8 armor_fortify_cmd  # 装甲加固请求计数：单调递增，每次 +1 表示请求使用一次
uint16 fortify_center_x  # 加固圆心 x，单位 mm
uint16 fortify_center_y  # 加固圆心 y，单位 mm
