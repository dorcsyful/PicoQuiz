#include "st7789.h"
#include "hardware/spi.h"
#include "hardware/dma.h"
#include "hardware/gpio.h"
#include "pico/stdlib.h"

// Wiring for the Waveshare Pico-LCD-1.3 (ST7789VW, 240x240, 4-wire SPI):
// https://www.waveshare.com/wiki/Pico-LCD-1.3
#define SPI_PORT   spi1
#define PIN_SCK    10
#define PIN_MOSI   11
#define PIN_DC      8
#define PIN_CS      9
#define PIN_RST    12
#define PIN_BL     13

static uint32_t dma_chan;

static inline void cs_select(void)   { gpio_put(PIN_CS, 0); }
static inline void cs_deselect(void) { while (spi_is_busy(SPI_PORT)) tight_loop_contents(); gpio_put(PIN_CS, 1); }

static void write_cmd(uint8_t cmd) {
    gpio_put(PIN_DC, 0);
    cs_select();
    spi_write_blocking(SPI_PORT, &cmd, 1);
    cs_deselect();
}
static void write_data8(uint8_t d) {
    gpio_put(PIN_DC, 1);
    cs_select();
    spi_write_blocking(SPI_PORT, &d, 1);
    cs_deselect();
}
static void write_data16(uint16_t v) {
    uint8_t b[2] = { (uint8_t)(v >> 8), (uint8_t)v };
    gpio_put(PIN_DC, 1);
    cs_select();
    spi_write_blocking(SPI_PORT, b, 2);
    cs_deselect();
}

static void set_window(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1) {
    write_cmd(0x2A); write_data16(x0); write_data16(x1); // CASET
    write_cmd(0x2B); write_data16(y0); write_data16(y1); // RASET
    write_cmd(0x2C);                                     // RAMWR
}

void st7789_init(void) {
    gpio_init(PIN_RST); gpio_set_dir(PIN_RST, GPIO_OUT);
    gpio_init(PIN_DC);  gpio_set_dir(PIN_DC, GPIO_OUT);
    gpio_init(PIN_CS);  gpio_set_dir(PIN_CS, GPIO_OUT); gpio_put(PIN_CS, 1);
    gpio_init(PIN_BL);  gpio_set_dir(PIN_BL, GPIO_OUT); gpio_put(PIN_BL, 1); // backlight on, no dimming

    spi_init(SPI_PORT, 62 * 1000 * 1000); // ST7789VW supports up to ~62.5MHz SPI
    spi_set_format(SPI_PORT, 8, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);
    gpio_set_function(PIN_SCK,  GPIO_FUNC_SPI);
    gpio_set_function(PIN_MOSI, GPIO_FUNC_SPI);

    gpio_put(PIN_RST, 0); sleep_ms(20);
    gpio_put(PIN_RST, 1); sleep_ms(120);

    write_cmd(0x01); sleep_ms(150);     // SWRESET
    write_cmd(0x11); sleep_ms(120);     // SLPOUT
    write_cmd(0x3A); write_data8(0x55); // COLMOD: 16bpc, RGB565
    write_cmd(0x36); write_data8(0xA0); // MADCTL: MV|MY, rotate 90 CCW to cancel the panel's 90-CW mount (swap MY 0xA0 <-> MX 0x60 to flip direction)
    write_cmd(0x21); sleep_ms(10);      // INVON: this panel needs inversion for correct colors
    write_cmd(0x13);                    // NORON
    write_cmd(0x29); sleep_ms(100);     // DISPON

    dma_chan = dma_claim_unused_channel(true);
}

void st7789_write_framebuffer(const framebuffer_t *fb) {
    set_window(0, 0, fb->w - 1, fb->h - 1);

    spi_set_format(SPI_PORT, 16, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);
    gpio_put(PIN_DC, 1);
    cs_select();

    dma_channel_config c = dma_channel_get_default_config(dma_chan);
    channel_config_set_transfer_data_size(&c, DMA_SIZE_16);
    channel_config_set_dreq(&c, spi_get_dreq(SPI_PORT, true));
    channel_config_set_read_increment(&c, true);
    channel_config_set_write_increment(&c, false);

    dma_channel_configure(dma_chan, &c, &spi_get_hw(SPI_PORT)->dr, fb->data,
                           (uint32_t)fb->w * fb->h, true);
    dma_channel_wait_for_finish_blocking(dma_chan);

    cs_deselect();
    spi_set_format(SPI_PORT, 8, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST); // back to 8-bit for the next command
}
