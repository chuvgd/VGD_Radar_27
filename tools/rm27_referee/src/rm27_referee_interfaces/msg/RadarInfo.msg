# 0x020E 雷达自主决策信息同步（8 B，服务器 -> 己方雷达）
# 台架测试时由模拟器发布，用于构造“剩余易伤机会/加密等级/剩余加固次数”等前置条件

uint8 double_vulnerability_chances  # 双倍易伤机会数（0~2）
bool opponent_double_vulnerable     # 对方是否正在被双倍易伤
uint8 own_encryption_level          # 己方加密等级（1~3）
bool can_change_password            # 当前是否可以修改密钥

bool fortify_active                 # 是否存在生效中的装甲加固区域
uint8 fortify_chances               # 剩余装甲加固机会数
uint16 fortify_center_x             # 加固圆心 x，单位 mm
uint16 fortify_center_y             # 加固圆心 y，单位 mm
uint16 fortify_radius               # 加固半径，单位 mm
