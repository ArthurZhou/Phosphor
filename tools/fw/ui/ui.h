#ifndef PHOS_UI_H
#define PHOS_UI_H

#include <stdint.h>

#ifdef UI_HOST_TEST
extern uint8_t  ui_cfg_host[128];
extern uint8_t  ui_wave_host[301];
extern uint16_t ui_sig_host[301];
extern uint8_t  ui_page_host;
extern uint16_t ui_wave_idx_b_host, ui_wave_idx_a_host;
extern int8_t   ui_saved_pos_host;
#define CFG_BASE        (ui_cfg_host)
#define WAVE_BUF        ((const uint8_t *)ui_wave_host)
#define SIG_WAVE        ((const uint16_t *)ui_sig_host)
#define UI_PAGE_VAR     ui_page_host
#define WAVE_IDX_B      ui_wave_idx_b_host
#define WAVE_IDX_A      ui_wave_idx_a_host
#define SAVED_POS       ui_saved_pos_host
#else
#define CFG_BASE        ((volatile uint8_t *)0x2000001Cu)
#define WAVE_BUF        ((volatile const uint8_t *)0x2000425Eu)
#define SIG_WAVE        ((volatile const uint16_t *)0x20004574u)
#define UI_PAGE_VAR     (*(volatile uint8_t *)0x20004FCCu)
#define WAVE_IDX_B      (*(volatile const uint16_t *)0x20000254u)
#define WAVE_IDX_A      (*(volatile const uint16_t *)0x20000256u)
#define SAVED_POS       (*(volatile const int8_t *)0x2000438Fu)
#endif

#define CFG_CPL         0u
#define CFG_VOLT        1u
#define CFG_VERT_POS    2u
#define CFG_PROBE       3u
#define CFG_TRIG_MODE   4u
#define CFG_TRIG_EDGE   5u
#define CFG_HORIZ_POS   6u
#define CFG_TRIG_LEVEL  8u
#define CFG_RUN         10u
#define CFG_TB          13u
#define CFG_SLOT        14u
#define CFG_MEAS_EN     84u      /* 原厂自动测量开关（CFG+0x54，1=运行） */
#define CFG_SG_EN       88u
#define CFG_SG_WAVE     89u
#define CFG_SG_FREQ     92u
#define CFG_SG_DUTY     96u
#define CFG_SG_AMP      97u
#define CFG_LIST_SEL    100u
#define CFG_SET_CARD    101u
#define CFG_SUB_SEL     102u
#define CFG_BRIGHT      104u
#define CFG_VOL         105u
#define CFG_SPEED       106u     /* 独立动画速度存储（原 theme 字段；0xA1..0xA8 编码） */
#define SPEED_TAG       0xA0u
#define CFG_BOOT_START  107u
#define CFG_AUTO_OFF    108u
#define CFG_LOWBAT_CNT  109u
#define CFG_BAT_PCT     110u
#define CFG_IDLE_TIMER  112u     /* 原厂自动关机空闲计数（u16） */

#define PAGE_MENU       0u
#define PAGE_SCOPE      2u
#define PAGE_SIGGEN     3u
#define PAGE_SETTINGS   4u
#define PAGE_ABOUT      8u

#define KEY_OFF         1u
#define KEY_RUN         2u
#define KEY_UP          3u
#define KEY_DOWN        4u
#define KEY_MODE        5u
#define KEY_AUTO        6u
#define KEY_RIGHT       7u
#define KEY_OK          8u
#define KEY_LEFT        9u
#define KEY_INFO        11u
#define KEY_EDGE        12u
#define KEY_LONG_AUTO   13u
#define KEY_BACK        14u

#define SCR_W           320
#define SCR_H           240
#define TOP_H           24
#define PLOT_Y0         24
#define PLOT_H          184
#define PLOT_X0         10
#define BOT_Y0          208

#define C_BG        0x0041u
#define C_CHROME    0x0883u
#define C_CARD      0x1105u
#define C_CARD_HI   0x1947u
#define C_CARD_ACT  0x0944u
#define C_BORDER    0x1947u
#define C_GRID      0x10A4u
#define C_AXIS      0x21C9u
#define C_TEXT      0xDEFBu
#define C_DIM       0x7C11u
#define C_GREEN     0x07F2u
#define C_GREEN_MID 0x05CAu
#define C_HALO      0x0327u
#define C_BLUE      0x4C7Eu
#define C_AMBER     0xFD24u
#define C_WARN_BG   0x2941u
#define C_ROSE      0xF2E9u
#define C_ROSE_BG   0x2843u

typedef enum {
    UI_EASE_OUT   = 0,
    UI_EASE_BACK  = 1,
    UI_EASE_INOUT = 2,
    UI_EASE_LINEAR = 3
} ui_ease_t;

typedef struct {
    int16_t cur;
    int16_t from;
    int16_t target;
    uint16_t t0;
    uint8_t dur;
    uint8_t kind;
} ui_anim_t;

void ui_anim_set_speed(int level);
int  ui_anim_get_speed(void);
int  ui_anim_dur_ms(int base_ms);
int  ui_ease_q8(int t_q8, uint8_t kind);
void ui_anim_set(ui_anim_t *a, int px);
void ui_anim_start(ui_anim_t *a, int px, uint8_t ease, int base_ms);
int  ui_anim_step(ui_anim_t *a);
int  ui_anim_px(const ui_anim_t *a);
int  ui_anim_busy(const ui_anim_t *a);
int  ui_progress(uint16_t t0, int delay_ms, int base_ms);
int  ui_smooth_to(int16_t *cur, int target, uint8_t shift);

/* ---- gfx ---- */
void gfx_row_clear(uint16_t *row, uint16_t c);
void gfx_row_fill(uint16_t *row, int x, int w, uint16_t c);
void gfx_row_rect(uint16_t *row, int y, int x, int ry, int w, int h,
                  uint16_t bg, uint16_t bd);
void gfx_row_text(uint16_t *row, int y, int x, int y0, const char *s, uint16_t fg);
void gfx_row_text2x(uint16_t *row, int y, int x, int y0, const char *s, uint16_t fg);
void gfx_row_text_center(uint16_t *row, int y, int x, int w, int y0,
                         const char *s, uint16_t fg);
void gfx_row_text_right(uint16_t *row, int y, int xr, int y0,
                        const char *s, uint16_t fg);
int  gfx_text_w(const char *s);
void gfx_row_battery(uint16_t *row, int y, int x, int y0);
void gfx_page_header_row(uint16_t *row, int y, const char *title,
                         const char *badge, uint16_t badge_bg, uint16_t badge_fg);

/* ---- model ---- */
int  ui_read_u8(int off);
int  ui_read_u16(int off);
int  ui_read_s16(int off);
int  ui_read_s8(int off);
void ui_write_u8(int off, uint8_t v);
void ui_write_u16(int off, uint16_t v);
int  ui_clamp(int v, int lo, int hi);
void ui_push_event(uint8_t ev);

void ui_apply_volt(int idx);
void ui_apply_timebase(int idx);
void ui_apply_probe(int idx);
void ui_apply_cpl(int idx);
void ui_apply_vert_pos(int val);
void ui_apply_horiz_pos(int val);
void ui_apply_trig_level(int val);
void ui_apply_trig_mode(int mode);
void ui_apply_trig_edge(int edge);
void ui_apply_brightness(int val);
void ui_apply_volume(int val);
int  ui_apply_sg_output(int on);
int  ui_apply_sg_field(int which, uint32_t val); /* 1 wave, 2 freq, 3 duty, 4 amp */
void ui_run_toggle(void);
void ui_auto_set(void);
void ui_calibrate(void);
void ui_power_off(void);
void ui_save_settings(void);
void ui_reset_defaults(void);
int  ui_sg_output_state(void); /* 0 off, 1 on, 2 unknown */
int  ui_charging(void);

void ui_fmt_u32(char *dst, uint32_t v);
void ui_fmt_pct(char *dst, uint8_t v);
void ui_fmt_freq_brief(char *buf, uint32_t hz);
void ui_fmt_amp(char *buf, uint8_t dv);
void ui_fmt_volt(char *buf, int idx);
void ui_fmt_tb(char *buf, int idx);
void ui_fmt_signed(char *buf, int v);
const char *ui_version_str(void);
const char *ui_boot_str(int v);
const char *ui_autooff_str(int v);
const char *ui_wave_str(int i);
const char *ui_status_str(void);

/* ---- page interface ---- */
typedef struct {
    void (*enter)(void);
    void (*tick)(void);
    void (*render_row)(uint16_t *row, int y);
    void (*event)(uint8_t key);
    void (*abort)(void);
} ui_page_t;

extern const ui_page_t ui_page_menu;
extern const ui_page_t ui_page_scope;
extern const ui_page_t ui_page_siggen;
extern const ui_page_t ui_page_settings;
extern const ui_page_t ui_page_about;

/* ---- core services ---- */
extern uint32_t ui_now_ms;
extern uint8_t *ui_wave_cache;
void ui_dirty_rows(int y0, int y1);
void ui_dirty_all(void);
void ui_nav(uint8_t page);
void ui_toast(const char *s, int ms);
void ui_modal_open(uint8_t type);
void ui_modal_close(void);
int  ui_modal_active(void);

/* page actions used by modal confirmations */
void ui_siggen_confirm_enable(void);
void ui_siggen_confirm_stop_exit(void);
void ui_settings_confirm_reset(void);
void ui_scope_confirm_calibrate(void);
void ui_menu_select_tool(uint8_t idx);
void ui_scope_prepare_cache(void);

#endif
