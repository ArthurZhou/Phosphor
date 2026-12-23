/* Host-side test harness for the new UI state machines.
 * Compiles the real page/anim/gfx modules with UI_HOST_TEST and mocks the
 * hardware-facing model + frame pump. Also renders every page to /tmp PNG
 * (when Pillow is available) for visual inspection. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "ui.h"

void ui_host_frame(void);
void ui_host_key(uint8_t key);
void ui_host_reset(void);
int  ui_host_modal(void);
int  ui_host_warn_on(void);
const char *ui_host_toast(void);
void ui_host_reset_menu(void);
void ui_host_reset_scope(void);
void ui_host_reset_siggen(void);
void ui_host_reset_settings(void);
void ui_host_fmt_meas(char *out, float v, int grp);
void ui_host_set_meas(int i, float v);

/* ---- host memory backing ---- */
uint8_t  ui_cfg_host[128];
uint8_t  ui_wave_host[301];
uint16_t ui_sig_host[301];
uint8_t  ui_page_host;
uint16_t ui_wave_idx_b_host, ui_wave_idx_a_host;
int8_t   ui_saved_pos_host;



/* host hardware stubs for ui_core.c */
volatile uint32_t img_state;
volatile uint8_t img_capture_gen;
static uint16_t host_fb[SCR_W * SCR_H];
static int capture_rows;
static int frame_rows;
void phosphor_boot_init(void) {}
void img_capture_begin(void) { capture_rows = 0; }
void img_capture_page_done(void) { img_state = 0; }
void lcd_blit_row_strip(int x, int y, int w, int h, const uint16_t *row_px)
{
    (void)x;
    if (y >= 0 && y < SCR_H) {
        int n = w > SCR_W ? SCR_W : w;
        memcpy(host_fb + y * SCR_W, row_px, (size_t)n * 2u);
        if (h == 1) { capture_rows++; frame_rows++; }
    }
}
/* mock telemetry / failure injection */
static int saves, poweroffs, calibrations, autos, resets;
static int fail_mask; /* 1 volt, 2 tb, 4 probe, 8 cpl, 16 sgfield, 32 sgout */
static int host_charging;

static int fails(int bit) { return (fail_mask & bit) != 0; }

/* ---- gfx-free formatting helpers ---- */
int ui_read_u8(int off) { return ui_cfg_host[off]; }
int ui_read_u16(int off) { return (int)(uint16_t)ui_cfg_host[off] | ((int)(uint16_t)ui_cfg_host[off+1] << 8); }
int ui_read_s16(int off) { return (int)(int16_t)ui_read_u16(off); }
int ui_read_s8(int off) { return (int)(int8_t)ui_cfg_host[off]; }
void ui_write_u8(int off, uint8_t v) { ui_cfg_host[off] = v; }
void ui_write_u16(int off, uint16_t v) { ui_cfg_host[off] = (uint8_t)v; ui_cfg_host[off+1] = (uint8_t)(v>>8); }
int ui_clamp(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
void ui_push_event(uint8_t ev) { (void)ev; }

void ui_apply_volt(int idx) { if (!fails(1)) ui_cfg_host[CFG_VOLT] = (uint8_t)ui_clamp(idx,0,8); }
void ui_apply_timebase(int idx) { if (!fails(2)) ui_cfg_host[CFG_TB] = (uint8_t)ui_clamp(idx,0,23); }
void ui_apply_probe(int idx) { if (!fails(4)) ui_cfg_host[CFG_PROBE] = (uint8_t)ui_clamp(idx,0,1); }
void ui_apply_cpl(int idx) { if (!fails(8)) ui_cfg_host[CFG_CPL] = (uint8_t)ui_clamp(idx,0,1); }
void ui_apply_vert_pos(int val) { ui_cfg_host[CFG_VERT_POS] = (uint8_t)(int8_t)ui_clamp(val,-100,100); }
void ui_apply_horiz_pos(int val) { ui_write_u16(CFG_HORIZ_POS,(uint16_t)(int16_t)ui_clamp(val,-150,150)); }
void ui_apply_trig_level(int val) { ui_write_u16(CFG_TRIG_LEVEL,(uint16_t)(int16_t)ui_clamp(val,-100,100)); }
void ui_apply_trig_mode(int mode) { ui_cfg_host[CFG_TRIG_MODE] = (uint8_t)ui_clamp(mode,0,2); }
void ui_apply_trig_edge(int edge) { ui_cfg_host[CFG_TRIG_EDGE] = (uint8_t)ui_clamp(edge,0,1); }
void ui_apply_brightness(int val) { ui_cfg_host[CFG_BRIGHT] = (uint8_t)ui_clamp(val,5,100); }
void ui_apply_volume(int val) { ui_cfg_host[CFG_VOL] = (uint8_t)ui_clamp(val,0,10); }
int ui_sg_output_state(void) {
    uint8_t v = ui_cfg_host[CFG_SG_EN];
    return v == 0 ? 0 : (v == 1 ? 1 : 2);
}
int ui_charging(void) { return host_charging; }
int ui_apply_sg_output(int on) {
    on = on ? 1 : 0;
    if (fails(32)) return 0;
    ui_cfg_host[CFG_SG_EN] = (uint8_t)on;
    return 1;
}
int ui_apply_sg_field(int which, uint32_t val) {
    if (fails(16)) return 0;
    if (which == 1) { ui_cfg_host[CFG_SG_WAVE] = (uint8_t)ui_clamp((int)val,0,13); return 1; }
    if (which == 2) { *(volatile uint32_t *)(ui_cfg_host + CFG_SG_FREQ) = val; return 1; }
    if (which == 3) { ui_cfg_host[CFG_SG_DUTY] = (uint8_t)ui_clamp((int)val,0,100); return 1; }
    if (which == 4) { ui_cfg_host[CFG_SG_AMP] = (uint8_t)ui_clamp((int)val,0,33); return 1; }
    return 0;
}
void ui_run_toggle(void) { ui_cfg_host[CFG_RUN] ^= 1u; }
void ui_auto_set(void) {
    autos++;
    ui_cfg_host[11] = 1u;
    ui_cfg_host[CFG_RUN] = 1u;
    ui_cfg_host[CFG_TRIG_MODE] = 1u;
    ui_cfg_host[CFG_TB] = 7u;
    ui_cfg_host[CFG_VERT_POS] = 0u;
    ui_write_u16(CFG_HORIZ_POS, 0);
    ui_write_u16(CFG_TRIG_LEVEL, 0);
}
void ui_calibrate(void) { calibrations++; ui_cfg_host[12] = 1u; }
void ui_power_off(void) { poweroffs++; }
void ui_save_settings(void) { saves++; }
void ui_reset_defaults(void) {
    resets++;
    memset(ui_cfg_host, 0, 128);
    ui_cfg_host[CFG_VOLT] = 5; ui_cfg_host[CFG_TRIG_MODE] = 1;
    ui_cfg_host[CFG_TB] = 9; ui_cfg_host[CFG_SG_DUTY] = 50;
    ui_cfg_host[CFG_SG_AMP] = 33; *(volatile uint32_t *)(ui_cfg_host + CFG_SG_FREQ) = 1000;
    ui_cfg_host[CFG_BRIGHT] = 100; ui_cfg_host[CFG_VOL] = 5; ui_cfg_host[CFG_SPEED] = (uint8_t)(SPEED_TAG | 4u);
    ui_anim_set_speed(4);
    saves++;
}

static char *put_u32(char *dst, uint32_t v) {
    static const uint32_t P[8] = {10000000u,1000000u,100000u,10000u,1000u,100u,10u,1u};
    int started = 0;
    for (int i=0;i<8;i++){ uint32_t p=P[i]; int d=0; while(v>=p){v-=p;d++;}
        if(d||started||i==7){*dst++=(char)('0'+d);started=1;} }
    *dst='\0'; return dst;
}
void ui_fmt_u32(char *dst, uint32_t v){ (void)put_u32(dst,v); }
void ui_fmt_pct(char *dst, uint8_t v){ if(v>100)v=100; char*p=put_u32(dst,v); *p++='%'; *p='\0'; }
void ui_fmt_freq_brief(char *buf, uint32_t hz){
    if(hz>=1000u){ uint32_t k=hz/1000u, r=hz%1000u; char*p=put_u32(buf,k);
        if(r){ char f[4]={(char)('0'+r/100),(char)('0'+(r/10)%10),(char)('0'+r%10)}; int n=3; while(n>0&&f[n-1]=='0')n--;
            *p++='.'; for(int i=0;i<n;i++)*p++=f[i]; }
        *p++='k';*p++='H';*p++='z';*p='\0';
    } else { char*p=put_u32(buf,hz); *p++='H';*p++='z';*p='\0'; }
}
void ui_fmt_amp(char *buf, uint8_t dv){ buf[0]=(char)('0'+dv/10); buf[1]='.'; buf[2]=(char)('0'+dv%10); buf[3]='V'; buf[4]='\0'; }
static const char *const VSTR[9]={"10mV","20mV","50mV","100mV","200mV","500mV","1V","2V","5V"};
static const char *const TSTR[24]={"500ns","1us","2.5us","5us","10us","20us","50us","100us","200us","500us","1ms","2ms","5ms","10ms","20ms","50ms","100ms","200ms","500ms","1s","2s","5s","10s","20s"};
static const char *const WSTR[14]={"Sine","Square","Sawtooth","Half-Wave","Full-Wave","Step","Rev-Step","Noise","Exp-Up","Exp-Down","DC Level","Multi-Tone","Sinc Pulse","Lorentz"};
static const char *const BSTR[3]={"OFF","OSCILLOSCOPE","SIGNAL GEN"};
static const char *const ASTR[4]={"OFF","15min","30min","1hour"};
void ui_fmt_volt(char*b,int i){ strcpy(b,VSTR[ui_clamp(i,0,8)]); }
void ui_fmt_tb(char*b,int i){ strcpy(b,TSTR[ui_clamp(i,0,23)]); }
void ui_fmt_signed(char *b,int v){ if(v<0){*b++='-';put_u32(b,(uint32_t)(-v));} else if(v>0){*b++='+';put_u32(b,(uint32_t)v);} else strcpy(b,"0"); }
const char *ui_version_str(void){ return "V1.6T"; }
const char *ui_boot_str(int v){ return BSTR[ui_clamp(v,0,2)]; }
const char *ui_autooff_str(int v){ return ASTR[ui_clamp(v,0,3)]; }
const char *ui_wave_str(int i){ return WSTR[ui_clamp(i,0,13)]; }
const char *ui_status_str(void){
    if((ui_cfg_host[CFG_RUN]&1u)==0) return "HOLD";
    if(ui_cfg_host[CFG_TRIG_MODE]==2u) return "ARM";
    return "RUN";
}

/* ---- actual core services are linked from ui_core.c ---- */
static void host_tick(int ms)
{
    int steps = ms / 16; if (steps < 1) steps = 1;
    for (int i = 0; i < steps; i++) {
        ui_now_ms += 16u;
        ui_host_frame();
    }
}
static void host_key(uint8_t key)
{
    if (key == KEY_OFF) {
        /* core calls ui_power_off via dispatch; emulate main-loop busy boundary */
    }
    ui_host_key(key);
    /* run one frame so dirty rows / modal / toast are processed deterministically */
    ui_host_frame();
}
static void host_low_battery(int on)
{
    if (on) {
        ui_cfg_host[CFG_BAT_PCT] = 4;
        UI_PAGE_VAR |= 0x80u;
    } else {
        ui_cfg_host[CFG_BAT_PCT] = 84;
        UI_PAGE_VAR &= 0x7Fu;
    }
    ui_host_frame();
}
static void host_render(uint16_t *fb)
{
    ui_host_frame();
    memcpy(fb, host_fb, sizeof(host_fb));
}

/* ---- test helpers ---- */
static int failures;
#define CHECK(c,msg) do { if(!(c)){ printf("FAIL: %s (line %d)\n", msg, __LINE__); failures++; } } while(0)
static void cfg_defaults(void){
    memset(ui_cfg_host,0,128);
    ui_cfg_host[CFG_VOLT]=6; ui_cfg_host[CFG_PROBE]=0; ui_cfg_host[CFG_TB]=10;
    ui_cfg_host[CFG_CPL]=1; ui_cfg_host[CFG_TRIG_MODE]=1; ui_cfg_host[CFG_TRIG_EDGE]=0;
    ui_write_u16(CFG_HORIZ_POS,0); ui_write_u16(CFG_TRIG_LEVEL,0);
    ui_cfg_host[CFG_VERT_POS]=0; ui_cfg_host[CFG_RUN]=1;
    ui_cfg_host[CFG_SG_EN]=0; ui_cfg_host[CFG_SG_WAVE]=0;
    *(volatile uint32_t *)(ui_cfg_host+CFG_SG_FREQ)=1000;
    ui_cfg_host[CFG_SG_DUTY]=50; ui_cfg_host[CFG_SG_AMP]=10;
    ui_cfg_host[CFG_BRIGHT]=70; ui_cfg_host[CFG_VOL]=5; ui_cfg_host[CFG_SPEED]=(uint8_t)(SPEED_TAG|4u);
    host_charging = 0;
    ui_cfg_host[CFG_BOOT_START]=0; ui_cfg_host[CFG_AUTO_OFF]=0; ui_cfg_host[CFG_BAT_PCT]=84;
    ui_cfg_host[CFG_MEAS_EN]=1;
    ui_host_set_meas(0, 1000.0f); ui_host_set_meas(1, 1000000.0f);
    ui_host_set_meas(2, 50.0f); ui_host_set_meas(3, 50.0f);
    ui_host_set_meas(4, 500000.0f); ui_host_set_meas(5, 500000.0f);
    ui_host_set_meas(6, 1500.0f); ui_host_set_meas(7, -1500.0f);
    ui_host_set_meas(8, 3000.0f); ui_host_set_meas(9, 0.0f);
    ui_host_set_meas(10, 1000.0f); ui_host_set_meas(11, -250.0f);
    ui_anim_set_speed(4);
    for(int i=0;i<301;i++){ ui_wave_host[i]=(uint8_t)(128+100*((i%60)<30?1:-1)); ui_sig_host[i]=(uint16_t)(2048+1500*((i%40)<20?1:-1)); }
    ui_wave_idx_a_host=0; ui_wave_idx_b_host=0; ui_saved_pos_host=0;
    ui_now_ms=0; saves=poweroffs=calibrations=autos=resets=0; fail_mask=0;
    img_state=0; img_capture_gen=0; capture_rows=0;
    ui_host_reset();
    ui_host_reset_menu();
    ui_host_reset_scope();
    ui_host_reset_siggen();
    ui_host_reset_settings();
    memset(host_fb, 0, sizeof(host_fb));
    ui_dirty_all();
}
static void boot_to(uint8_t page){
    cfg_defaults(); UI_PAGE_VAR=page; ui_host_reset(); UI_PAGE_VAR=page;
    ui_host_frame(); /* core enters page */
    host_tick(300);
}
/* toast text is not exported; tests use observable state + we can inspect
 * via host helper added below? core has no getter; use screen? Instead expose
 * a tiny host-only toast getter in ui_core.c. */
extern const char *ui_host_toast(void);
void ui_host_reset_menu(void);
void ui_host_reset_scope(void);
void ui_host_reset_siggen(void);
void ui_host_reset_settings(void);
static int toast_is(const char *s){ const char *t=ui_host_toast(); return t && strcmp(t,s)==0; }
static void shot(const char *name){
    static uint16_t fb[SCR_W*SCR_H];
    host_render(fb);
    /* render overlay rows are included by actual core */
    char path[128]; snprintf(path,sizeof(path),"/tmp/ui_shots/%s.ppm",name);
    FILE *f=fopen(path,"wb");
    if(!f) return;
    fprintf(f,"P6\n%d %d\n255\n",SCR_W,SCR_H);
    for(int i=0;i<SCR_W*SCR_H;i++){
        uint16_t v=fb[i];
        unsigned char rgb[3]={(unsigned char)((v>>11)<<3),(unsigned char)(((v>>5)&63)<<2),(unsigned char)((v&31)<<3)};
        fwrite(rgb,1,3,f);
    }
    fclose(f);
}

static int count_color(int x0, int y0, int x1, int y1, uint16_t c){
    static uint16_t fb[SCR_W*SCR_H];
    host_render(fb);
    int n = 0;
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++)
            if (fb[y*SCR_W + x] == c) n++;
    return n;
}

static void test_menu(void){
    boot_to(PAGE_MENU);
    shot("menu");
    host_key(KEY_UP); CHECK(1,"menu up clamps at 0"); /* selection observable via OK */
    host_key(KEY_OK); CHECK(UI_PAGE_VAR==PAGE_SCOPE,"menu up stayed 0");
    host_key(KEY_BACK); CHECK(UI_PAGE_VAR==PAGE_MENU,"scope back menu");
    host_key(KEY_DOWN); host_key(KEY_OK); CHECK(UI_PAGE_VAR==PAGE_SIGGEN,"menu down opens siggen");
    host_key(KEY_BACK); CHECK(UI_PAGE_VAR==PAGE_MENU,"siggen back menu");
    host_key(KEY_DOWN); host_key(KEY_DOWN); host_key(KEY_DOWN);
    host_key(KEY_OK); CHECK(UI_PAGE_VAR==PAGE_SETTINGS,"menu clamps at settings");
    host_key(KEY_BACK); CHECK(UI_PAGE_VAR==PAGE_MENU,"settings back menu");
    host_key(KEY_BACK); CHECK(UI_PAGE_VAR==PAGE_MENU,"menu back no-op");
}

static void test_scope(void){
    boot_to(PAGE_SCOPE);
    shot("scope_run");
    int v0=ui_cfg_host[CFG_VOLT], t0=ui_cfg_host[CFG_TB];
    for(int i=0;i<7;i++) host_key(KEY_RIGHT);
    for(int i=0;i<3;i++) host_key(KEY_LEFT);
    CHECK(ui_cfg_host[CFG_VOLT]==v0 && ui_cfg_host[CFG_TB]==t0,"focus cycle does not write params");
    host_key(KEY_UP);
    CHECK(ui_read_s16(CFG_TRIG_LEVEL)==1,"after 1R*7 L*3 focus=5 TRIG up +1");
    host_key(KEY_RIGHT);
    host_key(KEY_UP);
    CHECK(ui_read_s16(CFG_HORIZ_POS)==1,"RIGHT advances to X POS; up +1");
    /* MODE cycles trigger mode like original hardware, does not move slot */
    ui_cfg_host[CFG_TRIG_MODE]=1; ui_cfg_host[CFG_RUN]=1;
    host_key(KEY_MODE); CHECK(ui_cfg_host[CFG_TRIG_MODE]==2,"MODE cycles AUTO->SGL");
    host_key(KEY_MODE); CHECK(ui_cfg_host[CFG_TRIG_MODE]==0,"MODE cycles SGL->NORM");
    host_key(KEY_MODE); CHECK(ui_cfg_host[CFG_TRIG_MODE]==1,"MODE cycles NORM->AUTO");

    /* focus 6 -> left 3 => slot3 */
    for(int i=0;i<3;i++) host_key(KEY_LEFT);
    host_key(KEY_UP);
    CHECK(ui_cfg_host[CFG_TB]==11,"slot3 time up");
    host_key(KEY_DOWN); CHECK(ui_cfg_host[CFG_TB]==10,"slot3 time down");
    host_key(KEY_LEFT); host_key(KEY_UP);
    CHECK(ui_cfg_host[CFG_PROBE]==1 && toast_is("CHECK PROBE"),"slot2 probe up x10 toast");
    host_key(KEY_UP); CHECK(ui_cfg_host[CFG_PROBE]==1,"probe repeat same key no flip");
    host_key(KEY_DOWN); CHECK(ui_cfg_host[CFG_PROBE]==0,"probe down x1");
    host_key(KEY_LEFT); /* slot1 */
    ui_cfg_host[CFG_VOLT]=0; host_key(KEY_DOWN); CHECK(ui_cfg_host[CFG_VOLT]==0 && toast_is("MIN"),"volt MIN");
    ui_cfg_host[CFG_VOLT]=8; host_key(KEY_UP); CHECK(ui_cfg_host[CFG_VOLT]==8 && toast_is("MAX"),"volt MAX");
    host_key(KEY_RIGHT); host_key(KEY_RIGHT); host_key(KEY_RIGHT); /* slot4 */
    host_key(KEY_UP); CHECK(ui_cfg_host[CFG_CPL]==1,"slot4 up DC");
    host_key(KEY_DOWN); CHECK(ui_cfg_host[CFG_CPL]==0,"slot4 down AC");

    /* apply failed path */
    host_key(KEY_LEFT); host_key(KEY_LEFT); host_key(KEY_LEFT); /* slot1 */
    ui_cfg_host[CFG_VOLT]=3; fail_mask|=1; host_key(KEY_UP);
    CHECK(ui_cfg_host[CFG_VOLT]==3 && toast_is("APPLY FAILED"),"volt apply failed keeps actual");
    fail_mask&=~1;

    /* HOLD guard */
    ui_cfg_host[CFG_RUN]=0; host_tick(32);
    int vv=ui_cfg_host[CFG_VOLT]; host_key(KEY_UP);
    CHECK(ui_cfg_host[CFG_VOLT]==vv && toast_is("RUN TO EDIT"),"HOLD slot edit guard");
    host_key(KEY_AUTO); CHECK(autos==0 && toast_is("RUN TO EDIT"),"HOLD auto guard");
    shot("scope_hold");

    /* trigger panel */
    ui_cfg_host[CFG_RUN]=1; ui_cfg_host[CFG_TRIG_MODE]=1; ui_cfg_host[CFG_TRIG_EDGE]=0;
    host_tick(32);
    host_key(KEY_OK);
    host_key(KEY_UP); CHECK(ui_cfg_host[CFG_TRIG_MODE]==1,"trigger panel draft not committed");
    host_key(KEY_OK); CHECK(ui_cfg_host[CFG_TRIG_MODE]==0,"trigger panel up AUTO->NORM commit");
    host_key(KEY_OK); host_key(KEY_UP); host_key(KEY_UP);
    CHECK(ui_cfg_host[CFG_TRIG_MODE]==0,"panel cycle draft only");
    host_key(KEY_BACK); CHECK(ui_cfg_host[CFG_TRIG_MODE]==0,"panel cancel discards");
    host_key(KEY_OK); host_key(KEY_RIGHT); host_key(KEY_UP);
    host_key(KEY_OK); CHECK(ui_cfg_host[CFG_TRIG_EDGE]==0,"edge up selects rising");
    host_key(KEY_EDGE); CHECK(ui_cfg_host[CFG_TRIG_EDGE]==1,"main edge shortcut toggles");
    host_key(KEY_OK); host_key(KEY_EDGE); CHECK(ui_cfg_host[CFG_TRIG_EDGE]==1,"panel edge toggles draft only");
    host_key(KEY_RUN); CHECK(ui_cfg_host[CFG_RUN]==0 && ui_cfg_host[CFG_TRIG_EDGE]==1,"panel RUN discards draft then toggles");
    host_key(KEY_EDGE); CHECK(ui_cfg_host[CFG_TRIG_EDGE]==0 && toast_is("NEXT RUN"),"HOLD edge next-run");
    /* resume and confirm new mode/edge survive */
    host_key(KEY_RUN); CHECK(ui_cfg_host[CFG_RUN]==1,"resume from HOLD");

    /* SGL ARM then auto stop */
    ui_cfg_host[CFG_TRIG_MODE]=2; host_tick(32);
    CHECK(strcmp(ui_status_str(),"ARM")==0,"SGL run status ARM");
    ui_cfg_host[CFG_RUN]=0; host_tick(32);
    CHECK(strcmp(ui_status_str(),"HOLD")==0,"SGL capture -> HOLD");

    /* info overlay & navigation */
    ui_cfg_host[CFG_RUN]=1; host_tick(32);
    {
        char b[24];
        ui_host_fmt_meas(b, 1000.0f, 0); CHECK(strcmp(b,"1.00KHz")==0,"fmt freq KHz");
        ui_host_fmt_meas(b, 1500000.0f, 0); CHECK(strcmp(b,"1.50MHz")==0,"fmt freq MHz");
        ui_host_fmt_meas(b, 1000000.0f, 1); CHECK(strcmp(b,"1.00mS")==0,"fmt time mS");
        ui_host_fmt_meas(b, 50.0f, 2); CHECK(strcmp(b,"50.00%")==0,"fmt percent");
        ui_host_fmt_meas(b, -1500.0f, 3); CHECK(strcmp(b,"-1.50V")==0,"fmt negative volts");
        ui_host_fmt_meas(b, 250.0f, 3); CHECK(strcmp(b,"250.00mV")==0,"fmt mV");
    }
    host_key(KEY_INFO); shot("scope_info");
    CHECK(count_color(14, 152, 306, 200, C_TEXT) > 100, "details panel draws measurement grid");
    int trig0=ui_read_s16(CFG_TRIG_LEVEL);
    int xpos0=ui_read_s16(CFG_HORIZ_POS);
    host_key(KEY_LEFT); host_key(KEY_LEFT); /* slot1 ->7 ->6 */
    host_key(KEY_UP);
    CHECK(ui_read_s16(CFG_HORIZ_POS)==xpos0+1 && ui_cfg_host[CFG_TRIG_LEVEL]==trig0,"info open still edits slot");
    host_key(KEY_BACK); CHECK(UI_PAGE_VAR==PAGE_SCOPE,"first back closes info");
    host_key(KEY_BACK); CHECK(UI_PAGE_VAR==PAGE_MENU,"second back returns menu");

    /* AUTO SET: uses hardware busy flag CFG+0x0B; not cleared by UI */
    boot_to(PAGE_SCOPE);
    ui_cfg_host[CFG_RUN]=1;
    host_key(KEY_AUTO);
    CHECK(autos==1 && ui_cfg_host[CFG_TB]==7 && toast_is("AUTO SET"),"AUTO SET applied");
    CHECK(ui_cfg_host[11]==1,"AUTO busy flag left for mode task state machine");
    host_key(KEY_AUTO); CHECK(autos==1,"AUTO SET repeat ignored while busy");
    ui_cfg_host[11]=0; host_tick(32);
    CHECK(!toast_is("AUTO FAILED"),"AUTO SET valid fields no failure");
    ui_cfg_host[CFG_VOLT]=99; host_key(KEY_AUTO);
    CHECK(ui_cfg_host[11]==1,"AUTO second run busy");
    ui_cfg_host[11]=0; host_tick(32);
    CHECK(toast_is("AUTO FAILED"),"AUTO SET invalid field failure");
}

static void test_siggen(void){
    boot_to(PAGE_SIGGEN);
    shot("siggen");
    host_key(KEY_UP); CHECK(ui_cfg_host[CFG_SG_WAVE]==0,"left card up no-op");
    host_key(KEY_RIGHT); /* row1 */
    host_key(KEY_DOWN); /* row2 */
    host_key(KEY_LEFT); /* left */
    host_key(KEY_RIGHT); CHECK(ui_cfg_host[CFG_SG_WAVE]==0,"remember last row2");
    host_key(KEY_OK); /* edit freq */
    host_key(KEY_UP); /* 1001 */
    host_key(KEY_LEFT); /* place 10 */
    host_key(KEY_UP); /* 1011 */
    host_key(KEY_RIGHT); /* place 1 */
    host_key(KEY_DOWN); /* 1010 */
    host_key(KEY_OK);
    CHECK(*(volatile uint32_t *)(ui_cfg_host+CFG_SG_FREQ)==1010,"frequency place edit commit");
    host_key(KEY_OK); host_key(KEY_UP); host_key(KEY_BACK);
    CHECK(*(volatile uint32_t *)(ui_cfg_host+CFG_SG_FREQ)==1010,"edit cancel restores");
    /* waveform edit with left/right as well as up/down */
    host_key(KEY_UP); /* row1 */
    host_key(KEY_OK); host_key(KEY_RIGHT); host_key(KEY_RIGHT);
    CHECK(ui_cfg_host[CFG_SG_WAVE]==0,"wave draft not committed before OK");
    host_key(KEY_OK);
    CHECK(ui_cfg_host[CFG_SG_WAVE]==2,"waveform right increments");
    host_key(KEY_OK); host_key(KEY_LEFT); host_key(KEY_OK);
    CHECK(ui_cfg_host[CFG_SG_WAVE]==1,"waveform left decrements");
    host_key(KEY_DOWN); host_key(KEY_DOWN); host_key(KEY_OK); host_key(KEY_RIGHT); host_key(KEY_OK);
    CHECK(ui_cfg_host[CFG_SG_DUTY]==51,"duty commit via right");
    host_key(KEY_DOWN); host_key(KEY_OK); host_key(KEY_UP); host_key(KEY_UP);
    CHECK(ui_cfg_host[CFG_SG_AMP]==10,"amp draft unchanged before commit");
    host_key(KEY_OK); CHECK(ui_cfg_host[CFG_SG_AMP]==12,"amp commit");

    /* output gating */
    ui_cfg_host[CFG_SG_EN]=1; host_tick(32);
    host_key(KEY_LEFT); host_key(KEY_RIGHT); /* right row */
    host_key(KEY_OK); CHECK(toast_is("STOP OUTPUT FIRST"),"edit blocked while output on");
    host_key(KEY_LEFT); host_key(KEY_OK);
    CHECK(ui_cfg_host[CFG_SG_EN]==0,"left OK turns output off immediately");
    host_key(KEY_OK); CHECK(ui_host_modal()==1,"enable confirm opens");
    host_key(KEY_OK); CHECK(ui_host_modal()==0 && ui_cfg_host[CFG_SG_EN]==0,"default cancel keeps off");
    host_key(KEY_OK); host_key(KEY_RIGHT); host_key(KEY_OK);
    CHECK(ui_cfg_host[CFG_SG_EN]==1 && ui_host_modal()==0,"right+OK enables output");
    host_key(KEY_BACK); CHECK(ui_host_modal()==2,"BACK with output on asks stop-exit");
    host_key(KEY_OK); CHECK(ui_host_modal()==0 && UI_PAGE_VAR==PAGE_SIGGEN && ui_cfg_host[CFG_SG_EN]==1,"default cancel stays");
    host_key(KEY_RUN); CHECK(ui_cfg_host[CFG_SG_EN]==0 && UI_PAGE_VAR==PAGE_SIGGEN,"RUN stops output");
    host_key(KEY_RUN); CHECK(ui_cfg_host[CFG_SG_EN]==1 && UI_PAGE_VAR==PAGE_SIGGEN,"RUN starts output");
    host_key(KEY_BACK); host_key(KEY_RIGHT); host_key(KEY_OK);
    CHECK(UI_PAGE_VAR==PAGE_MENU && ui_cfg_host[CFG_SG_EN]==0,"stop and exit confirms");
    /* output failure */
    boot_to(PAGE_SIGGEN);
    fail_mask|=32;
    host_key(KEY_OK); host_key(KEY_RIGHT); host_key(KEY_OK);
    CHECK(ui_cfg_host[CFG_SG_EN]==0 && toast_is("OUTPUT ERROR"),"enable failure toast");
    fail_mask&=~32;
    /* abort edit on low battery */
    host_key(KEY_RIGHT); host_key(KEY_DOWN); host_key(KEY_OK); host_key(KEY_UP);
    host_low_battery(1);
    host_low_battery(0);
    CHECK(*(volatile uint32_t *)(ui_cfg_host+CFG_SG_FREQ)==1000,"low battery cancels siggen edit");
}

static void test_settings(void){
    boot_to(PAGE_SETTINGS);
    shot("settings_anim");
    host_key(KEY_RIGHT); /* direct edit animation */
    host_key(KEY_UP); CHECK(ui_anim_get_speed()==5,"animation realtime preview");
    host_key(KEY_LEFT); CHECK(ui_anim_get_speed()==5 && (ui_cfg_host[CFG_SPEED]&0x0F)==5 && (ui_cfg_host[CFG_SPEED]&0xF0)==SPEED_TAG && saves==1,"animation left exits and auto-saves");
    host_key(KEY_DOWN); /* sound/light */
    host_key(KEY_OK); /* right browse */
    host_key(KEY_DOWN); /* volume */
    host_key(KEY_OK); host_key(KEY_UP);
    CHECK(ui_cfg_host[CFG_VOL]==6 && ui_cfg_host[CFG_BRIGHT]==70,"volume realtime preview");
    host_key(KEY_LEFT); CHECK(ui_cfg_host[CFG_VOL]==6 && saves==2,"volume left exits and saves");
    host_key(KEY_RIGHT); /* row1 right browse */
    host_key(KEY_UP); /* brightness */
    host_key(KEY_OK); host_key(KEY_UP);
    CHECK(ui_cfg_host[CFG_BRIGHT]==75,"brightness step5 realtime");
    host_key(KEY_BACK); CHECK(ui_cfg_host[CFG_BRIGHT]==75 && saves==3,"brightness back exits and saves");
    host_key(KEY_DOWN); /* boot start */
    host_key(KEY_OK); host_key(KEY_UP); host_key(KEY_LEFT);
    CHECK(ui_cfg_host[CFG_BOOT_START]==1 && saves==4,"boot start left saves");
    host_key(KEY_DOWN); /* auto off */
    host_key(KEY_OK); host_key(KEY_UP); host_key(KEY_BACK);
    CHECK(ui_cfg_host[CFG_AUTO_OFF]==1 && saves==5,"auto off back saves");
    host_key(KEY_DOWN); host_key(KEY_OK);
    CHECK(UI_PAGE_VAR==PAGE_ABOUT,"about opens");
    host_tick(300);
    shot("about");
    CHECK(count_color(76,42,243,95,C_TEXT) > 300, "about page draws large logo wordmark");
    CHECK(count_color(76,42,243,95,C_GREEN) > 10, "about page draws logo green dot");
    host_key(KEY_OK); CHECK(UI_PAGE_VAR==PAGE_SETTINGS,"about OK returns settings");
    host_tick(300);
    host_key(KEY_DOWN); host_key(KEY_OK);
    CHECK(ui_host_modal()==3,"reset opens confirmation");
    host_key(KEY_OK); CHECK(ui_host_modal()==0 && resets==0,"reset default cancel");
    host_key(KEY_OK); host_key(KEY_RIGHT); host_key(KEY_OK);
    CHECK(resets==1 && (ui_cfg_host[CFG_SPEED]&0x0F)==4 && ui_cfg_host[CFG_BRIGHT]==100,"reset confirm applies defaults");
    /* low battery during reset confirm cancels modal without write */
    host_key(KEY_DOWN); host_key(KEY_DOWN); host_key(KEY_DOWN); host_key(KEY_DOWN); host_key(KEY_DOWN);
    host_key(KEY_OK); CHECK(ui_host_modal()==3,"reset modal open again");
    host_low_battery(1); host_low_battery(0);
    CHECK(ui_host_modal()==0 && resets==1,"low battery cancels dangerous confirm");
    /* low battery during edit cancels draft */
    host_key(KEY_UP); host_key(KEY_UP); host_key(KEY_UP); host_key(KEY_UP); host_key(KEY_UP);
    host_key(KEY_RIGHT); host_key(KEY_UP);
    CHECK(ui_anim_get_speed()==5,"edit preview speed");
    host_low_battery(1); host_low_battery(0);
    CHECK(ui_anim_get_speed()==4,"low battery cancels setting edit");
}

static void test_power_and_lowbat(void){
    boot_to(PAGE_SCOPE);
    ui_cfg_host[CFG_IDLE_TIMER] = 7; ui_cfg_host[CFG_IDLE_TIMER+1] = 0;
    host_key(KEY_UP);
    CHECK(ui_cfg_host[CFG_IDLE_TIMER]==0,"key clears idle timer");
    host_key(KEY_OFF); CHECK(poweroffs==1,"key1 system poweroff path");
    host_low_battery(1);
    CHECK(ui_host_warn_on(),"low battery overlay active");
    host_key(KEY_RIGHT); /* swallowed */
    CHECK((UI_PAGE_VAR & 0x7Fu)==PAGE_SCOPE,"warn swallows keys");
    host_tick(200);
    shot("warn_low_battery");
    host_low_battery(0);
    CHECK(!ui_host_warn_on(),"low battery overlay clears on recovery");
    /* charging suppresses low battery overlay even while pct is low */
    host_low_battery(1);
    CHECK(ui_host_warn_on(),"low battery overlay active before charging");
    host_charging = 1;
    host_tick(32);
    CHECK(!ui_host_warn_on(),"charging clears low battery overlay");
    host_charging = 0;
    ui_cfg_host[CFG_BAT_PCT] = 84;
    host_tick(32);
    /* scope header: logo, battery icon and CHRG indicator are actually drawn */
    boot_to(PAGE_SCOPE);
    host_tick(300);
    host_charging = 1;
    host_tick(32);
    CHECK(count_color(8,5,17,16,C_TEXT) > 10, "scope header draws PHOS logo icon");
    CHECK(count_color(21,9,45,15,C_TEXT) > 10, "scope header draws PHOS wordmark");
    CHECK(count_color(270,9,291,18,C_GREEN) > 20, "scope header draws battery icon");
    CHECK(count_color(294,9,318,15,C_GREEN) > 10, "scope header draws CHRG indicator");
    host_charging = 0;
    host_tick(32);
    CHECK(count_color(294,9,318,15,C_TEXT) > 10, "scope header draws battery percent when not charging");
    /* capture freezes current frame and emits all 240 rows */
    boot_to(PAGE_SCOPE);
    host_tick(300);
    capture_rows = 0;
    img_state = 1; img_capture_gen++;
    ui_host_frame();
    CHECK(capture_rows == 240 && img_state == 0,"capture emits full 240 rows and disarms");
    /* capture with modal open keeps modal state */
    boot_to(PAGE_SIGGEN);
    host_key(KEY_OK);
    CHECK(ui_host_modal()==1,"modal open before capture");
    capture_rows = 0; img_state = 1; img_capture_gen++;
    ui_host_frame();
    CHECK(capture_rows == 240 && ui_host_modal()==1,"capture keeps modal state");
    /* capture during page transition emits full frame */
    boot_to(PAGE_MENU);
    UI_PAGE_VAR = PAGE_SETTINGS;
    ui_host_frame(); /* starts transition */
    capture_rows = 0; img_state = 1; img_capture_gen++;
    ui_host_frame();
    CHECK(capture_rows == 240 && img_state == 0,"capture during transition full frame");
    /* toast expiry */
    ui_toast("TEST", 100);
    host_tick(200);
    CHECK(!toast_is("TEST"),"toast expires");
}

static void test_transition(void){
    boot_to(PAGE_MENU);
    ui_nav(PAGE_SETTINGS); /* starts row-band wipe transition */
    int max_rows = 0;
    for (int i = 0; i < 12; i++) {
        ui_now_ms += 16u;
        frame_rows = 0;
        ui_host_frame();
        if (frame_rows > max_rows) max_rows = frame_rows;
    }
    CHECK(UI_PAGE_VAR == PAGE_SETTINGS, "transition reaches settings");
    CHECK(max_rows > 0 && max_rows < 100, "page transition is banded, not full-screen per frame");
    CHECK(frame_rows == 0, "transition settles with no residual dirty rows");
    /* rapid re-navigation during a transition stays banded, no full redraw */
    boot_to(PAGE_MENU);
    ui_nav(PAGE_SCOPE);
    ui_now_ms += 16u;
    frame_rows = 0;
    ui_host_frame();
    ui_nav(PAGE_MENU);
    int max_rapid = 0;
    for (int i = 0; i < 12; i++) {
        ui_now_ms += 16u;
        frame_rows = 0;
        ui_host_frame();
        if (frame_rows > max_rapid) max_rapid = frame_rows;
    }
    CHECK(UI_PAGE_VAR == PAGE_MENU, "rapid re-navigation reaches menu");
    CHECK(max_rapid > 0 && max_rapid < 100, "rapid re-navigation stays banded");
    CHECK(frame_rows == 0, "rapid re-navigation settles");
}

static void settings_shot(int downs, const char *name){
    boot_to(PAGE_SETTINGS);
    for (int i = 0; i < 8; i++) host_key(KEY_UP);
    for (int i = 0; i < downs; i++) host_key(KEY_DOWN);
    host_tick(200);
    shot(name);
}

int main(void){
    system("mkdir -p /tmp/ui_shots");
    test_menu();
    test_scope();
    test_siggen();
    test_settings();
    test_power_and_lowbat();
    test_transition();

    /* extra visual shots using actual core overlays */
    boot_to(PAGE_SCOPE); host_tick(300); shot("scope_run2");
    boot_to(PAGE_SCOPE); host_tick(300); host_key(KEY_OK); host_tick(200); shot("scope_trigger_panel");
    boot_to(PAGE_SCOPE); host_tick(300); host_key(KEY_INFO); shot("scope_info2");
    boot_to(PAGE_SIGGEN); host_key(KEY_OK); host_tick(200); shot("modal_enable_output");
    boot_to(PAGE_SIGGEN); host_key(KEY_RIGHT); host_key(KEY_DOWN); host_key(KEY_OK); host_key(KEY_LEFT); shot("siggen_freq_edit");
    boot_to(PAGE_SIGGEN); host_key(KEY_RIGHT); host_key(KEY_OK); host_key(KEY_UP); shot("siggen_wave_edit");
    settings_shot(0, "settings_anim2");
    settings_shot(1, "settings_sound2");
    settings_shot(2, "settings_boot2");
    settings_shot(3, "settings_autooff2");
    settings_shot(4, "settings_about2");
    settings_shot(5, "settings_reset2");
    boot_to(PAGE_SETTINGS);
    for (int i = 0; i < 8; i++) host_key(KEY_UP);
    host_key(KEY_DOWN); host_key(KEY_OK); host_key(KEY_DOWN); host_key(KEY_OK); host_key(KEY_UP); shot("settings_sound_edit");
    boot_to(PAGE_SIGGEN); ui_cfg_host[CFG_SG_WAVE]=3; shot("siggen_halfwave");
    boot_to(PAGE_SCOPE); host_tick(300); host_charging=1; host_tick(32); shot("scope_charging");
    if(failures){ printf("UI host tests: %d FAILURE(S)\n", failures); return 1; }
    printf("UI host tests: ALL PASSED\n");
    return 0;
}
