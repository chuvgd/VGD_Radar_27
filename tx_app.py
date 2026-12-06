#!/usr/bin/env python3
"""DDSDR 发射端：RM2026 2-GFSK 信息波 / 干扰波模拟发射。

这个文件是从 JYSDR 的 tx_app.py、jam_tx_app.py、dual_tx_app.py 合并出来的
自包含版本，直接放在 DDSDR 仓库里即可运行，不依赖 JYSDR 包。

设计原则
--------
1. info / jam 单载波默认 1 MSPS、sps=47，这是现场已经验证能通的链路；
2. dual 双载波需要 2 MSPS，当前发射板实测 2 MSPS 链路还不稳定，
   因此 dual 标记为 experimental，等新版板子到了再重点验证；
3. 高斯成型滤波使用 FFT 卷积，避免 dual 在 Python 里生成波形时 underflow；
4. 只依赖 numpy + pyadi-iio，不引入 scipy，方便在 DDSDR 的现有环境里跑。

常用命令
--------
    python3 tx_app.py --mode info --team red --tx-ip 192.168.3.1
    python3 tx_app.py --mode jam  --team red --jam-level 1
    python3 tx_app.py --mode dual --team red --jam-level 1
    python3 tx_app.py --mode info --dry-run

注意：`--tx-ip` 是发射 SDR 的地址，不是接收 SDR 的地址。
"""

from __future__ import annotations

import argparse
import random
import signal
import string
import sys
import time
from dataclasses import dataclass

import numpy as np

try:
    import adi
except ImportError:  # dry-run 不要求安装 pyadi-iio
    adi = None


# ── 协议常量 ──────────────────────────────────────────────────────────────

INFO_ACCESS_CODE = 0x2F6F4C74B914492E
JAM_ACCESS_CODE = 0x16E8D377151C712D
SOF = 0xA5

CMD_0A01 = 0x0A01
CMD_0A02 = 0x0A02
CMD_0A03 = 0x0A03
CMD_0A04 = 0x0A04
CMD_0A05 = 0x0A05
CMD_0A06 = 0x0A06

INFO_CMD_ORDER = (CMD_0A01, CMD_0A02, CMD_0A03, CMD_0A04, CMD_0A05)
INFO_CMD_LEN = {
    CMD_0A01: 24,
    CMD_0A02: 12,
    CMD_0A03: 10,
    CMD_0A04: 8,
    CMD_0A05: 41,
}

PHY_PAYLOAD_BYTES = 15          # 每个空口包携带 15 字节协议流
PHY_PACKET_BYTES = 8 + 4 + 15   # 访问码 8B + 长度 4B + payload 15B


# ── CRC / 协议帧 ─────────────────────────────────────────────────────────

def crc8_maxim(data: bytes, init: int = 0xFF) -> int:
    crc = init & 0xFF
    for byte in data:
        crc ^= byte
        for _ in range(8):
            if crc & 0x01:
                crc = ((crc >> 1) ^ 0x8C) & 0xFF
            else:
                crc = (crc >> 1) & 0xFF
    return crc


def crc16_ibm(data: bytes, init: int = 0xFFFF) -> int:
    crc = init & 0xFFFF
    for byte in data:
        crc ^= byte
        for _ in range(8):
            if crc & 0x0001:
                crc = ((crc >> 1) ^ 0x8408) & 0xFFFF
            else:
                crc = (crc >> 1) & 0xFFFF
    return crc


def build_referee_frame(cmd_id: int, data: bytes, seq: int) -> bytes:
    """构造裁判系统协议帧：A5 | len(2 LE) | seq | CRC8 | cmd(2 LE) | data | CRC16(2 LE)。"""
    header = bytearray(5)
    header[0] = SOF
    header[1:3] = len(data).to_bytes(2, "little")
    header[3] = seq & 0xFF
    header[4] = crc8_maxim(header[:4])

    body = cmd_id.to_bytes(2, "little") + data
    packet_wo_crc16 = bytes(header) + body
    crc16 = crc16_ibm(packet_wo_crc16)
    return packet_wo_crc16 + crc16.to_bytes(2, "little")


def build_air_packet(payload15: bytes, access_code: int) -> bytes:
    """构造空口包：访问码 8B | 15 | 15 | 15 字节 payload。"""
    if len(payload15) != PHY_PAYLOAD_BYTES:
        raise ValueError(f"payload must be {PHY_PAYLOAD_BYTES} bytes, got {len(payload15)}")
    ac = access_code.to_bytes(8, "big")
    hdr = PHY_PAYLOAD_BYTES.to_bytes(2, "big") + PHY_PAYLOAD_BYTES.to_bytes(2, "big")
    return ac + hdr + payload15


# ── 信息波 / 干扰波数据源 ────────────────────────────────────────────────

def _u16(rng: random.Random, low: int, high: int) -> bytes:
    return rng.randint(low, high).to_bytes(2, "little")


def build_info_payload(cmd_id: int, rng: random.Random) -> bytes:
    """生成 0x0A01~0x0A05 的模拟 payload，字段长度严格匹配协议。"""
    if cmd_id == CMD_0A01:
        # 6 个敌方机器人，每个 x/y 各 2 字节
        return b"".join(_u16(rng, 0, 3000) + _u16(rng, 0, 3000) for _ in range(6))
    if cmd_id == CMD_0A02:
        return b"".join(_u16(rng, 0, 2000) for _ in range(6))
    if cmd_id == CMD_0A03:
        return b"".join(_u16(rng, 0, 1000) for _ in range(5))
    if cmd_id == CMD_0A04:
        left = rng.randint(0, 1000)
        total = rng.randint(left, 2000)
        occupation = rng.randint(0, 0xFFFFFFFF)
        return (
            left.to_bytes(2, "little")
            + total.to_bytes(2, "little")
            + occupation.to_bytes(4, "little")
        )
    if cmd_id == CMD_0A05:
        # 5 个机器人 × 7B + sentry_posture 1B + main_status 5B = 41B
        buff = bytearray()
        for _ in range(5):
            buff += bytes([rng.randint(0, 100)])                  # heal %
            buff += rng.randint(0, 60000).to_bytes(2, "little")   # cooling
            buff += bytes([rng.randint(0, 100)])                  # defense %
            buff += bytes([rng.randint(0, 100)])                  # negative defense %
            buff += rng.randint(0, 5000).to_bytes(2, "little")    # attack
        buff += bytes([rng.randint(0, 3)])                        # sentry posture
        buff += bytes(rng.randint(0, 2) for _ in range(5))        # main status
        return bytes(buff)
    raise ValueError(f"unsupported info cmd: 0x{cmd_id:04X}")


class InfoStream:
    """把完整的 0x0A01~0x0A05 协议帧切成 15 字节空口 payload。"""

    def __init__(self, rng: random.Random, update_hz: float, packet_period_s: float):
        self.rng = rng
        self.update_period_s = 1.0 / update_hz
        self.packet_period_s = packet_period_s
        self.seq = 0
        self.tick = 0
        self.stream = bytearray()
        self.cursor = 0
        self.sim_time_s = 0.0
        self.next_update_time_s = self.update_period_s
        self.stream += self._build_snapshot()

    def _build_snapshot(self) -> bytes:
        frames = []
        for cmd_id in INFO_CMD_ORDER:
            payload = build_info_payload(cmd_id, self.rng)
            frames.append(build_referee_frame(cmd_id, payload, self.seq))
            self.seq = (self.seq + 1) & 0xFF
        return b"".join(frames)

    def next_payload15(self) -> bytes:
        while self.sim_time_s + 1e-12 >= self.next_update_time_s:
            self.tick += 1
            self.stream += self._build_snapshot()
            self.next_update_time_s += self.update_period_s

        while self.cursor + PHY_PAYLOAD_BYTES > len(self.stream):
            self.stream += self._build_snapshot()

        chunk = bytes(self.stream[self.cursor:self.cursor + PHY_PAYLOAD_BYTES])
        self.cursor += PHY_PAYLOAD_BYTES
        if self.cursor > 4096 and self.cursor > (len(self.stream) // 2):
            del self.stream[:self.cursor]
            self.cursor = 0
        self.sim_time_s += self.packet_period_s
        return chunk


def random_key6(rng: random.Random) -> str:
    chars = string.ascii_uppercase + string.digits
    return "".join(rng.choice(chars) for _ in range(6))


def normalize_key(value: str, rng: random.Random) -> str:
    key = value.strip().upper()
    if len(key) == 6 and key.isalnum():
        return key
    if value:
        print(f"WARNING: invalid --key {value!r}, using a random 6-character key")
    return random_key6(rng)


class JamStream:
    """0x0A06 干扰密钥流：每个 15 字节 payload 恰好是一帧。"""

    def __init__(
        self,
        rng: random.Random,
        key: str,
        key_rotate_hz: float,
        packet_period_s: float,
    ):
        self.rng = rng
        self.current_key = normalize_key(key, rng)
        self.key_rotate_hz = key_rotate_hz
        self.packet_period_s = packet_period_s
        self.seq = 0
        self.elapsed_s = 0.0

    def _maybe_rotate(self) -> None:
        if self.key_rotate_hz <= 0:
            return
        period = 1.0 / self.key_rotate_hz
        while self.elapsed_s >= period:
            old = self.current_key
            self.current_key = random_key6(self.rng)
            self.elapsed_s -= period
            print(f"[TX] jam key rotated: {old} -> {self.current_key}")

    def next_payload15(self) -> bytes:
        self._maybe_rotate()
        data = self.current_key.encode("ascii")
        frame = build_referee_frame(CMD_0A06, data, self.seq)
        self.seq = (self.seq + 1) & 0xFF
        self.elapsed_s += self.packet_period_s
        if len(frame) != PHY_PAYLOAD_BYTES:
            raise RuntimeError(f"0x0A06 frame length {len(frame)} != {PHY_PAYLOAD_BYTES}")
        return frame


# ── PHY：2-GFSK 波形生成（FFT 卷积） ─────────────────────────────────────

def bytes_to_bits_msb(data: bytes) -> np.ndarray:
    arr = np.frombuffer(data, dtype=np.uint8)
    return np.unpackbits(arr, bitorder="big").astype(np.float64)


def gaussian_taps(sps: int, bt: float, span_symbols: int = 4) -> np.ndarray:
    n = np.arange(-span_symbols * sps, span_symbols * sps + 1, dtype=np.float64)
    t = n / float(sps)
    alpha = np.sqrt(np.log(2.0)) / (2.0 * np.pi * bt)
    h = np.exp(-(t * t) / (2.0 * alpha * alpha))
    h /= np.sum(h) + 1e-15
    return h


def _fft_convolve_same(x: np.ndarray, h: np.ndarray) -> np.ndarray:
    """用 FFT 实现 np.convolve(x, h, mode='same')。

    2 MSPS 双载波时，每个空口包要做 753 点高斯滤波；直接 np.convolve
    太慢，会导致 Pluto underflow。这里用 FFT 卷积，单包约 0.4 ms，
    与 np.convolve(mode='same') 逐点一致。
    """
    n = len(x) + len(h) - 1
    nfft = 1 << (n - 1).bit_length()
    y = np.fft.irfft(np.fft.rfft(x, nfft) * np.fft.rfft(h, nfft), nfft)
    start = (len(h) - 1) // 2
    return y[start:start + len(x)]


def packet_to_iq(
    packet: bytes,
    sps: int,
    bt: float,
    sensitivity: float,
    amplitude: float,
) -> np.ndarray:
    """把一个 27B 空口包变成 2-GFSK 复基带波形。"""
    bits = bytes_to_bits_msb(packet)
    nrz = 2.0 * bits - 1.0
    up = np.zeros(len(nrz) * sps, dtype=np.float64)
    up[::sps] = nrz
    shaped = _fft_convolve_same(up, gaussian_taps(sps=sps, bt=bt))
    phase = np.cumsum(sensitivity * shaped)
    # Pluto TX 输入按 int16 满量程 32768 缩放
    iq = (amplitude * 32768.0) * np.exp(1j * phase)
    return iq.astype(np.complex64)


def build_air_wave(
    payloads: list[bytes],
    access_code: int,
    sps: int,
    bt: float,
    sensitivity: float,
    amplitude: float,
) -> np.ndarray:
    packets = [build_air_packet(p, access_code) for p in payloads]
    iq = [
        packet_to_iq(p, sps=sps, bt=bt, sensitivity=sensitivity, amplitude=amplitude)
        for p in packets
    ]
    return np.concatenate(iq).astype(np.complex64, copy=False)


# ── 频点配置 ─────────────────────────────────────────────────────────────

@dataclass(frozen=True)
class TxProfile:
    center_freq: int
    rf_bandwidth: int
    sensitivity: float


INFO_PROFILES = {
    "red1": TxProfile(433_200_000, 540_000, 1.5628),
    "blue1": TxProfile(433_920_000, 540_000, 1.5628),
}

JAM_PROFILES = {
    "red1": TxProfile(432_200_000, 940_000, 2.8194),
    "red2": TxProfile(432_500_000, 860_000, 2.5681),
    "red3": TxProfile(432_800_000, 250_000, 0.6517),
    "blue1": TxProfile(434_920_000, 940_000, 2.8194),
    "blue2": TxProfile(434_620_000, 860_000, 2.5681),
    "blue3": TxProfile(434_320_000, 250_000, 0.6517),
}


# ── CLI / 主流程 ─────────────────────────────────────────────────────────

RUNNING = True


def _on_sigint(signum, frame) -> None:
    del signum, frame
    global RUNNING
    RUNNING = False


def _build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="DDSDR / RM2026 2-GFSK 发射端（info / jam / dual）"
    )
    parser.add_argument("--mode", choices=("info", "jam", "dual"), default="info")
    parser.add_argument("--tx-ip", default="192.168.3.1", help="发射 SDR 的 IIO 地址")
    parser.add_argument("--team", choices=("red", "blue"), default="red")
    parser.add_argument("--jam-level", type=int, choices=(1, 2, 3), default=1)
    parser.add_argument("--update-hz", type=float, default=10.0)
    parser.add_argument("--bt", type=float, default=0.35)
    parser.add_argument("--tx-gain-db", type=float, default=-10.0,
                        help="TX 衰减，0 dB 最大，负值衰减；默认 -10 dB")
    parser.add_argument("--duration", type=float, default=0.0,
                        help="运行秒数，0 表示一直运行")
    parser.add_argument("--key", default="", help="jam 初始 6 位密钥")
    parser.add_argument("--key-rotate-hz", type=float, default=0.1)
    parser.add_argument("--seed", type=int, default=2026)
    parser.add_argument("--dry-run", action="store_true",
                        help="只生成一块波形并打印耗时，不打开 SDR")
    # 以下参数默认按模式自动选择；显式传入则覆盖自动值。
    parser.add_argument("--sample-rate", type=int, default=None)
    parser.add_argument("--sps", type=int, default=None)
    parser.add_argument("--sensitivity", type=float, default=None)
    parser.add_argument("--rf-bandwidth", type=int, default=None)
    parser.add_argument("--amplitude", type=float, default=None)
    parser.add_argument("--packets-per-buffer", type=int, default=None)
    parser.add_argument("--tx-lo", type=int, default=None,
                        help="手动指定 TX LO；dual 默认取两载波中点")
    return parser


def _mode_defaults(args: argparse.Namespace) -> dict:
    if args.mode == "info":
        profile = INFO_PROFILES[f"{args.team}1"]
        return {
            "profile": profile,
            "sample_rate": 1_000_000,
            "sps": 47,
            "rf_bandwidth": profile.rf_bandwidth,
            "amplitude": 0.8,
            "packets_per_buffer": 24,
            "sensitivity": profile.sensitivity,
            "tx_lo": profile.center_freq,
        }
    if args.mode == "jam":
        profile = JAM_PROFILES[f"{args.team}{args.jam_level}"]
        return {
            "profile": profile,
            "sample_rate": 1_000_000,
            "sps": 47,
            "rf_bandwidth": profile.rf_bandwidth,
            "amplitude": 0.8,
            "packets_per_buffer": 24,
            "sensitivity": profile.sensitivity,
            "tx_lo": profile.center_freq,
        }

    # dual：两路各占 1 MHz 带宽，必须 2 MSPS；当前作为 experimental。
    jam_profile = JAM_PROFILES[f"{args.team}{args.jam_level}"]
    info_profile = INFO_PROFILES[f"{args.team}1"]
    midpoint = (jam_profile.center_freq + info_profile.center_freq) // 2
    return {
        "profile": info_profile,
        "jam_profile": jam_profile,
        "info_profile": info_profile,
        "sample_rate": 2_000_000,
        "sps": 94,
        "rf_bandwidth": 2_000_000,
        "amplitude": 0.45,
        "packets_per_buffer": 12,
        "sensitivity": None,  # dual 内部按 1 MSPS 基准折算
        "tx_lo": args.tx_lo if args.tx_lo is not None else midpoint,
    }


def main(argv: list[str] | None = None) -> int:
    args = _build_parser().parse_args(argv)
    cfg = _mode_defaults(args)

    # 显式参数覆盖自动值
    sample_rate = args.sample_rate if args.sample_rate is not None else cfg["sample_rate"]
    sps = args.sps if args.sps is not None else cfg["sps"]
    rf_bandwidth = args.rf_bandwidth if args.rf_bandwidth is not None else cfg["rf_bandwidth"]
    amplitude = args.amplitude if args.amplitude is not None else cfg["amplitude"]
    packets_per_buffer = (
        args.packets_per_buffer
        if args.packets_per_buffer is not None
        else cfg["packets_per_buffer"]
    )
    tx_lo = args.tx_lo if args.tx_lo is not None else cfg["tx_lo"]

    if args.update_hz <= 0 or args.bt <= 0 or sample_rate <= 0 or sps <= 0:
        print("ERROR: update-hz / bt / sample-rate / sps must be positive")
        return 1
    if sample_rate / sps < 2_000:
        print("ERROR: sample_rate / sps too low (< 2000 symbols/s)")
        return 1
    if not (0.0 <= amplitude <= 1.0):
        print("ERROR: amplitude must be in [0, 1]")
        return 1

    bit_rate = sample_rate / sps
    packet_period_s = (PHY_PACKET_BYTES * 8) / bit_rate
    rng = random.Random(args.seed)

    info_source = None
    jam_source = None
    if args.mode in ("info", "dual"):
        info_source = InfoStream(rng, args.update_hz, packet_period_s)
    if args.mode in ("jam", "dual"):
        jam_source = JamStream(
            rng,
            args.key,
            args.key_rotate_hz,
            packet_period_s,
        )

    # 单载波直接用 profile 的 sensitivity；dual 保持“绝对频偏”不变。
    sens_scale = 1_000_000.0 / float(sample_rate)
    if args.mode == "dual":
        info_sensitivity = (
            args.sensitivity
            if args.sensitivity is not None
            else cfg["info_profile"].sensitivity * sens_scale
        )
        jam_sensitivity = (
            args.sensitivity
            if args.sensitivity is not None
            else cfg["jam_profile"].sensitivity * sens_scale
        )
        info_offset = cfg["info_profile"].center_freq - tx_lo
        jam_offset = cfg["jam_profile"].center_freq - tx_lo
    else:
        # 单载波默认 1 MSPS；如果手动改到更高采样率，也按 1 MSPS 基准折算，
        # 保持绝对频偏不变。
        base_sensitivity = cfg["sensitivity"]
        info_sensitivity = (
            args.sensitivity
            if args.sensitivity is not None
            else base_sensitivity * sens_scale
        )
        jam_sensitivity = info_sensitivity
        info_offset = 0
        jam_offset = 0

    sample_index = 0

    def make_wave() -> np.ndarray:
        nonlocal sample_index

        if args.mode == "info":
            payloads = [info_source.next_payload15() for _ in range(packets_per_buffer)]
            return build_air_wave(
                payloads,
                INFO_ACCESS_CODE,
                sps=sps,
                bt=args.bt,
                sensitivity=info_sensitivity,
                amplitude=amplitude,
            )

        if args.mode == "jam":
            payloads = [jam_source.next_payload15() for _ in range(packets_per_buffer)]
            return build_air_wave(
                payloads,
                JAM_ACCESS_CODE,
                sps=sps,
                bt=args.bt,
                sensitivity=jam_sensitivity,
                amplitude=amplitude,
            )

        # dual：两路基带分别生成，再搬到同一个 TX LO 两侧相加。
        jam_payloads = [jam_source.next_payload15() for _ in range(packets_per_buffer)]
        info_payloads = [info_source.next_payload15() for _ in range(packets_per_buffer)]
        jam_iq = build_air_wave(
            jam_payloads,
            JAM_ACCESS_CODE,
            sps=sps,
            bt=args.bt,
            sensitivity=jam_sensitivity,
            amplitude=amplitude,
        )
        info_iq = build_air_wave(
            info_payloads,
            INFO_ACCESS_CODE,
            sps=sps,
            bt=args.bt,
            sensitivity=info_sensitivity,
            amplitude=amplitude,
        )
        n = np.arange(len(jam_iq), dtype=np.float64) + sample_index
        composite = (
            jam_iq * np.exp(2j * np.pi * jam_offset * n / sample_rate)
            + info_iq * np.exp(2j * np.pi * info_offset * n / sample_rate)
        ).astype(np.complex64, copy=False)
        sample_index += len(composite)

        peak = float(np.max(np.abs(composite))) if composite.size else 0.0
        limit = 0.95 * 32768.0
        if peak > limit:
            composite *= np.float32(limit / peak)
        return composite

    # 打印配置
    print("=" * 72)
    print(f"DDSDR TX  mode={args.mode}  team={args.team}")
    print("=" * 72)
    print(f"TX IP          : {args.tx_ip}")
    print(f"TX LO          : {tx_lo} Hz")
    if args.mode == "dual":
        print(f"Jam center     : {cfg['jam_profile'].center_freq} Hz "
              f"(offset {jam_offset:+d} Hz)")
        print(f"Info center    : {cfg['info_profile'].center_freq} Hz "
              f"(offset {info_offset:+d} Hz)")
    else:
        print(f"Center Freq    : {cfg['profile'].center_freq} Hz")
    print(f"Sample Rate    : {sample_rate} S/s")
    print(f"SPS            : {sps}")
    print(f"Bit Rate       : {bit_rate:.3f} bps")
    print(f"BT             : {args.bt}")
    if args.mode == "dual":
        print(f"Jam sensitivity: {jam_sensitivity:.4f} rad/sample")
        print(f"Info sensitivity:{info_sensitivity:.4f} rad/sample")
    else:
        print(f"Sensitivity    : {info_sensitivity:.4f} rad/sample")
    print(f"RF Bandwidth   : {rf_bandwidth} Hz")
    print(f"TX Gain        : {args.tx_gain_db} dB")
    print(f"Amplitude      : {amplitude}")
    if jam_source is not None:
        print(f"Jam key        : {jam_source.current_key}")
    print(f"Packets/buffer : {packets_per_buffer}")
    print(f"Buffer air time: {packets_per_buffer * PHY_PACKET_BYTES * 8 / bit_rate * 1000:.1f} ms")
    if args.mode == "dual":
        print("WARNING: dual 需要 2 MSPS；当前发射板 2 MSPS 链路尚未验证通过，")
        print("         等新版板子到了一定要先做单载波 2 MSPS 对照测试。")
    print("=" * 72)

    if args.dry_run:
        t0 = time.perf_counter()
        wave = make_wave()
        gen_ms = (time.perf_counter() - t0) * 1000.0
        air_ms = len(wave) / sample_rate * 1000.0
        print(f"DRY RUN: samples={len(wave)}, generate={gen_ms:.1f} ms, "
              f"air={air_ms:.1f} ms, ratio={gen_ms / air_ms:.2f}")
        print("DRY RUN: 未打开 SDR。")
        return 0

    if adi is None:
        print("ERROR: pyadi-iio 未安装。请先 pip install pyadi-iio，")
        print("       或用 DDSDR 的 tx.sh（会自动寻找 radar/sdr conda 环境）。")
        return 2

    signal.signal(signal.SIGINT, _on_sigint)

    tx = None
    try:
        tx = adi.Pluto(f"ip:{args.tx_ip}")
        tx.sample_rate = int(sample_rate)
        tx.tx_lo = int(tx_lo)
        tx.tx_rf_bandwidth = int(rf_bandwidth)
        # 注意：pyadi 没有 tx_hardwaregain 这个属性，必须用 chan0。
        tx.tx_hardwaregain_chan0 = float(args.tx_gain_db)
        tx.tx_enabled_channels = [0]
        tx.tx_cyclic_buffer = False

        t0 = time.perf_counter()
        wave = make_wave()
        gen_ms = (time.perf_counter() - t0) * 1000.0
        air_ms = len(wave) / sample_rate * 1000.0
        tx.tx(wave)
        print(f"Started TX. samples/buffer={len(wave)}")
        print(f"Buffer timing: generate={gen_ms:.1f} ms, air={air_ms:.1f} ms, "
              f"ratio={gen_ms / air_ms:.2f}")
        if gen_ms >= air_ms:
            print("WARNING: generation is slower than real time; TX may underflow.")

        start_time = time.time()
        while RUNNING:
            wave = make_wave()
            tx.tx(wave)
            if args.duration > 0 and (time.time() - start_time) >= args.duration:
                break

    except Exception as exc:
        print(f"TX ERROR: {exc}")
        return 1
    finally:
        if tx is not None:
            try:
                tx.tx_destroy_buffer()
            except Exception:
                pass
            del tx

    print("TX stopped.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
