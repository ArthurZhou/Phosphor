/*
 * 快速 SPI2 推屏 / 清屏 / 直写矩形 / 单窗口像素流
 *
 * AT32F435 SPI2 (0x40003800) 配置：
 *   APB1 = 150MHz, 原厂 MDIV=0 (/2 = 75MHz)
 *   ST7789 标称写周期上限 62.5MHz；连续突发推屏时 75MHz 会偶发错色/红线，
 *   因此这里把 LCD 专用 SPI2 降到 MDIV=1 (/4 = 37.5MHz)。
 *   PB10 = CS, PB12 = DC, PA8 = RST, PB13/14/15 = SCK/MISO/MOSI (AF5)
 *
 * 原厂 LCD 命令函数的字节间等待按 75MHz 编写，降到 37.5MHz 后会截断命令，
 * 所以窗口/写 GRAM 命令也由本文件自己按正确等待发送，不再调用原厂函数。
 */
#include <stdint.h>

/* GPIOB (0x40020400): SCR=+0x18 置位, CLR=+0x28 清零; PB10=CS, PB12=DC */
#define GPIOB_SCR   (*(volatile uint32_t *)0x40020418u)
#define GPIOB_CLR   (*(volatile uint32_t *)0x40020428u)
#define PIN_CS      (1u << 10)
#define PIN_DC      (1u << 12)

/* SPI2 (0x40003800): CTRL1=+0x00, STS=+0x08, DT=+0x0C */
#define SPI2_CTRL1  (*(volatile uint32_t *)0x40003800u)
#define SPI2_STS    (*(volatile uint32_t *)0x40003808u)
#define SPI2_DT     (*(volatile uint32_t *)0x4000380Cu)
#define SPI_SPIEN   (1u << 6)
#define SPI_MDIV_MASK (7u << 3)
#define SPI_MDIV_DIV4 (1u << 3)   /* /4 = 37.5MHz，低于 ST7789 62.5MHz 上限 */
#define SPI_TDBE    (1u << 1)
#define SPI_BF      (1u << 7)

/* 画面流抓取（img.c）：新 UI 直接写 LCD 时同步把当前像素送给主机 */
extern volatile uint32_t img_state;
extern void img_send_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                          const void *pixels);
extern void img_send_solid_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                                uint16_t color);

/* 把 LCD 的 SPI2 分频切到 /4（首次改写 CTRL1，之后只读判断）。 */
static inline void spi2_lcd_safe_clock(void)
{
    uint32_t c = SPI2_CTRL1;
    if ((c & SPI_MDIV_MASK) == SPI_MDIV_DIV4)
        return;
    while (SPI2_STS & SPI_BF) { }
    c &= ~SPI_SPIEN;
    SPI2_CTRL1 = c;
    c = (c & ~SPI_MDIV_MASK) | SPI_MDIV_DIV4;
    SPI2_CTRL1 = c;
    SPI2_CTRL1 = c | SPI_SPIEN;
}

static inline void lcd_send_byte(uint8_t b)
{
    while (!(SPI2_STS & SPI_TDBE)) { }
    SPI2_DT = b;
}

/* 等最后一个字节移出，再抬 CS；37.5MHz 一个字节约 213ns。 */
static inline void lcd_wait_done(void)
{
    while (!(SPI2_STS & SPI_TDBE)) { }
    for (volatile uint32_t d = 0; d < 80u; d++) { }
}

/* CS 拉低、DC 低：发送命令字节。 */
static inline void lcd_cmd_begin(void)
{
    spi2_lcd_safe_clock();
    GPIOB_CLR = PIN_CS;
    GPIOB_CLR = PIN_DC;
}

/* CS 拉低、DC 高：发送数据字节流。 */
static inline void lcd_data_begin(void)
{
    spi2_lcd_safe_clock();
    GPIOB_CLR = PIN_CS;
    GPIOB_SCR = PIN_DC;
}

static inline void lcd_data_end(void)
{
    lcd_wait_done();
    GPIOB_SCR = PIN_CS;
}

static inline void lcd_send_px(uint16_t px)
{
    lcd_send_byte((uint8_t)(px >> 8));
    lcd_send_byte((uint8_t)(px & 0xFFu));
}

/* ST7789 地址窗口 + 写 GRAM（0x2A/0x2B/0x2C），等价原厂 0x08011908 + 0x08011A4C */
static void lcd_set_window_gram(uint16_t x, uint16_t y, uint16_t w, uint16_t h)
{
    uint16_t xe = (uint16_t)(x + w - 1u);
    uint16_t ye = (uint16_t)(y + h - 1u);

    /* 0x2A + 4 个参数（命令字节 DC 低，参数 DC 高） */
    lcd_cmd_begin();
    lcd_send_byte(0x2Au);
    lcd_wait_done();
    GPIOB_SCR = PIN_DC;
    lcd_send_byte((uint8_t)(x >> 8));
    lcd_send_byte((uint8_t)x);
    lcd_send_byte((uint8_t)(xe >> 8));
    lcd_send_byte((uint8_t)xe);
    lcd_data_end();

    /* 0x2B + 4 个参数 */
    lcd_cmd_begin();
    lcd_send_byte(0x2Bu);
    lcd_wait_done();
    GPIOB_SCR = PIN_DC;
    lcd_send_byte((uint8_t)(y >> 8));
    lcd_send_byte((uint8_t)y);
    lcd_send_byte((uint8_t)(ye >> 8));
    lcd_send_byte((uint8_t)ye);
    lcd_data_end();

    /* 0x2C 开始写 GRAM */
    lcd_cmd_begin();
    lcd_send_byte(0x2Cu);
    lcd_data_end();
}

/* 直写实心矩形到 ST7789 GRAM（零 SRAM、不修改 WIN_*） */
__attribute__((noinline))
void lcd_fill_solid(int x, int y, int w, int h, uint16_t color)
{
    if (w <= 0 || h <= 0)
        return;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x >= 320 || y >= 240)
        return;
    if (x + w > 320) w = 320 - x;
    if (y + h > 240) h = 240 - y;
    if (w <= 0 || h <= 0)
        return;

    if (img_state != 0u)
        img_send_solid_rect((uint32_t)x, (uint32_t)y, (uint32_t)w,
                            (uint32_t)h, color);

    lcd_set_window_gram((uint16_t)x, (uint16_t)y, (uint16_t)w, (uint16_t)h);

    uint32_t count = (uint32_t)w * (uint32_t)h;
    lcd_data_begin();
    while (count--) {
        lcd_send_px(color);
    }
    lcd_data_end();
}

/* 单窗口整行连续直写 RGB565 颜色条（零闪烁：一次 set_window 原子覆写整段） */
__attribute__((noinline))
void lcd_blit_row_strip(int x, int y, int w, int h, const uint16_t *row_px)
{
    if (w <= 0 || h <= 0 || x < 0 || y < 0 || x + w > 320 || y + h > 240)
        return;

    if (img_state != 0u)
        img_send_rect((uint32_t)x, (uint32_t)y, (uint32_t)w, (uint32_t)h, row_px);

    lcd_set_window_gram((uint16_t)x, (uint16_t)y, (uint16_t)w, (uint16_t)h);

    lcd_data_begin();
    for (int r = 0; r < h; r++) {
        for (int i = 0; i < w; i++) {
            lcd_send_px(row_px[i]);
        }
    }
    lcd_data_end();
}
