# RM27 裁判系统协议工具箱 —— 通用帧消息
# 一条消息对应链路上的一帧（已去掉 SOF / data_length / CRC，只保留结构化字段）
# 帧格式：SOF(0xA5) + data_length(2 LE) + seq(1) + CRC8(1) + cmd_id(2 LE) + data(n) + CRC16(2 LE)

builtin_interfaces/Time stamp   # 收到或发出该帧的本地时间

uint8 direction                 # 方向：0 = RX（收到），1 = TX（发出）
uint8 link                      # 链路：0 = referee_serial 常规串口，1 = radar_wireless 雷达无线，2 = video 图传（本期不用）

uint16 cmd_id                   # 命令码，见 2027 通信协议表 1-5
uint16 sender_id                # 发送者 ID：0x0301/0x0308 等数据段内自带；其余命令为 0
uint16 receiver_id              # 接收者 ID：同上；广播类命令为 0

uint8 seq                       # 包序号，0~255 循环
uint8 data_len                  # data 段实际长度，最大 118（整帧 127 字节）
uint8[118] data                 # data 段原始字节，多字节字段按小端解释
bool crc_ok                     # 校验结果：RX 表示 CRC8/CRC16 是否通过，TX 恒为 true
