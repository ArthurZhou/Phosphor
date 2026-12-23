#include "ui.h"

extern volatile uint32_t img_state;
extern volatile uint8_t img_capture_gen;
void phosphor_boot_init(void);
void img_capture_begin(void);
void img_capture_page_done(void);
void lcd_blit_row_strip(int x, int y, int w, int h, const uint16_t *row_px);

#define REG32(a) (*(volatile uint32_t *)(a))
#define SYST_CSR REG32(0xE000E010u)
#define SYST_RVR REG32(0xE000E014u)
#define SYST_CVR REG32(0xE000E018u)
#define SCB_SHPR3 REG32(0xE000ED20u)
#define KEY_QUEUE 0x2000A53Eu
#define UI_EVENT_Q 0x2000A528u

#define MODAL_NONE          0u
#define MODAL_ENABLE_OUTPUT 1u
#define MODAL_STOP_EXIT     2u
#define MODAL_RESET         3u
#define MODAL_CALIB         4u

uint32_t ui_now_ms;
uint8_t *ui_wave_cache;
static uint8_t ui_wave_buf[301];
static uint8_t ui_dirty_bits[30];
static uint8_t ui_busy;
static uint8_t ui_started;
static uint8_t ui_last_page;
static uint8_t ui_warn;
static volatile uint8_t ui_warn_latch;
static uint8_t ui_warn_on;
static uint8_t ui_warn_prev_pct;
static uint8_t ui_modal;
static uint8_t ui_modal_yes;
static uint16_t ui_modal_t0;
static uint8_t ui_modal_anim;
static uint8_t ui_trans_fwd;
static uint8_t ui_trans_revealed;
static uint8_t ui_img_gen;
static uint8_t ui_img_seen;
static uint32_t ui_next_frame;
static const char *ui_toast_str;
static uint16_t ui_toast_t0;
static uint16_t ui_toast_dur;
static const ui_page_t *ui_cur_page;
static const ui_page_t *ui_trans_old;
static ui_anim_t ui_trans;
static ui_anim_t ui_warn_a;

static const ui_page_t *const ui_pages[9] = {
    &ui_page_menu, 0, &ui_page_scope, &ui_page_siggen,
    &ui_page_settings, 0, 0, 0, &ui_page_about
};

void ui_dirty_rows(int y0, int y1)
{
    if (y0 < 0) y0 = 0;
    if (y1 >= SCR_H) y1 = SCR_H - 1;
    for (int y = y0; y <= y1; y++)
        ui_dirty_bits[y >> 3] |= (uint8_t)(1u << (y & 7));
}

void ui_dirty_all(void)
{
    for (int i = 0; i < 30; i++) ui_dirty_bits[i] = 0xFFu;
}

static int dirty_any(void)
{
    for (int i = 0; i < 30; i++)
        if (ui_dirty_bits[i]) return 1;
    return 0;
}

static int page_depth(uint8_t p)
{
    if (p == PAGE_MENU) return 0;
    if (p == PAGE_ABOUT) return 2;
    return 1;
}

static void ui_switch_page(uint8_t page)
{
    const ui_page_t *np;
    const ui_page_t *old;
    uint8_t old_page;

    if (page >= 9u || ui_pages[page] == 0)
        page = PAGE_MENU;
    np = ui_pages[page];
    old = ui_cur_page;
    old_page = ui_last_page;
    if (old == np && page == ui_last_page)
        return;
    ui_last_page = page;
    ui_cur_page = np;
    if (np->enter) np->enter();
    {
        if (old && old != np && !ui_warn_on) {
            ui_trans_old = old;
            ui_trans_fwd = (uint8_t)(page_depth(page) >= page_depth(old_page));
            ui_trans_revealed = 0u;
            ui_anim_set(&ui_trans, 0);
            ui_anim_start(&ui_trans, 256,
                          ui_trans_fwd ? UI_EASE_OUT : UI_EASE_INOUT, 150);
        } else {
            ui_trans_old = 0;
            ui_dirty_all();
        }
    }
}

void ui_nav(uint8_t page)
{
    UI_PAGE_VAR = page;
    ui_switch_page(page);
}

void ui_toast(const char *s, int ms)
{
    ui_toast_str = s;
    ui_toast_t0 = (uint16_t)ui_now_ms;
    ui_toast_dur = (uint16_t)(ms > 0 ? ms : 1200);
    ui_dirty_rows(183, 200);
}

static int toast_active(void)
{
    if (!ui_toast_str) return 0;
    return (uint16_t)((uint16_t)ui_now_ms - ui_toast_t0) < ui_toast_dur;
}

void ui_modal_open(uint8_t type)
{
    ui_modal = type;
    ui_modal_yes = 0u;
    ui_modal_t0 = (uint16_t)ui_now_ms;
    ui_modal_anim = 1u;
    ui_dirty_rows(68, 180);
}

void ui_modal_close(void)
{
    if (!ui_modal) return;
    ui_modal = MODAL_NONE;
    ui_modal_anim = 0u;
    ui_dirty_rows(68, 180);
}

int ui_modal_active(void) { return ui_modal != MODAL_NONE; }

static void modal_action(uint8_t type)
{
    if (type == MODAL_ENABLE_OUTPUT) ui_siggen_confirm_enable();
    else if (type == MODAL_STOP_EXIT) ui_siggen_confirm_stop_exit();
    else if (type == MODAL_RESET) ui_settings_confirm_reset();
    else if (type == MODAL_CALIB) ui_scope_confirm_calibrate();
}

static void modal_key(uint8_t key)
{
    if (key == KEY_LEFT || key == KEY_RIGHT) {
        ui_modal_yes = (key == KEY_RIGHT) ? 1u : 0u;
        ui_dirty_rows(68, 180);
    } else if (key == KEY_OK) {
        if (ui_modal_yes) {
            uint8_t t = ui_modal;
            ui_modal = MODAL_NONE;
            ui_modal_anim = 0u;
            ui_dirty_rows(68, 180);
            modal_action(t);
        } else {
            ui_modal_close();
        }
    } else if (key == KEY_BACK) {
        ui_modal_close();
    }
}

static void append_str(char *dst, const char *s)
{
    while (*s) *dst++ = *s++;
    *dst = '\0';
}

static void modal_row(uint16_t *row, int y)
{
    static const char *const TITLE[5] = {
        0, "ENABLE OUTPUT?", "STOP AND EXIT?", "RESTORE DEFAULTS?", "CALIBRATION"
    };
    static const char *const BTN[5] = { 0, "ENABLE", "STOP", "RESET", "CALIBRATE" };
    uint8_t t = ui_modal;
    if (t == 0u || t > 4u) return;
    int q = ui_progress(ui_modal_t0, 0, 150);
    q = ui_ease_q8(q, UI_EASE_OUT);
    int off = ((256 - q) * 8) >> 8;
    int top = 68 + off;
    if (y < top || y >= top + 104) return;

    gfx_row_rect(row, y, 32, top, 256, 104, C_CARD, C_AMBER);
    if (y == top + 1) gfx_row_fill(row, 34, 252, C_AMBER);
    gfx_row_text(row, y, 48, top + 16, TITLE[t], C_AMBER);

    if (t == MODAL_ENABLE_OUTPUT) {
        char fbuf[16], abuf[8], line[40];
        char *p = line;
        ui_fmt_freq_brief(fbuf, *(volatile uint32_t *)(CFG_BASE + CFG_SG_FREQ));
        ui_fmt_amp(abuf, CFG_BASE[CFG_SG_AMP]);
        append_str(p, ui_wave_str(CFG_BASE[CFG_SG_WAVE]));
        p = line;
        while (*p) p++;
        *p++ = ' '; append_str(p, fbuf);
        p = line; while (*p) p++;
        *p++ = ' '; append_str(p, abuf);
        gfx_row_text(row, y, 48, top + 34, line, C_TEXT);
        gfx_row_text(row, y, 48, top + 50, "CANCEL TO KEEP OFF", C_DIM);
    } else if (t == MODAL_STOP_EXIT) {
        gfx_row_text(row, y, 48, top + 34, "OUTPUT IS ON", C_TEXT);
        gfx_row_text(row, y, 48, top + 50, "TURN OFF AND LEAVE?", C_DIM);
    } else if (t == MODAL_RESET) {
        gfx_row_text(row, y, 48, top + 34, "SETTINGS WILL BE RESTORED", C_TEXT);
        gfx_row_text(row, y, 48, top + 50, "CALIBRATION IS KEPT", C_DIM);
    } else {
        gfx_row_text(row, y, 48, top + 34, "CHECK MANUAL", C_TEXT);
        gfx_row_text(row, y, 48, top + 50, "PREPARE PROBE INPUT", C_DIM);
    }

    int selx = ui_modal_yes ? 185 : 64;
    if (y >= top + 75 && y <= top + 78)
        gfx_row_fill(row, selx - 8, 4, C_GREEN);
    gfx_row_text(row, y, 64, top + 73, "CANCEL", ui_modal_yes ? C_DIM : C_GREEN);
    gfx_row_text(row, y, 185, top + 73, BTN[t], ui_modal_yes ? C_GREEN : C_DIM);
}

static void toast_row(uint16_t *row, int y)
{
    int w = gfx_text_w(ui_toast_str) + 12;
    int x = (SCR_W - w) >> 1;
    gfx_row_rect(row, y, x, 183, w, 18, C_CARD, C_AMBER);
    gfx_row_text(row, y, x + 6, 188, ui_toast_str, C_TEXT);
}

static void warn_row(uint16_t *row, int y)
{
    uint8_t pct = CFG_BASE[CFG_BAT_PCT];
    char sp[8];
    if (pct > 100u) pct = 100u;
    ui_fmt_pct(sp, pct);

    int p = ui_anim_px(&ui_warn_a);
    if (p < 0) p = 0;
    if (p > 256) p = 256;
    int off = ((256 - p) * 160) >> 8;
    int top = 46 + off;
    int h = 158;
    if (y < top || y >= top + h) return;

    gfx_row_rect(row, y, 26, top, 268, h, C_WARN_BG, C_AMBER);
    if (y == top + 1) gfx_row_fill(row, 28, 264, C_AMBER);
    gfx_row_text2x(row, y, 94, top + 24, "LOW BATTERY", C_AMBER);
    gfx_row_text(row, y, 106, top + 56, "SHUTTING DOWN SOON", C_TEXT);

    int bx = 62, bw = 196, by = top + 78, bh = 18;
    gfx_row_rect(row, y, bx, by, bw, bh, C_BG, C_AMBER);
    if (y > by && y < by + bh - 1) {
        int fill = (int)(((uint32_t)pct * (uint32_t)(bw - 4)) / 100u);
        if (fill > 0) gfx_row_fill(row, bx + 2, fill, C_AMBER);
    }
    int tw = gfx_text_w(sp);
    gfx_row_text(row, y, (SCR_W - tw) >> 1, top + 106, sp, C_TEXT);
    gfx_row_text(row, y, 109, top + 128, "CONNECT USB POWER", C_DIM);
}

static void transition_row(uint16_t *row, int y)
{
    int revealed = (int)ui_trans_revealed;
    if (revealed > SCR_H) revealed = SCR_H;
    int is_new = ui_trans_fwd ? (y < revealed) : (y >= SCR_H - revealed);
    if (is_new) {
        if (ui_cur_page) ui_cur_page->render_row(row, y);
        else gfx_row_clear(row, C_BG);
    } else {
        if (ui_trans_old) ui_trans_old->render_row(row, y);
        else gfx_row_clear(row, C_BG);
    }
    if (revealed > 0 && revealed < SCR_H) {
        int boundary = ui_trans_fwd ? (revealed - 1) : (SCR_H - revealed);
        if (y == boundary) gfx_row_fill(row, 0, SCR_W, C_GREEN_MID);
    }
}

static void ui_frame(void)
{
    uint8_t raw_page = UI_PAGE_VAR;
    uint8_t page = raw_page & 0x7Fu;
    uint8_t capture = 0;

    if (ui_warn_latch) {
        ui_warn = 1u;
        ui_warn_latch = 0u;
    }
    if ((raw_page & 0x80u) != 0u)
        ui_warn = 1u;
    if (ui_warn && (CFG_BASE[CFG_BAT_PCT] >= 6u || ui_charging())) {
        ui_warn = 0u;
        if (raw_page & 0x80u) {
            UI_PAGE_VAR = page;
            raw_page = page;
        }
    }

    if (page < 9u && ui_pages[page] != 0 &&
        (page != ui_last_page || ui_cur_page == 0)) {
        ui_switch_page(page);
    } else if (page >= 9u || ui_pages[page] == 0) {
        if (page != PAGE_MENU) { UI_PAGE_VAR = PAGE_MENU; ui_switch_page(PAGE_MENU); }
    }

    if (img_state != 0u && (ui_img_seen == 0u || ui_img_gen != img_capture_gen)) {
        ui_img_seen = 1u;
        ui_img_gen = img_capture_gen;
        img_capture_begin();
        capture = 1u;
    } else if (img_state == 0u) {
        ui_img_seen = 0u;
    }

    if (ui_warn && !ui_warn_on) {
        ui_warn_on = 1u;
        ui_trans_old = 0;
        ui_modal = MODAL_NONE;
        ui_modal_anim = 0u;
        if (ui_cur_page && ui_cur_page->abort) ui_cur_page->abort();
        ui_warn_prev_pct = 0xFFu;
        ui_anim_set(&ui_warn_a, 0);
        ui_anim_start(&ui_warn_a, 256, UI_EASE_OUT, 150);
        ui_dirty_rows(28, 239);
    } else if (!ui_warn && ui_warn_on) {
        ui_warn_on = 0u;
        ui_dirty_rows(28, 239);
    }

    ui_wave_cache = ui_wave_buf;

    if (capture) {
        ui_dirty_all();
        if (ui_cur_page == &ui_page_scope || ui_trans_old == &ui_page_scope)
            ui_scope_prepare_cache();
    } else {
        if (ui_warn_on) {
            if (ui_anim_step(&ui_warn_a))
                ui_dirty_rows(28, 239);
            if (CFG_BASE[CFG_BAT_PCT] != ui_warn_prev_pct) {
                ui_warn_prev_pct = CFG_BASE[CFG_BAT_PCT];
                ui_dirty_rows(28, 239);
            }
        } else if (ui_trans_old) {
            int old_rev = ui_trans_revealed;
            ui_anim_step(&ui_trans);
            int p = ui_anim_px(&ui_trans);
            if (p < 0) p = 0;
            if (p > 256) p = 256;
            int rev = (p * SCR_H) >> 8;
            if (rev > SCR_H) rev = SCR_H;
            if (rev > old_rev + 80) rev = old_rev + 80;
            if (rev != old_rev) {
                int lo, hi;
                if (ui_trans_fwd) { lo = old_rev; hi = rev - 1; }
                else { lo = SCR_H - rev; hi = SCR_H - old_rev - 1; }
                if (lo <= hi) ui_dirty_rows(lo, hi);
                if (old_rev > 0 && old_rev < SCR_H) {
                    int ob = ui_trans_fwd ? (old_rev - 1) : (SCR_H - old_rev);
                    ui_dirty_rows(ob, ob);
                }
                ui_trans_revealed = (uint8_t)rev;
            }
            if (!ui_anim_busy(&ui_trans) && ui_trans_revealed >= SCR_H)
                ui_trans_old = 0;
        } else if (ui_cur_page && ui_cur_page->tick) {
            ui_cur_page->tick();
        }
        if (ui_toast_str && !toast_active()) {
            ui_toast_str = 0;
            ui_dirty_rows(183, 200);
        }
        if (ui_modal && ui_modal_anim) {
            int dur = ui_anim_dur_ms(150);
            ui_dirty_rows(68, 180);
            if ((uint16_t)((uint16_t)ui_now_ms - ui_modal_t0) >= (uint16_t)dur)
                ui_modal_anim = 0u;
        }
    }

    if (!dirty_any()) {
        if (img_state != 0u && ui_img_seen != 0u) img_capture_page_done();
        return;
    }

    {
        uint16_t row[SCR_W];
        for (int y = 0; y < SCR_H; y++) {
            if (!(ui_dirty_bits[y >> 3] & (1u << (y & 7)))) continue;
            ui_dirty_bits[y >> 3] &= (uint8_t)~(1u << (y & 7));
            if (ui_trans_old) {
                transition_row(row, y);
            } else {
                if (ui_cur_page) ui_cur_page->render_row(row, y);
                else gfx_row_clear(row, C_BG);
            }
            if (ui_warn_on) {
                warn_row(row, y);
            } else {
                if (ui_modal && y >= 68 && y < 181) modal_row(row, y);
                if (toast_active() && y >= 183 && y < 201) toast_row(row, y);
            }
            lcd_blit_row_strip(0, y, SCR_W, 1, row);
        }
    }

    if (img_state != 0u && ui_img_seen != 0u)
        img_capture_page_done();
}

__attribute__((used, section(".text.ui_isr")))
void ui_systick_isr(void)
{
    ui_now_ms++;
    if (ui_busy) return;
    if ((int32_t)(ui_now_ms - ui_next_frame) >= 0) {
        ui_next_frame = ui_now_ms + 16u;
        ui_frame();
    }
}

static void ui_systick_start(void)
{
    SYST_CVR = 0u;
    SYST_RVR = 37500u - 1u;
    SCB_SHPR3 = (SCB_SHPR3 & 0x00FFFFFFu) | 0xF0000000u;
    SYST_CSR = 3u;
    ui_now_ms = 0u;
    ui_next_frame = 0u;
}

static void ui_dispatch_key(uint8_t key)
{
    if (key == KEY_OFF) {
        ui_power_off();
        return;
    }
    if (key == 10u) return;
    CFG_BASE[CFG_IDLE_TIMER] = 0u;
    CFG_BASE[CFG_IDLE_TIMER + 1] = 0u;
    if (ui_warn_on) return;
    if (CFG_BASE[11] != 0u || CFG_BASE[12] != 0u) return;
    if (ui_modal) {
        modal_key(key);
        return;
    }
    if (ui_cur_page && ui_cur_page->event)
        ui_cur_page->event(key);
}

__attribute__((used, section(".text.ui_input")))
void ui_input_task(void)
{
    uint8_t (*pop)(void *) = (uint8_t (*)(void *))(0x080188A4u | 1u);
    for (int i = 0; i < 40; i++) {
        uint8_t key = pop((void *)(uintptr_t)KEY_QUEUE);
        if (key == 0xFFu) break;
        if (key == KEY_OFF) {
            ui_power_off();
            return;
        }
        ui_busy = 1u;
        ui_dispatch_key(key);
        ui_busy = 0u;
    }
}

__attribute__((used, section(".text.ui_task")))
void ui_menu_task(void)
{
    uint8_t (*pop)(void *) = (uint8_t (*)(void *))(0x080188A4u | 1u);

    phosphor_boot_init();
    if (!ui_started) {
        int sp = CFG_BASE[CFG_SPEED];
        if ((sp & 0xF0) == SPEED_TAG) sp &= 0x0F;
        else sp = 4;
        if (sp < 1 || sp > 8) sp = 4;
        CFG_BASE[CFG_SPEED] = (uint8_t)(SPEED_TAG | sp);
        CFG_BASE[CFG_MEAS_EN] = 1u;      /* 启用原厂 12 项自动测量 */
        ui_anim_set_speed(sp);
        if (ui_sg_output_state() != 0)
            ui_apply_sg_output(0);
        {
            uint8_t boot = CFG_BASE[CFG_BOOT_START];
            if (boot == 1u) UI_PAGE_VAR = PAGE_SCOPE;
            else if (boot == 2u) UI_PAGE_VAR = PAGE_SIGGEN;
            else UI_PAGE_VAR = PAGE_MENU;
        }
        ui_started = 1u;
        ui_dirty_all();
    }
    if ((SYST_CSR & 1u) == 0u || SYST_RVR != 37500u - 1u)
        ui_systick_start();
    for (int i = 0; i < 40; i++) {
        uint8_t ev = pop((void *)(uintptr_t)UI_EVENT_Q);
        if (ev == 0xFFu) break;
        if (ev == 12u) ui_warn_latch = 1u;
    }
}

#ifdef UI_HOST_TEST
void ui_host_frame(void) { ui_frame(); }
void ui_host_key(uint8_t key)
{
    ui_busy = 1u;
    ui_dispatch_key(key);
    ui_busy = 0u;
}
int ui_host_modal(void) { return (int)ui_modal; }
const char *ui_host_toast(void) { return ui_toast_str; }
int ui_host_warn_on(void) { return (int)ui_warn_on; }
void ui_host_reset(void)
{
    for (int i = 0; i < 30; i++) ui_dirty_bits[i] = 0u;
    ui_busy = 0u;
    ui_started = 0u;
    ui_last_page = 0xFFu;
    ui_warn = 0u;
    ui_warn_latch = 0u;
    ui_warn_on = 0u;
    ui_warn_prev_pct = 0xFFu;
    ui_modal = MODAL_NONE;
    ui_modal_yes = 0u;
    ui_trans_old = 0;
    ui_trans_revealed = 0u;
    ui_cur_page = 0;
    ui_toast_str = 0;
    ui_toast_t0 = 0u;
    ui_toast_dur = 0u;
    ui_img_seen = 0u;
    ui_img_gen = 0u;
    ui_next_frame = 0u;
}
#endif
