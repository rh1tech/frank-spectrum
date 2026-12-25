/*
 * frank-spectrum: what comes in over wires: the console's UART, with ZX Net on it, and a recorder's sound
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The UART keeps 32 bytes; at 115200 baud 230 come in a frame. So an interrupt takes them. A line of the network,
 * "~C net ...~", is taken out there: it is not the console's, which would answer it.
 */
#include <stdio.h>
#include <string.h>
#include "app.h"
#include "cassette.h"
#include "frank/platform.h"
#include "hardware/gpio.h"
#include "hardware/irq.h"
#include "hardware/sync.h"
#include "hardware/timer.h"
#include "relay.h"
#include "pico/stdlib.h"
#include "zxnet.h"

static uint32_t ticks;                      /* frames, whatever the machine does */

#if LIB_PICO_STDIO_UART && defined(PICO_DEFAULT_UART)
#include "hardware/uart.h"
#include "pico/stdio/driver.h"
#include "pico/stdio_uart.h"

enum { RING = 1024 };
static uint8_t ring[RING];
static volatile uint32_t ring_in, ring_out;
static char line[ZXNET_LINE] FRANK_PSRAM_BSS, tx[ZXNET_LINE + 16] FRANK_PSRAM_BSS;
static volatile int line_n;                 /* it is whole, and so long */
static volatile int tx_at, tx_n;
static const char mark[] = "~C net ";
enum { SHOWN = 3 };
static bool serves;

static void __not_in_flash_func(ring_put)(uint8_t c) { if (ring_in - ring_out < RING) ring[ring_in++ % RING] = c; }

static void __not_in_flash_func(came)(uint8_t c)
{
    static uint8_t matched;                 /* of mark[]; all: it is a line */
    static int n;
    if (matched == sizeof mark - 1) {
        if (c == '~') { if (!line_n && n) { line[n] = 0; line_n = n; } matched = 0; }
        else if (n < ZXNET_LINE - 1) { if (!line_n) line[n] = (char)c; n++; }
        else matched = 0;
        return;
    }
    /* "~C " goes on to the console at once, "net" when it is known to be something else */
    if (c == (uint8_t)mark[matched]) {
        if (++matched <= SHOWN) ring_put(c);
        else if (matched == sizeof mark - 1) { n = 0; ring_put('~'); }      /* an empty command: it does nothing */
        return;
    }
    for (int i = SHOWN; i < matched; i++) ring_put((uint8_t)mark[i]);
    ring_put(c);
    matched = c == '~';
}

static void __not_in_flash_func(fill)(void)
{
    uart_hw_t *const hw = uart_get_hw(uart_default);
    while (tx_at < tx_n && !(hw->fr & UART_UARTFR_TXFF_BITS)) hw->dr = (uint8_t)tx[tx_at++];
    if (tx_at < tx_n) hw_set_bits(&hw->imsc, UART_UARTIMSC_TXIM_BITS);
    else hw_clear_bits(&hw->imsc, UART_UARTIMSC_TXIM_BITS);
}

static void __not_in_flash_func(uart_isr)(void)
{
    uart_hw_t *const hw = uart_get_hw(uart_default);
    while (!(hw->fr & UART_UARTFR_RXFE_BITS)) came((uint8_t)hw->dr);
    fill();
}

/* what is printed goes between two lines of the network, never into one */
static void out_chars(const char *s, int n)
{
    const uint32_t start = time_us_32();
    while (tx_at < tx_n && time_us_32() - start < 60000) {
        const uint32_t save = save_and_disable_interrupts();
        fill();
        restore_interrupts(save);
    }
    stdio_uart.out_chars(s, n);
}
static void out_flush(void) { stdio_uart.out_flush(); }
static int in_chars(char *to, int n)
{
    int k = 0;
    while (k < n && ring_out != ring_in) to[k++] = (char)ring[ring_out++ % RING];
    return k ? k : PICO_ERROR_NO_DATA;
}
static stdio_driver_t driver = { .out_chars = out_chars, .out_flush = out_flush, .in_chars = in_chars,
#if PICO_STDIO_ENABLE_CRLF_SUPPORT
    .crlf_enabled = PICO_STDIO_DEFAULT_CRLF,
#endif
};

static bool send(const char *s)
{
    uint32_t save;
    int n;
    if (tx_at < tx_n) return false;
    n = snprintf(tx, sizeof tx, "~C net %s~\r\n", s);
    save = save_and_disable_interrupts();
    tx_at = 0;
    tx_n = n;
    fill();
    restore_interrupts(save);
    return true;
}

bool wire_there(void) { return true; }

static void wire_init(void)
{
    const uint irq = UART_IRQ_NUM(uart_default);
    stdio_flush();
    stdio_set_driver_enabled(&stdio_uart, false);
    irq_set_exclusive_handler(irq, uart_isr);
    irq_set_enabled(irq, true);
    uart_get_hw(uart_default)->imsc = UART_UARTIMSC_RXIM_BITS | UART_UARTIMSC_RTIM_BITS;
    stdio_set_driver_enabled(&driver, true);
    serves = true;
}

static void wire_net(void)
{
    if (line_n) { if (serves && cfg.net == NET_WIRE) zxnet_line(ticks, line); __dmb(); line_n = 0; }
    if (cfg.net == NET_WIRE && machine_has_if1()) zxnet_tick(ticks, send);
}
#else
bool wire_there(void) { return false; }     /* the console is USB's */
static void wire_init(void) { }
static void wire_net(void) { }
#endif

/* ---- a recorder: only on boards whose definition has a pin for it ---- */

#ifdef FRANK_TAPE_IN
bool cassette_there(void) { return true; }
static void __not_in_flash_func(tape_isr)(void)
{
    const uint32_t events = gpio_get_irq_event_mask(FRANK_TAPE_IN);
    if (!(events & (GPIO_IRQ_EDGE_RISE | GPIO_IRQ_EDGE_FALL))) return;
    gpio_acknowledge_irq(FRANK_TAPE_IN, events);
    cassette_edge(timer_hw->timerawl, gpio_get(FRANK_TAPE_IN));
}

static void cassette_tick(void)
{
    static bool on;
    if (on != (cfg.cassette != 0)) {
        on = cfg.cassette;
        if (on) {
            gpio_init(FRANK_TAPE_IN);
            gpio_add_raw_irq_handler(FRANK_TAPE_IN, tape_isr);
            irq_set_enabled(IO_IRQ_BANK0, true);
        } else {
            gpio_remove_raw_irq_handler(FRANK_TAPE_IN, tape_isr);
            if (zx.ear == cassette_ear) zx.ear = NULL;
        }
        gpio_set_irq_enabled(FRANK_TAPE_IN, GPIO_IRQ_EDGE_RISE | GPIO_IRQ_EDGE_FALL, on);
    }
    if (!on) return;
    cassette_frame(time_us_32());
    if (!zx.ear) zx.ear = cassette_ear;     /* a tape's file goes before it */
}
#else
bool cassette_there(void) { return false; }
static void cassette_tick(void) { }
#endif

static void net_line(const char *s) { if (cfg.net == NET_WIFI) zxnet_line(ticks, s); }

void wires_tick(void)
{
    ticks++;
    wire_net();
    card_tick();
    if (cfg.net == NET_WIFI && machine_has_if1()) zxnet_tick(ticks, relay_send);
    cassette_tick();
}

static void cmd_net(const char *a)
{
    char s[160];
    (void)a;
    zxnet_text(s, sizeof s, ticks);
    printf("net: %s: %s\n", !cfg.net ? "off" : cfg.net == NET_WIRE && !wire_there() ? "this console is no UART" : machine_has_if1() ? "on" : "no Interface 1", s);
    if (cfg.net == NET_WIFI) printf("Wi-Fi: %s; %s\n", card_text(), relay_text());
    if (cassette_there()) printf("recorder: %s, %u changes\n", cfg.cassette ? "on" : "off", cassette_edges());
}

void wires_init(void)
{
    wire_init();
    frank_console_add("net", cmd_net, "ZX Net, and the recorder's input: what they do. Another board's lines are \"net\" and more");
    card_init(net_line);
}
