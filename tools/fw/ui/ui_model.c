#include "ui.h"

#define KEY_QUEUE       0x2000A53Eu
#define UI_EVENT_Q      0x2000A528u
#define ORIG_VGAIN      0x08008754u
#define ORIG_TB_APPLY   0x0801B090u
#define ORIG_CPL_APPLY  0x080086CCu
#define ORIG_VPOS_APPLY 0x08012810u
#define ORIG_BRIGHT     0x0801B4A4u
#define ORIG_VOL_APPLY  0x08008BA0u
#define ORIG_SG_TABLE   0x080164E8u
#define ORIG_SG_FREQ    0x080161FCu
#define ORIG_SG_IO      0x080191C0u
#define ORIG_SG_APPLY   0x08016328u
#define ORIG_SAVE       0x0801A268u
#define ORIG_KEY1       0x0800A975u
#define ORIG_KEY2       0x0800ABADu
#define ORIG_KEY6       0x08009571u
#define ORIG_KEY13      0x0800A539u

static const char *const VOLT_STR[9] = {
    "10mV", "20mV", "50mV", "100mV", "200mV", "500mV", "1V", "2V", "5V"
};
static const char *const TB_STR[24] = {
    "500ns", "1us", "2.5us", "5us", "10us", "20us", "50us", "100us",
    "200us", "500us", "1ms", "2ms", "5ms", "10ms", "20ms", "50ms",
    "100ms", "200ms", "500ms", "1s", "2s", "5s", "10s", "20s"
};
static const char *const WAVE_STR[14] = {
    "Sine", "Square", "Sawtooth", "Half-Wave", "Full-Wave", "Step",
    "Rev-Step", "Noise", "Exp-Up", "Exp-Down", "DC Level", "Multi-Tone",
    "Sinc Pulse", "Lorentz"
};
static const char *const BOOT_STR[3] = { "OFF", "OSCILLOSCOPE", "SIGNAL GEN" };
static const char *const AUTO_STR[4] = { "OFF", "15min", "30min", "1hour" };

int ui_read_u8(int off) { return (int)CFG_BASE[off]; }
int ui_read_u16(int off)
{
    return (int)(uint16_t)CFG_BASE[off] | ((int)(uint16_t)CFG_BASE[off + 1] << 8);
}
int ui_read_s16(int off) { return (int)(int16_t)ui_read_u16(off); }
int ui_read_s8(int off) { return (int)(int8_t)CFG_BASE[off]; }
void ui_write_u8(int off, uint8_t v) { CFG_BASE[off] = v; }
void ui_write_u16(int off, uint16_t v)
{
    CFG_BASE[off] = (uint8_t)(v & 0xFFu);
    CFG_BASE[off + 1] = (uint8_t)(v >> 8);
}

int ui_clamp(int v, int lo, int hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

void ui_push_event(uint8_t ev)
{
    ((void (*)(uint32_t, uint32_t))(0x080188E8u | 1u))((uint32_t)UI_EVENT_Q, (uint32_t)ev);
}

static void push_display_events(void)
{
    ui_push_event(3u);
    ui_push_event(1u);
}

void ui_apply_volt(int idx)
{
    idx = ui_clamp(idx, 0, 8);
    CFG_BASE[CFG_VOLT] = (uint8_t)idx;
    ((void (*)(uint32_t))(ORIG_VGAIN | 1u))((uint32_t)idx);
    ((void (*)(uint32_t))(ORIG_VPOS_APPLY | 1u))((uint32_t)idx);
    push_display_events();
}

void ui_apply_timebase(int idx)
{
    idx = ui_clamp(idx, 0, 23);
    CFG_BASE[CFG_TB] = (uint8_t)idx;
    ((void (*)(uint32_t))(ORIG_TB_APPLY | 1u))((uint32_t)idx);
    push_display_events();
}

void ui_apply_probe(int idx)
{
    idx = ui_clamp(idx, 0, 1);
    CFG_BASE[CFG_PROBE] = (uint8_t)idx;
    push_display_events();
}

void ui_apply_cpl(int idx)
{
    idx = ui_clamp(idx, 0, 1);
    CFG_BASE[CFG_CPL] = (uint8_t)idx;
    ((void (*)(void))(ORIG_CPL_APPLY | 1u))();
    push_display_events();
}

void ui_apply_vert_pos(int val)
{
    val = ui_clamp(val, -100, 100);
    CFG_BASE[CFG_VERT_POS] = (uint8_t)(int8_t)val;
    ((void (*)(uint32_t))(ORIG_VPOS_APPLY | 1u))((uint32_t)(uint8_t)CFG_BASE[CFG_VOLT]);
    ui_push_event(1u);
}

void ui_apply_horiz_pos(int val)
{
    val = ui_clamp(val, -150, 150);
    ui_write_u16(CFG_HORIZ_POS, (uint16_t)(int16_t)val);
    ui_push_event(1u);
}

void ui_apply_trig_level(int val)
{
    val = ui_clamp(val, -100, 100);
    ui_write_u16(CFG_TRIG_LEVEL, (uint16_t)(int16_t)val);
    ui_push_event(1u);
}

void ui_apply_trig_mode(int mode)
{
    mode = ui_clamp(mode, 0, 2);
    CFG_BASE[CFG_TRIG_MODE] = (uint8_t)mode;
    ui_push_event(2u);
}

void ui_apply_trig_edge(int edge)
{
    edge = ui_clamp(edge, 0, 1);
    CFG_BASE[CFG_TRIG_EDGE] = (uint8_t)edge;
    ui_push_event(2u);
}

void ui_apply_brightness(int val)
{
    val = ui_clamp(val, 5, 100);
    CFG_BASE[CFG_BRIGHT] = (uint8_t)val;
    ((void (*)(uint32_t, uint32_t))(ORIG_BRIGHT | 1u))(0x40000800u, (uint32_t)val);
}

void ui_apply_volume(int val)
{
    val = ui_clamp(val, 0, 10);
    CFG_BASE[CFG_VOL] = (uint8_t)val;
    ((void (*)(void))(ORIG_VOL_APPLY | 1u))();
}

int ui_charging(void)
{
    return ((*(volatile uint32_t *)0x40020410u) & 0x200u) == 0u;
}

int ui_sg_output_state(void)
{
    uint8_t v = CFG_BASE[CFG_SG_EN];
    if (v == 0u) return 0;
    if (v == 1u) return 1;
    return 2;
}

int ui_apply_sg_output(int on)
{
    on = on ? 1 : 0;
    CFG_BASE[CFG_SG_EN] = (uint8_t)on;
    ((void (*)(void))(ORIG_SG_IO | 1u))();
    ((void (*)(void))(ORIG_SG_APPLY | 1u))();
    ((void (*)(void))(ORIG_SG_FREQ | 1u))();
    ui_push_event(5u);
    return CFG_BASE[CFG_SG_EN] == (uint8_t)on;
}

int ui_apply_sg_field(int which, uint32_t val)
{
    if (which == 1) {
        val = val > 13u ? 13u : val;
        CFG_BASE[CFG_SG_WAVE] = (uint8_t)val;
        ((void (*)(void))(ORIG_SG_TABLE | 1u))();
        return CFG_BASE[CFG_SG_WAVE] == (uint8_t)val;
    }
    if (which == 2) {
        if (val < 1u) val = 1u;
        if (val > 10000u) val = 10000u;
        *(volatile uint32_t *)(CFG_BASE + CFG_SG_FREQ) = val;
        ((void (*)(void))(ORIG_SG_FREQ | 1u))();
        return *(volatile uint32_t *)(CFG_BASE + CFG_SG_FREQ) == val;
    }
    if (which == 3) {
        val = val > 100u ? 100u : val;
        CFG_BASE[CFG_SG_DUTY] = (uint8_t)val;
        ((void (*)(void))(ORIG_SG_TABLE | 1u))();
        return CFG_BASE[CFG_SG_DUTY] == (uint8_t)val;
    }
    if (which == 4) {
        val = val > 33u ? 33u : val;
        CFG_BASE[CFG_SG_AMP] = (uint8_t)val;
        ((void (*)(void))(ORIG_SG_TABLE | 1u))();
        return CFG_BASE[CFG_SG_AMP] == (uint8_t)val;
    }
    return 0;
}

void ui_run_toggle(void)
{
    ((void (*)(void))(ORIG_KEY2))();
}

void ui_auto_set(void)
{
    ((void (*)(void))(ORIG_KEY6))();
}

void ui_calibrate(void)
{
    ((void (*)(void))(ORIG_KEY13))();
}

void ui_power_off(void)
{
    ((void (*)(void))(ORIG_KEY1))();
}

void ui_save_settings(void)
{
    uint8_t snap[80];
    for (int i = 0; i < 80; i++) snap[i] = 0u;
    snap[0] = 0x55u;
    snap[1] = CFG_BASE[CFG_CPL];
    snap[2] = CFG_BASE[CFG_VOLT];
    snap[3] = CFG_BASE[CFG_VERT_POS];
    snap[4] = CFG_BASE[CFG_PROBE];
    snap[5] = CFG_BASE[CFG_TRIG_MODE];
    snap[6] = CFG_BASE[CFG_TRIG_EDGE];
    snap[7] = CFG_BASE[CFG_TB];
    snap[8] = CFG_BASE[CFG_SLOT];
    snap[9] = CFG_BASE[0x54];
    for (int i = 0; i < 10; i++) {
        snap[10 + i * 2] = CFG_BASE[0x10 + i * 2];
        snap[11 + i * 2] = CFG_BASE[0x10 + i * 2 + 1];
    }
    snap[30] = 0u;
    snap[31] = 0u;
    snap[32] = CFG_BASE[CFG_HORIZ_POS];
    snap[33] = CFG_BASE[CFG_HORIZ_POS + 1];
    snap[34] = CFG_BASE[CFG_TRIG_LEVEL];
    snap[35] = CFG_BASE[CFG_TRIG_LEVEL + 1];
    snap[36] = CFG_BASE[CFG_SG_EN];
    snap[37] = CFG_BASE[CFG_SG_WAVE];
    snap[38] = CFG_BASE[CFG_SG_DUTY];
    snap[39] = CFG_BASE[CFG_SG_AMP];
    snap[40] = CFG_BASE[CFG_SG_FREQ];
    snap[41] = CFG_BASE[CFG_SG_FREQ + 1];
    snap[42] = CFG_BASE[CFG_SG_FREQ + 2];
    snap[43] = CFG_BASE[CFG_SG_FREQ + 3];
    snap[44] = CFG_BASE[0x67];
    snap[45] = CFG_BASE[CFG_BRIGHT];
    snap[46] = CFG_BASE[CFG_VOL];
    snap[47] = CFG_BASE[CFG_SPEED];
    snap[48] = CFG_BASE[CFG_BOOT_START];
    snap[49] = CFG_BASE[CFG_AUTO_OFF];
    ((void (*)(const void *))(ORIG_SAVE | 1u))(snap);
}

void ui_reset_defaults(void)
{
    CFG_BASE[CFG_CPL] = 0u;
    CFG_BASE[CFG_PROBE] = 0u;
    CFG_BASE[CFG_TRIG_MODE] = 1u;
    CFG_BASE[CFG_TRIG_EDGE] = 0u;
    CFG_BASE[CFG_SG_WAVE] = 0u;
    CFG_BASE[CFG_SG_DUTY] = 50u;
    CFG_BASE[CFG_SG_AMP] = 33u;
    *(volatile uint32_t *)(CFG_BASE + CFG_SG_FREQ) = 1000u;
    CFG_BASE[CFG_SPEED] = (uint8_t)(SPEED_TAG | 4u);
    CFG_BASE[CFG_BOOT_START] = 0u;
    CFG_BASE[CFG_AUTO_OFF] = 0u;
    CFG_BASE[CFG_MEAS_EN] = 1u;
    ui_anim_set_speed(4);
    ui_apply_sg_output(0);
    ui_apply_volt(5);
    ui_apply_timebase(9);
    ui_apply_cpl(0);
    ui_apply_probe(0);
    ui_apply_vert_pos(0);
    ui_apply_horiz_pos(0);
    ui_apply_trig_level(0);
    ui_apply_trig_mode(1);
    ui_apply_trig_edge(0);
    ui_apply_brightness(100);
    ui_apply_volume(5);
    ((void (*)(void))(ORIG_SG_TABLE | 1u))();
    ((void (*)(void))(ORIG_SG_FREQ | 1u))();
    ui_save_settings();
}

static char *put_u32(char *dst, uint32_t v)
{
    static const uint32_t POW10[8] = {
        10000000u, 1000000u, 100000u, 10000u, 1000u, 100u, 10u, 1u
    };
    int started = 0;
    for (int i = 0; i < 8; i++) {
        uint32_t p = POW10[i];
        int d = 0;
        while (v >= p) { v -= p; d++; }
        if (d || started || i == 7) {
            *dst++ = (char)('0' + d);
            started = 1;
        }
    }
    *dst = '\0';
    return dst;
}

void ui_fmt_u32(char *dst, uint32_t v) { (void)put_u32(dst, v); }

void ui_fmt_pct(char *dst, uint8_t v)
{
    if (v > 100u) v = 100u;
    char *p = put_u32(dst, v);
    *p++ = '%'; *p = '\0';
}

void ui_fmt_freq_brief(char *buf, uint32_t hz)
{
    if (hz >= 1000u) {
        uint32_t khz = hz / 1000u;
        uint32_t rem = hz % 1000u;
        char *p = put_u32(buf, khz);
        if (rem != 0u) {
            char frac[4];
            frac[0] = (char)('0' + (rem / 100u));
            frac[1] = (char)('0' + ((rem / 10u) % 10u));
            frac[2] = (char)('0' + (rem % 10u));
            int n = 3;
            while (n > 0 && frac[n - 1] == '0') n--;
            *p++ = '.';
            for (int i = 0; i < n; i++) *p++ = frac[i];
        }
        *p++ = 'k'; *p++ = 'H'; *p++ = 'z'; *p = '\0';
    } else {
        char *p = put_u32(buf, hz);
        *p++ = 'H'; *p++ = 'z'; *p = '\0';
    }
}

void ui_fmt_amp(char *buf, uint8_t dv)
{
    if (dv > 99u) dv = 99u;
    buf[0] = (char)('0' + (dv / 10u));
    buf[1] = '.';
    buf[2] = (char)('0' + (dv % 10u));
    buf[3] = 'V';
    buf[4] = '\0';
}

void ui_fmt_volt(char *buf, int idx)
{
    const char *s = VOLT_STR[ui_clamp(idx, 0, 8)];
    int i = 0;
    while (s[i]) { buf[i] = s[i]; i++; }
    buf[i] = '\0';
}

void ui_fmt_tb(char *buf, int idx)
{
    const char *s = TB_STR[ui_clamp(idx, 0, 23)];
    int i = 0;
    while (s[i]) { buf[i] = s[i]; i++; }
    buf[i] = '\0';
}

void ui_fmt_signed(char *buf, int v)
{
    if (v < 0) {
        *buf++ = '-';
        (void)put_u32(buf, (uint32_t)(-v));
    } else if (v > 0) {
        *buf++ = '+';
        (void)put_u32(buf, (uint32_t)v);
    } else {
        buf[0] = '0'; buf[1] = '\0';
    }
}

const char *ui_version_str(void)
{
    const char *s = (const char *)0x08035654u;
    if (s[0] == ':') s++;
    return s;
}

const char *ui_boot_str(int v) { return BOOT_STR[ui_clamp(v, 0, 2)]; }
const char *ui_autooff_str(int v) { return AUTO_STR[ui_clamp(v, 0, 3)]; }
const char *ui_wave_str(int i) { return WAVE_STR[ui_clamp(i, 0, 13)]; }

const char *ui_status_str(void)
{
    if ((CFG_BASE[CFG_RUN] & 1u) == 0u)
        return "HOLD";
    if ((CFG_BASE[CFG_TRIG_MODE] & 0xFFu) == 2u)
        return "ARM";
    return "RUN";
}

#ifndef UI_HOST_TEST
/* -Oz 偶尔会为结构体/数组拷贝生成对 __aeabi_memcpy 的调用；补丁不链接 libgcc。 */
void *__aeabi_memcpy(void *dst, const void *src, unsigned int n)
{
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;
    while (n--) *d++ = *s++;
    return dst;
}
#endif
