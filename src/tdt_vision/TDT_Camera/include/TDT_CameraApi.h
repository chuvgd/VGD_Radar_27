#pragma once
// TDT_Camera 对外接口
// 上层 ROS 节点 (tdt_camera_node) 通过本头文件调用海康 MVS SDK 封装。
// 注意：函数签名与 tdt_camera_node.cpp 的调用方式强耦合，请勿随意修改。

#include <cstddef>
#include <cstdint>

namespace TDT_CAM {

// 返回值约定（节点用 ret == TDT_CAM::OK 判断成功，必须是 int 可比较常量）
inline constexpr int OK            = 0;   // 成功
inline constexpr int ERR_NOT_FOUND = -1;  // camera_id 在配置/枚举中不存在
inline constexpr int ERR_SDK       = -2;  // MVS SDK 调用失败（日志带 hex 返回码）
inline constexpr int ERR_NO_FRAME  = -3;  // 尚未收到任何帧
inline constexpr int ERR_SIZE      = -4;  // get_frame_data 的缓冲区大小与帧尺寸不符

// 日志模式：0=只输出错误，1=详细（节点构造时会调用 set_logger_mode(1)）
void set_logger_mode(int mode);

// 解析 json 配置（cameras[].id/guid/params），枚举 USB 相机并按 guid 匹配，
// 打开设备、应用参数、注册回调。失败返回 nullptr。
// 首次运行若 guid 填错，会打印所有发现设备的 Model+Serial 清单，照抄回配置即可。
void* create_manager(const char* json_path);

// 停流、关闭、销毁所有相机，并反初始化 SDK
void destroy_manager(void* manager);

// 开始/停止采集。重复 start 幂等返回 OK。
int start_grab(void* manager, const char* id);
int stop_grab(void* manager, const char* id);

// 查询最新一帧的元信息（不拷贝像素数据）。
// c 只会是 1(mono8) 或 3(bgr8)；imu_id 预留恒为 0；
// timestamp_sec 来自主机时钟（秒）。无帧返回 ERR_NO_FRAME。
int get_frame_info(void* manager, const char* id, int* w, int* h, int* c,
                   uint64_t* raw_id, int* imu_id, double* timestamp_sec);

// 拷贝 get_frame_info 报告的那一帧像素数据（保证 info 与 data 同帧）。
// 若之前没调过 get_frame_info，则拷贝最新帧。buf 需 >= w*h*c 字节。
int get_frame_data(void* manager, const char* id, uint8_t* buf, size_t size);

}  // namespace TDT_CAM
