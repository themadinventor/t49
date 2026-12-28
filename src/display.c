#include "display.h"
#include "board.h"

/* ST7789V commands */
#define SWRESET 0x01
#define SLPOUT 0x11
#define INVON 0x21
#define DISPON 0x29
#define CASET 0x2A
#define RASET 0x2B
#define RAMWR 0x2C
#define MADCTL 0x36
#define COLMOD 0x3A

/* The panel is mounted sideways: swap x and y (MV) and reverse the columns (MX).
 * 0xA0 turns the picture by 180 degrees. */
#define ORIENTATION 0x60

#define HI(p) (LCD_CTRL_PORT->BSRR = 1u << (p))
#define LO(p) (LCD_CTRL_PORT->BRR = 1u << (p))

/* The controller latches the bus when WR rises. It needs 66 ns per write; three
 * register writes at 48 MHz take at least that. */
__attribute__((always_inline)) static inline void put(uint16_t v)
{
    LCD_DATA_PORT->ODR = v;
    LO(LCD_WR);
    HI(LCD_WR);
}

static void command(uint8_t c)
{
    LO(LCD_DC);
    put(c);
    HI(LCD_DC); /* everything that follows is data */
}

static void window(unsigned x, unsigned y, unsigned w, unsigned h)
{
    unsigned x1 = x + w - 1, y1 = y + h - 1;
    command(CASET);
    put((uint16_t)(x >> 8)); put(x & 0xFF); put((uint16_t)(x1 >> 8)); put(x1 & 0xFF);
    command(RASET);
    put((uint16_t)(y >> 8)); put(y & 0xFF); put((uint16_t)(y1 >> 8)); put(y1 & 0xFF);
    command(RAMWR);
}

static void wait_ms(uint32_t ms)
{
    uint32_t t0 = board_ms;
    while (board_ms - t0 <= ms)
        __asm volatile("wfi");
}

void display_init(void)
{
    HI(LCD_RD);
    HI(LCD_WR);
    HI(LCD_DC);
    gpio_mode(LCD_CTRL_PORT, LCD_RD, PIN_OUT_50M);
    gpio_mode(LCD_CTRL_PORT, LCD_WR, PIN_OUT_50M);
    gpio_mode(LCD_CTRL_PORT, LCD_DC, PIN_OUT_50M);
    for (unsigned i = 0; i < 16; i++)
        gpio_mode(LCD_DATA_PORT, i, PIN_OUT_50M);

    /* No reset pin is known. This also switches the display off, so the random
     * contents of its memory never show. */
    command(SWRESET);
    wait_ms(120);
    command(SLPOUT);
    wait_ms(120);
    command(COLMOD);
    put(0x55); /* 16 bits per pixel */
    command(MADCTL);
    put(ORIENTATION);
    command(INVON); /* without it this panel shows every colour inverted */
    display_clear(0);
    command(DISPON);
}

void display_fill(unsigned x, unsigned y, unsigned w, unsigned h, uint16_t colour)
{
    if (!w || !h)
        return;
    window(x, y, w, h);
    for (uint32_t n = w * h; n; n--)
        put(colour);
}

void display_clear(uint16_t colour)
{
    display_fill(0, 0, DISPLAY_W, DISPLAY_H_PX, colour);
}

void display_char(unsigned col, unsigned row, char c, uint16_t fg, uint16_t bg)
{
    if (col >= DISPLAY_COLS || row >= DISPLAY_ROWS)
        return;
    unsigned i = (unsigned char)c - FONT_FIRST;
    if (i >= FONT_COUNT)
        i = '?' - FONT_FIRST;
    window(col * FONT_W, row * FONT_H, FONT_W, FONT_H);
    for (unsigned y = 0; y < FONT_H; y++) {
        uint32_t bits = font_glyphs[i][y];
        for (unsigned x = 0; x < FONT_W; x++, bits >>= 1)
            put(bits & 1 ? fg : bg);
    }
}

void display_text(unsigned col, unsigned row, const char *s, uint16_t fg, uint16_t bg)
{
    while (*s && col < DISPLAY_COLS)
        display_char(col++, row, *s++, fg, bg);
}
