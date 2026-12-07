#!/usr/bin/env python3
"""虚拟串口桥：把两条 socat 串口对的空闲端对接，模拟裁判系统中转。

真实链路：
  雷达主控 --radar_serial--> 裁判系统 --服务器/无线--> 哨兵裁判系统 --sentry_serial--> 哨兵主控

台架测试没有裁判系统时，用本脚本把雷达串口对的另一端和哨兵串口对的另一端对接：
  /tmp/rm27_radar_b  <-->  /tmp/rm27_sentry_b

这样数据流向就是：
  雷达模拟器话题 -> rm27_comm_node(radar_serial) -> /tmp/rm27_radar_a
  -> socat -> /tmp/rm27_radar_b -> 本脚本 -> /tmp/rm27_sentry_b
  -> socat -> /tmp/rm27_sentry_a -> rm27_comm_node(sentry_serial)

用法：
  python3 scripts/serial_bridge.py \
      --left /tmp/rm27_radar_b --right /tmp/rm27_sentry_b

说明：
  - 需要先创建两条 socat 串口对；
  - 本脚本只做透明字节转发，不改写协议，等价于“裁判系统原样转发”；
  - 双向转发，任意一端写入的数据都会出现在另一端；
  - 每秒打印一次帧统计（命令码、字节数、CRC 错误）。
"""

import argparse
import os
import select
import signal
import sys
import threading
import time
import tty

# 与 rm27_protocol 一致的 CRC 参数
def crc8(data):
    crc = 0xFF
    for byte in data:
        crc ^= byte
        for _ in range(8):
            crc = ((crc << 1) ^ 0x31) & 0xFF if (crc & 0x80) else (crc << 1) & 0xFF
    return crc


def crc16(data):
    crc = 0xFFFF
    for byte in data:
        crc ^= byte << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if (crc & 0x8000) else (crc << 1) & 0xFFFF
    return crc


class FrameCounter:
    """按 2027 帧格式统计一侧数据：SOF + len(2) + seq + CRC8 + cmd(2) + data + CRC16。"""

    def __init__(self):
        self.buffer = b""
        self.bytes = 0
        self.frames = 0
        self.crc_errors = 0
        self.length_errors = 0
        self.cmds = {}

    def feed(self, data):
        self.bytes += len(data)
        self.buffer += data
        while True:
            start = self.buffer.find(b"\xA5")
            if start < 0:
                self.buffer = b""
                return
            self.buffer = self.buffer[start:]
            if len(self.buffer) < 7:
                return

            length = self.buffer[1] | (self.buffer[2] << 8)
            if length > 118:
                self.length_errors += 1
                self.buffer = self.buffer[1:]
                continue

            total = length + 9
            if len(self.buffer) < total:
                return

            frame = self.buffer[:total]
            if frame[4] != crc8(frame[:4]):
                self.crc_errors += 1
                self.buffer = self.buffer[1:]
                continue
            tail = frame[7 + length] | (frame[8 + length] << 8)
            if tail != crc16(frame[:7 + length]):
                self.crc_errors += 1
                self.buffer = self.buffer[1:]
                continue

            cmd_id = frame[5] | (frame[6] << 8)
            self.frames += 1
            self.cmds[cmd_id] = self.cmds.get(cmd_id, 0) + 1
            self.buffer = self.buffer[total:]

    def snapshot(self):
        return self.frames, self.bytes, self.crc_errors, self.length_errors, dict(self.cmds)


class BridgeStats:
    """两个方向共享的统计，线程安全。"""

    def __init__(self):
        self.lock = threading.Lock()
        self.counters = {
            "radar->sentry": FrameCounter(),
            "sentry->radar": FrameCounter(),
        }

    def feed(self, direction, data):
        with self.lock:
            self.counters[direction].feed(data)

    def snapshot(self):
        with self.lock:
            return {name: counter.snapshot() for name, counter in self.counters.items()}


def open_pty(path):
    """打开 socat 的 pty 从端，并设置为 raw 模式。"""
    fd = os.open(path, os.O_RDWR | os.O_NOCTTY)
    tty.setraw(fd)
    return fd


def write_all(fd, data, stop):
    """把数据完整写入，处理 pty 缓冲区暂无空间的情况。"""
    view = memoryview(data)
    while view and not stop.is_set():
        try:
            written = os.write(fd, view)
            view = view[written:]
        except BlockingIOError:
            select.select([], [fd], [], 0.5)


def pump(src_path, dst_path, direction, stats, stop):
    """一个方向一个线程：src 收到的数据原样写到 dst，断开后自动重连。"""
    src_fd = None
    dst_fd = None
    while not stop.is_set():
        try:
            if src_fd is None:
                src_fd = open_pty(src_path)
            if dst_fd is None:
                dst_fd = open_pty(dst_path)
        except OSError:
            # socat 还没启动或已退出，稍后重试
            if src_fd is not None:
                os.close(src_fd)
                src_fd = None
            if dst_fd is not None:
                os.close(dst_fd)
                dst_fd = None
            time.sleep(0.5)
            continue

        try:
            data = os.read(src_fd, 4096)
            if not data:
                continue
            stats.feed(direction, data)
            write_all(dst_fd, data, stop)
        except OSError:
            # pty 对端关闭时 read/write 会返回 EIO，关闭后重连
            os.close(src_fd)
            os.close(dst_fd)
            src_fd = None
            dst_fd = None
            time.sleep(0.5)

    if src_fd is not None:
        os.close(src_fd)
    if dst_fd is not None:
        os.close(dst_fd)


def format_cmds(cmds):
    if not cmds:
        return "-"
    return " ".join("0x%04X:%d" % (cmd, count) for cmd, count in sorted(cmds.items()))


def main():
    # 重定向到日志文件时也按行刷新，方便实时观察
    try:
        sys.stdout.reconfigure(line_buffering=True)
    except AttributeError:
        pass

    parser = argparse.ArgumentParser(
        description="把两条 socat 虚拟串口对的空闲端对接，模拟裁判系统中转")
    parser.add_argument(
        "--left", default="/tmp/rm27_radar_b",
        help="雷达串口对的空闲端，默认 /tmp/rm27_radar_b")
    parser.add_argument(
        "--right", default="/tmp/rm27_sentry_b",
        help="哨兵串口对的空闲端，默认 /tmp/rm27_sentry_b")
    args = parser.parse_args()

    stop = threading.Event()

    def handle_signal(_signum, _frame):
        stop.set()

    signal.signal(signal.SIGINT, handle_signal)
    signal.signal(signal.SIGTERM, handle_signal)

    stats = BridgeStats()
    threads = [
        threading.Thread(
            target=pump,
            args=(args.left, args.right, "radar->sentry", stats, stop),
            daemon=True),
        threading.Thread(
            target=pump,
            args=(args.right, args.left, "sentry->radar", stats, stop),
            daemon=True),
    ]

    print("虚拟串口桥已启动：%s <--> %s" % (args.left, args.right))
    print("只做透明转发；按 Ctrl-C 退出。等待 socat 串口对就绪……")
    for thread in threads:
        thread.start()

    last = stats.snapshot()
    last_time = time.time()
    try:
        while not stop.wait(1.0):
            now = time.time()
            elapsed = max(now - last_time, 1e-6)
            current = stats.snapshot()
            print("[%s]" % time.strftime("%H:%M:%S"))
            for direction in ("radar->sentry", "sentry->radar"):
                frames, total_bytes, crc_errors, length_errors, cmds = current[direction]
                last_frames, last_bytes = last[direction][0], last[direction][1]
                rate = (total_bytes - last_bytes) / elapsed
                print(
                    "  %-13s 新增 %4d 帧  总 %6d 帧  %7.1f B/s  CRC 错误 %d  长度错误 %d  命令 %s"
                    % (direction, frames - last_frames, frames, rate,
                       crc_errors, length_errors, format_cmds(cmds)))
            last = current
            last_time = now
    except KeyboardInterrupt:
        stop.set()

    print("虚拟串口桥已退出。")
    for thread in threads:
        thread.join(timeout=1.0)
    return 0


if __name__ == "__main__":
    sys.exit(main())
