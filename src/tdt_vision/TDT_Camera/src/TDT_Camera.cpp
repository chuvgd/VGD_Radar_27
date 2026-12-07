// TDT_Camera 实现：海康 MVS SDK 的封装层
// 数据流：SDK 回调线程收帧 -> Bayer转BGR -> 打包成不可变快照(shared_ptr)
//        上层节点轮询 get_frame_info / get_frame_data 读取快照
// 线程模型：回调线程做转换和分配，锁内只做指针交换，绝不阻塞 SDK 回调

#include "TDT_CameraApi.h"

#include "MvCameraControl.h"
#include "PixelType.h"

#include <nlohmann/json.hpp>

#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#ifndef MV_OK
#define MV_OK 0x00000000
#endif

namespace TDT_CAM {
namespace {

int g_log_mode = 1;  // 默认详细，节点构造后会显式 set_logger_mode(1)

void log_info(const char* fmt, ...) {
  if (!g_log_mode) return;
  va_list args;
  va_start(args, fmt);
  std::printf("[TDT_Camera] ");
  std::vprintf(fmt, args);
  std::printf("\n");
  va_end(args);
}

void log_err(const char* fmt, ...) {
  va_list args;
  va_start(args, fmt);
  std::printf("[TDT_Camera][ERROR] ");
  std::vprintf(fmt, args);
  std::printf("\n");
  va_end(args);
}

double now_seconds() {
  return std::chrono::duration<double>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

// 一帧的不可变快照：构建完成后只读，线程间用 shared_ptr 传递
struct FrameSnapshot {
  int w = 0;
  int h = 0;
  int c = 0;  // 1=mono8, 3=bgr8
  uint64_t raw_id = 0;
  int imu_id = 0;
  double timestamp_sec = 0.0;
  std::vector<uint8_t> data;
};
using SnapshotPtr = std::shared_ptr<const FrameSnapshot>;

// ------------------------------------------------------------------
// 单个相机：打开、设参、回调收帧
// ------------------------------------------------------------------
class CameraDevice {
public:
  ~CameraDevice() { Shutdown(); }

  bool Init(const nlohmann::json& cam_cfg) {
    id_ = cam_cfg.at("id").get<std::string>();
    guid_ = cam_cfg.value("guid", "");
    return true;
  }

  // 用枚举到的设备信息创建句柄并打开
  bool Open(const MV_CC_DEVICE_INFO* dev_info) {
    int ret = MV_CC_CreateHandle(&handle_, dev_info);
    if (ret != MV_OK) {
      log_err("[%s] MV_CC_CreateHandle 失败 ret=0x%X", id_.c_str(), ret);
      return false;
    }
    ret = MV_CC_OpenDevice(handle_, MV_ACCESS_Exclusive, 0);
    if (ret != MV_OK) {
      log_err("[%s] MV_CC_OpenDevice 失败 ret=0x%X", id_.c_str(), ret);
      MV_CC_DestroyHandle(handle_);
      handle_ = nullptr;
      return false;
    }
    return true;
  }

  // 应用 config.json "params" 里的海康原生参数
  // PixelFormat/Width/Height 失败视为致命（分辨率/格式错了下游全错）
  bool ApplyParams(const nlohmann::json& params) {
    if (!params.is_object()) return true;
    for (auto it = params.begin(); it != params.end(); ++it) {
      const std::string key = it.key();
      int ret = MV_OK;
      if (it.value().is_string()) {
        const std::string value = it.value().get<std::string>();
        ret = MV_CC_SetEnumValueByString(handle_, key.c_str(), value.c_str());
      } else if (it.value().is_boolean()) {
        ret = MV_CC_SetBoolValue(handle_, key.c_str(), it.value().get<bool>());
      } else if (it.value().is_number_integer()) {
        ret = MV_CC_SetIntValueEx(handle_, key.c_str(),
                                  it.value().get<int64_t>());
      } else if (it.value().is_number_float()) {
        ret = MV_CC_SetFloatValue(handle_, key.c_str(),
                                  it.value().get<float>());
      } else {
        log_err("[%s] 参数 %s 类型不支持，跳过", id_.c_str(), key.c_str());
        continue;
      }
      if (ret != MV_OK) {
        const bool fatal = (key == "PixelFormat" || key == "Width" ||
                            key == "Height");
        if (fatal) {
          log_err("[%s] 关键参数 %s 设置失败 ret=0x%X，放弃该相机",
                  id_.c_str(), key.c_str(), ret);
          return false;
        }
        // 非关键参数失败只告警：相机保持默认值，采集不受影响
        log_err("[%s] 参数 %s 设置失败 ret=0x%X（保持默认值）", id_.c_str(),
                key.c_str(), ret);
      }
    }
    // 打印实际生效的分辨率，方便核对
    return true;
  }

  // 注册回调并开始取流（幂等）
  int Start() {
    if (grabbing_.load()) return OK;
    std::lock_guard<std::mutex> lock(snap_mutex_);
    int ret = MV_CC_RegisterImageCallBackEx(handle_, &CameraDevice::OnFrame, this);
    if (ret != MV_OK) {
      log_err("[%s] MV_CC_RegisterImageCallBackEx 失败 ret=0x%X",
              id_.c_str(), ret);
      return ERR_SDK;
    }
    ret = MV_CC_StartGrabbing(handle_);
    if (ret != MV_OK) {
      log_err("[%s] MV_CC_StartGrabbing 失败 ret=0x%X", id_.c_str(), ret);
      return ERR_SDK;
    }
    grabbing_.store(true);
    log_info("[%s] 开始采集", id_.c_str());
    return OK;
  }

  int Stop() {
    if (!grabbing_.exchange(false)) return OK;  // 幂等
    stopping_.store(true);
    int ret = MV_CC_StopGrabbing(handle_);
    stopping_.store(false);
    if (ret != MV_OK) {
      log_err("[%s] MV_CC_StopGrabbing 失败 ret=0x%X", id_.c_str(), ret);
      return ERR_SDK;
    }
    log_info("[%s] 停止采集", id_.c_str());
    return OK;
  }

  bool IsGrabbing() const { return grabbing_.load(); }

  // SDK 回调入口（__stdcall 在 Linux 下是空宏，等价普通函数指针）
  static void OnFrame(unsigned char* pData, MV_FRAME_OUT_INFO_EX* info,
                      void* pUser) {
    if (pData == nullptr || info == nullptr || info->nFrameLen == 0) return;
    auto* self = static_cast<CameraDevice*>(pUser);
    self->HandleFrame(pData, info);
  }

  SnapshotPtr GetLatest() const {
    std::lock_guard<std::mutex> lock(snap_mutex_);
    return latest_;
  }

  SnapshotPtr TakeReported() {
    std::lock_guard<std::mutex> lock(snap_mutex_);
    SnapshotPtr snap = reported_;
    reported_ = nullptr;  // 只取一次，之后回退到最新帧
    return snap;
  }

  void SetReported(SnapshotPtr snap) {
    std::lock_guard<std::mutex> lock(snap_mutex_);
    reported_ = std::move(snap);
  }

  const std::string& id() const { return id_; }

private:
  void HandleFrame(unsigned char* pData, MV_FRAME_OUT_INFO_EX* info) {
    if (stopping_.load()) return;

    // ---- 组装快照（锁外） ----
    auto snap = std::make_shared<FrameSnapshot>();
    snap->w = static_cast<int>(info->nWidth);
    snap->h = static_cast<int>(info->nHeight);
    snap->raw_id = info->nFrameNum;
    snap->imu_id = 0;
    // 主机时间戳（纳秒），为 0 时退化用系统时钟
    snap->timestamp_sec = info->nHostTimeStamp > 0
                              ? static_cast<double>(info->nHostTimeStamp) * 1e-9
                              : now_seconds();

    const bool is_mono8 = (info->enPixelType == PixelType_Gvsp_Mono8);
    const bool is_bgr8 = (info->enPixelType == PixelType_Gvsp_BGR8_Packed);

    if (is_mono8) {
      // 单色直通：不转换，省带宽
      snap->c = 1;
      snap->data.assign(pData, pData + info->nFrameLen);
    } else if (is_bgr8) {
      snap->c = 3;
      snap->data.assign(pData, pData + info->nFrameLen);
    } else {
      // 彩色原始数据（BayerRG8 等）转 BGR8。优先 BGR 一步到位，
      // 固件不支持时退路是 RGB8 + 手动交换红蓝。
      bool ok = false;
      for (int attempt = 0; attempt < 2 && !ok; ++attempt) {
        const MvGvspPixelType dst_type =
            (attempt == 0) ? PixelType_Gvsp_BGR8_Packed
                           : PixelType_Gvsp_RGB8_Packed;
        std::vector<uint8_t> dst(static_cast<size_t>(snap->w) * snap->h * 3);
        MV_CC_PIXEL_CONVERT_PARAM_EX cvt{};
        cvt.nWidth = info->nWidth;
        cvt.nHeight = info->nHeight;
        cvt.enSrcPixelType = info->enPixelType;
        cvt.pSrcData = pData;
        cvt.nSrcDataLen = info->nFrameLen;
        cvt.enDstPixelType = dst_type;
        cvt.pDstBuffer = dst.data();
        cvt.nDstBufferSize = static_cast<unsigned int>(dst.size());
        int ret = MV_CC_ConvertPixelTypeEx(handle_, &cvt);
        if (ret == MV_OK && cvt.nDstLen == dst.size()) {
          if (dst_type == PixelType_Gvsp_RGB8_Packed) {
            SwapRB(dst);  // RGB -> BGR
          }
          snap->c = 3;
          snap->data = std::move(dst);
          ok = true;
          if (attempt == 1) {
            log_err("[%s] BGR 直接转换不支持，已用 RGB+红蓝交换退路",
                    id_.c_str());
          }
        } else if (ret != MV_OK && attempt == 1) {
          log_err("[%s] 像素转换失败 ret=0x%X src=0x%X，按 mono8 原样透传",
                  id_.c_str(), ret, info->enPixelType);
        }
      }
      if (!ok) {
        // 全部转换失败：原样透传单通道语义（c=1），让下游显式看到异常
        snap->c = 1;
        snap->data.assign(pData, pData + info->nFrameLen);
      }
    }

    // ---- 锁内只做指针交换 ----
    std::lock_guard<std::mutex> lock(snap_mutex_);
    latest_ = std::move(snap);
  }

  static void SwapRB(std::vector<uint8_t>& img) {
    for (size_t i = 0; i + 2 < img.size(); i += 3) {
      std::swap(img[i], img[i + 2]);  // RGB -> BGR
    }
  }

  void Shutdown() {
    if (handle_ == nullptr) return;
    Stop();
    MV_CC_CloseDevice(handle_);
    MV_CC_DestroyHandle(handle_);
    handle_ = nullptr;
  }

  std::string id_;
  std::string guid_;
  void* handle_ = nullptr;
  std::atomic<bool> grabbing_{false};
  std::atomic<bool> stopping_{false};

  mutable std::mutex snap_mutex_;
  SnapshotPtr latest_;     // SDK 回调线程写入的最新帧
  SnapshotPtr reported_;   // get_frame_info 报告过的帧（保证 info/data 同帧）
};

// ------------------------------------------------------------------
// 管理器：解析配置、枚举匹配、持有所有相机
// ------------------------------------------------------------------
const MV_CC_DEVICE_INFO* MatchByGuid(const MV_CC_DEVICE_INFO_LIST& list,
                                     const std::string& guid);

class CameraManager {
public:
  ~CameraManager() { devices_.clear(); }

  bool Load(const std::string& json_path) {
    // 1. 读配置
    std::ifstream f(json_path);
    if (!f.is_open()) {
      log_err("配置文件打不开: %s", json_path.c_str());
      return false;
    }
    nlohmann::json data;
    try {
      data = nlohmann::json::parse(f);
    } catch (const std::exception& e) {
      log_err("配置解析失败: %s", e.what());
      return false;
    }
    if (!data.contains("cameras") || !data["cameras"].is_array()) {
      log_err("配置缺少 'cameras' 数组");
      return false;
    }

    // 2. 初始化 SDK 并枚举 USB 相机
    int ret = MV_CC_Initialize();
    if (ret != MV_OK) {
      log_err("MV_CC_Initialize 失败 ret=0x%X", ret);
      return false;
    }
    sdk_ready_ = true;

    MV_CC_DEVICE_INFO_LIST dev_list{};
    memset(&dev_list, 0, sizeof(dev_list));
    ret = MV_CC_EnumDevices(MV_USB_DEVICE, &dev_list);
    if (ret != MV_OK) {
      log_err("MV_CC_EnumDevices 失败 ret=0x%X", ret);
      return false;
    }
    log_info("枚举到 %u 台 USB 相机", dev_list.nDeviceNum);
    for (unsigned int i = 0; i < dev_list.nDeviceNum; ++i) {
      auto* dev =
          reinterpret_cast<MV_CC_DEVICE_INFO*>(dev_list.pDeviceInfo[i]);
      const auto& usb = dev->SpecialInfo.stUsb3VInfo;
      log_info("  设备[%u]: Model=%s Serial=%s", i,
               reinterpret_cast<const char*>(usb.chModelName),
               reinterpret_cast<const char*>(usb.chSerialNumber));
    }

    // 3. 逐条配置匹配设备并打开
    for (const auto& cam_cfg : data["cameras"]) {
      if (!cam_cfg.contains("id")) continue;
      auto device = std::make_unique<CameraDevice>();
      device->Init(cam_cfg);

      const std::string guid = guid_of(cam_cfg);
      const MV_CC_DEVICE_INFO* matched = MatchByGuid(dev_list, guid);
      if (matched == nullptr) {
        log_err("配置的相机 id=%s guid=%s 未在 USB 设备中找到"
                "（对照上面打印的 Serial 清单修正 config.json 的 guid）",
                device->id().c_str(), guid.c_str());
        continue;
      }
      if (!device->Open(matched)) continue;
      if (!device->ApplyParams(cam_cfg.value("params",
                                              nlohmann::json::object()))) {
        continue;  // 析构会自动关掉已打开的设备
      }
      log_info("相机就绪: id=%s", device->id().c_str());
      devices_[device->id()] = std::move(device);
    }
    return true;
  }

  CameraDevice* Find(const std::string& id) {
    auto it = devices_.find(id);
    return (it == devices_.end()) ? nullptr : it->second.get();
  }

  void Shutdown() {
    devices_.clear();  // CameraDevice 析构里完成 停流->关设备->销毁句柄
    if (sdk_ready_) {
      MV_CC_Finalize();
      sdk_ready_ = false;
    }
  }

private:
  static std::string guid_of(const nlohmann::json& cam_cfg) {
    return cam_cfg.value("guid", std::string(""));
  }

  std::map<std::string, std::unique_ptr<CameraDevice>> devices_;
  bool sdk_ready_ = false;
};

const MV_CC_DEVICE_INFO* MatchByGuid(const MV_CC_DEVICE_INFO_LIST& list,
                                     const std::string& guid) {
  for (unsigned int i = 0; i < list.nDeviceNum; ++i) {
    auto* dev = reinterpret_cast<MV_CC_DEVICE_INFO*>(list.pDeviceInfo[i]);
    const auto& usb = dev->SpecialInfo.stUsb3VInfo;
    const std::string serial(reinterpret_cast<const char*>(usb.chSerialNumber));
    const std::string dev_guid(reinterpret_cast<const char*>(usb.chDeviceGUID));
    if ((!guid.empty() && serial == guid) || (!guid.empty() && dev_guid == guid)) {
      return dev;
    }
  }
  return nullptr;
}

}  // namespace

// ==================================================================
// 对外 API 实现
// ==================================================================

void set_logger_mode(int mode) { g_log_mode = mode; }

void* create_manager(const char* json_path) {
  if (json_path == nullptr) return nullptr;
  auto* mgr = new CameraManager();
  if (!mgr->Load(json_path)) {
    delete mgr;
    return nullptr;
  }
  return mgr;
}

void destroy_manager(void* manager) {
  if (manager == nullptr) return;
  auto* mgr = static_cast<CameraManager*>(manager);
  mgr->Shutdown();
  delete mgr;
}

int start_grab(void* manager, const char* id) {
  auto* mgr = static_cast<CameraManager*>(manager);
  if (mgr == nullptr || id == nullptr) return ERR_NOT_FOUND;
  CameraDevice* dev = mgr->Find(id);
  if (dev == nullptr) {
    log_err("start_grab: 找不到相机 %s", id);
    return ERR_NOT_FOUND;
  }
  return dev->Start();
}

int stop_grab(void* manager, const char* id) {
  auto* mgr = static_cast<CameraManager*>(manager);
  if (mgr == nullptr || id == nullptr) return ERR_NOT_FOUND;
  CameraDevice* dev = mgr->Find(id);
  if (dev == nullptr) {
    log_err("stop_grab: 找不到相机 %s", id);
    return ERR_NOT_FOUND;
  }
  return dev->Stop();
}

int get_frame_info(void* manager, const char* id, int* w, int* h, int* c,
                   uint64_t* raw_id, int* imu_id, double* timestamp_sec) {
  auto* mgr = static_cast<CameraManager*>(manager);
  if (mgr == nullptr || id == nullptr) return ERR_NOT_FOUND;
  CameraDevice* dev = mgr->Find(id);
  if (dev == nullptr) return ERR_NOT_FOUND;

  SnapshotPtr snap = dev->GetLatest();
  if (!snap) return ERR_NO_FRAME;

  if (w) *w = snap->w;
  if (h) *h = snap->h;
  if (c) *c = snap->c;
  if (raw_id) *raw_id = snap->raw_id;
  if (imu_id) *imu_id = snap->imu_id;
  if (timestamp_sec) *timestamp_sec = snap->timestamp_sec;
  dev->SetReported(std::move(snap));  // 记住这帧，get_frame_data 拷同一帧
  return OK;
}

int get_frame_data(void* manager, const char* id, uint8_t* buf, size_t size) {
  auto* mgr = static_cast<CameraManager*>(manager);
  if (mgr == nullptr || id == nullptr || buf == nullptr) return ERR_NOT_FOUND;
  CameraDevice* dev = mgr->Find(id);
  if (dev == nullptr) return ERR_NOT_FOUND;

  SnapshotPtr snap = dev->TakeReported();
  if (!snap) snap = dev->GetLatest();
  if (!snap) return ERR_NO_FRAME;

  const size_t need =
      static_cast<size_t>(snap->w) * snap->h * static_cast<size_t>(snap->c);
  if (size < need) {
    log_err("get_frame_data: 缓冲区 %zu < 需要的 %zu", size, need);
    return ERR_SIZE;
  }
  // snap 是不可变快照，锁外 memcpy 安全
  std::memcpy(buf, snap->data.data(), need);
  return OK;
}

}  // namespace TDT_CAM
