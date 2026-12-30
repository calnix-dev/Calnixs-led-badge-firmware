# Calnix's badge firmware

This firmware is for LED name badges that have 44×11 dots and a **WCH CH582M** chip. It shows 8 shades of brightness and 60
pictures each second. It has 256 KB of memory for messages.

Its base is [Nick's badge firmware](https://github.com/Nixntric/nicks-badge-firmware) v1.4.0. The base of Nick's firmware is
[FOSSASIA's badgemagic-firmware](https://github.com/fossasia/badgemagic-firmware).

| Document | Contents |
|---|---|
| **[FLASHING.md](FLASHING.md)** | **How to install this firmware on a new badge, with Windows or Linux** |
| [firmware](firmware) | The firmware files, v2.4 |
| [BUILDING.md](BUILDING.md) | How to build the firmware, with Windows or Linux |
| [CHANGELOG.md](CHANGELOG.md) | The changes in each version |
| [FORMAT.md](FORMAT.md) | The data format, for persons who write programs |

> [!WARNING]
> - You cannot install the original firmware again. The chip has read protection, thus you cannot make a copy of it.
> - Firmware for a different board can cause permanent damage to the badge. Make sure that your board is in the table below.
> - You do this at your own risk.

## Supported boards

All these boards have a CH582M chip, 44×11 LEDs, two buttons and a soldered battery. Open the case and read the number on the
board.

| Board | USB port | Firmware file | Flash button |
|---|---|---|---|
| **B1144_220515** | Micro USB | `...-b1144-microusb.bin` | The button near the USB port |
| **B1144C_240525** | USB-C | `...-b1144c.bin` | The button near the USB port |
| **B1144C_250404** | USB-C | `...-b1144c.bin` | The button **away from** the USB port |
| **B1144C_250901** | USB-C | `...-b1144c.bin` | The button near the USB port |
| **B1144C_260404** | USB-C | `...-b1144c.bin` | The button **away from** the USB port |

- Always use the table to find the flash button. You cannot calculate its position from the board number.
- We installed the firmware on each of these boards and did a test. The last test on the B1144C_240525 was with v2.2.
- We did no tests with other boards, other chips, badges with four buttons, or displays with 48 or 55 columns.
- Do not use the file for one type of USB port on the other type. One LED line connects to a different pin. On USB-C boards,
  that pin is the reset pin.

## Differences from Nick's v1.4.0

| Function | Nick's v1.4.0 | This firmware (v2.4) |
|---|---|---|
| Brightness of a dot | On or off | **8 shades** |
| Speed of animations | 8 pictures each second, maximum | **60** pictures each second, maximum, with shades |
| Memory for messages | 32 KB | **256 KB**, in program memory that the firmware does not use |
| Clock for animations | Internal oscillator, with an error of approximately 3 seconds each hour | Crystal, for animations with shades |
| More than one badge as one display | No | **Yes, through radio.** You do not need a cable. |
| Time to send data through Bluetooth | Minutes: 16 bytes in each step | **Seconds:** the data is compressed |
| When the badge starts, and after you send data | The menu shows | **The messages show** |
| Boards | B1144C | B1144C, **B1144 with Micro USB**, **B1144C_250404** and **B1144C_260404** |
| When you hold the flash button for 5 seconds | Flash mode starts, because of a software error | Flash mode starts correctly, and the firmware stays on the chip |

These functions of Nick's firmware did not change: the brightness menu, tall images, inverted messages, borders and the 90 Hz
display. The badge also accepts messages in the format of the original firmware.

## Use the badge

### Open the menu

- When the badge shows messages, hold the lower button.
- When the badge starts, push the lower button while the start text moves across the display.

In the menu, push the lower button to go down. Hold the upper button to select an item.

### Send messages from a computer

Use the LED badge program from [led-animation-app](https://github.com/calnix-dev/led-animation-app) with a USB cable. You can also
use programs for the original badges.

### Send messages from a phone

1. Select BT-PAIRING in the menu of the badge.
2. Open this [web page](https://calnix.dev/led-animation-app/phone/) on the phone. The browser must have Web Bluetooth. On an
   iPhone, use the free browser Bluefy.
3. Select an animation and send it.

We did not do a test with the apps for the original badges.

### Set a PIN

When the badge is new, the PIN is off. While BT-PAIRING is on, all persons near you can send data to the badge. To prevent this,
select SECURITY in the menu and set the PIN to on.

### Use more than one badge as one display

1. Send each badge its part of the show. All parts must have the same number of pictures and the same speed.
2. Start the badges. They find each other through radio.
3. To start the show again on all badges, push the lower button of one badge.

If a person near you has a show with the same length and speed, their badges also connect to yours. This occurs although the
shows are different.

## Credits

- **Nick ([Nixntric](https://github.com/Nixntric/nicks-badge-firmware))** made the firmware that is the base of this version.
  Nick added the B1144C, messages directly from flash memory, 32 KB of data, brightness levels and a display without ghost dots.
  Nick also made it possible to start flash mode with the case closed. Refer to the [README](README-upstream.md) and the
  [changelog](CHANGELOG.md#nicks-versions). The installation procedure in that README is only for Nick's version.
- **[FOSSASIA](https://github.com/fossasia/badgemagic-firmware) and the contributors to badgemagic-firmware** found out how the
  hardware operates. They wrote the first open firmware.
- **arakonon** made it possible to build the firmware with the standard GCC compiler, as Nick's README tells you.
- [wchisp](https://github.com/ch32-rs/wchisp) by the ch32-rs team installs the firmware on the chip.

This repository contains the full history of the two projects. Use `git log` to see who wrote each part. The photos of C3 in
`assets/` are parts of `burn-badge.svg` from FOSSASIA. We added the red marks.

## License

The license is [Apache-2.0](LICENSE.md), the same as for the two projects. Each file that we changed has a note at the top.
The WCH library in `CH5xx_ble_firmware_library/` has its own license. You can use it only with chips from WCH.
