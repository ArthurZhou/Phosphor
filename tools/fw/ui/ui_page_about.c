#include "ui.h"
#include "logo_wide.h"

#define ABOUT_Y0   34
#define ABOUT_LOGO_Y 42

static void about_enter(void) {}
static void about_tick(void) {}
static void about_abort(void) {}

static void about_logo_row(uint16_t *row, int y)
{
    int ly = y - ABOUT_LOGO_Y;
    if (ly < 0 || ly >= LOGO_H) return;
    const uint8_t *mr = logo_wide + ly * LOGO_WB;
    const uint8_t *dr = logo_wide_dot + ly * LOGO_WB;
    int x0 = (SCR_W - LOGO_W) / 2;
    for (int x = 0; x < LOGO_W; x++) {
        uint8_t bit = (uint8_t)(0x80u >> (x & 7));
        if (dr[x >> 3] & bit) row[x0 + x] = C_GREEN;
        else if (mr[x >> 3] & bit) row[x0 + x] = C_TEXT;
    }
}

static void about_render(uint16_t *row, int y)
{
    char fw[24];
    if (y < 28) {
        gfx_page_header_row(row, y, "ABOUT", 0, 0, 0);
        return;
    }
    gfx_row_clear(row, C_BG);
    gfx_row_rect(row, y, 24, ABOUT_Y0, 272, 182, C_CARD, C_BORDER);
    if (y == ABOUT_Y0 + 1) gfx_row_fill(row, 25, 270, C_GREEN);

    about_logo_row(row, y);
    gfx_row_text_center(row, y, 24, 272, 102, "DSO-153  PORTABLE OSCILLOSCOPE", C_DIM);
    if (y == 113) gfx_row_fill(row, 48, 224, C_BORDER);

    gfx_row_text(row, y, 52, 120, "MODEL   DSO-153", C_TEXT);
    gfx_row_text(row, y, 52, 133, "MCU     AT32F435CCT7", C_TEXT);
    gfx_row_text(row, y, 52, 146, "LCD     ST7789 320x240", C_TEXT);
    gfx_row_text(row, y, 52, 159, "USB     CDC-ACM 12Mbps", C_TEXT);

    {
        const char *a = "FW      ";
        const char *v = ui_version_str();
        char *p = fw;
        while (*a) *p++ = *a++;
        while (*v) *p++ = *v++;
        *p = '\0';
    }
    gfx_row_text(row, y, 52, 172, fw, C_BLUE);
    gfx_row_text(row, y, 52, 185, "BOOT    IAP INTACT", C_DIM);
    gfx_row_text_center(row, y, 24, 272, 201, "OK / BACK: RETURN", C_DIM);
}

static void about_event(uint8_t key)
{
    if (key == KEY_OK || key == KEY_BACK)
        ui_nav(PAGE_SETTINGS);
}

const ui_page_t ui_page_about = {
    about_enter, about_tick, about_render, about_event, about_abort
};
