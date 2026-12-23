#include "ui.h"

static const char *const ITEMS[6] = {
    "Animation", "Sound/Light", "Boot Start", "Auto Off", "About", "Reset"
};
static const char *const SUB_LABELS[2] = { "BRIGHTNESS", "VOLUME" };

static uint8_t row;
static uint8_t in_right;
static uint8_t edit;
static uint8_t sub;
static int16_t draft;
static int16_t orig;
static uint16_t prev_sig;

static int row_y(int r) { return 36 + r * 30; }

static uint16_t set_sig(void)
{
    uint16_t h = (uint16_t)ui_anim_get_speed();
    h = (uint16_t)(h * 33u + CFG_BASE[CFG_BRIGHT]);
    h = (uint16_t)(h * 33u + CFG_BASE[CFG_VOL]);
    h = (uint16_t)(h * 33u + CFG_BASE[CFG_BOOT_START]);
    h = (uint16_t)(h * 33u + CFG_BASE[CFG_AUTO_OFF]);
    return h;
}

static void dirty_panel(void) { ui_dirty_rows(36, 228); }

static void settings_enter(void)
{
    in_right = 0;
    edit = 0;
    sub = 0;
    prev_sig = set_sig();
}

static void settings_abort(void)
{
    if (!edit) return;
    if (row == 0u) {
        ui_anim_set_speed(orig);
        CFG_BASE[CFG_SPEED] = (uint8_t)(SPEED_TAG | (uint8_t)orig);
    } else if (row == 1u) {
        if (sub == 0u) ui_apply_brightness(orig);
        else ui_apply_volume(orig);
    }
    edit = 0;
    in_right = 0;
    ui_dirty_rows(28, 228);
}

static void settings_tick(void)
{
    uint16_t s = set_sig();
    if (s != prev_sig) {
        prev_sig = s;
        dirty_panel();
    }
}

static void render_right(uint16_t *rowbuf, int cy)
{
    uint8_t r = row;
    char buf[32];

    if (r == 0u) {
        int spd = edit ? (int)draft : ui_anim_get_speed();
        char sb[8];
        ui_fmt_u32(sb, (uint32_t)spd);
        char *p = sb; while (*p) p++;
        *p++ = '/'; *p++ = '8'; *p = '\0';
        gfx_row_text(rowbuf, cy, 154, 78, "ANIMATION SPEED", C_GREEN);
        if (edit) {
            int w = gfx_text_w(sb) + 18;
            int x = 298 - w;
            gfx_row_text(rowbuf, cy, x, 78, "<", C_GREEN);
            gfx_row_text(rowbuf, cy, x + 9, 78, sb, C_GREEN);
            gfx_row_text(rowbuf, cy, x + 9 + gfx_text_w(sb) + 4, 78, ">", C_GREEN);
        } else {
            gfx_row_text_right(rowbuf, cy, 298, 78, sb, C_TEXT);
        }
        gfx_row_rect(rowbuf, cy, 154, 94, 144, 16, C_BG, C_BORDER);
        int fill = spd * 140 / 8;
        if (cy >= 96 && cy < 108 && fill > 0) gfx_row_fill(rowbuf, 156, fill, C_GREEN);
        gfx_row_text(rowbuf, cy, 154, 122, "SLOW", C_DIM);
        gfx_row_text_right(rowbuf, cy, 298, 122, "FAST", C_DIM);
        gfx_row_text(rowbuf, cy, 154, 152, "UP/DOWN: ADJUST", C_DIM);
        gfx_row_text(rowbuf, cy, 154, 168, "OK/LEFT: SAVE", C_DIM);
    } else if (r == 1u) {
        int bri = (edit && sub == 0u) ? (int)draft : ui_clamp(CFG_BASE[CFG_BRIGHT], 0, 100);
        int vol = (edit && sub == 1u) ? (int)draft : ui_clamp(CFG_BASE[CFG_VOL], 0, 10);
        char sb[12], sv[12];
        ui_fmt_pct(sb, (uint8_t)bri);
        char *p = sv; ui_fmt_u32(sv, (uint32_t)vol);
        while (*p) p++;
        *p++ = '/'; *p++ = '1'; *p++ = '0'; *p = '\0';

        int a0 = (sub == 0u), a1 = (sub == 1u);
        gfx_row_text(rowbuf, cy, 154, 78, SUB_LABELS[0], a0 ? C_GREEN : C_DIM);
        if (edit && sub == 0u) {
            gfx_row_text(rowbuf, cy, 232, 78, "<", C_GREEN);
            gfx_row_text(rowbuf, cy, 241, 78, sb, C_GREEN);
            gfx_row_text(rowbuf, cy, 241 + gfx_text_w(sb) + 4, 78, ">", C_GREEN);
        } else {
            gfx_row_text_right(rowbuf, cy, 298, 78, sb, a0 ? C_TEXT : C_DIM);
        }
        gfx_row_rect(rowbuf, cy, 154, 92, 144, 14, C_BG, C_BORDER);
        { int fill = bri * 140 / 100;
          if (cy >= 94 && cy < 104 && fill > 0) gfx_row_fill(rowbuf, 156, fill, a0 ? C_GREEN : C_BLUE); }

        gfx_row_text(rowbuf, cy, 154, 126, SUB_LABELS[1], a1 ? C_GREEN : C_DIM);
        if (edit && sub == 1u) {
            gfx_row_text(rowbuf, cy, 232, 126, "<", C_GREEN);
            gfx_row_text(rowbuf, cy, 241, 126, sv, C_GREEN);
            gfx_row_text(rowbuf, cy, 241 + gfx_text_w(sv) + 4, 126, ">", C_GREEN);
        } else {
            gfx_row_text_right(rowbuf, cy, 298, 126, sv, a1 ? C_TEXT : C_DIM);
        }
        gfx_row_rect(rowbuf, cy, 154, 140, 144, 14, C_BG, C_BORDER);
        { int fill = vol * 140 / 10;
          if (cy >= 142 && cy < 152 && fill > 0) gfx_row_fill(rowbuf, 156, fill, a1 ? C_GREEN : C_BLUE); }
        if (!edit) {
            gfx_row_text(rowbuf, cy, 154, 170, "UP/DOWN: SELECT", C_DIM);
            gfx_row_text(rowbuf, cy, 154, 186, "OK: EDIT  LEFT: BACK", C_DIM);
        } else {
            gfx_row_text(rowbuf, cy, 154, 170, "UP/DOWN: ADJUST", C_DIM);
            gfx_row_text(rowbuf, cy, 154, 186, "OK/LEFT: SAVE", C_DIM);
        }
    } else if (r == 2u) {
        uint8_t v = (uint8_t)(edit ? draft : CFG_BASE[CFG_BOOT_START]);
        if (v > 2u) v = 0u;
        for (int i = 0; i < 3; i++) {
            int ry = 76 + i * 38;
            int cur = (v == (uint8_t)i);
            gfx_row_rect(rowbuf, cy, 154, ry, 144, 30, cur ? C_CARD_ACT : C_BG,
                         cur ? C_GREEN : C_BORDER);
            gfx_row_text(rowbuf, cy, 164, ry + 12, ui_boot_str(i), cur ? C_GREEN : C_TEXT);
        }
        gfx_row_text(rowbuf, cy, 154, 198, edit ? "UP/DOWN: CHOOSE  OK/LEFT: SAVE" : "OK/RIGHT: EDIT",
                     C_DIM);
    } else if (r == 3u) {
        uint8_t v = (uint8_t)(edit ? draft : CFG_BASE[CFG_AUTO_OFF]);
        if (v > 3u) v = 0u;
        for (int i = 0; i < 4; i++) {
            int ry = 78 + i * 28;
            int cur = (v == (uint8_t)i);
            gfx_row_rect(rowbuf, cy, 154, ry, 144, 22, cur ? C_CARD_ACT : C_BG,
                         cur ? C_GREEN : C_BORDER);
            gfx_row_text(rowbuf, cy, 168, ry + 8, ui_autooff_str(i), cur ? C_GREEN : C_TEXT);
        }
        gfx_row_text(rowbuf, cy, 154, 198, edit ? "UP/DOWN: CHOOSE  OK/LEFT: SAVE" : "OK/RIGHT: EDIT",
                     C_DIM);
    } else if (r == 4u) {
        gfx_row_text(rowbuf, cy, 154, 78, "PHOSPHOR DSO-153", C_TEXT);
        gfx_row_text(rowbuf, cy, 154, 96, "MCU  AT32F435CCT7", C_DIM);
        gfx_row_text(rowbuf, cy, 154, 114, "LCD  ST7789 320x240", C_DIM);
        gfx_row_text(rowbuf, cy, 154, 132, "USB  CDC-ACM 12Mbps", C_DIM);
        {
            const char *a = "FW   ";
            const char *v = ui_version_str();
            char *q = buf;
            while (*a) *q++ = *a++;
            while (*v) *q++ = *v++;
            *q = '\0';
        }
        gfx_row_text(rowbuf, cy, 154, 150, buf, C_BLUE);
        gfx_row_text(rowbuf, cy, 154, 178, "OK/RIGHT: OPEN ABOUT", C_DIM);
    } else {
        gfx_row_rect(rowbuf, cy, 154, 82, 144, 52, C_ROSE_BG, C_ROSE);
        gfx_row_text(rowbuf, cy, 168, 96, "FACTORY RESET", C_ROSE);
        gfx_row_text(rowbuf, cy, 168, 114, "Restore defaults", C_TEXT);
        gfx_row_text(rowbuf, cy, 154, 150, "Settings only", C_DIM);
        gfx_row_text(rowbuf, cy, 154, 166, "Calibration kept", C_DIM);
        gfx_row_text(rowbuf, cy, 154, 190, "OK/RIGHT: CONFIRM", C_DIM);
    }
}

static void settings_render(uint16_t *rowbuf, int y)
{
    int by = row_y(row);

    if (y < 28) {
        gfx_page_header_row(rowbuf, y, "SYSTEM SETTINGS", 0, 0, 0);
        return;
    }
    gfx_row_clear(rowbuf, C_BG);

    for (int k = 0; k < 6; k++) {
        int ry = row_y(k);
        gfx_row_rect(rowbuf, y, 8, ry, 124, 26, C_CARD, C_BORDER);
    }
    if (!in_right && y > by && y < by + 25)
        gfx_row_fill(rowbuf, 9, 122, C_CARD_ACT);
    for (int k = 0; k < 6; k++) {
        int ry = row_y(k);
        int sel = (!in_right && row == (uint8_t)k);
        gfx_row_text(rowbuf, y, 18, ry + 10, ITEMS[k], sel ? C_GREEN : C_TEXT);
        if (sel) gfx_row_text(rowbuf, y, 120, ry + 10, ">", C_GREEN);
    }
    if (!in_right && y >= by && y <= by + 25) {
        if (y == by || y == by + 25) {
            gfx_row_fill(rowbuf, 8, 124, C_GREEN);
        } else {
            rowbuf[8] = C_GREEN; rowbuf[131] = C_GREEN;
            if (y >= by + 4 && y < by + 22)
                gfx_row_fill(rowbuf, 9, 3, C_GREEN);
        }
    }

    gfx_row_rect(rowbuf, y, 140, 36, 172, 192, C_CARD,
                 in_right ? C_GREEN : C_BORDER);
    gfx_row_text(rowbuf, y, 152, 48, ITEMS[row], C_GREEN);
    if (y == 61) gfx_row_fill(rowbuf, 152, 148, C_BORDER);
    if (y >= 62 && y <= 226)
        render_right(rowbuf, y);
}

static void set_row_dirty(uint8_t old, uint8_t nw)
{
    int oy = row_y(old), ny = row_y(nw);
    ui_dirty_rows((oy < ny ? oy : ny) - 2, (oy > ny ? oy : ny) + 28);
    dirty_panel();
}

static void settings_adjust_draft(int dir)
{
    if (row == 0u) {
        int v = ui_clamp((int)draft + dir, 1, 8);
        if (v == draft) { ui_toast(dir > 0 ? "MAX" : "MIN", 600); return; }
        draft = (int16_t)v;
        ui_anim_set_speed(v);
        ui_dirty_rows(62, 226);
    } else if (row == 1u) {
        if (sub == 0u) {
            int v = ui_clamp((int)draft + dir * 5, 5, 100);
            if (v == draft) { ui_toast(dir > 0 ? "MAX" : "MIN", 600); return; }
            draft = (int16_t)v;
            ui_apply_brightness(v);
        } else {
            int v = ui_clamp((int)draft + dir, 0, 10);
            if (v == draft) { ui_toast(dir > 0 ? "MAX" : "MIN", 600); return; }
            draft = (int16_t)v;
            ui_apply_volume(v);
        }
        ui_dirty_rows(62, 226);
    } else if (row == 2u) {
        int v = ui_clamp((int)draft + dir, 0, 2);
        if (v == draft) { ui_toast(dir > 0 ? "MAX" : "MIN", 600); return; }
        draft = (int16_t)v;
        ui_dirty_rows(62, 226);
    } else if (row == 3u) {
        int v = ui_clamp((int)draft + dir, 0, 3);
        if (v == draft) { ui_toast(dir > 0 ? "MAX" : "MIN", 600); return; }
        draft = (int16_t)v;
        ui_dirty_rows(62, 226);
    }
}

static void settings_commit_exit(void)
{
    if (row == 0u) {
        CFG_BASE[CFG_SPEED] = (uint8_t)(SPEED_TAG | (uint8_t)draft);
        ui_anim_set_speed(draft);
        ui_save_settings();
    } else if (row == 1u) {
        ui_save_settings();
    } else if (row == 2u) {
        CFG_BASE[CFG_BOOT_START] = (uint8_t)draft;
        ui_save_settings();
    } else if (row == 3u) {
        CFG_BASE[CFG_AUTO_OFF] = (uint8_t)draft;
        ui_save_settings();
    }
    edit = 0;
    in_right = 0;
    prev_sig = set_sig();
    ui_dirty_rows(28, 228);
}

void ui_settings_confirm_reset(void)
{
    ui_reset_defaults();
    ui_anim_set_speed(ui_clamp(CFG_BASE[CFG_SPEED] & 0x0F, 1, 8));
    row = 0;
    in_right = 0;
    edit = 0;
    sub = 0;
    prev_sig = set_sig();
    ui_toast("RESET DONE", 1200);
    ui_dirty_rows(28, 228);
}

static void settings_event(uint8_t key)
{
    if (in_right) {
        if (edit) {
            if (key == KEY_UP) { settings_adjust_draft(1); return; }
            if (key == KEY_DOWN) { settings_adjust_draft(-1); return; }
            if (key == KEY_OK || key == KEY_LEFT || key == KEY_BACK) {
                settings_commit_exit();
                return;
            }
            return;
        }
        /* 右栏浏览 */
        if (row == 1u) {
            if (key == KEY_UP) {
                if (sub > 0u) { sub--; ui_dirty_rows(62, 226); }
            } else if (key == KEY_DOWN) {
                if (sub < 1u) { sub++; ui_dirty_rows(62, 226); }
            } else if (key == KEY_OK) {
                edit = 1;
                if (sub == 0u) draft = (int16_t)ui_clamp(CFG_BASE[CFG_BRIGHT], 5, 100);
                else draft = (int16_t)ui_clamp(CFG_BASE[CFG_VOL], 0, 10);
                orig = draft;
                ui_dirty_rows(62, 226);
            } else if (key == KEY_LEFT || key == KEY_BACK) {
                in_right = 0;
                ui_dirty_rows(28, 228);
            }
            return;
        }
        if (key == KEY_OK) {
            if (row == 0u) draft = (int16_t)ui_clamp(ui_anim_get_speed(), 1, 8);
            else if (row == 2u) draft = (int16_t)ui_clamp(CFG_BASE[CFG_BOOT_START], 0, 2);
            else if (row == 3u) draft = (int16_t)ui_clamp(CFG_BASE[CFG_AUTO_OFF], 0, 3);
            orig = draft;
            edit = 1;
            ui_dirty_rows(62, 226);
        } else if (key == KEY_LEFT || key == KEY_BACK) {
            in_right = 0;
            ui_dirty_rows(28, 228);
        }
        return;
    }

    /* 左栏 */
    if (key == KEY_UP) {
        if (row > 0u) {
            uint8_t old = row;
            row--;
            set_row_dirty(old, row);
        }
    } else if (key == KEY_DOWN) {
        if (row < 5u) {
            uint8_t old = row;
            row++;
            set_row_dirty(old, row);
        }
    } else if (key == KEY_OK || key == KEY_RIGHT) {
        if (row == 4u) {
            ui_nav(PAGE_ABOUT);
        } else if (row == 5u) {
            ui_modal_open(3u);
        } else {
            in_right = 1;
            edit = 0;
            sub = 0;
            if (row == 0u) {
                draft = (int16_t)ui_clamp(ui_anim_get_speed(), 1, 8);
                orig = draft;
                edit = 1;
            } else if (row == 2u) {
                draft = (int16_t)ui_clamp(CFG_BASE[CFG_BOOT_START], 0, 2);
                orig = draft;
                edit = 1;
            } else if (row == 3u) {
                draft = (int16_t)ui_clamp(CFG_BASE[CFG_AUTO_OFF], 0, 3);
                orig = draft;
                edit = 1;
            }
            ui_dirty_rows(28, 228);
        }
    } else if (key == KEY_BACK) {
        ui_menu_select_tool(2u);
        ui_nav(PAGE_MENU);
    }
}

#ifdef UI_HOST_TEST
void ui_host_reset_settings(void)
{
    row = 0; in_right = 0; edit = 0; sub = 0; draft = 0; orig = 0; prev_sig = 0;
}
#endif

const ui_page_t ui_page_settings = {
    settings_enter, settings_tick, settings_render, settings_event, settings_abort
};
