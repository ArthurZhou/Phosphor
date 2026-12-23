//! Phosphor 数据通道协议实现（与 tools/host/phosphor_proto.py 对应）。

#![allow(dead_code)]

use std::collections::VecDeque;
use std::time::{Duration, Instant};

pub const VID: u16 = 0x2E3C;
pub const PID: u16 = 0x5740;
pub const DEFAULT_BAUD: u32 = 921_600;

pub const CMD_STOP: u8 = 0x00;
pub const CMD_SINGLE: u8 = 0x01;
pub const CMD_STREAM: u8 = 0x02;
pub const CMD_SCREEN: u8 = 0x03;
pub const CMD_DIAG: u8 = 0x04;
pub const CMD_FAULT: u8 = 0x05;
pub const CMD_KEY: u8 = 0x06;
pub const CMD_SETTINGS: u8 = 0x07;
pub const CMD_RAMREAD: u8 = 0x08;
pub const CMD_SET_PARAM: u8 = 0x0D;
pub const CMD_WRITE_RAM: u8 = 0x0E;
pub const CMD_APPLY: u8 = 0x0F;
pub const CMD_SRC: u8 = 0x10;

pub const PARAM_TIMEBASE: u8 = 1;
pub const PARAM_VOLTAGE: u8 = 2;
pub const PARAM_PROBE: u8 = 3;

pub const STRUCT_ADDR: u32 = 0x2000_001C;
pub const SLOT_ADDR: u32 = 0x2000_4FCC;
pub const SETTINGS_WINDOW: usize = 128;

pub const TIMEBASE_OFFSET: usize = 0x0D;
pub const VOLTAGE_OFFSET: usize = 0x01;
pub const PROBE_OFFSET: usize = 0x03;
pub const CURSOR_OFFSET: usize = 0x0E;

pub const VOLTAGE_MAX: usize = 8;
pub const PROBE_MAX: usize = 1;
pub const TIMEBASE_MAX: usize = TIMEBASE_STEPS.len() - 1;

pub const FLAG_LIVE: u8 = 0x01;
pub const FLAG_CHK_ADV: u8 = 0x02;
pub const FLAG_SCREEN: u8 = 0x04;
pub const FLAG_SETTINGS: u8 = 0x08;
pub const FLAG_IMG: u8 = 0x20;

pub const SRC_RAW: u8 = 0;
pub const SRC_SCREEN: u8 = 1;
pub const SRC_IMAGE: u8 = 2;

pub const BAND_DESC_LEN: usize = 8;
pub const FRAME_SAMPLES: usize = 4096;
pub const SCREEN_SAMPLES: usize = 301;
pub const HEADER_LEN: usize = 8;
pub const MAX_SAMPLES: usize = 16384;
pub const CODES_PER_DIV: f64 = 25.0;
pub const CAL_1KHZ: f64 = 1000.0;

pub const SCR_W: u16 = 320;
pub const SCR_H: u16 = 240;

pub const VOLTAGE_STEPS: &[&str] = &[
    "10mV", "20mV", "50mV", "100mV", "200mV", "500mV", "1V", "2V", "5V", "10V", "20V", "50V",
    "100V",
];
pub const VOLTAGE_MV_PER_DIV: &[u32] = &[
    10, 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000, 50000, 100000,
];
pub const TIMEBASE_STEPS: &[&str] = &[
    "500nS", "1uS", "2.5uS", "5uS", "10uS", "20uS", "50uS", "100uS", "200uS", "500uS", "1mS",
    "2mS", "5mS", "10mS", "20mS", "50mS", "100mS", "200mS", "500mS", "1S", "2S", "5S", "10S",
    "20S",
];
pub const PROBE_STEPS: &[&str] = &["×1", "×10"];

pub fn key_name(code: u8) -> &'static str {
    match code {
        1 => "关机",
        2 => "RUN/停止",
        3 => "上",
        4 => "下",
        5 => "MODE",
        6 => "AUTO",
        7 => "拨轮 ▶",
        8 => "确定",
        9 => "◀ 拨轮",
        10 => "未标定",
        11 => "详细信息",
        12 => "触发边沿",
        13 => "长按 AUTO（自动校正）",
        14 => "返回",
        _ => "未知按键",
    }
}

pub fn key_confirm_prompt(code: u8) -> Option<&'static str> {
    match code {
        1 => Some("将向设备注入「关机」键码，设备会立即关机。确定继续？"),
        13 => Some(
            "这是设备上的「长按 AUTO」，触发自动校正并改写内部零点/增益校准值。\n\
             说明书要求校准时拔掉 BNC 探头或将探头正负极短接。\n确定继续？",
        ),
        _ => None,
    }
}

pub fn volts_per_code(v_index: Option<usize>) -> Option<f64> {
    let idx = v_index?;
    let mv = *VOLTAGE_MV_PER_DIV.get(idx)?;
    Some(mv as f64 / 1000.0 / CODES_PER_DIV)
}

pub fn fmt_volts(v: f64) -> String {
    let a = v.abs();
    if a >= 1.0 {
        format!("{v:.3} V")
    } else if a >= 1e-3 {
        format!("{:.2} mV", v * 1e3)
    } else {
        format!("{:.1} uV", v * 1e6)
    }
}

pub fn fmt_seconds(s: f64) -> String {
    let a = s.abs();
    if a < 1e-12 {
        "0".into()
    } else if a >= 1.0 {
        format!("{s:.3} S")
    } else if a >= 1e-3 {
        format!("{:.3} mS", s * 1e3)
    } else if a >= 1e-6 {
        format!("{:.3} uS", s * 1e6)
    } else {
        format!("{:.1} nS", s * 1e9)
    }
}

pub fn fmt_freq(f: f64) -> String {
    if f >= 1e6 {
        format!("{:.4} MHz", f / 1e6)
    } else if f >= 1e3 {
        format!("{:.3} kHz", f / 1e3)
    } else {
        format!("{f:.2} Hz")
    }
}

#[derive(Debug, Clone)]
pub struct Frame {
    pub seq: u16,
    pub flags: u8,
    pub samples: Vec<u8>,
    pub checksum_ok: bool,
    pub checksum: u8,
}

impl Frame {
    pub fn is_screen(&self) -> bool {
        self.flags & FLAG_SCREEN != 0
    }
    pub fn is_image(&self) -> bool {
        self.flags & FLAG_IMG != 0
    }
    pub fn is_settings(&self) -> bool {
        self.flags & FLAG_SETTINGS != 0
    }
    pub fn checksum_advisory(&self) -> bool {
        if self.flags & FLAG_CHK_ADV != 0 {
            return true;
        }
        (self.flags & FLAG_LIVE != 0) && !self.is_screen()
    }
    pub fn checksum_text(&self) -> &'static str {
        if self.checksum_ok {
            "通过"
        } else if self.checksum_advisory() {
            "参照值"
        } else {
            "不符"
        }
    }
}

pub fn encode_frame(seq: u16, flags: u8, samples: &[u8]) -> Vec<u8> {
    let n = samples.len() as u16;
    let mut out = Vec::with_capacity(HEADER_LEN + samples.len() + 1);
    out.extend_from_slice(&[0xA5, 0x5A]);
    out.extend_from_slice(&n.to_le_bytes());
    out.extend_from_slice(&seq.to_le_bytes());
    out.push(flags);
    out.push(0);
    out.extend_from_slice(samples);
    let chk = out.iter().fold(0u8, |acc, &b| acc.wrapping_add(b));
    out.push(chk);
    out
}

#[derive(Default)]
pub struct FrameParser {
    buf: Vec<u8>,
    pub bytes_discarded: u64,
    pub frames_ok: u64,
    pub frames_bad_chk: u64,
}

impl FrameParser {
    pub fn reset(&mut self) {
        self.buf.clear();
    }

    pub fn feed(&mut self, chunk: &[u8]) -> Vec<Frame> {
        let mut out = Vec::new();
        self.buf.extend_from_slice(chunk);
        loop {
            let head = self.buf.windows(2).position(|w| w == [0xA5, 0x5A]);
            let Some(head) = head else {
                if self.buf.len() > 1 {
                    let drop = self.buf.len() - 1;
                    self.bytes_discarded += drop as u64;
                    self.buf.drain(..drop);
                }
                break;
            };
            if head > 0 {
                self.bytes_discarded += head as u64;
                self.buf.drain(..head);
            }
            if self.buf.len() < HEADER_LEN {
                break;
            }
            let n = u16::from_le_bytes([self.buf[2], self.buf[3]]) as usize;
            if n == 0 || n > MAX_SAMPLES {
                self.bytes_discarded += 1;
                self.buf.drain(..1);
                continue;
            }
            let total = HEADER_LEN + n + 1;
            if self.buf.len() < total {
                break;
            }
            let chk_got = self.buf[HEADER_LEN + n];
            let chk_exp = self.buf[..HEADER_LEN + n]
                .iter()
                .fold(0u8, |acc, &b| acc.wrapping_add(b));
            let ok = chk_got == chk_exp;
            let seq = u16::from_le_bytes([self.buf[4], self.buf[5]]);
            let flags = self.buf[6];
            let samples = self.buf[HEADER_LEN..HEADER_LEN + n].to_vec();
            if ok {
                self.frames_ok += 1;
            } else {
                self.frames_bad_chk += 1;
            }
            self.buf.drain(..total);
            out.push(Frame {
                seq,
                flags,
                samples,
                checksum_ok: ok,
                checksum: chk_got,
            });
        }
        out
    }
}

#[derive(Debug, Clone, Copy, Default)]
pub struct SignalStats {
    pub count: usize,
    pub minimum: u8,
    pub maximum: u8,
    pub mean: f64,
    pub rms: f64,
    pub peak_to_peak: u8,
}

impl SignalStats {
    pub fn from_samples(samples: &[u8]) -> Self {
        let n = samples.len();
        if n == 0 {
            return Self::default();
        }
        let mut lo = u8::MAX;
        let mut hi = u8::MIN;
        let mut sum = 0.0f64;
        let mut sum_sq = 0.0f64;
        for &v in samples {
            lo = lo.min(v);
            hi = hi.max(v);
            let f = v as f64;
            sum += f;
            sum_sq += f * f;
        }
        let mean = sum / n as f64;
        let rms = (sum_sq / n as f64).sqrt();
        Self {
            count: n,
            minimum: lo,
            maximum: hi,
            mean,
            rms,
            peak_to_peak: hi - lo,
        }
    }
}

#[derive(Debug, Clone, Copy, Default)]
pub struct WaveMeasure {
    pub min: u8,
    pub max: u8,
    pub pp: u8,
    pub mean: f64,
    pub rms_ac: f64,
    pub period_samples: Option<f64>,
    pub duty: Option<f64>,
    pub cycles: usize,
}

pub fn measure_wave(samples: &[u8]) -> WaveMeasure {
    let n = samples.len();
    if n < 8 {
        return WaveMeasure::default();
    }
    let mut lo = u8::MAX;
    let mut hi = u8::MIN;
    let mut sum = 0.0f64;
    for &v in samples {
        lo = lo.min(v);
        hi = hi.max(v);
        sum += v as f64;
    }
    let mean = sum / n as f64;
    let var = samples
        .iter()
        .map(|&v| {
            let d = v as f64 - mean;
            d * d
        })
        .sum::<f64>()
        / n as f64;
    let rms_ac = var.sqrt();
    let mid = (hi as f64 + lo as f64) * 0.5;
    let hys = ((hi - lo) as f64 * 0.1).max(1.0);
    let mut rising = Vec::new();
    let mut armed = false;
    for i in 1..n {
        if (samples[i - 1] as f64) <= mid - hys {
            armed = true;
        }
        if armed && (samples[i] as f64) > mid + hys {
            rising.push(i);
            armed = false;
        }
    }
    let mut period_samples = None;
    let mut duty = None;
    let mut cycles = 0;
    if rising.len() >= 2 {
        let gaps: f64 = rising.windows(2).map(|w| (w[1] - w[0]) as f64).sum();
        cycles = rising.len() - 1;
        period_samples = Some(gaps / cycles as f64);
        if rising.len() >= 3 {
            let seg = &samples[rising[0]..rising[1]];
            if !seg.is_empty() {
                let high = seg.iter().filter(|&&v| (v as f64) > mid).count();
                duty = Some(high as f64 / seg.len() as f64);
            }
        }
    }
    WaveMeasure {
        min: lo,
        max: hi,
        pp: hi - lo,
        mean,
        rms_ac,
        period_samples,
        duty,
        cycles,
    }
}

pub fn align_trigger(samples: &[u8], level: Option<u8>, pre_ratio: f32) -> &[u8] {
    let n = samples.len();
    if n < 16 {
        return samples;
    }
    let lo = *samples.iter().min().unwrap_or(&0);
    let hi = *samples.iter().max().unwrap_or(&0);
    if hi.saturating_sub(lo) < 8 {
        return samples;
    }
    let mid = level.unwrap_or(((lo as u16 + hi as u16) / 2) as u8);
    let pre = (n as f32 * pre_ratio) as usize;
    let idx = (pre..n - 1)
        .find(|&i| samples[i] < mid && samples[i + 1] >= mid)
        .or_else(|| (0..n - 1).find(|&i| samples[i] < mid && samples[i + 1] >= mid));
    if let Some(i) = idx {
        let start = i.saturating_sub(pre);
        if start > 0 {
            return &samples[start..];
        }
    }
    samples
}

#[derive(Debug, Clone)]
pub struct ImgBand {
    pub x: u16,
    pub y: u16,
    pub w: u16,
    pub h: u16,
    pub rgb565: Vec<u8>,
}

pub fn decode_band(payload: &[u8]) -> Option<ImgBand> {
    if payload.len() < BAND_DESC_LEN {
        return None;
    }
    let x = u16::from_le_bytes([payload[0], payload[1]]);
    let y = u16::from_le_bytes([payload[2], payload[3]]);
    let w = u16::from_le_bytes([payload[4], payload[5]]);
    let h = u16::from_le_bytes([payload[6], payload[7]]);
    let need = (w as usize).checked_mul(h as usize)?.checked_mul(2)?;
    let px = &payload[BAND_DESC_LEN..];
    if w == 0 || h == 0 || px.len() < need {
        return None;
    }
    Some(ImgBand {
        x,
        y,
        w,
        h,
        rgb565: px[..need].to_vec(),
    })
}

pub fn rgb565_to_rgba(src: &[u8], dst: &mut [u8]) {
    for (p, out) in src.chunks_exact(2).zip(dst.chunks_exact_mut(4)) {
        let v = u16::from_le_bytes([p[0], p[1]]);
        let r = ((v >> 11) & 0x1F) as u8;
        let g = ((v >> 5) & 0x3F) as u8;
        let b = (v & 0x1F) as u8;
        out[0] = (r << 3) | (r >> 2);
        out[1] = (g << 2) | (g >> 4);
        out[2] = (b << 3) | (b >> 2);
        out[3] = 255;
    }
}

#[derive(Debug, Clone)]
pub struct DiagInfo {
    pub stack_base: u32,
    pub stack_top: u32,
    pub stack_total: u32,
    pub stack_peak: u32,
    pub stack_free: u32,
    pub min_sp: u32,
    pub painted: u8,
    pub tx_errors: u8,
}

pub fn decode_diag(payload: &[u8]) -> Option<DiagInfo> {
    if payload.len() < 20 || &payload[0..4] != b"STK1" {
        return None;
    }
    let min_sp = u32::from_le_bytes(payload[4..8].try_into().ok()?);
    let peak = u16::from_le_bytes(payload[8..10].try_into().ok()?) as u32;
    let painted = payload[10];
    let tx_errors = payload[11];
    let base = u32::from_le_bytes(payload[12..16].try_into().ok()?);
    let top = u32::from_le_bytes(payload[16..20].try_into().ok()?);
    let total = top.saturating_sub(base);
    Some(DiagInfo {
        stack_base: base,
        stack_top: top,
        stack_total: total,
        stack_peak: peak,
        stack_free: total.saturating_sub(peak),
        min_sp,
        painted,
        tx_errors,
    })
}

#[derive(Debug, Clone)]
pub struct FaultInfo {
    pub cfsr: u32,
    pub hfsr: u32,
    pub mmfar: u32,
    pub bfar: u32,
    pub r0: u32,
    pub r1: u32,
    pub r2: u32,
    pub r3: u32,
    pub r12: u32,
    pub lr: u32,
    pub pc: u32,
    pub xpsr: u32,
    pub count: u32,
}

pub fn decode_fault(payload: &[u8]) -> Option<FaultInfo> {
    if payload.len() < 56 {
        return None;
    }
    let w = |i: usize| -> u32 { u32::from_le_bytes(payload[i * 4..i * 4 + 4].try_into().unwrap()) };
    if w(13) != 0x464C_5431 {
        return None;
    }
    Some(FaultInfo {
        cfsr: w(0),
        hfsr: w(1),
        mmfar: w(2),
        bfar: w(3),
        r0: w(4),
        r1: w(5),
        r2: w(6),
        r3: w(7),
        r12: w(8),
        lr: w(9),
        pc: w(10),
        xpsr: w(11),
        count: w(12),
    })
}

pub fn fault_explain(info: &FaultInfo) -> Vec<String> {
    let mut out = Vec::new();
    let c = info.cfsr;
    if c & 0x01 != 0 {
        out.push("MMFSR.IACCVIOL：取指访问违例".into());
    }
    if c & 0x02 != 0 {
        out.push("MMFSR.DACCVIOL：数据访问违例（常见于栈溢出）".into());
    }
    if c & 0x08 != 0 {
        out.push("MMFSR.MUNSTKERR：异常返回出栈失败".into());
    }
    if c & 0x10 != 0 {
        out.push("MMFSR.MSTKERR：异常入栈失败（栈越界）".into());
    }
    if c & 0x0100 != 0 {
        out.push("BFSR.IBUSERR：取指总线错误".into());
    }
    if c & 0x0200 != 0 {
        out.push(format!("BFSR.PRECISERR：精确总线错误，BFAR=0x{:08X}", info.bfar));
    }
    if c & 0x0400 != 0 {
        out.push("BFSR.IMPRECISERR：非精确总线错误".into());
    }
    if c & 0x1000 != 0 {
        out.push("BFSR.STKERR：入栈总线错误".into());
    }
    if c & 0x2000 != 0 {
        out.push("BFSR.UNSTKERR：出栈总线错误".into());
    }
    if c & 0x0001_0000 != 0 {
        out.push("UFSR.UNDEFINSTR：未定义指令".into());
    }
    if c & 0x0002_0000 != 0 {
        out.push("UFSR.INVSTATE：非法状态切换（Thumb 位未置 1）".into());
    }
    if c & 0x0008_0000 != 0 {
        out.push("UFSR.NOCP：协处理器不可用（FPU 未使能）".into());
    }
    if c & 0x0100_0000 != 0 {
        out.push("UFSR.UNALIGNED：非对齐访问".into());
    }
    if c & 0x0200_0000 != 0 {
        out.push("UFSR.DIVBYZERO：除零".into());
    }
    if info.hfsr & 0x4000_0000 != 0 {
        out.push("HFSR.FORCED：其它异常升级为 HardFault".into());
    }
    if info.hfsr & 0x0000_0002 != 0 {
        out.push("HFSR.VECTTBL：取向量总线错误".into());
    }
    if out.is_empty() {
        out.push("CFSR/HFSR 未置位，请结合 PC 人工判断".into());
    }
    out
}

#[derive(Debug, Clone)]
pub struct PortInfo {
    pub name: String,
    pub description: String,
    pub vid: Option<u16>,
    pub pid: Option<u16>,
}

impl PortInfo {
    pub fn is_target(&self) -> bool {
        self.vid == Some(VID) && self.pid == Some(PID)
    }
    pub fn label(&self) -> String {
        if self.is_target() {
            format!("{}  ★ {}", self.name, self.description)
        } else {
            format!("{}  {}", self.name, self.description)
        }
    }
}

pub fn list_ports() -> Vec<PortInfo> {
    let Ok(ports) = serialport::available_ports() else {
        return Vec::new();
    };
    ports
        .into_iter()
        .map(|p| {
            let (vid, pid, desc) = match p.port_type {
                serialport::SerialPortType::UsbPort(usb) => {
                    let prod = usb.product.unwrap_or_else(|| "USB Serial".into());
                    (Some(usb.vid), Some(usb.pid), prod)
                }
                serialport::SerialPortType::BluetoothPort => (None, None, "Bluetooth".into()),
                serialport::SerialPortType::PciPort => (None, None, "PCI Serial".into()),
                serialport::SerialPortType::Unknown => (None, None, "Serial".into()),
            };
            PortInfo {
                name: p.port_name,
                description: desc,
                vid,
                pid,
            }
        })
        .collect()
}

/// 离线仿真设备：支持动态相位波形、直设档位、RAM 回读、诊断与模拟 320x240 抓屏块。
pub struct SimulatedSerial {
    buf: VecDeque<u8>,
    stream: bool,
    src: u8,
    interval: Duration,
    last: Instant,
    seq: u16,
    phase: f64,
    ram: Vec<u8>,
    slot: usize,
    tick: u32,
}

impl SimulatedSerial {
    const SIM_BASE: u32 = STRUCT_ADDR;
    const SIM_RAM_LO: u32 = 0x2000_0000;
    const SIM_RAM_SPAN: usize = 0x10000;

    pub fn new(frame_interval: Duration) -> Self {
        let mut s = Self {
            buf: VecDeque::new(),
            stream: false,
            src: SRC_RAW,
            interval: frame_interval,
            last: Instant::now() - frame_interval,
            seq: 0,
            phase: 0.0,
            ram: vec![0; Self::SIM_RAM_SPAN],
            slot: 0,
            tick: 0,
        };
        s.auto();
        s
    }

    fn auto(&mut self) {
        self.field_set(TIMEBASE_OFFSET, 1, 10); // 1mS
        self.field_set(VOLTAGE_OFFSET, 1, 7); // 2V/div
        self.field_set(PROBE_OFFSET, 1, 0); // ×1
        self.field_set(0x24, 2, 128);
        self.field_set(0x2A, 1, 1);
        self.slot = 0;
        self.ram[(SLOT_ADDR - Self::SIM_RAM_LO) as usize] = 2; // main page
        self.field_set(CURSOR_OFFSET, 1, 1);
    }

    fn field_get(&self, off: usize, size: usize) -> u32 {
        let base = (Self::SIM_BASE - Self::SIM_RAM_LO) as usize + off;
        let mut v = 0u32;
        for i in 0..size {
            v |= (self.ram[base + i] as u32) << (8 * i);
        }
        v
    }

    fn field_set(&mut self, off: usize, size: usize, val: u32) {
        let base = (Self::SIM_BASE - Self::SIM_RAM_LO) as usize + off;
        for i in 0..size {
            self.ram[base + i] = ((val >> (8 * i)) & 0xFF) as u8;
        }
    }

    fn make_wave(&mut self, n: usize, cycles: f64) -> Vec<u8> {
        let v_idx = self.field_get(VOLTAGE_OFFSET, 1) as usize;
        let t_idx = self.field_get(TIMEBASE_OFFSET, 1) as usize;
        // Scale simulated amplitude and frequency modestly with gear so user sees feedback!
        let amp = (82.0 * (1.25 - (v_idx as f64) * 0.08).clamp(0.32, 1.08)).min(112.0);
        let freq_mul = (1.6 - (t_idx as f64) * 0.05).clamp(0.35, 1.8);
        let p = self.phase;
        let jitter = (self.tick as f64 * 0.73).sin() * 1.4;
        let mut data = Vec::with_capacity(n);
        for i in 0..n {
            let t = i as f64 / n as f64;
            let w1 = (2.0 * std::f64::consts::PI * (cycles * freq_mul * t) + p).sin();
            let w2 = (2.0 * std::f64::consts::PI * (cycles * freq_mul * 3.0 * t) + p * 1.02).sin();
            let w3 = (2.0 * std::f64::consts::PI * (cycles * 7.0 * t) + p * 2.1).sin();
            // Deterministic subtle ADC noise
            let h = (i as u32).wrapping_mul(1_664_525).wrapping_add(self.tick.wrapping_mul(1_013_904_223));
            let noise = (((h >> 24) as f64) / 255.0 - 0.5) * 3.2;
            let v = 128.0 + amp * (0.86 * w1 + 0.16 * w2) + 4.5 * w3 + noise + jitter;
            data.push(v.round().clamp(0.0, 255.0) as u8);
        }
        data
    }

    fn queue_frame(&mut self, flags: u8, payload: &[u8]) {
        let frame = encode_frame(self.seq, flags, payload);
        self.buf.extend(frame);
        self.seq = self.seq.wrapping_add(1);
    }

    fn queue_sim_image(&mut self) {
        // Render a stylized 320x240 DSO-153 Phosphor UI screenshot split into bands!
        let w = SCR_W as usize;
        let h = SCR_H as usize;
        let mut fb = vec![0u16; w * h];
        let c_bg = to_565(0x0B, 0x0F, 0x14);
        let c_rule = to_565(0x28, 0x34, 0x38);
        let c_grid = to_565(0x18, 0x22, 0x2B);
        let c_green = to_565(0x00, 0xE5, 0xA0);
        let c_dim = to_565(0x78, 0x83, 0x8D);
        let c_white = to_565(0xE8, 0xF0, 0xF2);
        let c_card = to_565(0x16, 0x1F, 0x28);

        fb.fill(c_bg);
        // Divider lines matching hook.c layout
        for x in 0..w {
            fb[20 * w + x] = c_rule;
            fb[220 * w + x] = c_rule;
        }
        for y in 21..220 {
            fb[y * w + 112] = c_rule;
        }
        for x in 140..306 {
            fb[118 * w + x] = c_rule;
            fb[174 * w + x] = c_rule;
        }
        // Top status blocks
        for y in 4..16 {
            for x in 8..58 {
                fb[y * w + x] = c_green;
            }
            for x in 68..116 {
                fb[y * w + x] = c_card;
            }
            for x in 262..310 {
                fb[y * w + x] = c_card;
            }
        }
        // Waveform grid inside right/main panel
        for gx in (12..308).step_by(24) {
            for y in (28..212).step_by(4) {
                fb[y * w + gx] = c_grid;
            }
        }
        for gy in (28..212).step_by(24) {
            for x in (12..308).step_by(4) {
                fb[gy * w + x] = c_grid;
            }
        }
        // Sine trace
        let mut prev_y = 120usize;
        for x in 12..308 {
            let t = (x - 12) as f64 / 296.0;
            let sy = (120.0 - 58.0 * (2.0 * std::f64::consts::PI * 3.5 * t + self.phase).sin())
                .round()
                .clamp(30.0, 208.0) as usize;
            let (y0, y1) = (prev_y.min(sy), prev_y.max(sy));
            for y in y0..=y1 {
                fb[y * w + x] = c_green;
                if y + 1 < h {
                    fb[(y + 1) * w + x] = c_green;
                }
            }
            prev_y = sy;
        }
        // Bottom flat cards
        for i in 0..5 {
            let x0 = 6 + i * 62;
            let fill = if i == 0 { c_green } else { c_card };
            let bar = if i == 0 { c_bg } else { c_white };
            for y in 223..238 {
                for x in x0..(x0 + 56).min(w) {
                    fb[y * w + x] = fill;
                }
            }
            for y in 229..232 {
                for x in (x0 + 10)..(x0 + 44).min(w) {
                    fb[y * w + x] = bar;
                }
            }
        }
        // Right side subtle indicator dots
        for y in 36..106 {
            if (y - 36) % 18 < 6 {
                for x in 18..98 {
                    fb[y * w + x] = if y < 50 { c_white } else { c_dim };
                }
            }
        }
        // Split into horizontal bands <= 4096 bytes payload (max h=6 rows for 320px wide)
        let band_h = 6usize;
        let mut y = 0usize;
        while y < h {
            let bh = band_h.min(h - y);
            let mut payload = Vec::with_capacity(BAND_DESC_LEN + w * bh * 2);
            payload.extend_from_slice(&0u16.to_le_bytes());
            payload.extend_from_slice(&(y as u16).to_le_bytes());
            payload.extend_from_slice(&SCR_W.to_le_bytes());
            payload.extend_from_slice(&(bh as u16).to_le_bytes());
            for row in y..(y + bh) {
                for col in 0..w {
                    payload.extend_from_slice(&fb[row * w + col].to_le_bytes());
                }
            }
            self.queue_frame(FLAG_IMG, &payload);
            y += bh;
        }
    }

    pub fn write(&mut self, data: &[u8]) {
        let mut i = 0;
        while i < data.len() {
            match data[i] {
                CMD_KEY if i + 1 < data.len() => {
                    self.key(data[i + 1]);
                    i += 2;
                }
                CMD_SET_PARAM if i + 2 < data.len() => {
                    let (role, target) = (data[i + 1], data[i + 2] as usize);
                    if role == PARAM_TIMEBASE && target <= TIMEBASE_MAX {
                        self.field_set(TIMEBASE_OFFSET, 1, target as u32);
                    } else if role == PARAM_VOLTAGE && target <= VOLTAGE_MAX {
                        self.field_set(VOLTAGE_OFFSET, 1, target as u32);
                    } else if role == PARAM_PROBE && target <= PROBE_MAX {
                        self.field_set(PROBE_OFFSET, 1, target as u32);
                    }
                    i += 3;
                }
                CMD_WRITE_RAM if i + 5 < data.len() => {
                    let n = data[i + 5] as usize;
                    if n > 0 && i + 6 + n <= data.len() {
                        let addr = u32::from_le_bytes(data[i + 1..i + 5].try_into().unwrap());
                        let end = addr.saturating_add(n as u32);
                        if addr >= Self::SIM_RAM_LO && end <= Self::SIM_RAM_LO + Self::SIM_RAM_SPAN as u32 {
                            let off = (addr - Self::SIM_RAM_LO) as usize;
                            self.ram[off..off + n].copy_from_slice(&data[i + 6..i + 6 + n]);
                        }
                    }
                    i += 6 + n;
                }
                CMD_APPLY if i + 1 < data.len() => {
                    i += 2;
                }
                CMD_SRC if i + 1 < data.len() => {
                    self.stream = false;
                    self.src = data[i + 1];
                    i += 2;
                }
                CMD_RAMREAD if i + 5 < data.len() => {
                    let addr = u32::from_le_bytes(data[i + 1..i + 5].try_into().unwrap());
                    let n = if data[i + 5] == 0 {
                        256
                    } else {
                        data[i + 5] as usize
                    };
                    if addr >= Self::SIM_RAM_LO
                        && addr.saturating_add(n as u32) <= Self::SIM_RAM_LO + Self::SIM_RAM_SPAN as u32
                    {
                        let off = (addr - Self::SIM_RAM_LO) as usize;
                        let snap = self.ram[off..off + n].to_vec();
                        self.queue_frame(0, &snap);
                    }
                    i += 6;
                }
                CMD_SINGLE => {
                    match self.src {
                        SRC_IMAGE => self.queue_sim_image(),
                        SRC_SCREEN => {
                            let w = self.make_wave(SCREEN_SAMPLES, 4.0);
                            self.queue_frame(FLAG_SCREEN, &w);
                        }
                        _ => {
                            let w = self.make_wave(FRAME_SAMPLES, 5.0);
                            self.queue_frame(FLAG_LIVE | FLAG_CHK_ADV, &w);
                        }
                    }
                    i += 1;
                }
                CMD_SCREEN => {
                    let w = self.make_wave(SCREEN_SAMPLES, 4.0);
                    self.queue_frame(FLAG_SCREEN, &w);
                    i += 1;
                }
                CMD_SETTINGS => {
                    let off = (Self::SIM_BASE - Self::SIM_RAM_LO) as usize;
                    let snap = self.ram[off..off + 64].to_vec();
                    self.queue_frame(FLAG_SETTINGS, &snap);
                    i += 1;
                }
                CMD_DIAG => {
                    let mut p = Vec::with_capacity(20);
                    p.extend_from_slice(b"STK1");
                    p.extend_from_slice(&0x2000_AE20u32.to_le_bytes()); // min_sp
                    p.extend_from_slice(&1888u16.to_le_bytes()); // peak
                    p.push(1); // painted
                    p.push(0); // tx_errors
                    p.extend_from_slice(&0x2000_A580u32.to_le_bytes()); // stack_base
                    p.extend_from_slice(&0x2000_B580u32.to_le_bytes()); // stack_top
                    self.queue_frame(0, &p);
                    i += 1;
                }
                CMD_FAULT => {
                    // Clean zeroed fault record (no HardFault recorded in sim)
                    let p = vec![0u8; 56];
                    self.queue_frame(0, &p);
                    i += 1;
                }
                CMD_STREAM => {
                    self.stream = true;
                    self.last = Instant::now() - self.interval;
                    i += 1;
                }
                CMD_STOP => {
                    self.stream = false;
                    i += 1;
                }
                _ => {
                    i += 1;
                }
            }
        }
    }

    fn key(&mut self, code: u8) {
        let slots: [(usize, u32, u32, usize); 4] = [
            (VOLTAGE_OFFSET, VOLTAGE_MAX as u32, 1, 1),
            (PROBE_OFFSET, PROBE_MAX as u32, 1, 1),
            (TIMEBASE_OFFSET, TIMEBASE_MAX as u32, 1, 1),
            (0x24, 232, 8, 2),
        ];
        match code {
            3 | 7 => {
                let (off, max, step, size) = slots[self.slot];
                let v = (self.field_get(off, size) + step).min(max);
                self.field_set(off, size, v);
            }
            4 | 9 => {
                let (off, _, step, size) = slots[self.slot];
                let v = self.field_get(off, size).saturating_sub(step);
                self.field_set(off, size, v);
            }
            5 => {
                self.slot = (self.slot + 1) % slots.len();
                self.field_set(CURSOR_OFFSET, 1, (self.slot + 1) as u32);
            }
            6 => self.auto(),
            _ => {}
        }
    }

    pub fn read(&mut self, max_len: usize) -> Vec<u8> {
        if self.stream && self.last.elapsed() >= self.interval {
            self.last = Instant::now();
            self.phase += 0.22;
            self.tick = self.tick.wrapping_add(1);
            match self.src {
                SRC_IMAGE => self.queue_sim_image(),
                SRC_SCREEN => {
                    let w = self.make_wave(SCREEN_SAMPLES, 4.0);
                    self.queue_frame(FLAG_SCREEN, &w);
                }
                _ => {
                    let w = self.make_wave(FRAME_SAMPLES, 5.0);
                    self.queue_frame(FLAG_LIVE | FLAG_CHK_ADV, &w);
                }
            }
        }
        // Advance phase subtly even on CMD_SCREEN / CMD_SINGLE polls
        if self.buf.is_empty() {
            return Vec::new();
        }
        let n = max_len.min(self.buf.len());
        self.buf.drain(..n).collect()
    }

    pub fn step_phase(&mut self) {
        self.phase += 0.16;
        self.tick = self.tick.wrapping_add(1);
    }
}

fn to_565(r: u8, g: u8, b: u8) -> u16 {
    (((r as u16) >> 3) << 11) | (((g as u16) >> 2) << 5) | ((b as u16) >> 3)
}
