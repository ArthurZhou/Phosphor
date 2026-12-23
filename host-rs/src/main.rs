//! Phosphor DSO-153 Rust + cpui 上位机入口。

mod app;
mod gear;
mod proto;
mod transport;

use std::path::PathBuf;

use app::{AcqMode, PhosphorApp, SideTab, phosphor_theme};
use cpui::{Context, Offscreen, Options};

struct Args {
    port: Option<String>,
    simulate: bool,
    autostart: bool,
    snapshot: Option<PathBuf>,
    view: String,
}

fn parse_args() -> Args {
    let mut args = Args {
        port: None,
        simulate: false,
        autostart: false,
        snapshot: None,
        view: "wave".into(),
    };
    let mut it = std::env::args().skip(1);
    while let Some(a) = it.next() {
        match a.as_str() {
            "-p" | "--port" => args.port = it.next(),
            "--simulate" => args.simulate = true,
            "--autostart" => args.autostart = true,
            "--snapshot" => args.snapshot = it.next().map(PathBuf::from),
            "--view" => {
                if let Some(v) = it.next() {
                    args.view = v;
                }
            }
            "-h" | "--help" => {
                println!(
                    "Phosphor 上位机 (Rust + cpui)\n\
                     用法: phosphor-host [选项]\n\
                     \n\
                     选项:\n\
                       -p, --port PORT      指定串口（缺省自动识别 2E3C:5740）\n\
                       --simulate           使用内置仿真设备（离线演示）\n\
                       --autostart          启动后立即开始连续采集\n\
                       --snapshot FILE.png  无头离屏渲染一帧并保存 PNG\n\
                       --view wave|image|diag  快照视图模式"
                );
                std::process::exit(0);
            }
            _ => {}
        }
    }
    args
}

fn save_snapshot(path: &std::path::Path, snap: &cpui::Snapshot) -> Result<(), String> {
    let file = std::fs::File::create(path).map_err(|e| e.to_string())?;
    let mut enc = png::Encoder::new(std::io::BufWriter::new(file), snap.width, snap.height);
    enc.set_color(png::ColorType::Rgba);
    enc.set_depth(png::BitDepth::Eight);
    let mut writer = enc.write_header().map_err(|e| e.to_string())?;
    let mut rgba = Vec::with_capacity(snap.pixels.len() * 4);
    for &px in &snap.pixels {
        let a = ((px >> 24) & 0xFF) as u8;
        let r = ((px >> 16) & 0xFF) as u8;
        let g = ((px >> 8) & 0xFF) as u8;
        let b = (px & 0xFF) as u8;
        rgba.extend_from_slice(&[r, g, b, if a == 0 { 255 } else { a }]);
    }
    writer.write_image_data(&rgba).map_err(|e| e.to_string())
}

fn main() -> Result<(), cpui::Error> {
    let args = parse_args();
    let theme = phosphor_theme();

    if let Some(snap_path) = args.snapshot {
        let mut app = PhosphorApp::new(true, None, false);
        match args.view.as_str() {
            "image" => app.seed_demo_data(AcqMode::Image, SideTab::Session),
            "diag" => app.seed_demo_data(AcqMode::Stream, SideTab::Diag),
            _ => app.seed_demo_data(AcqMode::Stream, SideTab::Measure),
        }
        let mut target = Offscreen::new(1180.0, 720.0, 1.5)?;
        let mut ctx = Context::new(theme);
        // Run 2 frames so canvas sizes settle after initial layout pass
        ctx.frame(&mut target, &mut app);
        ctx.frame(&mut target, &mut app);
        save_snapshot(&snap_path, target.snapshot()).expect("保存快照失败");
        println!("已保存快照: {}", snap_path.display());
        return Ok(());
    }

    let options = Options::new("Phosphor — DSO-153 上位机")
        .size(1180, 720)
        .min_size(940, 580)
        .theme(theme)
        .centered();

    let app = PhosphorApp::new(args.simulate, args.port, args.autostart);
    cpui::run(options, app)
}
