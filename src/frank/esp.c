/*
 * frank-spectrum: the Netcard's UART, on any two pins that have one and that the board leaves free; and /spectrum/wifi.txt
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * After frank-react's serial_pins.c and serial_rp2350.c. An RP2350's GPIO n is a UART's TX if n is even, and n + 1
 * its RX: function 2 for n % 4 == 0, 11 for the others. Which UART goes by fours: 0 1 1 0 0 1 1 0 ...
 */
#include <stdio.h>
#include <string.h>
#include "app.h"
#include "frank/platform.h"
#include "frank/psram.h"
#include "hardware/gpio.h"
#include "hardware/irq.h"
#include "hardware/structs/sysinfo.h"
#include "hardware/sync.h"
#include "hardware/timer.h"
#include "hardware/uart.h"
#include "netcard.h"
#include "relay.h"
#include "pico/stdlib.h"

#define WIFI "/spectrum/wifi.txt"
enum { RING = 16384, PAIRS = 24 };         /* at 921600 baud, 180 ms */
char wifi_name[33] FRANK_PSRAM_BSS, wifi_password[65] FRANK_PSRAM_BSS;
static uint8_t rx[RING] FRANK_PSRAM_BSS, tx[RING] FRANK_PSRAM_BSS;
static volatile uint32_t rx_in, rx_out, tx_in, tx_out;
static uint32_t bad;
static uart_inst_t *u;                      /* NULL: closed */
static int pin;                             /* TX; RX is the next */
static gpio_function_t was[2];              /* what the pins did before: a gamepad's, say */
static bool looking;                        /* the menu wants the networks, whatever else is set */

/* ---- the pins ---- */

#define PIN(n) (1ull << (n))
#define PINS(n, many) (((1ull << (many)) - 1) << (n))
static uint64_t taken(void)
{
    uint64_t t = PIN(frank_psram_cs());
#ifdef FRANK_VIDEO_HDMI_BASE
    t |= PINS(FRANK_VIDEO_HDMI_BASE, 8);
#endif
#ifdef FRANK_VIDEO_CVBS_PIN
    t |= PIN(FRANK_VIDEO_CVBS_PIN);
#endif
#ifdef FRANK_SD_DAT3
    t |= PIN(FRANK_SD_CLK) | PIN(FRANK_SD_CMD) | PIN(FRANK_SD_DAT0) | PIN(FRANK_SD_DAT3);
#else
    t |= PIN(FRANK_SD_CLK) | PIN(FRANK_SD_CMD) | PINS(FRANK_SD_DAT0, 4);
#endif
#ifdef FRANK_GPIO_SDIO_CLK                  /* the same card, another way */
    t |= PIN(FRANK_GPIO_SDIO_CLK) | PIN(FRANK_GPIO_SDIO_CMD) | PINS(FRANK_GPIO_SDIO_DAT0, 4);
#endif
#ifdef FRANK_AUDIO_I2S_DATA
    t |= PIN(FRANK_AUDIO_I2S_DATA) | PIN(FRANK_AUDIO_I2S_BCLK) | PIN(FRANK_AUDIO_I2S_LRCK);
#endif
#ifdef FRANK_AUDIO_I2S_RESET
    t |= PIN(FRANK_AUDIO_I2S_RESET);
#endif
#ifdef FRANK_AUDIO_HAT_DATA
    t |= PIN(FRANK_AUDIO_HAT_DATA) | PIN(FRANK_AUDIO_HAT_BCLK) | PIN(FRANK_AUDIO_HAT_LRCK) | PIN(FRANK_AUDIO_HAT_SDA) | PIN(FRANK_AUDIO_HAT_SCL);
#endif
#ifdef FRANK_AUDIO_PWM_LEFT
    t |= PIN(FRANK_AUDIO_PWM_LEFT) | PIN(FRANK_AUDIO_PWM_RIGHT);
#endif
#ifdef FRANK_AUDIO_PWM_BEEPER
    t |= PIN(FRANK_AUDIO_PWM_BEEPER);
#endif
#ifdef FRANK_I2C_SDA
    t |= PIN(FRANK_I2C_SDA) | PIN(FRANK_I2C_SCL);
#endif
#ifdef FRANK_USB_PIO_USB_DP
    t |= PINS(FRANK_USB_PIO_USB_DP, 2);
#endif
#ifdef FRANK_TAPE_IN                        /* something drives it */
    t |= PIN(FRANK_TAPE_IN);
#endif
#ifdef FRANK_LED_PLAIN
    t |= PIN(FRANK_LED_PLAIN);
#endif
#ifdef FRANK_LED_WS2812
    t |= PIN(FRANK_LED_WS2812);
#endif
#ifdef FRANK_LINK_A_DATA                    /* the other processor's */
    t |= PINS(FRANK_LINK_A_DATA, 10) | PINS(FRANK_LINK_B_DATA, 10) | PINS(FRANK_LINK_DB_IN, 2);
#endif
    return t;
}

static int uart_of(int gpio) { return (gpio >> 2 ^ gpio >> 3) & 1; }

/* cfg.card: 0 the board's own socket, 1 none, 2 + n: GPIO 2n and the next */
#if defined(FRANK_GPIO_ESP_TX) && defined(FRANK_GPIO_ESP_RX) && FRANK_GPIO_ESP_RX == FRANK_GPIO_ESP_TX + 1
enum { OWN = FRANK_GPIO_ESP_TX };
#else
enum { OWN = -1 };
#endif

static bool pair_ok(int gpio)
{
    const int top = (sysinfo_hw->package_sel & 1) ? 29 : 47;
    if (gpio < 0 || gpio + 1 > top || (taken() & PINS(gpio, 2))) return false;
#if LIB_PICO_STDIO_UART && defined(PICO_DEFAULT_UART)
    if (uart_of(gpio) == PICO_DEFAULT_UART) return false;       /* the console's */
#endif
    return true;
}
bool card_pins_ok(int v) { return v == 0 ? pair_ok(OWN) : v == 1 || pair_ok((v - 2) * 2); }
static int chosen(void) { return !card_pins_ok(cfg.card) || cfg.card == 1 ? -1 : cfg.card ? (cfg.card - 2) * 2 : OWN; }

const char *card_pins_text(void)            /* what else is at the chosen ones */
{
    static char t[48];
    const int p = chosen();
    const uint64_t m = p < 0 ? 0 : PINS(p, 2);
    uint64_t pad = 0, ps2 = 0;
#ifdef FRANK_NESPAD_CLK
    pad = PIN(FRANK_NESPAD_CLK) | PIN(FRANK_NESPAD_LATCH) | PIN(FRANK_NESPAD_DATA);
#endif
#ifdef FRANK_NESPAD_DATA2
    pad |= PIN(FRANK_NESPAD_DATA2);
#endif
#ifdef FRANK_PS2_KBD_CLK
    ps2 = PINS(FRANK_PS2_KBD_CLK, 2);
#endif
#ifdef FRANK_PS2_MOUSE_CLK
    ps2 |= PINS(FRANK_PS2_MOUSE_CLK, 2);
#endif
    if (p < 0) return cfg.card == 1 ? "No card" : "Choose its pins";
    snprintf(t, sizeof t, "UART%d%s", uart_of(p), m & pad ? ", not with a gamepad" : m & ps2 ? ", not with PS/2" : "");
    return t;
}

/* ---- the line: 115200 8N1 ---- */

static void drain(void)
{
    while (tx_out != tx_in && uart_is_writable(u)) uart_get_hw(u)->dr = tx[tx_out++ % RING];
}

static void isr(void)
{
    while (uart_is_readable(u)) {
        const uint32_t c = uart_get_hw(u)->dr;
        if (c & 0xF00) bad++;
        if (rx_in - rx_out < RING) rx[rx_in++ % RING] = (uint8_t)c;
        else bad++;
    }
    drain();
    if (tx_out == tx_in) hw_clear_bits(&uart_get_hw(u)->imsc, UART_UARTIMSC_TXIM_BITS);
}

static void line_close(void)
{
    if (!u) return;
    irq_set_enabled(UART_IRQ_NUM(u), false);
    irq_remove_handler(UART_IRQ_NUM(u), isr);
    uart_deinit(u);
    for (int i = 0; i < 2; i++) gpio_set_function((uint)(pin + i), was[i]);
    u = NULL;
}

static void line_open(int gpio)
{
    u = uart_of(gpio) ? uart1 : uart0;
    pin = gpio;
    rx_in = rx_out = tx_in = tx_out = bad = 0;
    uart_init(u, 115200);
    gpio_pull_up((uint)pin + 1);            /* no card: a line at rest, not noise */
    for (int i = 0; i < 2; i++) {
        was[i] = gpio_get_function((uint)(pin + i));
        gpio_set_function((uint)(pin + i), pin & 2 ? GPIO_FUNC_UART_AUX : GPIO_FUNC_UART);
    }
    irq_set_exclusive_handler(UART_IRQ_NUM(u), isr);
    irq_set_enabled(UART_IRQ_NUM(u), true);
    uart_get_hw(u)->imsc = UART_UARTIMSC_RXIM_BITS | UART_UARTIMSC_RTIM_BITS;
}

static void put(const void *p, size_t n)
{
    const uint8_t *b = p;
    uint32_t save;
    if (!u) return;
    while (n-- && tx_in - tx_out < RING) tx[tx_in++ % RING] = *b++;
    save = save_and_disable_interrupts();
    drain();
    if (tx_out != tx_in) hw_set_bits(&uart_get_hw(u)->imsc, UART_UARTIMSC_TXIM_BITS);
    restore_interrupts(save);
}

static void speed(uint32_t baud)
{
    if (!u) return;
    while (tx_out != tx_in) tight_loop_contents();
    uart_tx_wait_blocking(u);
    uart_set_baudrate(u, baud);
}

uint32_t card_bad(void) { return bad; }

static int get(void) { return !u || rx_out == rx_in ? -1 : rx[rx_out++ % RING]; }

/* ---- the network: its name in the file's first line, the password in the second ---- */

void wifi_load(void)
{
    FIL f;
    char *const to[2] = { wifi_name, wifi_password };
    const size_t room[2] = { sizeof wifi_name, sizeof wifi_password };
    char s[128];
    if (f_open(&f, WIFI, FA_READ) != FR_OK) return;
    for (int i = 0; i < 2 && f_gets(s, sizeof s, &f); i++) {
        const char *from = s;
        if (!i && !strncmp(s, "\xEF\xBB\xBF", 3)) from += 3;
        snprintf(to[i], room[i], "%s", from);
        to[i][strcspn(to[i], "\r\n")] = 0;
    }
    f_close(&f);
}

bool wifi_save(void)
{
    FIL f;
    bool ok;
    f_mkdir("/spectrum");
    if (f_open(&f, WIFI, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK) return false;
    ok = f_printf(&f, "%s\n%s\n", wifi_name, wifi_password) > 0;
    return f_close(&f) == FR_OK && ok;
}

/* ---- */

static void (*line_to)(const char *);
bool card_on(void) { return cfg.wifi || cfg.net == NET_WIFI; }
static netcard_config_t running FRANK_PSRAM_BSS;

/* as often as can be, in the menus too; what is set goes to work by itself */
void card_tick(void)
{
    static netcard_config_t want FRANK_PSRAM_BSS;
    const int p = card_on() || looking ? chosen() : -1;
    const uint32_t ms = to_ms_since_boot(get_absolute_time());
    int c;
    if (p < 0) { if (u) { netcard_stop(); line_close(); } return; }
    memset(&want, 0, sizeof want);
    if (card_on()) {
        snprintf(want.name, sizeof want.name, "%s", wifi_name);
        snprintf(want.password, sizeof want.password, "%s", wifi_password);
    }
    if (!u || pin != p || (!looking && memcmp(&want, &running, sizeof want))) {
        line_close();
        line_open(p);
        running = want;
        netcard_start(&running, put, speed);
    }
    while ((c = get()) >= 0) { const uint8_t b = (uint8_t)c; netcard_bytes(&b, 1); }
    netcard_tick(ms);
    relay_set(cfg.net == NET_WIFI ? cfg.net_server : NULL, cfg.net_room);
    relay_tick(ms, line_to);
    online_tick(ms);
}

void card_look(bool on)
{
    looking = on;
    if (!on) return;
    card_tick();
    netcard_scan();
}

const char *card_text(void) { return !card_on() ? "Off" : chosen() < 0 ? card_pins_text() : netcard_text(); }

/* a line to it, and what it says until it is silent, OK or an ERROR: the machine stands still meanwhile */
static void cmd_esp(const char *a)
{
    enum { FIRST = 1000, MOST = 5000 };     /* ms */
    char got[100];
    int n = 0, lines = 0;
    const bool open = u != NULL;
    const uint32_t start = time_us_32();
    if (!*a) {
        printf("esp: %s; %s; pairs", card_pins_text(), card_text());
        for (int i = 2; i < 2 + PAIRS; i++) if (card_pins_ok(i)) printf(" %d/%d:UART%d", (i - 2) * 2, (i - 2) * 2 + 1, uart_of((i - 2) * 2));
        printf("; %lu bytes in, %lu out, %lu bad\n", (unsigned long)rx_in, (unsigned long)tx_out, (unsigned long)bad);
        return;
    }
    if (chosen() < 0) { printf("esp: %s\n", card_pins_text()); return; }
    if (!open) line_open(chosen());
    while (get() >= 0) { }
    put(a, strlen(a));
    put("\r", 1);
    while (time_us_32() - start < (lines ? MOST : FIRST) * 1000u) {
        const int c = get();
        if (c < 0) continue;
        if (c != '\n' && c != '\r') { if (n < (int)sizeof got - 1) got[n++] = (char)c; continue; }
        if (!n) continue;
        got[n] = 0;
        n = 0;
        lines++;
        printf("esp: %s\n", got);
        if (!strcmp(got, "OK") || !strncmp(got, "ERROR", 5)) break;
    }
    if (!lines) printf("esp: silent on GPIO%d and %d%s\n", pin, pin + 1, n ? ", but for noise" : "");
    netcard_stop();
    line_close();                           /* card_tick() begins again, if it is to */
}

void card_init(void (*line)(const char *))
{
    line_to = line;
    frank_console_add("esp", cmd_esp, "[AT...]: a line to the Netcard, and its answer; alone: its pins, and how it is");
}
