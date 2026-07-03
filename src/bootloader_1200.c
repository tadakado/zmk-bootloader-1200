// SPDX-License-Identifier: MIT
// Reboot into the UF2 bootloader on the classic Arduino "1200bps touch": when
// the host has the board CDC ACM open at 1200 baud and then CLOSES it (DTR goes
// low), enter the bootloader. So flashing can be automated without RESET or a
// key. Same reboot path as ZMK's &bootloader.
//
// Like the Arduino cores, the trigger is "1200 baud + port closed", not merely
// "baud == 1200": a program that opens the port at 1200 and keeps it open does
// NOT reset -- only closing it (which a flash tool does) fires. `stty -f <port>
// 1200` opens+sets+closes, so it still works.

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/sys/reboot.h>
#include <zephyr/retention/bootmode.h>
#include <zephyr/usb/usb_device.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(boot1200, LOG_LEVEL_INF);

/* The CDC ACM to watch. Prefer an explicit chosen node
   (chosen { zmk,bootloader-1200-uart = &...; }); otherwise fall back to the
   board's "board_cdc_acm_uart" nodelabel (present on XIAO nRF52840 & friends),
   which keeps those boards zero-config. The Kconfig guarantees one exists. */
#if DT_HAS_CHOSEN(zmk_bootloader_1200_uart)
#define CDC_NODE DT_CHOSEN(zmk_bootloader_1200_uart)
#else
#define CDC_NODE DT_NODELABEL(board_cdc_acm_uart)
#endif

#define MAGIC_BAUD 1200

/* True when the host has set 1200 baud and the port is currently closed (DTR
   deasserted). Requiring DTR low means a tool merely holding the port open at
   1200 won't trigger -- only releasing it does. Default dtr=1 so a failed read
   is treated as "open" (no trigger). */
static bool closed_at_magic_baud(const struct device *cdc) {
    uint32_t baud = 0;
    uint32_t dtr = 1;
    return uart_line_ctrl_get(cdc, UART_LINE_CTRL_BAUD_RATE, &baud) == 0 &&
           baud == MAGIC_BAUD &&
           uart_line_ctrl_get(cdc, UART_LINE_CTRL_DTR, &dtr) == 0 && dtr == 0;
}

static void boot1200_thread(void *a, void *b, void *c) {
    ARG_UNUSED(a);
    ARG_UNUSED(b);
    ARG_UNUSED(c);

    const struct device *cdc = DEVICE_DT_GET(CDC_NODE);

    /* On a split peripheral ZMK doesn't bring USB up (that path is central-only),
       so enumerate it here. On the central it's already enabled (-EALREADY). */
#if !IS_ENABLED(CONFIG_ZMK_USB)
    usb_enable(NULL);
#endif

    while (!device_is_ready(cdc)) {
        k_sleep(K_MSEC(200));
    }

    while (1) {
        if (closed_at_magic_baud(cdc)) {
            /* Arduino-style debounce: confirm it's still closed at 1200 a moment
               later, so a host that immediately reopens the port cancels it. */
            k_sleep(K_MSEC(250));
            if (closed_at_magic_baud(cdc)) {
                LOG_INF("1200bps touch (port closed at 1200) -> bootloader");
                bootmode_set(BOOT_MODE_TYPE_BOOTLOADER);
                k_sleep(K_MSEC(50)); /* let the log flush */
                sys_reboot(SYS_REBOOT_WARM);
            }
        }
        k_sleep(K_MSEC(250));
    }
}

K_THREAD_DEFINE(boot1200_tid, 1024, boot1200_thread, NULL, NULL, NULL,
                K_LOWEST_APPLICATION_THREAD_PRIO, 0, 1000);
