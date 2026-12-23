#include "ui.h"

static uint8_t slot = 1;
static int16_t focus_x;
static uint8_t prev_slot;
static uint8_t first_tick;
static uint16_t prev_head, prev_bot;
static uint32_t prev_wave;
static uint8_t wave_valid;
static uint16_t run_t0;
static uint8_t prev_run;
static int16_t prev_trig_val, prev_x_val, prev_y_val;
static uint8_t prev_wave_valid, prev_hold;
static uint8_t trig_open;
static uint16_t trig_t0;
static uint8_t trig_anim;
static uint8_t trig_field;
static uint8_t draft_mode, draft_edge;
static uint8_t info_open;
static uint8_t auto_busy;

typedef struct {
    uint8_t volt, probe, tb, cpl, mode, edge;
    int16_t trig, xpos;
    int8_t ypos;
} held_t;
static held_t held;
static uint8_t held_valid;

static const char *const MODE_STR[3] = { "NORM", "AUTO", "SGL" };

#define INFO_Y0 120
static const char *const MEAS_LABEL[12] = {
    "Freq:", "Peri:", "Duty+:", "Duty-", "Wid+:", "Wid-",
    "Vmax:", "Vmin:", "Vp-p:", "Amp:", "Vrms:", "Avg:"
};
static const uint8_t MEAS_GRP[12] = { 0, 1, 2, 2, 1, 1, 3, 3, 3, 3, 3, 3 };
static uint32_t prev_meas;

static const char *meas_unit(uint8_t grp, int unit)
{
    if (grp == 0u) return unit == 0 ? "Hz" : (unit == 1 ? "KHz" : "MHz");
    if (grp == 1u) return unit == 0 ? "nS" : (unit == 1 ? "uS" : (unit == 2 ? "mS" : "S"));
    if (grp == 2u) return "%";
    return unit ? "V" : "mV";
}

static float read_meas(int i)
{
    union { uint32_t u; float f; } v;
    v.u = *(volatile uint32_t *)(CFG_BASE + 0x24u + (uint32_t)i * 4u);
    return v.f;
}

static void fmt_meas_f(char *out, float v, uint8_t grp)
{
    char *p = out;
    if (!(v == v)) { *p++ = '-'; *p++ = '-'; *p = '\0'; return; }
    if (v < 0.0f) { *p++ = '-'; v = -v; }
    if (v > 99999999.0f) v = 99999999.0f;
    int unit = 0;
    int maxu = grp == 0u ? 2 : (grp == 1u ? 3 : (grp == 3u ? 1 : 0));
    while (unit < maxu && v >= 1000.0f) { v /= 1000.0f; unit++; }
    uint32_t whole = (uint32_t)v;
    uint32_t frac = (uint32_t)((v - (float)whole) * 100.0f + 0.5f);
    if (frac >= 100u) { whole++; frac = 0u; }
    char tmp[10];
    int n = 0;
    if (whole == 0u) tmp[n++] = '0';
    else while (whole) { tmp[n++] = (char)('0' + (whole % 10u)); whole /= 10u; }
    while (n) *p++ = tmp[--n];
    *p++ = '.';
    *p++ = (char)('0' + (frac / 10u));
    *p++ = (char)('0' + (frac % 10u));
    const char *u = meas_unit(grp, unit);
    while (*u) *p++ = *u++;
    *p = '\0';
}

static void fmt_meas(char *out, int i)
{
    float v = (i == 9) ? read_meas(8) * 0.5f : read_meas(i);
    fmt_meas_f(out, v, MEAS_GRP[i]);
}

static uint32_t meas_hash(void)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < 12; i++) {
        h ^= *(volatile uint32_t *)(CFG_BASE + 0x24u + (uint32_t)i * 4u);
        h = (h << 5) | (h >> 27);
        h += 0x01000193u;
    }
    return h;
}

static char *put_str(char *p, const char *s)
{
    while (*s) *p++ = *s++;
    *p = '\0';
    return p;
}

static int wave_scale(int raw)
{
#ifdef UI_HOST_TEST
    return raw;
#else
    return (int)((int16_t (*)(int16_t))(0x08016D40u | 1u))((int16_t)raw);
#endif
}

static int y_to_ry(int y_stk)
{
    if (y_stk < 20) y_stk = 20;
    if (y_stk > 220) y_stk = 220;
    int ry = (((y_stk - 20) * 232) >> 8) + 1;
    if (ry < 1) ry = 1;
    if (ry >= PLOT_H - 1) ry = PLOT_H - 2;
    return ry;
}

static int trig_ry(int tlev) { return y_to_ry(121 - ui_clamp(tlev, -100, 100)); }
static int gnd_ry(int ypos) { return y_to_ry(249 - (128 + ui_clamp(ypos, -100, 100))); }
static int hx_x(int xpos) { return ui_clamp(160 + ui_clamp(xpos, -150, 150), PLOT_X0, PLOT_X0 + 300); }

static void fill_wave_cache(int vert_pos)
{
    int delta = (int)WAVE_IDX_A - (int)WAVE_IDX_B;
    int saved = (int)SAVED_POS;
    for (int i = 0; i < 301; i++) {
        int idx = i + delta;
        if (idx < 0) idx = 0;
        if (idx > 300) idx = 300;
        int sc = wave_scale((int16_t)WAVE_BUF[idx]);
        ui_wave_cache[i] = (uint8_t)y_to_ry(249 + saved - (sc + vert_pos));
    }
}

static int disp_ypos(void);

void ui_scope_prepare_cache(void)
{
    if (ui_wave_cache) fill_wave_cache((int8_t)disp_ypos());
}

static int is_hold(void) { return (CFG_BASE[CFG_RUN] & 1u) == 0u; }
static int disp_volt(void) { return (is_hold() && held_valid) ? held.volt : CFG_BASE[CFG_VOLT]; }
static int disp_probe(void) { return (is_hold() && held_valid) ? held.probe : CFG_BASE[CFG_PROBE]; }
static int disp_tb(void) { return (is_hold() && held_valid) ? held.tb : CFG_BASE[CFG_TB]; }
static int disp_cpl(void) { return (is_hold() && held_valid) ? held.cpl : CFG_BASE[CFG_CPL]; }
static int disp_mode(void) { return (is_hold() && held_valid) ? held.mode : CFG_BASE[CFG_TRIG_MODE]; }
static int disp_edge(void) { return (is_hold() && held_valid) ? held.edge : CFG_BASE[CFG_TRIG_EDGE]; }
static int disp_trig(void) { return (is_hold() && held_valid) ? held.trig : ui_read_s16(CFG_TRIG_LEVEL); }
static int disp_xpos(void) { return (is_hold() && held_valid) ? held.xpos : ui_read_s16(CFG_HORIZ_POS); }
static int disp_ypos(void) { return (is_hold() && held_valid) ? held.ypos : ui_read_s8(CFG_VERT_POS); }

static void snapshot_held(void)
{
    held.volt = CFG_BASE[CFG_VOLT];
    held.probe = CFG_BASE[CFG_PROBE];
    held.tb = CFG_BASE[CFG_TB];
    held.cpl = CFG_BASE[CFG_CPL];
    held.mode = CFG_BASE[CFG_TRIG_MODE];
    held.edge = CFG_BASE[CFG_TRIG_EDGE];
    held.trig = (int16_t)ui_read_s16(CFG_TRIG_LEVEL);
    held.xpos = (int16_t)ui_read_s16(CFG_HORIZ_POS);
    held.ypos = (int8_t)ui_read_s8(CFG_VERT_POS);
    held_valid = 1u;
}

static int focus_target(void)
{
    int k = slot <= 4u ? (int)slot - 1 : 4;
    return 4 + k * 63;
}

static uint16_t head_hash(void)
{
    uint16_t h = (uint16_t)disp_volt();
    h = (uint16_t)(h * 33u + disp_tb());
    h = (uint16_t)(h * 33u + disp_cpl());
    h = (uint16_t)(h * 33u + disp_mode());
    h = (uint16_t)(h * 33u + disp_edge());
    h = (uint16_t)(h * 33u + CFG_BASE[CFG_BAT_PCT]);
    h = (uint16_t)(h * 33u + (uint8_t)(auto_busy || CFG_BASE[11] != 0u));
    h = (uint16_t)(h * 33u + (uint8_t)(CFG_BASE[12] != 0u));
    h = (uint16_t)(h * 33u + (uint8_t)ui_charging());
    return h;
}

static uint16_t bot_hash(void)
{
    uint16_t h = (uint16_t)slot;
    h = (uint16_t)(h * 33u + disp_volt());
    h = (uint16_t)(h * 33u + disp_probe());
    h = (uint16_t)(h * 33u + disp_tb());
    h = (uint16_t)(h * 33u + disp_cpl());
    h = (uint16_t)(h * 33u + (uint8_t)is_hold());
    h = (uint16_t)(h * 33u + disp_trig());
    h = (uint16_t)(h * 33u + disp_xpos());
    h = (uint16_t)(h * 33u + disp_ypos());
    return h;
}

static uint32_t wave_sig(void)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < 301; i++) {
        h ^= WAVE_BUF[i];
        h = (h << 5) | (h >> 27);
        h += 0x01000193u;
    }
    h ^= ((uint32_t)WAVE_IDX_A << 16) | (uint32_t)WAVE_IDX_B;
    h ^= ((uint32_t)disp_volt() << 24) | ((uint32_t)disp_tb() << 16) |
         ((uint32_t)disp_probe() << 12) | ((uint32_t)disp_cpl() << 8) |
         (uint32_t)(uint8_t)disp_ypos();
    h ^= (uint32_t)(uint8_t)SAVED_POS << 4;
    h ^= h >> 13;
    h += 0x9E3779B9u;
    return h;
}

static void dirty_markers(void)
{
    int tr = trig_ry(disp_trig());
    int gd = gnd_ry(disp_ypos());
    int lo = tr < gd ? tr : gd;
    int hi = tr > gd ? tr : gd;
    if (lo < 0) lo = 0;
    if (hi >= PLOT_H) hi = PLOT_H - 1;
    ui_dirty_rows(PLOT_Y0 + lo - 7, PLOT_Y0 + hi + 7);
    ui_dirty_rows(PLOT_Y0, PLOT_Y0 + 6);
}

static void dirty_detail(void)
{
    if (info_open) ui_dirty_rows(INFO_Y0, SCR_H - 1);
}

static void dirty_trig_marker(int oldv, int newv)
{
    int a = trig_ry(oldv), b = trig_ry(newv);
    int lo = (a < b ? a : b) - 7;
    int hi = (a > b ? a : b) + 7;
    if (lo < 0) lo = 0;
    if (hi >= PLOT_H) hi = PLOT_H - 1;
    ui_dirty_rows(PLOT_Y0 + lo, PLOT_Y0 + hi);
}

static void dirty_gnd_marker(int oldv, int newv)
{
    int a = gnd_ry(oldv), b = gnd_ry(newv);
    int lo = (a < b ? a : b) - 8;
    int hi = (a > b ? a : b) + 8;
    if (lo < 0) lo = 0;
    if (hi >= PLOT_H) hi = PLOT_H - 1;
    ui_dirty_rows(PLOT_Y0 + lo, PLOT_Y0 + hi);
}

static void dirty_top_bottom(void)
{
    ui_dirty_rows(0, 23);
    ui_dirty_rows(BOT_Y0, SCR_H - 1);
}

static void scope_enter(void)
{
    if (slot < 1u || slot > 7u) slot = 1u;
    focus_x = (int16_t)focus_target();
    first_tick = 1;
    prev_slot = slot;
    prev_head = prev_bot = 0;
    prev_wave = 0;
    prev_trig_val = (int16_t)disp_trig();
    prev_x_val = (int16_t)disp_xpos();
    prev_y_val = (int16_t)disp_ypos();
    prev_wave_valid = 0;
    prev_hold = (uint8_t)is_hold();
    trig_open = 0;
    info_open = 0;
    auto_busy = 0;
    prev_meas = meas_hash();
    prev_run = CFG_BASE[CFG_RUN] & 1u;
    if (prev_run == 0u) {
        if (!held_valid) snapshot_held();
    } else {
        held_valid = 0;
        wave_valid = 0;
        run_t0 = (uint16_t)ui_now_ms;
    }
    fill_wave_cache((int8_t)disp_ypos());
}

static void scope_abort(void)
{
    if (trig_open) {
        trig_open = 0;
        trig_anim = 0u;
        ui_dirty_rows(138, 205);
    }
}

static void scope_tick(void)
{
    uint8_t run = CFG_BASE[CFG_RUN] & 1u;

    if (run != prev_run) {
        if (run == 0u) {
            snapshot_held();
            if (wave_sig() != prev_wave) wave_valid = 1u;
        } else {
            held_valid = 0u;
            wave_valid = 0u;
            run_t0 = (uint16_t)ui_now_ms;
        }
        prev_run = run;
        dirty_top_bottom();
    }

    if (run && !wave_valid) {
        if ((uint16_t)((uint16_t)ui_now_ms - run_t0) >= 120u) {
            wave_valid = 1u;
            ui_dirty_rows(PLOT_Y0, PLOT_Y0 + PLOT_H - 1);
        }
    }

    {
        uint8_t hw_auto = (CFG_BASE[11] != 0u) ? 1u : 0u;
        if (hw_auto) {
            if (!auto_busy) {
                auto_busy = 1u;
                ui_dirty_rows(0, 23);
            }
        } else if (auto_busy) {
            auto_busy = 0u;
            int bad = CFG_BASE[CFG_VOLT] > 8u || CFG_BASE[CFG_TB] > 23u ||
                      CFG_BASE[CFG_PROBE] > 1u || CFG_BASE[CFG_CPL] > 1u ||
                      CFG_BASE[CFG_TRIG_MODE] > 2u || CFG_BASE[CFG_TRIG_EDGE] > 1u ||
                      ui_read_s8(CFG_VERT_POS) < -100 || ui_read_s8(CFG_VERT_POS) > 100 ||
                      ui_read_s16(CFG_HORIZ_POS) < -150 || ui_read_s16(CFG_HORIZ_POS) > 150 ||
                      ui_read_s16(CFG_TRIG_LEVEL) < -100 || ui_read_s16(CFG_TRIG_LEVEL) > 100;
            if (bad) ui_toast("AUTO FAILED", 1200);
            ui_dirty_rows(0, 23);
        }
    }

    if (first_tick) {
        prev_head = head_hash();
        prev_bot = bot_hash();
        prev_wave = wave_sig();
        prev_trig_val = (int16_t)disp_trig();
        prev_x_val = (int16_t)disp_xpos();
        prev_y_val = (int16_t)disp_ypos();
        prev_wave_valid = wave_valid;
        prev_hold = (uint8_t)is_hold();
        fill_wave_cache((int8_t)disp_ypos());
        first_tick = 0;
    } else {
        uint16_t hh = head_hash();
        if (hh != prev_head) {
            prev_head = hh;
            ui_dirty_rows(0, 23);
            dirty_detail();
        }
        uint16_t hb = bot_hash();
        if (hb != prev_bot) {
            prev_bot = hb;
            ui_dirty_rows(BOT_Y0, SCR_H - 1);
        }
        uint32_t hw = wave_sig();
        if (hw != prev_wave) {
            prev_wave = hw;
            fill_wave_cache((int8_t)disp_ypos());
            ui_dirty_rows(PLOT_Y0, PLOT_Y0 + PLOT_H - 1);
            if (info_open) ui_dirty_rows(INFO_Y0, SCR_H - 1);
        }
        int tv = disp_trig();
        if (tv != prev_trig_val) {
            dirty_trig_marker(prev_trig_val, tv);
            prev_trig_val = (int16_t)tv;
            dirty_detail();
        }
        int xv = disp_xpos();
        if (xv != prev_x_val) {
            ui_dirty_rows(PLOT_Y0, PLOT_Y0 + 6);
            prev_x_val = (int16_t)xv;
            dirty_detail();
        }
        int yv = disp_ypos();
        if (yv != prev_y_val) {
            dirty_gnd_marker(prev_y_val, yv);
            prev_y_val = (int16_t)yv;
            dirty_detail();
        }
        if (wave_valid != prev_wave_valid) {
            prev_wave_valid = wave_valid;
            ui_dirty_rows(PLOT_Y0, PLOT_Y0 + PLOT_H - 1);
        }
        if ((uint8_t)is_hold() != prev_hold) {
            prev_hold = (uint8_t)is_hold();
            ui_dirty_rows(PLOT_Y0, PLOT_Y0 + PLOT_H - 1);
        }
    }

    if (info_open) {
        uint32_t mh = meas_hash();
        if (mh != prev_meas) {
            prev_meas = mh;
            ui_dirty_rows(INFO_Y0, SCR_H - 1);
        }
    }

    if (trig_open && trig_anim) {
        int dur = ui_anim_dur_ms(150);
        ui_dirty_rows(138, 205);
        if ((uint16_t)((uint16_t)ui_now_ms - trig_t0) >= (uint16_t)dur)
            trig_anim = 0u;
    }

    if (slot != prev_slot) {
        prev_slot = slot;
        dirty_markers();
        ui_dirty_rows(BOT_Y0, SCR_H - 1);
    }

    {
        int tgt = focus_target();
        if (ui_smooth_to(&focus_x, tgt, 2))
            ui_dirty_rows(BOT_Y0, SCR_H - 1);
    }
}

static void render_header(uint16_t *row, int y)
{
    char vt[12], tt[12], bs[8];
    int run = (CFG_BASE[CFG_RUN] & 1u) != 0u;
    int mode = disp_mode();
    int edge = disp_edge();
    int cpl = disp_cpl();
    const char *st = ui_status_str();
    uint16_t sc = C_TEXT;

    if (y == TOP_H - 1) {
        gfx_row_clear(row, C_BORDER);
        return;
    }
    gfx_row_clear(row, C_CHROME);
    if (y >= TOP_H - 1) return;

    {
        int ry = y - 5;
        if (ry >= 0 && ry <= 11) {
            if (ry >= 1) gfx_row_fill(row, 8, 2, C_TEXT);
            if (ry == 1 || ry == 2 || ry == 6 || ry == 7) gfx_row_fill(row, 8, 7, C_TEXT);
            if (ry >= 2 && ry <= 6) gfx_row_fill(row, 14, 2, C_TEXT);
            if (ry <= 2) gfx_row_fill(row, 15, 2, C_GREEN);
        }
    }
    gfx_row_text(row, y, 21, 9, "PHOS", C_TEXT);

    int calib = (CFG_BASE[12] != 0u);
    if (calib) {
        st = "CALIB";
        sc = C_AMBER;
    } else if (auto_busy || CFG_BASE[11] != 0u) {
        st = "AUTO SET";
        sc = C_AMBER;
    } else if (!run) {
        sc = C_AMBER;
    } else if (mode == 2) {
        sc = C_AMBER;
    } else {
        sc = C_GREEN;
    }
    gfx_row_text(row, y, 50, 9, st, sc);
    if (!calib && !auto_busy && CFG_BASE[11] == 0u)
        gfx_row_text(row, y, 94, 9, MODE_STR[ui_clamp(mode, 0, 2)], C_TEXT);

    /* 边沿阶跃图标：上升沿 / 下降沿 */
    if (edge == 0) {
        if (y == 13) gfx_row_fill(row, 136, 8, C_BLUE);
        if (y >= 8 && y <= 13) row[143] = C_BLUE;
        if (y == 8) gfx_row_fill(row, 144, 7, C_BLUE);
    } else {
        if (y == 8) gfx_row_fill(row, 136, 8, C_BLUE);
        if (y >= 8 && y <= 13) row[143] = C_BLUE;
        if (y == 13) gfx_row_fill(row, 144, 7, C_BLUE);
    }

    gfx_row_text(row, y, 164, 9, cpl ? "DC" : "AC", C_BLUE);
    ui_fmt_volt(vt, disp_volt());
    ui_fmt_tb(tt, disp_tb());
    gfx_row_text(row, y, 198, 9, vt, C_GREEN);
    gfx_row_text(row, y, 240, 9, tt, C_DIM);

    gfx_row_battery(row, y, 270, 9);
    if (ui_charging()) {
        gfx_row_text_right(row, y, 318, 9, "CHRG", C_GREEN);
    } else {
        uint8_t pct = CFG_BASE[CFG_BAT_PCT];
        if (pct > 100u) {
            gfx_row_text_right(row, y, 318, 9, "--%", C_DIM);
        } else {
            ui_fmt_pct(bs, pct);
            gfx_row_text_right(row, y, 318, 9, bs, pct < 20u ? C_AMBER : C_TEXT);
        }
    }
}

static void render_plot(uint16_t *row, int y)
{
    int ry = y - PLOT_Y0;
    int trig = trig_ry(disp_trig());
    int gnd = gnd_ry(disp_ypos());
    int hx = hx_x(disp_xpos());
    int sel5 = (slot == 5u), sel6 = (slot == 6u), sel7 = (slot == 7u);
    uint16_t trig_c = sel5 ? C_GREEN : C_BLUE;
    uint16_t hc = sel6 ? C_GREEN : C_BLUE;
    uint16_t vc = sel7 ? C_GREEN : C_BLUE;
    int gy = (ry == 23 || ry == 46 || ry == 69 || ry == 92 ||
              ry == 115 || ry == 138 || ry == 161);
    int vg_cnt = 0;

    for (int x = 0; x < SCR_W; x++) {
        uint16_t c = C_BG;
        int vg = 0;
        if (x >= 10 && x <= 310) {
            if (vg_cnt == 0) vg = 1;
            vg_cnt++;
            if (vg_cnt >= 30) vg_cnt = 0;
        }
        if (x == 160) c = C_AXIS;
        else if (ry == 92) c = ((x & 3) == 0) ? C_AXIS : 0x10C5u;
        else if (gy && (x & 3) == 0) c = C_GRID;
        else if (vg && (ry & 3) == 0) c = C_GRID;
        row[x] = c;
    }

    /* 右侧触发电平：左指三角 + 方点（不画贯穿线） */
    {
        int maxd = sel5 ? 5 : 4;
        int d = ry - trig;
        if (d < 0) d = -d;
        if (d <= maxd) {
            int x0 = 310 + d;
            int x1 = 310 + maxd;
            if (x1 > 319) x1 = 319;
            for (int x = x0; x <= x1 && x < SCR_W; x++) row[x] = trig_c;
        }
        if (sel5) {
            if (ry >= trig - 2 && ry <= trig + 1)
                gfx_row_fill(row, 315, 4, trig_c);
        } else {
            if (ry >= trig - 1 && ry <= trig + 1)
                gfx_row_fill(row, 316, 3, trig_c);
        }
    }

    /* 顶部水平位置：倒三角 */
    {
        int maxd = sel6 ? 5 : 4;
        if (ry >= 0 && ry <= maxd) {
            int half = maxd - ry;
            int x0 = hx - half;
            int x1 = hx + half;
            if (x0 < PLOT_X0) x0 = PLOT_X0;
            if (x1 > PLOT_X0 + 300) x1 = PLOT_X0 + 300;
            if (x1 >= x0) gfx_row_fill(row, x0, x1 - x0 + 1, hc);
        }
    }

    /* 左侧零位：短竖尺 + 竖条 */
    {
        int d = ry - gnd;
        if (sel7) {
            if (ry >= gnd - 6 && ry <= gnd + 6)
                gfx_row_fill(row, 1, 3, vc);
        } else {
            if (ry >= gnd - 5 && ry <= gnd + 5)
                row[2] = vc;
        }
        if (d == 0) gfx_row_fill(row, 5, 5, vc);
        else if (d == 2 || d == -2) gfx_row_fill(row, 6, 4, vc);
        else if (d == 4 || d == -4) gfx_row_fill(row, 7, 3, vc);
    }

    if (ui_wave_cache && wave_valid) {
        for (int x = PLOT_X0; x <= PLOT_X0 + 300; x++) {
            int wi = x - PLOT_X0;
            int yc = ui_wave_cache[wi];
            int yp = wi ? ui_wave_cache[wi - 1] : yc;
            int y0 = yc < yp ? yc : yp;
            int y1 = yc > yp ? yc : yp;
            if (ry >= y0 && ry <= y1) row[x] = C_GREEN;
            else if (ry == y0 - 1 || ry == y1 + 1) row[x] = C_HALO;
            if ((yc <= 1 && ry <= 1) || (yc >= PLOT_H - 2 && ry >= PLOT_H - 3))
                row[x] = C_AMBER;
        }
    }

    if (wave_valid && is_hold()) {
        gfx_row_text(row, y, 14, PLOT_Y0 + 4, "LAST", C_AMBER);
    }
    if (!wave_valid && y >= PLOT_Y0 + 86 && y < PLOT_Y0 + 94) {
        gfx_row_text_center(row, y, 0, SCR_W, PLOT_Y0 + 88, "WAIT", C_DIM);
    }

    /* 原厂 12 项自动测量详情面板：覆盖绘图区下部，保留上部波形 */
    if (info_open && y >= INFO_Y0) {
        char l1[48], l2[64], vb[12], sb[12];
        char *p = l1;
        p = put_str(p, ui_status_str()); *p++ = ' ';
        p = put_str(p, MODE_STR[ui_clamp(disp_mode(), 0, 2)]); *p++ = ' ';
        p = put_str(p, disp_edge() ? "FALLING" : "RISING");
        p = put_str(p, "  BASE ");
        ui_fmt_volt(vb, disp_volt()); p = put_str(p, vb);
        p = put_str(p, disp_probe() ? " x10" : " x1");
        *p = '\0';

        p = l2;
        p = put_str(p, "TIME ");
        ui_fmt_tb(vb, disp_tb()); p = put_str(p, vb);
        p = put_str(p, disp_cpl() ? "  DC" : "  AC");
        p = put_str(p, "  TRIG ");
        ui_fmt_signed(sb, disp_trig()); p = put_str(p, sb);
        p = put_str(p, "  X ");
        ui_fmt_signed(sb, disp_xpos()); p = put_str(p, sb);
        p = put_str(p, "  Y ");
        ui_fmt_signed(sb, disp_ypos()); p = put_str(p, sb);
        *p = '\0';

        gfx_row_rect(row, y, 8, INFO_Y0, 304, SCR_H - INFO_Y0, C_CARD, C_GREEN);
        if (y == INFO_Y0 + 1) gfx_row_fill(row, 10, 300, C_GREEN_MID);
        gfx_row_text(row, y, 14, INFO_Y0 + 6, l1, C_GREEN);
        gfx_row_text(row, y, 14, INFO_Y0 + 17, l2, C_DIM);
        if (y == INFO_Y0 + 27) gfx_row_fill(row, 14, 292, C_BORDER);
        for (int i = 0; i < 12; i++) {
            int col = i % 3, rr = i / 3;
            int x = 14 + col * 100;
            int y0 = INFO_Y0 + 32 + rr * 14;
            char val[16];
            fmt_meas(val, i);
            gfx_row_text(row, y, x, y0, MEAS_LABEL[i], C_DIM);
            gfx_row_text(row, y, x + gfx_text_w(MEAS_LABEL[i]) + 5, y0, val, C_TEXT);
        }
    }

    /* 触发面板 (8,138)-(311,205) */
    if (trig_open && y >= 138 && y <= 205) {
        char line[32];
        int q = ui_progress(trig_t0, 0, 150);
        q = ui_ease_q8(q, UI_EASE_OUT);
        int off = ((256 - q) * 30) >> 8;
        int top = 138 + off;
        if (y < top) return;
        gfx_row_rect(row, y, 8, top, 304, 68 - off, C_CARD, C_BORDER);
        gfx_row_text(row, y, 18, top + 6, is_hold() ? "NEXT RUN" : "TRIGGER", C_GREEN);
        {
            char *p = line;
            if (trig_field == 0) *p++ = '>'; else *p++ = ' ';
            *p++ = ' ';
            const char *a = "MODE    ";
            while (*a) *p++ = *a++;
            const char *ms = MODE_STR[ui_clamp(draft_mode, 0, 2)];
            while (*ms) *p++ = *ms++;
            *p = '\0';
        }
        gfx_row_text(row, y, 18, top + 20, line, trig_field == 0 ? C_GREEN : C_TEXT);
        {
            char *p = line;
            if (trig_field == 1) *p++ = '>'; else *p++ = ' ';
            *p++ = ' ';
            const char *a = "EDGE    ";
            while (*a) *p++ = *a++;
            const char *es = draft_edge ? "FALLING" : "RISING";
            while (*es) *p++ = *es++;
            *p = '\0';
        }
        gfx_row_text(row, y, 18, top + 36, line, trig_field == 1 ? C_GREEN : C_TEXT);
        gfx_row_text(row, y, 18, top + 52, "OK APPLY   BACK CANCEL", C_DIM);
    }
}

static void render_bottom(uint16_t *row, int y)
{
    static const char *const labels[4] = { "V/DIV", "PROBE", "TIME", "CPL" };
    char v0[12], v1[12], v2[12], v3[12], vs[12];
    int run = (CFG_BASE[CFG_RUN] & 1u) != 0u;
    int slot_idx = slot <= 4u ? (int)slot - 1 : 4;
    int bx = focus_x;

    if (y == BOT_Y0) {
        gfx_row_clear(row, C_BORDER);
        return;
    }
    gfx_row_clear(row, C_CHROME);
    if (y < BOT_Y0 + 3 || y > SCR_H - 3) return;

    for (int k = 0; k < 5; k++) {
        int cx = 4 + k * 63;
        gfx_row_rect(row, y, cx, BOT_Y0 + 3, 60, 26, C_CARD, C_BORDER);
    }
    if (bx > 0 && bx < SCR_W) {
        if (y > BOT_Y0 + 3 && y < BOT_Y0 + 28) {
            int x0 = bx + 1;
            int x1 = bx + 59;
            if (x0 < 0) x0 = 0;
            if (x1 > SCR_W) x1 = SCR_W;
            if (x1 > x0) gfx_row_fill(row, x0, x1 - x0, C_CARD_ACT);
        }
        if (y == BOT_Y0 + 3 || y == BOT_Y0 + 28) {
            if (bx >= 0 && bx + 59 < SCR_W) gfx_row_fill(row, bx, 60, C_GREEN);
        } else if (y > BOT_Y0 + 3 && y < BOT_Y0 + 28) {
            if (bx >= 0 && bx < SCR_W) row[bx] = C_GREEN;
            if (bx + 59 >= 0 && bx + 59 < SCR_W) row[bx + 59] = C_GREEN;
        }
        if ((y == BOT_Y0 + 1 || y == BOT_Y0 + 2) && bx + 8 + 44 <= SCR_W)
            gfx_row_fill(row, bx + 8, 44, C_GREEN);
        if (y >= BOT_Y0 + 8 && y <= BOT_Y0 + 22 && bx + 3 <= SCR_W)
            gfx_row_fill(row, bx + 2, 2, C_GREEN);
    }

    ui_fmt_volt(v0, disp_volt());
    const char *p = disp_probe() ? "x10" : "x1";
    { int i = 0; while (p[i]) { v1[i] = p[i]; i++; } v1[i] = '\0'; }
    ui_fmt_tb(v2, disp_tb());
    p = disp_cpl() ? "DC" : "AC";
    { int i = 0; while (p[i]) { v3[i] = p[i]; i++; } v3[i] = '\0'; }
    const char *vals[5];
    vals[0] = v0; vals[1] = v1; vals[2] = v2; vals[3] = v3;

    if (slot <= 4u) {
        const char *st = ui_status_str();
        int i = 0;
        while (st[i]) { vs[i] = st[i]; i++; }
        vs[i] = '\0';
    } else if (slot == 5u) {
        ui_fmt_signed(vs, disp_trig());
    } else if (slot == 6u) {
        ui_fmt_signed(vs, disp_xpos());
    } else {
        ui_fmt_signed(vs, disp_ypos());
    }
    vals[4] = vs;

    for (int k = 0; k < 5; k++) {
        int cx = 4 + k * 63;
        int selected = (k == slot_idx);
        const char *lbl;
        if (k < 4) lbl = labels[k];
        else if (slot <= 4u) lbl = "STATE";
        else if (slot == 5u) lbl = "TRIG";
        else if (slot == 6u) lbl = "X POS";
        else lbl = "Y POS";
        uint16_t vc = C_TEXT;
        if (k == 4) {
            if (slot <= 4u)
                vc = run ? (disp_mode() == 2 ? C_AMBER : C_GREEN) : C_AMBER;
            else
                vc = C_GREEN;
        } else if (selected) {
            vc = C_GREEN;
        }
        gfx_row_text_center(row, y, cx, 60, BOT_Y0 + 7, lbl, C_DIM);
        gfx_row_text_center(row, y, cx, 60, BOT_Y0 + 18, vals[k], vc);
    }
}

static void scope_render(uint16_t *row, int y)
{
    if (y < TOP_H) render_header(row, y);
    else if (y < BOT_Y0) render_plot(row, y);
    else render_bottom(row, y);
}

static void apply_failed(int old_val, int which)
{
    if (which == 1) ui_apply_volt(old_val);
    else if (which == 2) ui_apply_probe(old_val);
    else if (which == 3) ui_apply_timebase(old_val);
    else if (which == 4) ui_apply_cpl(old_val);
    ui_toast("APPLY FAILED", 1200);
}

static void dirty_config_change(void)
{
    dirty_top_bottom();
    dirty_detail();
}

static void adjust_slot(int dir)
{
    int cur, nv, old;
    if ((CFG_BASE[CFG_RUN] & 1u) == 0u) {
        ui_toast("RUN TO EDIT", 600);
        return;
    }
    if (slot == 1u) {
        cur = CFG_BASE[CFG_VOLT];
        nv = ui_clamp(cur + dir, 0, 8);
        if (nv == cur) { ui_toast(dir > 0 ? "MAX" : "MIN", 600); return; }
        old = cur; ui_apply_volt(nv);
        if (CFG_BASE[CFG_VOLT] != (uint8_t)nv) apply_failed(old, 1);
        dirty_config_change();
    } else if (slot == 2u) {
        cur = CFG_BASE[CFG_PROBE];
        nv = dir > 0 ? 1 : 0;
        if (nv == cur) return;
        old = cur; ui_apply_probe(nv);
        if (CFG_BASE[CFG_PROBE] != (uint8_t)nv) apply_failed(old, 2);
        else ui_toast("CHECK PROBE", 1200);
        dirty_config_change();
    } else if (slot == 3u) {
        cur = CFG_BASE[CFG_TB];
        nv = ui_clamp(cur + dir, 0, 23);
        if (nv == cur) { ui_toast(dir > 0 ? "MAX" : "MIN", 600); return; }
        old = cur; ui_apply_timebase(nv);
        if (CFG_BASE[CFG_TB] != (uint8_t)nv) apply_failed(old, 3);
        dirty_config_change();
    } else if (slot == 4u) {
        cur = CFG_BASE[CFG_CPL] & 1u;
        nv = dir > 0 ? 1 : 0;
        if (nv == cur) return;
        old = cur; ui_apply_cpl(nv);
        if ((CFG_BASE[CFG_CPL] & 1u) != (uint8_t)nv) apply_failed(old, 4);
        dirty_config_change();
    } else if (slot == 5u) {
        cur = ui_read_s16(CFG_TRIG_LEVEL);
        nv = ui_clamp(cur + dir, -100, 100);
        if (nv == cur) { ui_toast(dir > 0 ? "MAX" : "MIN", 600); return; }
        ui_apply_trig_level(nv);
        dirty_trig_marker(cur, nv);
        ui_dirty_rows(BOT_Y0, SCR_H - 1);
        dirty_detail();
    } else if (slot == 6u) {
        cur = ui_read_s16(CFG_HORIZ_POS);
        nv = ui_clamp(cur + dir, -150, 150);
        if (nv == cur) { ui_toast(dir > 0 ? "MAX" : "MIN", 600); return; }
        ui_apply_horiz_pos(nv);
        ui_dirty_rows(PLOT_Y0, PLOT_Y0 + 6);
        ui_dirty_rows(BOT_Y0, SCR_H - 1);
        dirty_detail();
    } else {
        cur = ui_read_s8(CFG_VERT_POS);
        nv = ui_clamp(cur + dir, -100, 100);
        if (nv == cur) { ui_toast(dir > 0 ? "MAX" : "MIN", 600); return; }
        ui_apply_vert_pos(nv);
        dirty_gnd_marker(cur, nv);
        ui_dirty_rows(BOT_Y0, SCR_H - 1);
        dirty_detail();
    }
}

static void focus_move(int dir)
{
    int ns = (int)slot + dir;
    if (ns < 1) ns = 7;
    if (ns > 7) ns = 1;
    slot = (uint8_t)ns;
    CFG_BASE[CFG_SLOT] = slot;
    dirty_markers();
    ui_dirty_rows(BOT_Y0, SCR_H - 1);
}

static void trig_panel_open(void)
{
    trig_open = 1;
    trig_t0 = (uint16_t)ui_now_ms;
    trig_anim = 1u;
    trig_field = 0;
    draft_mode = CFG_BASE[CFG_TRIG_MODE];
    if (draft_mode > 2u) draft_mode = 1u;
    draft_edge = CFG_BASE[CFG_TRIG_EDGE] & 1u;
    if (info_open) {
        info_open = 0;
        ui_dirty_rows(INFO_Y0, SCR_H - 1);
    }
    ui_dirty_rows(138, 205);
}

static void trig_panel_close(void)
{
    trig_open = 0;
    trig_anim = 0u;
    ui_dirty_rows(138, 205);
}

void ui_scope_confirm_calibrate(void)
{
    ui_calibrate();
    auto_busy = 0;
    held_valid = 0;
    prev_run = CFG_BASE[CFG_RUN] & 1u;
    ui_toast("CALIBRATING", 1200);
    dirty_top_bottom();
    dirty_markers();
    dirty_detail();
}

static void scope_event(uint8_t key)
{
    if (trig_open) {
        if (key == KEY_LEFT || key == KEY_RIGHT) {
            trig_field = key == KEY_RIGHT ? 1u : 0u;
            ui_dirty_rows(138, 205);
        } else if (key == KEY_UP || key == KEY_DOWN) {
            if (trig_field == 0u) {
                if (key == KEY_UP) draft_mode = (uint8_t)((draft_mode + 2u) % 3u);
                else draft_mode = (uint8_t)((draft_mode + 1u) % 3u);
            } else {
                draft_edge = key == KEY_UP ? 0u : 1u;
            }
            ui_dirty_rows(138, 205);
        } else if (key == KEY_EDGE) {
            draft_edge ^= 1u;
            ui_dirty_rows(138, 205);
        } else if (key == KEY_OK) {
            ui_apply_trig_mode(draft_mode);
            ui_apply_trig_edge(draft_edge);
            if (CFG_BASE[CFG_TRIG_MODE] != draft_mode || CFG_BASE[CFG_TRIG_EDGE] != draft_edge)
                ui_toast("APPLY FAILED", 1200);
            else if (is_hold())
                ui_toast("NEXT RUN", 1200);
            trig_panel_close();
            ui_dirty_rows(0, 23);
            dirty_detail();
        } else if (key == KEY_BACK) {
            trig_panel_close();
        } else if (key == KEY_INFO) {
            trig_panel_close();
            info_open = 1;
            prev_meas = meas_hash();
            ui_dirty_rows(INFO_Y0, SCR_H - 1);
        } else if (key == KEY_RUN) {
            trig_panel_close();
            ui_run_toggle();
        }
        return;
    }

    if (key == KEY_LEFT) focus_move(-1);
    else if (key == KEY_RIGHT) focus_move(1);
    else if (key == KEY_MODE) {
        int nm = ((int)CFG_BASE[CFG_TRIG_MODE] + 1) % 3;
        ui_apply_trig_mode(nm);
        if (is_hold()) ui_toast("NEXT RUN", 1200);
        ui_dirty_rows(0, 23);
        dirty_detail();
    }
    else if (key == KEY_UP) adjust_slot(1);
    else if (key == KEY_DOWN) adjust_slot(-1);
    else if (key == KEY_OK) {
        trig_panel_open();
    } else if (key == KEY_RUN) {
        ui_run_toggle();
    } else if (key == KEY_EDGE) {
        int ne = (CFG_BASE[CFG_TRIG_EDGE] & 1u) ? 0 : 1;
        ui_apply_trig_edge(ne);
        if (is_hold()) ui_toast("NEXT RUN", 1200);
        ui_dirty_rows(0, 23);
        dirty_detail();
    } else if (key == KEY_INFO) {
        info_open = !info_open;
        prev_meas = meas_hash();
        ui_dirty_rows(INFO_Y0, SCR_H - 1);
    } else if (key == KEY_AUTO) {
        if (is_hold()) {
            ui_toast("RUN TO EDIT", 600);
        } else if (!auto_busy && CFG_BASE[11] == 0u) {
            ui_auto_set();
            auto_busy = 1u;
            held_valid = 0;
            prev_run = CFG_BASE[CFG_RUN] & 1u;
            ui_toast("AUTO SET", 1200);
            dirty_top_bottom();
        }
    } else if (key == KEY_LONG_AUTO) {
        ui_modal_open(4u);
    } else if (key == KEY_BACK) {
        if (info_open) {
            info_open = 0;
            ui_dirty_rows(INFO_Y0, SCR_H - 1);
        } else {
            ui_menu_select_tool(0u);
            ui_nav(PAGE_MENU);
        }
    }
}

#ifdef UI_HOST_TEST
void ui_host_reset_scope(void)
{
    slot = 1; focus_x = (int16_t)focus_target(); prev_slot = 0xFF;
    first_tick = 1; prev_head = prev_bot = 0; prev_wave = 0;
    wave_valid = 0; run_t0 = 0; prev_run = 0;
    prev_trig_val = prev_x_val = prev_y_val = 0;
    prev_wave_valid = 0; prev_hold = 0;
    trig_open = 0; trig_anim = 0; trig_field = 0; draft_mode = 1; draft_edge = 0;
    info_open = 0; auto_busy = 0;
    prev_meas = 0;
    held_valid = 0; CFG_BASE[CFG_SLOT] = 1;
}
void ui_host_fmt_meas(char *out, float v, int grp) { fmt_meas_f(out, v, (uint8_t)grp); }
void ui_host_set_meas(int i, float v)
{
    union { float f; uint32_t u; } c;
    c.f = v;
    *(volatile uint32_t *)(CFG_BASE + 0x24u + (uint32_t)i * 4u) = c.u;
}
#endif

const ui_page_t ui_page_scope = {
    scope_enter, scope_tick, scope_render, scope_event, scope_abort
};
