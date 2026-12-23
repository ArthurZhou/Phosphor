//! 后台串口/仿真传输线程（线程安全命令发送 + Waker 唤醒 UI）。

use std::collections::VecDeque;
use std::io::{Read, Write};
use std::sync::mpsc::{self, Receiver, Sender};
use std::thread::{self, JoinHandle};
use std::time::{Duration, Instant};

use cpui::Waker;

use crate::proto::{self, DiagInfo, FaultInfo, Frame, FrameParser, ImgBand, SimulatedSerial};

pub enum TxCmd {
    WriteRaw(Vec<u8>),
    SetScreenLive(bool),
    ReadSettings(u64),
    ReadDiag,
    ReadFault,
    Close,
}

pub enum RxEvent {
    Wave(Frame, u64),
    ImgBand(ImgBand, u16, u64),
    Settings(Vec<u8>, u64),
    Diag(DiagInfo),
    Fault(Option<FaultInfo>),
    Status(String),
    Disconnected(String),
}

pub struct TransportHandle {
    tx: Sender<TxCmd>,
    join: Option<JoinHandle<()>>,
    pub label: String,
    pub simulated: bool,
}

impl TransportHandle {
    pub fn send(&self, cmd: TxCmd) {
        let _ = self.tx.send(cmd);
    }

    pub fn write_bytes(&self, bytes: Vec<u8>) {
        self.send(TxCmd::WriteRaw(bytes));
    }

    pub fn close(mut self) {
        let _ = self.tx.send(TxCmd::WriteRaw(vec![proto::CMD_STOP]));
        let _ = self.tx.send(TxCmd::Close);
        if let Some(j) = self.join.take() {
            let _ = j.join();
        }
    }
}

enum Link {
    Serial(Box<dyn serialport::SerialPort>),
    Sim(SimulatedSerial),
}

impl Link {
    fn write_all(&mut self, data: &[u8]) -> Result<(), String> {
        match self {
            Link::Serial(p) => {
                p.write_all(data).map_err(|e| e.to_string())?;
                let _ = p.flush();
                Ok(())
            }
            Link::Sim(s) => {
                s.write(data);
                Ok(())
            }
        }
    }

    fn read_chunk(&mut self, buf: &mut [u8]) -> Result<usize, String> {
        match self {
            Link::Serial(p) => match p.read(buf) {
                Ok(n) => Ok(n),
                Err(e) if e.kind() == std::io::ErrorKind::TimedOut => Ok(0),
                Err(e) => Err(e.to_string()),
            },
            Link::Sim(s) => {
                let data = s.read(buf.len());
                let n = data.len();
                buf[..n].copy_from_slice(&data);
                Ok(n)
            }
        }
    }

    fn step_sim_phase(&mut self) {
        if let Link::Sim(s) = self {
            s.step_phase();
        }
    }
}

pub fn connect_simulated(waker: Waker) -> (TransportHandle, Receiver<RxEvent>) {
    let (tx, rx_cmd) = mpsc::channel();
    let (tx_ev, rx_ev) = mpsc::channel();
    let join = thread::spawn(move || {
        let link = Link::Sim(SimulatedSerial::new(Duration::from_millis(33)));
        run_worker(link, rx_cmd, tx_ev, waker);
    });
    (
        TransportHandle {
            tx,
            join: Some(join),
            label: "仿真设备（离线）".into(),
            simulated: true,
        },
        rx_ev,
    )
}

pub fn connect_serial(port_name: String, waker: Waker) -> Result<(TransportHandle, Receiver<RxEvent>), String> {
    let port = serialport::new(&port_name, proto::DEFAULT_BAUD)
        .timeout(Duration::from_millis(35))
        .open()
        .map_err(|e| format!("打开 {port_name} 失败：{e}"))?;
    let _ = port.clear(serialport::ClearBuffer::Input);
    let (tx, rx_cmd) = mpsc::channel();
    let (tx_ev, rx_ev) = mpsc::channel();
    let label = port_name.clone();
    let join = thread::spawn(move || {
        let link = Link::Serial(port);
        run_worker(link, rx_cmd, tx_ev, waker);
    });
    Ok((
        TransportHandle {
            tx,
            join: Some(join),
            label,
            simulated: false,
        },
        rx_ev,
    ))
}

fn run_worker(mut link: Link, rx_cmd: Receiver<TxCmd>, tx_ev: Sender<RxEvent>, waker: Waker) {
    let mut parser = FrameParser::default();
    let mut buf = [0u8; 8192];
    let mut screen_live = false;
    let mut next_screen_req = Instant::now();
    let mut settings_tokens: VecDeque<u64> = VecDeque::new();
    let mut awaiting_diag = false;
    let mut awaiting_fault = false;
    let mut diag_deadline = Instant::now();
    let mut fault_deadline = Instant::now();
    let mut rx_bytes = 0u64;

    loop {
        let mut should_close = false;
        while let Ok(cmd) = rx_cmd.try_recv() {
            match cmd {
                TxCmd::WriteRaw(bytes) => {
                    if let Err(e) = link.write_all(&bytes) {
                        let _ = tx_ev.send(RxEvent::Status(format!("发送失败：{e}")));
                        waker.wake();
                    }
                }
                TxCmd::SetScreenLive(on) => {
                    screen_live = on;
                    next_screen_req = Instant::now();
                }
                TxCmd::ReadSettings(token) => {
                    let mut c = Vec::with_capacity(6);
                    c.push(proto::CMD_RAMREAD);
                    c.extend_from_slice(&proto::STRUCT_ADDR.to_le_bytes());
                    c.push(proto::SETTINGS_WINDOW as u8);
                    if link.write_all(&c).is_ok() {
                        settings_tokens.push_back(token);
                    }
                }
                TxCmd::ReadDiag => {
                    if link.write_all(&[proto::CMD_DIAG]).is_ok() {
                        awaiting_diag = true;
                        diag_deadline = Instant::now() + Duration::from_millis(800);
                    }
                }
                TxCmd::ReadFault => {
                    if link.write_all(&[proto::CMD_FAULT]).is_ok() {
                        awaiting_fault = true;
                        fault_deadline = Instant::now() + Duration::from_millis(800);
                    }
                }
                TxCmd::Close => {
                    should_close = true;
                }
            }
        }
        if should_close {
            break;
        }

        let now = Instant::now();
        if awaiting_diag && now > diag_deadline {
            awaiting_diag = false;
        }
        if awaiting_fault && now > fault_deadline {
            awaiting_fault = false;
        }

        // Independent screen-live polling (recovers cleanly if a frame is dropped!)
        if screen_live && now >= next_screen_req {
            link.step_sim_phase();
            let _ = link.write_all(&[proto::CMD_SCREEN]);
            next_screen_req = now + Duration::from_millis(120);
        }

        match link.read_chunk(&mut buf) {
            Ok(0) => {
                thread::sleep(Duration::from_millis(8));
            }
            Ok(n) => {
                rx_bytes += n as u64;
                let mut woke = false;
                for frame in parser.feed(&buf[..n]) {
                    if frame.is_image() {
                        if let Some(band) = proto::decode_band(&frame.samples) {
                            let _ = tx_ev.send(RxEvent::ImgBand(band, frame.seq, rx_bytes));
                            woke = true;
                        }
                        continue;
                    }
                    if frame.is_settings() {
                        continue;
                    }
                    if awaiting_diag && frame.samples.len() == 20 {
                        awaiting_diag = false;
                        if let Some(d) = proto::decode_diag(&frame.samples) {
                            let _ = tx_ev.send(RxEvent::Diag(d));
                            woke = true;
                        }
                        continue;
                    }
                    if awaiting_fault && frame.samples.len() == 56 {
                        awaiting_fault = false;
                        let _ = tx_ev.send(RxEvent::Fault(proto::decode_fault(&frame.samples)));
                        woke = true;
                        continue;
                    }
                    // 0x08 SRAM 回读：flags=0 且长度 128；按请求顺序配对 token，
                    // 无等待者的陈旧回读直接丢弃，不能落入波形分支。
                    let raw_reply = (frame.flags
                        & (proto::FLAG_LIVE | proto::FLAG_SCREEN | proto::FLAG_IMG | proto::FLAG_SETTINGS))
                        == 0;
                    if raw_reply && frame.samples.len() == proto::SETTINGS_WINDOW {
                        if let Some(tok) = settings_tokens.pop_front() {
                            let _ = tx_ev.send(RxEvent::Settings(frame.samples, tok));
                            woke = true;
                        }
                        continue;
                    }
                    // Route waveform frames (skip stray non-waveform small replies)
                    if frame.samples.len() >= 100 {
                        let _ = tx_ev.send(RxEvent::Wave(frame, rx_bytes));
                        woke = true;
                    }
                }
                if woke {
                    waker.wake();
                }
            }
            Err(e) => {
                let _ = tx_ev.send(RxEvent::Disconnected(format!("读取中断：{e}")));
                waker.wake();
                break;
            }
        }
    }
}
