#include "ui.h"

static uint8_t sg_focus;       /* 0 = 左卡, 1..4 = 右列行 */
static uint8_t sg_last_row = 1;
static uint8_t sg_edit;
static uint8_t sg_place;       /* 0..4 -> 1..10000 */
static uint32_t sg_draft;
static int16_t duty_w, amp_w;
static uint16_t preview_t0;
static uint8_t preview_anim;
static uint8_t prev_wave;
static uint16_t prev_sig;

static const uint32_t PLACE[5] = { 1u, 10u, 100u, 1000u, 10000u };

static int focus_row_y(int row) { return 38 + (row - 1) * 48; }

static void focus_rect(uint8_t f, int *x, int *y, int *w, int *h)
{
    if (f == 0u) {
        *x = 8; *y = 38; *w = 126; *h = 190;
    } else {
        *x = 144; *y = focus_row_y((int)f); *w = 168; *h = 42;
    }
}

static void dirty_focus_one(uint8_t f)
{
    int x, y, w, h;
    focus_rect(f, &x, &y, &w, &h);
    ui_dirty_rows(y, y + h - 1);
}

static void dirty_focus_change(uint8_t oldf, uint8_t newf)
{
    dirty_focus_one(oldf);
    dirty_focus_one(newf);
}

static uint32_t sg_freq(void)
{
    return *(volatile uint32_t *)(CFG_BASE + CFG_SG_FREQ);
}

static uint8_t row_value_u8(int row)
{
    if (row == 1) return CFG_BASE[CFG_SG_WAVE];
    if (row == 3) return CFG_BASE[CFG_SG_DUTY];
    return CFG_BASE[CFG_SG_AMP];
}

static uint16_t sg_sig(void)
{
    uint16_t h = (uint16_t)ui_sg_output_state();
    h = (uint16_t)(h * 33u + CFG_BASE[CFG_SG_WAVE]);
    uint32_t f = sg_freq();
    h = (uint16_t)(h * 33u + (uint8_t)(f & 0xFFu));
    h = (uint16_t)(h * 33u + (uint8_t)((f >> 8) & 0xFFu));
    h = (uint16_t)(h * 33u + CFG_BASE[CFG_SG_DUTY]);
    h = (uint16_t)(h * 33u + CFG_BASE[CFG_SG_AMP]);
    return h;
}

static void dirty_row(int row)
{
    if (row >= 1 && row <= 4) {
        int y = focus_row_y(row);
        ui_dirty_rows(y, y + 41);
        if (row == 3) ui_dirty_rows(150, 163);
        if (row == 4) ui_dirty_rows(198, 211);
    }
}

static void dirty_output_state(void)
{
    ui_dirty_rows(0, 27);
    ui_dirty_rows(80, 164);
    ui_dirty_rows(170, 216);
}

static void dirty_preview_anim_start(void)
{
    preview_t0 = (uint16_t)ui_now_ms;
    preview_anim = 1u;
    ui_dirty_rows(80, 164);
}

static void sg_enter(void)
{
    sg_focus = 0;
    sg_edit = 0;
    sg_place = 0;
    duty_w = (int16_t)(ui_clamp(CFG_BASE[CFG_SG_DUTY], 0, 100) * 62 / 100);
    amp_w = (int16_t)(ui_clamp(CFG_BASE[CFG_SG_AMP], 0, 33) * 62 / 33);
    preview_t0 = (uint16_t)ui_now_ms;
    preview_anim = 1u;
    prev_wave = CFG_BASE[CFG_SG_WAVE];
    prev_sig = sg_sig();
}

static void sg_abort(void)
{
    if (sg_edit) {
        sg_edit = 0;
        if (sg_focus) dirty_row((int)sg_focus);
    }
}

static void sg_tick(void)
{
    int duty_t = (sg_edit && sg_focus == 3u) ?
                 (ui_clamp((int)sg_draft, 0, 100) * 62 / 100) :
                 (ui_clamp(CFG_BASE[CFG_SG_DUTY], 0, 100) * 62 / 100);
    int amp_t = (sg_edit && sg_focus == 4u) ?
                (ui_clamp((int)sg_draft, 0, 33) * 62 / 33) :
                (ui_clamp(CFG_BASE[CFG_SG_AMP], 0, 33) * 62 / 33);
    if (ui_smooth_to(&duty_w, duty_t, 2)) ui_dirty_rows(150, 163);
    if (ui_smooth_to(&amp_w, amp_t, 2)) ui_dirty_rows(198, 211);

    if (preview_anim) {
        int dur = ui_anim_dur_ms(150);
        if ((uint16_t)((uint16_t)ui_now_ms - preview_t0) >= (uint16_t)dur) {
            preview_anim = 0;
            ui_dirty_rows(80, 164);
        } else {
            ui_dirty_rows(80, 164);
        }
    }

    uint8_t wave = CFG_BASE[CFG_SG_WAVE];
    if (wave > 13u) wave = 0u;
    if (wave != prev_wave) {
        prev_wave = wave;
        dirty_preview_anim_start();
    }
    uint16_t s = sg_sig();
    if (s != prev_sig) {
        prev_sig = s;
        ui_dirty_rows(28, 239);
    }
}

static int preview_y(int i, int q)
{
    int idx = (i * 688) >> 8;
    if (idx > 300) idx = 300;
    uint32_t v = SIG_WAVE[idx];
    if (v > 4095u) v = 4095u;
    int yv = 72 - (int)((v * 64u) >> 12);
    if (yv < 6) yv = 6;
    if (yv > 74) yv = 74;
    return 40 + (((yv - 40) * q) >> 8);
}

static void sg_render(uint16_t *row, int y)
{
    uint8_t en = ui_sg_output_state();
    int wave_idx = CFG_BASE[CFG_SG_WAVE];
    if (wave_idx > 13) wave_idx = 0;
    uint8_t duty = CFG_BASE[CFG_SG_DUTY];
    if (duty > 100u) duty = 50u;
    uint8_t amp = CFG_BASE[CFG_SG_AMP];
    if (amp > 33u) amp = 30u;

    if (y < 28) {
        const char *badge = en == 1u ? "ON" : (en == 0u ? "OFF" : "UNKNOWN");
        gfx_page_header_row(row, y, "SIGNAL GENERATOR", badge,
                            en == 1u ? C_CARD_ACT : C_WARN_BG,
                            en == 1u ? C_GREEN : C_AMBER);
        return;
    }
    gfx_row_clear(row, C_BG);

    /* 左卡：预览与输出状态 */
    gfx_row_rect(row, y, 8, 38, 126, 190, C_CARD, C_BORDER);
    gfx_row_text(row, y, 18, 48, "PREVIEW", C_DIM);
    gfx_row_text(row, y, 18, 62, ui_wave_str(wave_idx), C_GREEN);
    gfx_row_rect(row, y, 15, 82, 112, 80, C_BG, C_BORDER);
    if (y == 122) {
        for (int gx = 17; gx < 125; gx += 4) gfx_row_fill(row, gx, 2, C_AXIS);
    }
    if (y >= 84 && y <= 160) {
        int ly = y - 82;
        int q = 256;
        if (preview_anim) {
            q = ui_progress(preview_t0, 0, 150);
            q = ui_ease_q8(q, UI_EASE_OUT);
        }
        if (q < 0) q = 0;
        if (q > 256) q = 256;
        int limit = (112 * q) >> 8;
        if (limit > 111) limit = 111;
        for (int i = 0; i < limit; i++) {
            int y0 = preview_y(i, q);
            int y1 = preview_y(i + 1, q);
            if (y0 > y1) { int t = y0; y0 = y1; y1 = t; }
            int gx = 16 + i;
            if (ly >= y0 && ly <= y1) row[gx] = en == 1u ? C_GREEN : C_BLUE;
            else if (ly == y0 - 1 || ly == y1 + 1) row[gx] = en == 1u ? C_HALO : C_GRID;
        }
        if (preview_anim && limit < 112) {
            int gx = 16 + limit;
            if (gx < 125 && y >= 86 && y <= 158) row[gx] = C_GREEN;
        }
    }
    gfx_row_rect(row, y, 18, 174, 106, 40,
                 en == 1u ? C_CARD_ACT : C_WARN_BG, en == 1u ? C_GREEN : C_AMBER);
    gfx_row_text(row, y, 28, 182, "OUTPUT", C_DIM);
    gfx_row_text(row, y, 28, 196,
                 en == 1u ? "ACTIVE" : (en == 0u ? "MUTED" : "UNKNOWN"),
                 en == 1u ? C_GREEN : C_AMBER);

    /* 右列四行 */
    for (int k = 1; k <= 4; k++) {
        int cy = focus_row_y(k);
        gfx_row_rect(row, y, 144, cy, 168, 42, C_CARD, C_BORDER);
        static const char *const LABELS[5] = {
            0, "WAVEFORM", "FREQUENCY", "DUTY CYCLE", "AMPLITUDE"
        };
        gfx_row_text(row, y, 155, cy + 8, LABELS[k], C_DIM);

        int editing = (sg_edit && sg_focus == (uint8_t)k);
        if (k == 2) {
            if (editing) {
                char digits[10];
                uint32_t v = sg_draft, t = sg_draft;
                int nd = 1;
                while (t >= 10u) { t /= 10u; nd++; }
                if (nd < (int)sg_place + 1) nd = (int)sg_place + 1;
                if (nd > 5) nd = 5;
                for (int i = nd - 1; i >= 0; i--) { digits[i] = (char)('0' + (v % 10u)); v /= 10u; }
                digits[nd] = 'H'; digits[nd + 1] = 'z'; digits[nd + 2] = '\0';
                int vw = gfx_text_w(digits);
                gfx_row_text(row, y, 148, cy + 21, "<", C_GREEN);
                gfx_row_text(row, y, 158, cy + 21, digits, C_GREEN);
                gfx_row_text(row, y, 158 + vw + 4, cy + 21, ">", C_GREEN);
                int digit_idx = nd - 1 - (int)sg_place;
                if (digit_idx < 0) digit_idx = 0;
                int dx = 158 + digit_idx * 6;
                if (y == cy + 29) gfx_row_fill(row, dx, 5, C_GREEN);
            } else {
                char fb[18];
                ui_fmt_freq_brief(fb, sg_freq());
                gfx_row_text(row, y, 155, cy + 21, fb, C_TEXT);
            }
        } else {
            char buf[28];
            const char *val;
            if (k == 1) {
                val = ui_wave_str(editing ? (int)sg_draft : wave_idx);
            } else if (k == 3) {
                char pb[8];
                ui_fmt_pct(pb, (uint8_t)(editing ? sg_draft : duty));
                int i = 0; while (pb[i]) { buf[i] = pb[i]; i++; } buf[i] = '\0';
                val = buf;
            } else {
                char ab[8];
                ui_fmt_amp(ab, (uint8_t)(editing ? sg_draft : amp));
                int i = 0; while (ab[i]) { buf[i] = ab[i]; i++; } buf[i] = '\0';
                val = buf;
            }
            if (editing) {
                gfx_row_text(row, y, 148, cy + 21, "<", C_GREEN);
                gfx_row_text(row, y, 158, cy + 21, val, C_GREEN);
                gfx_row_text(row, y, 158 + gfx_text_w(val) + 4, cy + 21, ">", C_GREEN);
            } else {
                gfx_row_text(row, y, 155, cy + 21, val, C_TEXT);
            }
        }
        if (k == 3 || k == 4) {
            int bx = 236, by = cy + 18, bw = 66, bh = 10;
            gfx_row_rect(row, y, bx, by, bw, bh, C_BG, C_BORDER);
            int fill = k == 3 ? duty_w : amp_w;
            if (fill > bw - 4) fill = bw - 4;
            if (y >= by + 2 && y < by + bh - 2 && fill > 0)
                gfx_row_fill(row, bx + 2, fill, k == 3 ? C_BLUE : C_GREEN);
        }
    }

    /* 焦点框（直接落位，不做跨区形变） */
    {
        int fx, fy, fw, fh;
        focus_rect(sg_focus, &fx, &fy, &fw, &fh);
        if (y >= fy && y < fy + fh) {
            if (y == fy || y == fy + fh - 1) {
                if (fw > 0 && fx >= 0 && fx + fw <= SCR_W)
                    gfx_row_fill(row, fx, fw, C_GREEN);
            } else {
                if (fx >= 0 && fx < SCR_W) row[fx] = C_GREEN;
                if (fx + fw - 1 >= 0 && fx + fw - 1 < SCR_W) row[fx + fw - 1] = C_GREEN;
                if (fw > 8 && y >= fy + 4 && y < fy + fh - 4 && fx + 3 < SCR_W)
                    gfx_row_fill(row, fx + 1, 2, C_GREEN);
            }
        }
    }
}

static void sg_toggle_output(void)
{
    uint8_t out = (uint8_t)ui_sg_output_state();
    int target = (out == 1u) ? 0 : 1;
    if (!ui_apply_sg_output(target))
        ui_toast("OUTPUT ERROR", 1200);
    prev_sig = sg_sig();
    dirty_output_state();
}

void ui_siggen_confirm_enable(void)
{
    if (!ui_apply_sg_output(1))
        ui_toast("OUTPUT ERROR", 1200);
    prev_sig = sg_sig();
    dirty_output_state();
}

void ui_siggen_confirm_stop_exit(void)
{
    if (ui_apply_sg_output(0)) {
        ui_menu_select_tool(1u);
        ui_nav(PAGE_MENU);
    } else {
        ui_toast("OUTPUT ERROR", 1200);
        prev_sig = sg_sig();
        dirty_output_state();
    }
}

static void sg_adjust_draft(int dir)
{
    int changed = 0;
    if (sg_focus == 1u) {
        int v = ui_clamp((int)sg_draft + dir, 0, 13);
        if ((uint32_t)v == sg_draft) ui_toast(dir > 0 ? "MAX" : "MIN", 600);
        else { sg_draft = (uint32_t)v; changed = 1; }
    } else if (sg_focus == 2u) {
        uint32_t step = PLACE[sg_place];
        uint32_t v = sg_draft;
        if (dir > 0) {
            if (v > 10000u - step) v = 10000u;
            else v += step;
        } else {
            if (v <= step) v = 1u;
            else v -= step;
        }
        if (v == sg_draft) ui_toast(dir > 0 ? "MAX" : "MIN", 600);
        else { sg_draft = v; changed = 1; }
    } else if (sg_focus == 3u) {
        int v = ui_clamp((int)sg_draft + dir, 0, 100);
        if ((uint32_t)v == sg_draft) ui_toast(dir > 0 ? "MAX" : "MIN", 600);
        else { sg_draft = (uint32_t)v; changed = 1; }
    } else if (sg_focus == 4u) {
        int v = ui_clamp((int)sg_draft + dir, 0, 33);
        if ((uint32_t)v == sg_draft) ui_toast(dir > 0 ? "MAX" : "MIN", 600);
        else { sg_draft = (uint32_t)v; changed = 1; }
    }
    if (changed) dirty_row((int)sg_focus);
}

static void sg_commit_edit(void)
{
    int row = (int)sg_focus;
    int ok = 0;
    if (row == 1) ok = ui_apply_sg_field(1, sg_draft);
    else if (row == 2) ok = ui_apply_sg_field(2, sg_draft);
    else if (row == 3) ok = ui_apply_sg_field(3, sg_draft);
    else if (row == 4) ok = ui_apply_sg_field(4, sg_draft);
    if (!ok) ui_toast("APPLY FAILED", 1200);
    sg_edit = 0;
    prev_sig = sg_sig();
    dirty_row(row);
    if (ok) {
        if (row == 1) {
            ui_dirty_rows(56, 70);
            dirty_preview_anim_start();
        } else if (row == 3 || row == 4) {
            dirty_preview_anim_start();
        }
    }
}

static void sg_event(uint8_t key)
{
    uint8_t out = (uint8_t)ui_sg_output_state();

    if (sg_edit) {
        if (key == KEY_UP) { sg_adjust_draft(1); return; }
        if (key == KEY_DOWN) { sg_adjust_draft(-1); return; }
        if (sg_focus == 2u) {
            if (key == KEY_LEFT) {
                if (sg_place < 4u) { sg_place++; dirty_row(2); }
                return;
            }
            if (key == KEY_RIGHT) {
                if (sg_place > 0u) { sg_place--; dirty_row(2); }
                return;
            }
        } else {
            if (key == KEY_LEFT) { sg_adjust_draft(-1); return; }
            if (key == KEY_RIGHT) { sg_adjust_draft(1); return; }
        }
        if (key == KEY_OK) { sg_commit_edit(); return; }
        if (key == KEY_BACK) {
            sg_edit = 0;
            dirty_row((int)sg_focus);
            return;
        }
        if (key == KEY_RUN) {
            if (out == 0u) sg_commit_edit();
            sg_toggle_output();
            return;
        }
        return;
    }

    if (key == KEY_LEFT) {
        if (sg_focus != 0u) {
            uint8_t old = sg_focus;
            sg_last_row = old;
            sg_focus = 0;
            dirty_focus_change(old, 0);
        }
    } else if (key == KEY_RIGHT) {
        if (sg_focus == 0u) {
            sg_focus = sg_last_row;
            dirty_focus_change(0, sg_focus);
        }
    } else if (key == KEY_UP) {
        if (sg_focus > 1u) {
            uint8_t old = sg_focus;
            sg_focus--;
            dirty_focus_change(old, sg_focus);
        }
    } else if (key == KEY_DOWN) {
        if (sg_focus >= 1u && sg_focus < 4u) {
            uint8_t old = sg_focus;
            sg_focus++;
            dirty_focus_change(old, sg_focus);
        }
    } else if (key == KEY_OK) {
        if (sg_focus == 0u) {
            if (out == 1u) {
                sg_toggle_output();
            } else if (out == 0u) {
                ui_modal_open(1u);
            } else {
                sg_toggle_output();
            }
        } else {
            if (out != 0u) {
                ui_toast("STOP OUTPUT FIRST", 1200);
            } else {
                sg_edit = 1u;
                sg_place = 0u;
                if (sg_focus == 2u) sg_draft = sg_freq();
                else sg_draft = row_value_u8((int)sg_focus);
                dirty_row((int)sg_focus);
            }
        }
    } else if (key == KEY_RUN) {
        sg_toggle_output();
    } else if (key == KEY_BACK) {
        if (out != 0u) {
            ui_modal_open(2u);
        } else {
            ui_menu_select_tool(1u);
            ui_nav(PAGE_MENU);
        }
    }
}

#ifdef UI_HOST_TEST
void ui_host_reset_siggen(void)
{
    sg_focus = 0; sg_last_row = 1; sg_edit = 0; sg_place = 0; sg_draft = 0;
    duty_w = 0; amp_w = 0; preview_t0 = 0; preview_anim = 0; prev_wave = 0xFF; prev_sig = 0;
}
#endif

const ui_page_t ui_page_siggen = {
    sg_enter, sg_tick, sg_render, sg_event, sg_abort
};
