#include "ui.h"

static uint8_t anim_speed = 4u;
/* 速度档 1..8：越小越慢（时长百分比） */
static const uint8_t DUR_PCT[8] = { 180, 155, 130, 105, 85, 70, 58, 48 };
/* 连续跟踪指数趋近系数，档位 4 默认 72/256 */
static const uint8_t TRACK_ALPHA[8] = { 20, 32, 48, 72, 104, 144, 184, 224 };

void ui_anim_set_speed(int level)
{
    if (level < 1) level = 1;
    if (level > 8) level = 8;
    anim_speed = (uint8_t)level;
}

int ui_anim_get_speed(void)
{
    return (int)anim_speed;
}

int ui_anim_dur_ms(int base_ms)
{
    int ms;
    if (base_ms < 1) base_ms = 1;
    ms = (base_ms * (int)DUR_PCT[anim_speed - 1u] + 50) / 100;
    if (ms < 16) ms = 16;
    if (ms > 500) ms = 500;
    return ms;
}

static int cube_q8(int v)
{
    int v2 = (v * v) >> 8;
    return (v2 * v) >> 8;
}

int ui_ease_q8(int t_q8, uint8_t kind)
{
    if (t_q8 <= 0) return 0;
    if (t_q8 >= 256) return 256;
    if (kind == UI_EASE_OUT) {
        int u = 256 - t_q8;
        return 256 - cube_q8(u);
    }
    if (kind == UI_EASE_BACK) {
        /* 1 + c3*x^3 + c1*x^2, x = t-1, c1=1.70158, c3=2.70158 */
        int x = t_q8 - 256;
        int x2 = (x * x) >> 8;
        int x3 = (x2 * x) >> 8;
        return 256 + ((x3 * 692) >> 8) + ((x2 * 436) >> 8);
    }
    if (kind == UI_EASE_INOUT) {
        if (t_q8 < 128) return cube_q8(t_q8) * 4;
        return 256 - cube_q8(256 - t_q8) * 4;
    }
    return t_q8;
}

void ui_anim_set(ui_anim_t *a, int px)
{
    a->cur = (int16_t)(px * 16);
    a->from = a->cur;
    a->target = a->cur;
    a->t0 = (uint16_t)ui_now_ms;
    a->dur = 0u;
    a->kind = UI_EASE_OUT;
}

void ui_anim_start(ui_anim_t *a, int px, uint8_t ease, int base_ms)
{
    int ms = ui_anim_dur_ms(base_ms);
    a->from = a->cur;
    a->target = (int16_t)(px * 16);
    a->t0 = (uint16_t)ui_now_ms;
    a->dur = (uint8_t)((ms + 1) >> 1);
    if (a->dur < 1u) a->dur = 1u;
    a->kind = ease;
}

int ui_anim_px(const ui_anim_t *a)
{
    return (int)(a->cur >> 4);
}

int ui_anim_busy(const ui_anim_t *a)
{
    return a->cur != a->target;
}

int ui_anim_step(ui_anim_t *a)
{
    int old = a->cur;
    uint16_t elapsed;
    int e;

    if (a->cur == a->target)
        return 0;
    elapsed = (uint16_t)((uint16_t)ui_now_ms - a->t0) >> 1;
    if (elapsed >= (uint16_t)a->dur) {
        a->cur = a->target;
        return old != a->cur;
    }
    if (a->dur == 0u) {
        a->cur = a->target;
        return old != a->cur;
    }
    e = ui_ease_q8((int)((elapsed * 256u) / a->dur), a->kind);
    a->cur = (int16_t)((int)a->from + (((int)a->target - (int)a->from) * e >> 8));
    return old != a->cur;
}

int ui_progress(uint16_t t0, int delay_ms, int base_ms)
{
    uint16_t el = (uint16_t)((uint16_t)ui_now_ms - t0);
    int dur = ui_anim_dur_ms(base_ms);
    if (el <= (uint16_t)delay_ms) return 0;
    el = (uint16_t)(el - (uint16_t)delay_ms);
    if ((int)el >= dur) return 256;
    return (int)(((uint32_t)el * 256u) / (uint32_t)dur);
}

int ui_smooth_to(int16_t *cur, int target, uint8_t shift)
{
    int d = target - (int)*cur;
    int alpha;
    int step;

    if (d == 0) return 0;
    alpha = TRACK_ALPHA[anim_speed - 1u];
    if (shift > 2u) alpha >>= (shift - 2u);
    if (alpha < 8) alpha = 8;
    step = (d * alpha) >> 8;
    if (step == 0) step = (d > 0) ? 1 : -1;
    if (d > 0 && step > d) step = d;
    if (d < 0 && step < d) step = d;
    *cur = (int16_t)((int)*cur + step);
    return 1;
}
