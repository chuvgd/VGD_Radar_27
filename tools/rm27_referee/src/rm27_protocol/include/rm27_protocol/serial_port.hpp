#ifndef RM27_PROTOCOL__SERIAL_PORT_HPP_
#define RM27_PROTOCOL__SERIAL_PORT_HPP_

#include <cstddef>
#include <cstdint>
#include <string>

namespace rm27 {

// 简易 termios 串口封装：8N1、无硬件流控、非阻塞读
class SerialPort {
 public:
  SerialPort() = default;
  ~SerialPort();

  SerialPort(const SerialPort&) = delete;
  SerialPort& operator=(const SerialPort&) = delete;

  // 打开串口并配置 8N1 无流控；baud_rate 支持 115200 / 921600 等标准值
  bool Open(const std::string& device, int baud_rate, std::string* error = nullptr);
  void Close();
  bool IsOpen() const { return fd_ >= 0; }

  // 非阻塞读：返回实际读到的字节数；0 表示暂无数据；-1 表示读失败
  int Read(uint8_t* buffer, size_t capacity);

  // 写满所有字节，失败返回 false
  bool WriteAll(const uint8_t* data, size_t len, std::string* error = nullptr);

  const std::string& device() const { return device_; }
  int fd() const { return fd_; }

 private:
  int fd_{-1};
  std::string device_;
};

// 常用波特率到 termios 常量的映射；不支持时返回 false
bool ToTermiosBaud(int baud_rate, unsigned int* termios_baud);

}  // namespace rm27

#endif  // RM27_PROTOCOL__SERIAL_PORT_HPP_
