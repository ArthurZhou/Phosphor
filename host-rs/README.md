# Phosphor Host (Rust + cpui)

基于 Rust 与 [`cpui`](https://crates.io/crates/cpui)（纯 CPU 渲染、低内存、无 GPU 依赖、原生 CJK 支持）重写的 DSO-153 上位机。

## 构建与运行

```bash
cd host-rs
cargo build --release

# 离线仿真演示（无需硬件）
./target/release/phosphor-host --simulate --autostart

# 连接真机（自动识别 2E3C:5740，或用 -p 指定串口）
./target/release/phosphor-host -p /dev/ttyACM0

# 无头离屏截图
./target/release/phosphor-host --snapshot wave.png --view wave   # wave | image | diag
```

## 主要特性

- **示波器波形视图**：16×8 细腻网格、中心刻度十字丝、双层荧光余辉（可开关）、触发预留线（`T`）、右侧 `GND` 参考线、悬停十字光标与实时 `(t, V, code)` 读数、最小/最大包络抽点不丢峰值。
- **实时校准坐标**：校准零点与采样率后自动切换为真实电压/时间坐标轴，并计算 `Vpp`/`Vmax`/`Vmin`/`DC`/`Vrms (AC & 真有效)`/`频率`/`周期`/`占空比`。
- **四模式切换**：屏幕波形（301 点，带丢帧自恢复轮询）、单帧（4096 点）、连续流、RGB565 抓屏预览（含行覆盖进度条与 PNG 保存）。
- **可滚动侧栏三标签页**：`测量` / `帧·会话` / `诊断`（栈水印使用率条 + HardFault 现场解码）。
- **底部控制栏**：时基/垂直/探头直设（`0x0D`）与 `◀`/`▶` 微调、常用按键、可展开完整键区与校准按钮（危险键带确认弹窗）。
- **快捷键**：`Space` 运行/停止、`S` 单帧、`A` AUTO、`P` 荧光余辉开关。
- **兼容旧配置**：复用 `phosphor_gear.json` 校准文件格式。
