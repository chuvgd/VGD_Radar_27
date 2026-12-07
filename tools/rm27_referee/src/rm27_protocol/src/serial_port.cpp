#include "rm27_protocol/serial_port.hpp"

#include <fcntl.h>
#include <termios.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstring>
#include <thread>

namespace rm27 {
namespace {

void SetError(std::string* error, const std::string& message) {
  if (error != nullptr) {
    *error = message;
  }
}

}  // namespace

bool ToTermiosBaud(int baud_rate, unsigned int* termios_baud) {
  if (termios_baud == nullptr) {
    return false;
  }
  switch (baud_rate) {
    case 9600:
      *termios_baud = B9600;
      return true;
    case 19200:
      *termios_baud = B19200;
      return true;
    case 38400:
      *termios_baud = B38400;
      return true;
    case 57600:
      *termios_baud = B57600;
      return true;
    case 115200:
      *termios_baud = B115200;
      return true;
    case 230400:
      *termios_baud = B230400;
      return true;
    case 460800:
      *termios_baud = B460800;
      return true;
    case 921600:
      *termios_baud = B921600;
      return true;
    default:
      return false;
  }
}

SerialPort::~SerialPort() { Close(); }

bool SerialPort::Open(const std::string& device, int baud_rate, std::string* error) {
  Close();

  unsigned int speed = 0;
  if (!ToTermiosBaud(baud_rate, &speed)) {
    SetError(error, "unsupported baud rate: " + std::to_string(baud_rate));
    return false;
  }

  const int fd = ::open(device.c_str(), O_RDWR | O_NOCTTY | O_NONBLOCK);
  if (fd < 0) {
    SetError(error, "open " + device + " failed: " + std::strerror(errno));
    return false;
  }

  termios tio{};
  if (tcgetattr(fd, &tio) != 0) {
    SetError(error, "tcgetattr " + device + " failed: " + std::strerror(errno));
    ::close(fd);
    return false;
  }

  cfmakeraw(&tio);                       // 8 位数据、无校验、无回显
  tio.c_cflag |= (CLOCAL | CREAD);       // 忽略调制解调器控制线，使能接收
  tio.c_cflag &= ~PARENB;                // 无校验位
  tio.c_cflag &= ~CSTOPB;                // 1 位停止位
  tio.c_cflag &= ~CSIZE;
  tio.c_cflag |= CS8;
  tio.c_cflag &= ~CRTSCTS;               // 无硬件流控
  tio.c_cc[VMIN] = 0;
  tio.c_cc[VTIME] = 0;

  cfsetispeed(&tio, speed);
  cfsetospeed(&tio, speed);

  if (tcsetattr(fd, TCSANOW, &tio) != 0) {
    SetError(error, "tcsetattr " + device + " failed: " + std::strerror(errno));
    ::close(fd);
    return false;
  }
  tcflush(fd, TCIOFLUSH);

  fd_ = fd;
  device_ = device;
  return true;
}

void SerialPort::Close() {
  if (fd_ >= 0) {
    ::close(fd_);
    fd_ = -1;
  }
}

int SerialPort::Read(uint8_t* buffer, size_t capacity) {
  if (fd_ < 0 || buffer == nullptr || capacity == 0) {
    return -1;
  }
  const ssize_t n = ::read(fd_, buffer, capacity);
  if (n < 0) {
    if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
      return 0;
    }
    return -1;
  }
  return static_cast<int>(n);
}

bool SerialPort::WriteAll(const uint8_t* data, size_t len, std::string* error) {
  if (fd_ < 0) {
    SetError(error, "serial port is not open");
    return false;
  }
  if (len > 0 && data == nullptr) {
    SetError(error, "data is null but len > 0");
    return false;
  }

  size_t written = 0;
  int retries = 0;
  while (written < len) {
    const ssize_t n = ::write(fd_, data + written, len - written);
    if (n > 0) {
      written += static_cast<size_t>(n);
      retries = 0;
      continue;
    }
    if (n < 0 && (errno == EINTR)) {
      continue;
    }
    if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
      if (++retries > 100) {
        SetError(error, "write timeout on " + device_);
        return false;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
      continue;
    }
    SetError(error, "write " + device_ + " failed: " + std::strerror(errno));
    return false;
  }
  return true;
}

}  // namespace rm27
