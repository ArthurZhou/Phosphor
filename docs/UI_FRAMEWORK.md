# Phosphor 新 UI 框架设计

目标：彻底不再依赖原厂 UI 的绘制与按键分派，在 DSO-153 硬件约束内重写一套
**事件驱动 + 行扫描脏矩形渲染 + 固定点可打断缓动动画** 的模块化 UI。

参考 WouoUI 的交互感觉，但不照搬其显存双缓冲实现：

- 所有移动/展开/弹出都是非线性、可打断的平滑过渡；
- 动画目标改变时从当前值继续过渡，不重置时间线；
- 选择框在菜单项之间平滑滑动，进入页面时展开；
- 弹窗独立于页面运行，背景页面可继续重绘。

---

## 1. 硬件与资源边界

| 项目 | 约束 | 设计含义 |
|---|---|---|
| 屏幕 | 320×240 RGB565，ST7789，SPI2 | 无整屏显存，只能按行/脏矩形直写 GRAM |
| SRAM | 可用 48KB，补丁 `.bss` 当前只剩约 376B | 禁止堆、禁止大型动画对象池，状态尽量静态压缩 |
| Flash | 当前补丁区只剩约 1KB | 必须先移除废弃的原厂 UI 钩子与资源释放空间 |
| 主循环 | 原厂主循环约 5Hz（模式任务等待采样占主要时间） | 动画不能挂在原厂主循环上，需要独立帧泵 |
| 显示总线 | 37.5MHz 8-bit 突发（R43 起安全配置） | 一行 320px 约 0.14ms；整屏约 33ms |

### 1.1 Flash 腾挪

新框架前移除/停用：

- `about_logo.c`、`logo_wide.c`、`hook_about.S`（原厂关于页 logo 钩子，原厂关于页已不再绘制）；
- `img_hook.S`、`img.c` 中 `img_send_band()`（原厂 `push_band` 链路）；
- `fast_push_pixels()` / `fast_clear_pixels()` 及对应钩子（仅保留新 UI 需要的 LCD 驱动函数）；
- `patch.py` 中原厂 UI 装饰/主题/字形等不再影响新 UI 的改写（保留 `set_version` 与刷写安全相关项）；
- 旧的单体 `phos_ui.c` 由新 `ui/` 模块替换。

预计释放 5–9KB，足够容纳新框架；若不够，再删除原厂菜单/字体相关的补丁期改写。

### 1.2 RAM 预算

- 新增 `.bss` 目标 ≤ 300B；
- 行缓冲只在栈上临时使用，宽 320px 时为 640B；分块时最多 160px 一档降低栈峰值；
- 动画变量使用 `int16_t`/`int32_t` 定点数，单属性 4–6B；
- 事件队列 8–16 项，每项 4B（`type + arg`）；
- 不保存页面树/控件树，页面与控件描述全部放 Flash 的 `static const`。

---

## 2. 总体架构

```
                SysTick 1ms (tick + frame due)
                          │
                          ▼
                 PendSV (最低优先级帧泵)
                     ui_frame()
                          │
        ┌─────────────────┼─────────────────┐
        ▼                 ▼                 ▼
   ui_events        ui_anim/spring     dirty rows
        │                 │                 │
        └───────▶ ui_app / ui_page ◀───────┘
                          │
                     row compositor
              （页面层 + 覆盖层逐行合成）
                          │
                      ui_gfx 行缓冲
                          │
              fast_lcd lcd_blit_row_strip
                    │                 │
                 ST7789 GRAM      img_send_rect（抓屏）
```

### 2.1 帧泵与调度

原厂采样任务可能长时间阻塞主循环，所以 UI **不依赖主循环频率**：

- SysTick 接管 1ms 时基（原厂未使用 SysTick 中断，当前 `get_ms()` 也只用其计数）；
- SysTick 只做两件事：累计毫秒、到帧时间置起 PendSV；
- PendSV 以最低优先级运行 `ui_frame()`，低于 USB 中断，不阻塞 USB；
- 无动画、无脏行时跳过合成；有动画时按帧间隔（33ms/16ms）推进；
- 输入事件由主循环上下文写入小环形队列，PendSV 消费；队列用单生产者/单消费者原子索引，避免关中断。

渲染在 PendSV 中完成，因此主线程的采样/原厂任务可继续运行；LCD SPI 只由 UI
PendSV 与抓屏逻辑访问，不再存在原厂 UI 争用。

### 2.2 行合成模型（无帧缓冲）

所有绘制统一为“给定裁剪矩形，逐行输出 320px RGB565 行缓冲”：

1. 脏区按**行位图**记录（240bit = 30B）；
2. 对每个脏行 `y`：
   - 清行缓冲为背景色；
   - 调当前页面 `render_row(y, row, clip)` 绘制基础层；
   - 如存在覆盖层（弹窗/菜单选择框/低电量警告），调覆盖层 `render_row` 叠加；
   - 调 `lcd_blit_row_strip(0, y, 320, 1, row)` 一次写整行；
3. 清空脏行位图。

好处：

- 一行一次窗口命令 + 320px 连续突发，效率远高于当前 80×1 小瓦片；
- 抓屏时每行一个图像块，整屏 240 块（当前 960 块），主机拼接和状态更干净；
- 背景页 + 覆盖层可以在同一行缓冲里合成，天然支持弹窗动画；
- 全屏重绘约 33ms，小范围动画（约 20–40 行）约 3–6ms，可跑 30–60fps。

### 2.3 脏行与动画节流

- 静态页面不产生脏行；
- 波形刷新只标定波形区脏行（24..207）；
- 移动选择框/滑条只标定 old ∪ new 的包围盒行；
- 列表滚动重绘整个视口行范围；
- 单帧脏行超过阈值（如 120 行）自动降到 30fps；小脏区维持 60fps。

---

## 3. 动画引擎（WouoUI 风格）

### 3.1 可打断指数缓动

采用 WouoUI 的单阶指数趋近，用定点 Q8 实现，无浮点、无需时间线对象：

```c
typedef struct {
    int16_t cur;      /* Q8 当前值 */
    int16_t target;   /* Q8 目标值 */
    uint8_t speed;    /* 1..5，越大越快；可逐属性配置 */
    uint8_t flags;
} ui_anim_t;

void ui_anim_to(ui_anim_t *a, int16_t target_q4, uint8_t speed);
bool ui_anim_step(ui_anim_t *a, uint8_t shift);
```

每帧：

```
diff = target - cur
if (abs(diff) <= snap_threshold) cur = target;
else cur += diff >> shift;      /* shift 例如 2..5 */
```

特点：

- 目标改变时直接改 `target`，从当前位置自然继续，天然可打断；
- 非线性 ease-out，越接近目标越慢；
- 到目标后立即停止，不再消耗 CPU；
- 不同类别独立权重：列表滚动、选择框位置/尺寸、弹窗位移、进度条、亮度/音量；
- 需要轻微回弹时可在个别属性上用二阶弹簧（少量属性，避免大范围抖动）。

### 3.2 动画对象

不建通用动画链表，使用领域状态：

- `ui_sel`：选中项索引、选择框 `x/y/w/h`、列表视口 `scroll_q8`；
- `ui_popup`：弹窗 `y_q8`、`h_q8`、背景是否压暗；
- `ui_scope`：底栏高亮条位置、触发线/位置标记淡入、状态点呼吸相位；
- `ui_bar`：滑条填充宽度 Q8（亮度/音量/占空比/幅度）。

### 3.3 视觉动效清单

| 场景 | 效果 |
|---|---|
| 主菜单/设置列表 | 选择框位置、宽度（文本长度）、高度平滑变化；进入页面从锚点展开 |
| 列表滚动 | 视口内容用 Q8 偏移连续滚动，选中框同步吸附；到头/尾无突跳 |
| 底栏卡片 | 高亮框在卡片间滑动，上方 2px 指示条同步滑动 |
| 弹窗/低电量警告 | 从下方滑入 + 边框高亮渐入；背景页保持静态或轻压暗 |
| 滑条 | 填充宽度缓动，数值文字同步更新 |
| 页面切换 | 行带式擦入/展开（避免整屏黑闪），保留无闪切换 |
| 示波器 | 波形带按新帧脏行刷新；触发/位置标记移动平滑；状态点呼吸 |

所有颜色固定为新主题，不再保留多语言与主题设置页面。

---

## 4. 模块划分

```
tools/fw/ui/
  ui_types.h        颜色、矩形、事件、页面接口、公共常量
  ui_gfx.c/.h       行画布：像素/矩形/圆角/线/文本/5x7 字库/图标/电池
  ui_anim.c/.h      Q8 缓动、弹簧、插值、脏行标记
  ui_core.c/.h      SysTick/PendSV 帧泵、事件队列、页面栈、图层合成、抓屏联动
  ui_widgets.c/.h   通用列表、选择框、卡片、滑条、选项框、弹窗、电量条
  ui_app.c/.h       应用状态、键盘事件到页面动作、模型/参数桥接
  pages/
    page_scope.c    示波器页（波形、顶栏、底栏、触发/位置标记）
    page_menu.c     主菜单
    page_siggen.c   信号发生器
    page_settings.c 设置（仅保留 Sound/Light、Boot Start、Auto Off、About、Reset）
    page_about.c    关于页
  platform/
    ui_model.c/.h   对原厂设置结构/采集函数的只读读取与受控写入桥接
```

### 4.1 页面接口

```c
typedef struct ui_page {
    uint8_t id;                       /* 对应原 UI 页面号 0/2/3/4/8 */
    void (*enter)(void);
    void (*leave)(void);
    void (*tick)(uint32_t now_ms);    /* 只更新动画/目标，不直接碰 LCD */
    void (*event)(const ui_event_t *ev);
    void (*render_row)(int y, uint16_t *dst, const ui_clip_t *clip);
} ui_page_t;
```

- 页面只描述“这一行怎么画”，不直接调用 LCD；
- 全局覆盖层（弹窗/低电量）由 `ui_core` 在页面之后叠加；
- `event` 只改状态并标脏行，不阻塞输入。

### 4.2 事件模型

统一事件：`UP/DOWN/LEFT/RIGHT/OK/BACK/MODE/RUN/TRIG_EDGE/INFO/LONG_AUTO/OFF`。

- 输入源：替换原厂主循环键任务调用点，自己从按键队列 `0x2000A53E` 取键码；
- 页面把事件解释为选择移动、值增减、进出页面；
- 参数修改通过 `ui_model` 调用原厂已确认的施加函数（如垂直档位 `0x08008754`、
  时基刷新、采集复位），字段仍写原厂设置结构以保持采集/校准/持久化兼容；
- 不再调用原厂按键分派函数和原厂绘制函数。

### 4.3 模型桥接

`ui_model` 保留原厂设置结构 `0x2000001C` 的字段读写，但对 UI 暴露语义化接口：

```c
int  model_get_volt(void);
void model_set_volt(int idx);
int  model_get_timebase(void);
void model_set_timebase(int idx);
int  model_get_probe(void);
void model_set_probe(int idx);
int  model_get_run(void);
void model_toggle_run(void);
int  model_get_trigger_mode(void);
void model_cycle_trigger_mode(void);
int  model_get_trigger_edge(void);
void model_cycle_trigger_edge(void);
int  model_get_vert_pos(void);
void model_adjust_vert_pos(int delta);
int  model_get_horiz_pos(void);
void model_adjust_horiz_pos(int delta);
int  model_get_trig_level(void);
void model_adjust_trig_level(int delta);
/* 信号发生器字段、亮度/音量/开机启动/自动关机等 */
```

这样页面不直接散落硬编码地址，后续需修正字段或换硬件只改 `platform/ui_model.c`。

---

## 5. 页面设计

### 5.1 示波器页

- 顶栏：LOGO、RUN/HOLD 状态徽标、触发模式、边沿、耦合、V/div、时基、电量；
- 主波形区：网格/十字轴/波形/触发与位置标记，全部按脏行合成；
- 底栏 5 卡片：V/DIV、PROBE、TIME、CPL、STATE；前 4 项可选中，高亮框平滑滑动；
- 槽位 5/6/7 控制触发电平、水平位置、垂直位置，波形区显示对应标记：
  - 触发电平：仅右边缘三角+小方块（不画横贯整屏的线）；
  - 水平位置：顶部小三角；
  - 垂直位置：左侧标尺；
- 波形更新由事件触发，只刷波形区脏行；动画中的高亮条/标记只刷其包围盒行。

### 5.2 主菜单 / 设置 / 信号源 / 关于

- 设置只保留：Sound/Light、Boot Start、Auto Off、About、Reset；
- 多语言、主题/颜色设置彻底删除；
- 列表项由静态表描述（标题、控件类型、模型字段、范围、步进），通用列表控件统一渲染和交互；
- 弹窗使用独立覆盖层动画，例如数值调节、出厂确认、低电量警告。

### 5.3 低电量警告

- 由原厂低电量事件（页面位 bit7 / `id12`）触发 `ui_popup_low_battery()`；
- 覆盖层显示电量百分比与关机倒计时提示，背景页面继续保留；
- 电量恢复后自动关闭弹窗并回到原页面。

---

## 6. 输入与页面迁移策略

### Phase 0：清理与骨架

1. 删除废弃原厂 UI 钩子/资源，释放 Flash；
2. 新建 `ui/` 目录、头文件接口、平台适配层；
3. 保留旧 UI 作为回退编译开关，直到新框架通过静态自检与实机验证。

### Phase 1：核心渲染与动画

1. SysTick + PendSV 帧泵；
2. 脏行渲染器 + 行缓冲 + 抓屏接口；
3. Q8 动画库；
4. 先实现 `page_scope`（最有价值、刷新最频繁），验证 30fps 波形更新与平滑底栏；
5. 验证抓屏：整页 240 行块，覆盖完整，单帧自动解除武装。

### Phase 2：其余页面与覆盖层

1. `page_menu` 列表展开/选择框滑动；
2. `page_settings`（5 项）与通用选项/滑条；
3. `page_siggen` 预览与参数卡；
4. `page_about`；
5. 弹窗/低电量警告/页面转场。

### Phase 3：彻底移除原厂 UI 控制路径

1. 替换主循环按键任务 `0x08009500` 为 `ui_input_task`；
2. 替换菜单 UI 任务 `0x0800B544` 为 `ui_core` 调度入口（不再使用 UI 队列与 `draw_block`）；
3. 移除 `draw_block_hook.S` 与所有旧钩子；
4. 停止对原厂 UI 调色板/字库/装饰的补丁步骤；
5. 验证按键注入（`0x06`）、档位直设（`0x0D`）、抓屏（`0x10/0x01`）、诊断命令全部兼容。

---

## 7. 风险与对策

| 风险 | 对策 |
|---|---|
| PendSV 渲染期间 USB 中断抢占导致 SPI 时序错乱 | USB IRQ 只访问 USB 寄存器，不碰 LCD；LCD 只由 UI 帧泵访问 |
| 行缓冲栈占用过大 | 320px 行 640B；必要时拆成 2×160px 行块；编译期检查栈峰值 |
| 动画太快导致 SPI 写不过来 | 脏行预算 + 自适应 30/60fps；大区域动画降帧 |
| 原厂主循环等待采样导致输入延迟 | 输入事件由主循环入队即可；渲染与动画在 PendSV 独立推进 |
| 抓屏与动画并发 | 抓屏武装时帧泵只走“整页渲染”路径，发完单帧后自动解除；抓屏块从 `lcd_blit_row_strip` 同步发出 |
| 原厂按键/采集逻辑耦合 | 先用 `ui_model` 桥接调用已确认的施加函数；逐个页面独立替换，保留回退开关 |
| Flash 不足 | 先完成 Phase 0 清理，再按模块增量编译，链接脚本持续检查片外边界 |

---

## 8. 验收标准

- 页面切换无黑闪、无残留、无原厂 UI 元素；
- 主菜单/设置选择框、滚动、弹窗动画连续无跳变，打断后自然衔接；
- 30fps 持续动画下 USB 采集/按键响应正常，无 HardFault；
- 抓屏单帧 240 行完整覆盖，完成后设备自动退出抓屏态；
- 设置页仅保留 5 项功能，语言与颜色设置不可见且不可选；
- `verify_patch.py` 静态自检全部通过，离线图像流测试通过。


---

## 9. 实现状态（R45）

- 新框架模块已落到 `tools/fw/ui/`，原 `phos_ui.c` 与旧 `draw_block` 路径已移除。
- 主循环原厂菜单/UI 任务已替换为 `ui_menu_task`，SysTick 帧泵已接管渲染。
- 动画速度可在「设置 → Animation」里用上下键调 1..8 档，作用于所有选择框、滑条和转场。
- 抓屏改为整页 240 行直出，单帧结束自动解除武装。

---

## 10. 实现状态（R47）

- 输入任务 `ui_input_task` 已替换原厂按键任务（`0x0801A7B0`），直接消费键队列并按 `UI_DESIGN.md` 的页面/模态状态机分派；原厂菜单任务继续由 `ui_menu_task` 接管并清空旧 UI 队列。
- 示波器：七槽循环焦点、底栏四卡 + 第五卡状态/图内位置读数、触发面板、EDGE/INFO/AUTO/RUN/HOLD/ARM、`RUN TO EDIT`、`MIN/MAX`、HOLD 冻结配置快照与 NEXT RUN 编辑已接入。
- 信号源：左卡/右列焦点、编辑草稿/提交/撤销、频率位权与下划线、输出确认、`STOP OUTPUT FIRST`、`STOP AND EXIT?`、输出失败回读已接入。
- 设置：六项（Animation/Sound/Light/Boot Start/Auto Off/About/Reset），Animation 使用独立 `CFG_SPEED`（`0x6A`）并随确认快照保存；亮度/音量实时预览与撤销、Boot/Auto Off 保存、Reset 二次确认与默认值重建已接入。
- 全局：低电警告覆盖层（保留页面/焦点、取消未提交编辑与危险确认）、Toast、确认框、面板/页面转场、抓屏冻结当前动画位置并输出完整 240 行已接入。
- 持久化：按原厂 Flash 设置快照布局调用 `0x0801A268`，仅在确认/重置时写入；滑动/编辑过程不写 Flash。
- 验证：`tools/test/run.sh` 新增宿主机 UI 状态机与整帧渲染测试（含 ASan/UBSan 可运行路径）；`tools/verify_patch.py` 增加输入任务、UI 调度与 SysTick 向量检查。

---

## 11. 实现状态（R48）

- 页面转场：`ui_core` 用 `ui_trans_revealed` 记录已揭示行数，每帧增量标记最多 80 行；旧页在未覆盖区保留，快速连续切页重启行带而不整屏重绘；抓屏在转场中按当前揭示状态整屏输出 240 行。
- 输入：`ui_dispatch_key` 在 `CFG+0x0B/0x0C` 忙时忽略普通按键；`ui_auto_set`/`ui_calibrate` 直接调用原厂入口（`0x08009570`/`0x0800A538`），由原厂 mode task 状态机推进，UI 仅镜像忙状态并显示 `AUTO SET`/`CALIB`。
- MODE：示波器页按原厂 `0x0800A78C` page2 逻辑循环 `CFG_TRIG_MODE`，不再移动焦点。
- 信号源：`KEY_RUN` 直接切换输出，`sg_toggle_output` 施加并回读；编辑态左右键调整波形/占空比/幅度，频率左右键选位；焦点框直接落位，输出/编辑只标局部脏行。
- 设置：移除焦点/内容/滑条动画；编辑退出（OK/LEFT/BACK）提交并 `ui_save_settings()` 自动保存回左栏；低电中止恢复原值。
- 显示与电源：`ui_charging()` 读取 GPIOB IDT PB9 低有效；充电时页头 `CHRG`、电池满格、低电告警清除；示波器顶栏恢复 PHOS 图标/字标和小电池图标。
- 构建：`set_theme.py --no-labels` 避免覆盖补丁字符串区，`build.sh` 末尾校验 `Half-Wave`/`CHRG`/`OUTPUT ERROR` 字符串完整。
- 验证：R48 构建补丁 42032B（Flash 余量 208B），`.bss` 1880B（余量 436B），静态检查 16 项通过；`tools/test/run.sh` 与 ASan/UBSan 宿主机测试通过。

---

## 12. 实现状态（R1）

- 原厂测量复用：`ui_menu_task` 首次启动与 `ui_reset_defaults` 设置 `CFG_MEAS_EN (0x54)=1`，让原厂 mode task 继续执行 `0x08014B70` 并把 12 项测量浮点写入 `CFG+0x24..0x53`；新 UI 在详情面板直接读取并用硬件 FPU 格式化为原厂单位（Hz/KHz/MHz、nS/uS/mS/S、%、mV/V，两位小数）；`Amp` 取 `Vp-p/2`。
- 详情面板：`ui_page_scope` 在 `INFO_Y0=120..207` 绘制 304×88 面板，两行状态/档位 + 3×4 测量网格；测量浮点签名变化时局部重绘面板；`KEY_INFO` 在触发面板内也可收起面板打开详情。
- 绘图顺序：触发电平、水平位置、零位标记先绘制，波形/余辉后绘制，避免位置标记遮挡波形。
- 档位回读一致性：`phosphor_usb.c` 处理 `0x0D` 时立即把目标值写入 `CFG` 对应字段并置 `g_set_force=1`，主循环 `phosphor_param_poll` 仍负责 `VGAIN_SET` 与 UI 事件；`0x08` 回读若遇到 `tx_active` 则存入 `pending_ram_*`，在当前帧发送完成后补发。
- 上位机：host-rs 的 `ReadSettings(token)`/`Settings(bytes, token)` 使用 epoch 忽略陈旧回读，直设后不立即回读；按键后延迟 380ms 再回读。Python 上位机增加 `_gear_epoch`、待确认目标保护与 `_ram_lock` 串行化，并丢弃无等待者的陈旧 128 字节回读。
- 关于页：`ui_page_about.c` 引入 `logo_wide.c` 双位平面，在卡片顶部居中绘制 168×54 大号 logo（主文色 P+字标、品牌绿点）；`build.sh` 与宿主机测试均已链接该资源。
- 构建：`-Oz -mfloat-abi=hard -mfpu=fpv4-sp-d16`，`ui_model.c` 提供 `__aeabi_memcpy`；静态检查 16 项通过。
