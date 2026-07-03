# zmk-bootloader-1200

A [ZMK](https://zmk.dev) module that enters the UF2 bootloader when the host
performs a **1200-baud "touch"** on the board's USB CDC serial port — the same
trick the Arduino toolchain uses. This lets you flash firmware **without pressing
RESET or a key**, so the whole flow can be scripted:

```sh
# put the board into the bootloader, then copy the new firmware
stty -f /dev/cu.usbmodemXXXX 1200        # macOS  (Linux: stty -F /dev/ttyACM0 1200)
sleep 2                                    # wait for it to re-enumerate as the UF2 drive
cp my_keyboard.uf2 /Volumes/*XIAO-BOOT*/   # copy the firmware
```

Great for keyboards that live in a case, or for CI/scripted flashing.

## How it works

A low-priority thread watches the board CDC ACM (`board_cdc_acm_uart`). When the
host sets the line rate to **1200 baud** and then **closes the port (DTR goes
low)**, the module reboots into the bootloader via Zephyr's retention boot-mode
API — exactly the path ZMK's `&bootloader` behavior uses:

```c
bootmode_set(BOOT_MODE_TYPE_BOOTLOADER);
sys_reboot(SYS_REBOOT_WARM);
```

The Adafruit nRF52 bootloader reads the retained magic value on boot and comes up
in UF2 mode.

Like the Arduino cores, the trigger is **"1200 baud **and** port closed"**, not
merely "baud == 1200" — so a program that opens the port at 1200 and holds it open
does *not* reset; only releasing it does. `stty ... 1200` opens, sets, and closes,
so it works.

## Requirements

- An nRF52840 (or similar) board with the **Adafruit nRF52 UF2 bootloader**.
- A board target that provides Zephyr **retention boot-mode** (`CONFIG_RETENTION_BOOT_MODE`
  and the ZMK boot-mode magic mapper). On the Seeed XIAO nRF52840 this means the
  ZMK board variant **`xiao_ble/nrf52840/zmk`** (not the bare `xiao_ble`).
- A USB CDC ACM exposed as the devicetree node label **`board_cdc_acm_uart`**
  (present on the XIAO nRF52840 and similar boards).

`CONFIG_UART_LINE_CTRL` is selected automatically.

## Installation

Add the module to your `config/west.yml`:

```yaml
manifest:
  remotes:
    - name: zmkfirmware
      url-base: https://github.com/zmkfirmware
    - name: tadakado
      url-base: https://github.com/tadakado
  projects:
    - name: zmk
      remote: zmkfirmware
      revision: main
      import: app/west.yml
    - name: zmk-bootloader-1200
      remote: tadakado
      revision: main
  self:
    path: config
```

On boards that expose a `board_cdc_acm_uart` nodelabel (XIAO nRF52840 and
similar) that's it — `CONFIG_ZMK_BOOTLOADER_1200` defaults to `y`, nothing else
to do.

### Selecting the port on other boards

If your board doesn't have a `board_cdc_acm_uart` nodelabel, point the module at
your CDC ACM with a `chosen` node in your board/shield overlay:

```dts
/ {
    chosen {
        zmk,bootloader-1200-uart = &my_cdc_acm;
    };
};
```

The chosen node takes precedence over the nodelabel fallback.

## Configuration

| Kconfig | Default | Description |
|---|---|---|
| `CONFIG_ZMK_BOOTLOADER_1200` | `y` | Enable the 1200bps-touch bootloader trigger. |

## Notes

- **Split keyboards:** on a split *peripheral* ZMK does not bring USB up (that path
  is central-only), so the module calls `usb_enable()` itself there. Flash each
  half by connecting it individually.
- **False triggers:** because the trigger requires the port to be *closed* at 1200
  baud, ordinary console use (115200) and tools that merely hold a port open won't
  fire it. Note that 1200 baud is essentially never used by normal software.
- **Board portability:** the watched port is the `zmk,bootloader-1200-uart`
  chosen node if set, otherwise the `board_cdc_acm_uart` nodelabel (present on
  the XIAO nRF52840 and similar). On boards that provide neither, the module
  quietly disables itself (a Kconfig `depends on`), so it's safe to leave enabled
  everywhere.

## License

MIT — see [LICENSE](LICENSE).
