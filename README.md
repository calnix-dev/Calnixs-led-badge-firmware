# Calnix's badge firmware

Firmware for 44×11 LED name badges with a **WCH CH582M** chip: real shades, animations at up to 60 pictures a second, and
256 KB for messages. It is based on [Nick's badge firmware](https://github.com/Nixntric/nicks-badge-firmware) v1.4.0,
which is based on [FOSSASIA's badgemagic-firmware](https://github.com/fossasia/badgemagic-firmware).

- **[FLASHING.md](FLASHING.md): from a stock badge to this firmware, on Windows or Linux**
- [firmware](firmware): the finished files, v2.4
- [BUILDING.md](BUILDING.md): build it yourself, on Windows or Linux
- [CHANGELOG.md](CHANGELOG.md): every version
- [FORMAT.md](FORMAT.md): what to send to the badge, for people who write programs

> **There is no way back to the original firmware.** It is read-protected, so nobody can make a copy of it first.
> Firmware for the wrong board can break a badge for good. Check yours against the table below. You do this at your own risk.

## Supported boards

All of them have a CH582M, 44×11 LEDs, two buttons and a soldered battery. Open the case and read the number on the board.

| Board | USB port | Firmware file | Flash button |
|---|---|---|---|
| **B1144_220515** | Micro USB | `...-b1144-microusb.bin` | the one next to the USB port |
| **B1144C_240525** | USB-C | `...-b1144c.bin` | the one next to the USB port |
| **B1144C_250404** | USB-C | `...-b1144c.bin` | the one **away from** the USB port |
| **B1144C_250901** | USB-C | `...-b1144c.bin` | the one next to the USB port |
| **B1144C_260404** | USB-C | `...-b1144c.bin` | the one **away from** the USB port |

The numbers don't tell which button it is: the 250404 has it at the other end than the boards before and after it.

Each of these was flashed and tested on a real badge, the B1144C_240525 last with v2.2. Anything else is untested: other board numbers, badges with four
buttons, 48 or 55 columns, or another chip.

The two files are not interchangeable: one LED line is on another pin, which is the reset pin on the USB-C boards.

## What's new since Nick's v1.4.0

| | Nick's v1.4.0 | This firmware (v2.4) |
|---|---|---|
| Brightness of a dot | on or off | **8 shades** |
| Animations | up to 8 pictures a second | **up to 60** with shades |
| Space for messages | 32 KB | **256 KB**, in program memory the firmware doesn't need |
| Timing | internal oscillator, about 3 seconds off per hour | shades: the crystal |
| Several badges as one display | | **keep together by radio**, no cable |
| Uploads over Bluetooth | 16 bytes at a time: minutes | also **compressed**: seconds |
| After switching on, and after an upload | opens the menu | **plays your messages** |
| Boards | B1144C | also the **B1144 with Micro USB**, and the **B1144C_250404** and **B1144C_260404**, whose buttons are wired the other way round |
| Hold the flash button for 5 s | starts flash mode, but by way of a crash | starts flash mode on purpose. Nothing is erased, so without flashing the badge starts again |

From Nick's version it keeps the brightness menu, tall images, inverted messages, borders, a steady 90 Hz display and many
fixes. Messages in the format of the original firmware still work.

## Using it

- The badge plays your messages as soon as it is on. To get the menu instead, press the lower button while the startup text
  scrolls by.
- Send animations over USB with the LED badge app that goes with this firmware (see [led-animation-app](https://github.com/calnix-dev/led-animation-app)), or with any program for the original badges.
- **From a phone:** choose BT-PAIRING in the menu and use the [phone app](https://calnix.dev/led-animation-app/phone/). It is a
  web page, for browsers with Web Bluetooth. On an iPhone, open it in the free app Bluefy. Other apps for the original badges
  should work too, but this wasn't tested.
- **PIN:** it is off at first, so anyone nearby can send something while a badge is in BT-PAIRING. Turn it on in the menu, under
  security.
- **Several badges:** send each its part of a show, all with as many pictures at the same speed. They find each other by radio.
  The lower button restarts the show on all of them. Badges of someone else nearby join in if their show is as long and as
  fast as yours, even if it is another one.

## Credits

- **Nick ([Nixntric](https://github.com/Nixntric/nicks-badge-firmware))** made the version this one is built on: support for
  the B1144C, messages played straight from flash, uploads of 32 KB, brightness levels, a display without ghost dots, flash
  mode without opening the case, and more. See his [README](README-upstream.md) (its flashing instructions are for his
  version) and the [change log](CHANGELOG.md#nicks-versions).
- **[FOSSASIA](https://github.com/fossasia/badgemagic-firmware) and the contributors to badgemagic-firmware** worked out the
  hardware and wrote the original open firmware.
- **arakonon** made it build with the standard GCC compiler, as Nick's README notes.
- [wchisp](https://github.com/ch32-rs/wchisp) by the ch32-rs team does the flashing.

This repository contains the complete history of both projects, so `git log` shows who wrote what. The photos of C3 in
`assets/` are cut from FOSSASIA's `burn-badge.svg`, with the red marks added.

## License

[Apache-2.0](LICENSE.md), like the projects it is based on. Files changed for this version say so at the top.
WCH's library in `CH5xx_ble_firmware_library/` has its own terms: it is for chips made by WCH.
