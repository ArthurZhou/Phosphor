#include "ui.h"

static uint8_t menu_sel;
static int16_t focus_y;
static uint16_t prev_sig;

static int card_y(uint8_t k) { return 42 + (int)k * 56; }

void ui_menu_select_tool(uint8_t idx)
{
    if (idx > 2u) idx = 0u;
    menu_sel = idx;
}

static uint16_t menu_sig(void)
{
    uint16_t h = (uint16_t)(CFG_BASE[CFG_RUN] & 1u);
    h = (uint16_t)(h * 33u + CFG_BASE[CFG_VOLT]);
    h = (uint16_t)(h * 33u + CFG_BASE[CFG_TB]);
    h = (uint16_t)(h * 33u + CFG_BASE[CFG_TRIG_MODE]);
    h = (uint16_t)(h * 33u + CFG_BASE[CFG_SG_EN]);
    h = (uint16_t)(h * 33u + CFG_BASE[CFG_SG_WAVE]);
    h = (uint16_t)(h * 33u + (uint8_t)(*(volatile uint32_t *)(CFG_BASE + CFG_SG_FREQ) & 0xFFu));
    h = (uint16_t)(h * 33u + (uint8_t)((*(volatile uint32_t *)(CFG_BASE + CFG_SG_FREQ) >> 8) & 0xFFu));
    h = (uint16_t)(h * 33u + CFG_BASE[CFG_BOOT_START]);
    h = (uint16_t)(h * 33u + CFG_BASE[CFG_AUTO_OFF]);
    return h;
}

static void menu_enter(void)
{
    focus_y = (int16_t)card_y(menu_sel);
    prev_sig = menu_sig();
}

static void menu_tick(void)
{
    int old = focus_y;
    int tgt = card_y(menu_sel);
    if (ui_smooth_to(&focus_y, tgt, 2)) {
        int lo = old < focus_y ? old : focus_y;
        int hi = old > focus_y ? old : focus_y;
        if (tgt < lo) lo = tgt;
        if (tgt > hi) hi = tgt;
        ui_dirty_rows(lo - 2, hi + 48);
    }
    uint16_t s = menu_sig();
    if (s != prev_sig) {
        prev_sig = s;
        ui_dirty_rows(28, 215);
    }
}

static void menu_render(uint16_t *row, int y)
{
    static const char *const TITLES[3] = {
        "OSCILLOSCOPE", "SIGNAL GENERATOR", "SYSTEM SETTINGS"
    };
    char sub[3][48];
    char vt[12], tt[12], fb[16];
    int by = focus_y;

    if (y < 28) {
        gfx_page_header_row(row, y, "PHOSPHOR DSO-153", ui_version_str(),
                            C_CARD_ACT, C_GREEN);
        return;
    }
    gfx_row_clear(row, (y == 216) ? C_BORDER : ((y > 216) ? C_CHROME : C_BG));

    /* 动态摘要 */
    {
        const char *st = "HOLD";
        ui_fmt_volt(vt, CFG_BASE[CFG_VOLT]);
        ui_fmt_tb(tt, CFG_BASE[CFG_TB]);
        char *p = sub[0];
        while (*st) *p++ = *st++;
        *p++ = ' '; *p++ = ' ';
        for (const char *q = vt; *q; q++) *p++ = *q;
        *p++ = ' '; *p++ = ' ';
        for (const char *q = tt; *q; q++) *p++ = *q;
        *p = '\0';
    }
    {
        const char *st = ui_sg_output_state() == 1 ? "ON" :
                         (ui_sg_output_state() == 0 ? "OFF" : "UNKNOWN");
        const char *wv = ui_wave_str(CFG_BASE[CFG_SG_WAVE]);
        ui_fmt_freq_brief(fb, *(volatile uint32_t *)(CFG_BASE + CFG_SG_FREQ));
        char *p = sub[1];
        while (*st) *p++ = *st++;
        *p++ = ' '; *p++ = ' ';
        while (*wv) *p++ = *wv++;
        *p++ = ' '; *p++ = ' ';
        for (const char *q = fb; *q; q++) *p++ = *q;
        *p = '\0';
    }
    {
        const char *bs = ui_boot_str(CFG_BASE[CFG_BOOT_START]);
        const char *as = ui_autooff_str(CFG_BASE[CFG_AUTO_OFF]);
        char *p = sub[2];
        const char *a = "Boot ";
        while (*a) *p++ = *a++;
        while (*bs) *p++ = *bs++;
        a = "  Auto Off ";
        while (*a) *p++ = *a++;
        while (*as) *p++ = *as++;
        a = "  About";
        while (*a) *p++ = *a++;
        *p = '\0';
    }

    for (int k = 0; k < 3; k++) {
        int cy = card_y((uint8_t)k);
        gfx_row_rect(row, y, 18, cy, 284, 46, C_CARD, C_BORDER);
    }

    if (by > 40 && y > by && y < by + 45)
        gfx_row_fill(row, 19, 282, C_CARD_ACT);

    for (int k = 0; k < 3; k++) {
        int cy = card_y((uint8_t)k);
        int sel = (menu_sel == (uint8_t)k);
        uint16_t tc = sel ? C_GREEN : C_TEXT;
        gfx_row_rect(row, y, 30, cy + 9, 28, 28, C_BG, sel ? C_GREEN : C_BORDER);
        if (k == 0) {
            int ly = y - (cy + 23);
            if (ly >= -5 && ly <= 5) {
                for (int ix = 35; ix <= 53; ix++) {
                    int d = ix - 44;
                    int py = (d < -4 || d > 4) ? 0 : (d < 0 ? -5 : 5);
                    if (d == -4 || d == 0 || d == 4)
                        row[ix] = tc;
                    else if (ly == py)
                        row[ix] = tc;
                }
            }
        } else if (k == 1) {
            int ly = y - (cy + 23);
            if (ly == -5) gfx_row_fill(row, 36, 8, tc);
            if (ly == 5) gfx_row_fill(row, 44, 8, tc);
            if (ly >= -5 && ly <= 5) row[44] = tc;
        } else {
            int ly = y - cy;
            if (ly == 16 || ly == 17) gfx_row_fill(row, 36, 16, C_DIM);
            if (ly >= 14 && ly <= 19) gfx_row_fill(row, 40, 4, tc);
            if (ly == 23 || ly == 24) gfx_row_fill(row, 36, 16, C_DIM);
            if (ly >= 21 && ly <= 26) gfx_row_fill(row, 46, 4, tc);
            if (ly == 30 || ly == 31) gfx_row_fill(row, 36, 16, C_DIM);
            if (ly >= 28 && ly <= 33) gfx_row_fill(row, 38, 4, tc);
        }
        gfx_row_text(row, y, 68, cy + 12, TITLES[k], tc);
        gfx_row_text(row, y, 68, cy + 27, sub[k], C_DIM);
        if (sel) gfx_row_text(row, y, 286, cy + 19, ">", C_GREEN);
    }

    if (y >= 220)
        gfx_row_text_center(row, y, 0, SCR_W, 224,
                            "UP/DOWN/LEFT/RIGHT  OK: OPEN", C_DIM);

    if (by > 40 && y >= by && y <= by + 45) {
        if (y == by || y == by + 45) {
            gfx_row_fill(row, 18, 284, C_GREEN);
        } else {
            row[18] = C_GREEN;
            row[301] = C_GREEN;
            if (y >= by + 5 && y < by + 41)
                gfx_row_fill(row, 19, 3, C_GREEN);
        }
    }
}

static void menu_event(uint8_t key)
{
    if (key == KEY_UP || key == KEY_LEFT) {
        if (menu_sel > 0u) {
            uint8_t old = menu_sel;
            menu_sel--;
            if (old != menu_sel) {
                int oy = card_y(old), ny = card_y(menu_sel);
                ui_dirty_rows(oy - 2, oy + 48);
                ui_dirty_rows(ny - 2, ny + 48);
            }
        }
    } else if (key == KEY_DOWN || key == KEY_RIGHT) {
        if (menu_sel < 2u) {
            uint8_t old = menu_sel;
            menu_sel++;
            if (old != menu_sel) {
                int oy = card_y(old), ny = card_y(menu_sel);
                ui_dirty_rows(oy - 2, oy + 48);
                ui_dirty_rows(ny - 2, ny + 48);
            }
        }
    } else if (key == KEY_OK) {
        if (menu_sel == 0u) ui_nav(PAGE_SCOPE);
        else if (menu_sel == 1u) ui_nav(PAGE_SIGGEN);
        else ui_nav(PAGE_SETTINGS);
    }
}

static void menu_abort(void) {}

#ifdef UI_HOST_TEST
void ui_host_reset_menu(void)
{
    menu_sel = 0; focus_y = (int16_t)card_y(0); prev_sig = 0;
}
#endif

const ui_page_t ui_page_menu = {
    menu_enter, menu_tick, menu_render, menu_event, menu_abort
};
