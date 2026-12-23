#include "ui.h"

static void about_enter(void) {}
static void about_tick(void) {}
static void about_abort(void) {}

static void about_render(uint16_t *row, int y)
{
    char fw[24];
    if (y < 28) {
        gfx_page_header_row(row, y, "ABOUT", 0, 0, 0);
        return;
    }
    gfx_row_clear(row, C_BG);
    gfx_row_rect(row, y, 24, 42, 272, 174, C_CARD, C_BORDER);
    if (y == 43) gfx_row_fill(row, 25, 270, C_GREEN);
    gfx_row_text2x(row, y, 112, 60, "PHOSPHOR", C_GREEN);
    gfx_row_text_center(row, y, 24, 272, 84, "DSO-153  PORTABLE OSCILLOSCOPE", C_DIM);
    if (y == 98) gfx_row_fill(row, 48, 224, C_BORDER);

    gfx_row_text(row, y, 52, 110, "MODEL   DSO-153", C_TEXT);
    gfx_row_text(row, y, 52, 126, "MCU     AT32F435CCT7", C_TEXT);
    gfx_row_text(row, y, 52, 142, "LCD     ST7789 320x240", C_TEXT);
    gfx_row_text(row, y, 52, 158, "USB     CDC-ACM 12Mbps", C_TEXT);

    {
        const char *a = "FW      ";
        const char *v = ui_version_str();
        char *p = fw;
        while (*a) *p++ = *a++;
        while (*v) *p++ = *v++;
        *p = '\0';
    }
    gfx_row_text(row, y, 52, 174, fw, C_BLUE);
    gfx_row_text(row, y, 52, 190, "BOOT    IAP INTACT", C_DIM);
    gfx_row_text_center(row, y, 24, 272, 206, "OK / BACK: RETURN", C_DIM);
}

static void about_event(uint8_t key)
{
    if (key == KEY_OK || key == KEY_BACK)
        ui_nav(PAGE_SETTINGS);
}

const ui_page_t ui_page_about = {
    about_enter, about_tick, about_render, about_event, about_abort
};
