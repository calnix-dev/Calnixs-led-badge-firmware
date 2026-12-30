# From a stock badge to this firmware

It takes about 15 minutes, no soldering. You need:

- a badge from the [table of supported boards](README.md#supported-boards)
- a USB cable that carries data
- something to open the case, and metal tweezers
- a computer with Windows or Linux

> **Before you start**
> - The original firmware and its animations can't be saved or restored.
> - The battery is soldered in, so the board is live even when unplugged. Only touch C3 with the tweezers. Shorting
>   something else can break the board. Never bridge the battery's contacts.

## 1. Check your badge

Open the case and look at the back of the board.

1. The chip has to be a **CH582M**.
2. The display has to have **44 columns** and 11 rows.
3. The board number has to be in this table. It also tells you what to use in the next steps.

| Board | USB port | File | Hold this button in step 4 |
|---|---|---|---|
| B1144_220515 | Micro USB | `calnix-firmware-v2.4-b1144-microusb.bin` | the one next to the USB port |
| B1144C_240525 | USB-C | `calnix-firmware-v2.4-b1144c.bin` | the one next to the USB port |
| B1144C_250404 | USB-C | `calnix-firmware-v2.4-b1144c.bin` | the one **away from** the USB port |
| B1144C_250901 | USB-C | `calnix-firmware-v2.4-b1144c.bin` | the one next to the USB port |
| B1144C_260404 | USB-C | `calnix-firmware-v2.4-b1144c.bin` | the one **away from** the USB port |

If one of these doesn't match, stop here. Don't guess the button from a similar number: it changes back and forth.

## 2. Get the files

1. Download the file for your board, and `SHA256SUMS`. They are also in the folder [firmware](firmware):
   - USB-C: [calnix-firmware-v2.4-b1144c.bin](https://github.com/calnix-dev/Calnixs-led-badge-firmware/raw/main/firmware/calnix-firmware-v2.4-b1144c.bin)
   - Micro USB: [calnix-firmware-v2.4-b1144-microusb.bin](https://github.com/calnix-dev/Calnixs-led-badge-firmware/raw/main/firmware/calnix-firmware-v2.4-b1144-microusb.bin)
   - [SHA256SUMS](https://github.com/calnix-dev/Calnixs-led-badge-firmware/raw/main/firmware/SHA256SUMS)
2. Download [**wchisp**, the nightly build](https://github.com/ch32-rs/wchisp/releases/tag/nightly):
   `wchisp-win-x64.zip` for Windows or `wchisp-linux-x64.tar.gz` for Linux.
3. Unpack it and put the firmware file into the same folder as `wchisp`. Open a terminal there.
4. Check the download. The result has to match the line in `SHA256SUMS` (capitals don't matter):

   ```powershell
   Get-FileHash calnix-firmware-v2.4-b1144c.bin      # Windows
   ```
   ```sh
   sha256sum calnix-firmware-v2.4-b1144c.bin         # Linux
   ```

## 3. Set up the computer, once

### Windows

`wchisp` needs a driver for the chip's flash mode. Either one is enough:

- **WCH's own driver** (used for all our badges). It comes with
  [WCHISPStudio](https://www.wch-ic.com/downloads/WCHISPTool_Setup_exe.html), or separately as
  [CH372DRV](https://www.wch-ic.com/downloads/CH372DRV_ZIP.html). It needs the **nightly** `wchisp`: version 0.3.0 can't
  use this driver.
- **WinUSB with [Zadig](https://zadig.akeo.ie/)** (not tested by us). The badge has to be in flash mode for this (step 4).
  It shows up for about 10 seconds as USB ID `4348:55E0`. Choose WinUSB for that device and nothing else.

If Windows says that a `VCRUNTIME` file is missing, install
[Microsoft's Visual C++ runtime](https://learn.microsoft.com/en-US/cpp/windows/latest-supported-vc-redist).

### Linux

All our badges were flashed from Windows. The steps for Linux follow the instructions of `wchisp`. We started it on Ubuntu, but
have not flashed a badge from there yet.

The nightly `wchisp` needs Ubuntu 24.04, Debian 13 or newer. Make it executable first:

```sh
chmod +x wchisp
```

On older systems, take [version 0.3.0](https://github.com/ch32-rs/wchisp/releases/tag/v0.3.0) instead. It doesn't know
`--retry`, so let the shell repeat it: `until ./wchisp info; do sleep 1; done`, and the same with `flash` in step 6.

Then allow yourself to use the chip's flash mode without root:

```sh
echo 'SUBSYSTEM=="usb", ATTRS{idVendor}=="4348", ATTRS{idProduct}=="55e0", MODE="0666"' | sudo tee /etc/udev/rules.d/50-wchisp.rules
sudo udevadm control --reload-rules
```

## 4. Start flash mode

The chip only checks the flash button at the moment it gets power. The battery is always connected, so you have to
interrupt the power for a moment, by shorting the capacitor **C3**.

| USB-C boards | Micro USB board |
|---|---|
| ![C3 on USB-C boards](assets/c3-usb-c.jpg) | ![C3 on the Micro USB board](assets/c3-micro-usb.jpg) |
| At the end away from the USB port, between IC1 and RESET | At the end with the USB port, below the outer button |

The USB-C photo is of a similar board. Yours has a RESET button where this one has wires. That button does **not** start
flash mode.

1. Plug the badge into the computer.
2. In the terminal, start this. It waits up to a minute for the badge:

   ```powershell
   .\wchisp.exe --retry 60 info      # Windows
   ```
   ```sh
   ./wchisp --retry 60 info          # Linux
   ```
3. **Hold the button from the table** and keep holding it.
4. Touch both ends of C3 with the tweezers for a moment, then let go of C3, then of the button.

The display goes dark except for **one dot near the middle**. That is flash mode. It ends by itself after about 10 seconds
if nothing talks to the chip, and nothing has changed then.

**If the battery picture comes back instead**, you held the wrong button, or let go of it too early. Check the table and try
again. Holding the wrong one does no harm.

## 5. Check the chip

`wchisp` now shows what it found. Compare two lines:

- `Chip: CH582`
- `CFG_RESET_EN`: `0x1` on the USB-C boards, `0x0` on the Micro USB board

If one is different, stop and don't flash.

## 6. Flash

Right after that, with the file for your board:

```powershell
.\wchisp.exe --retry 60 flash calnix-firmware-v2.4-b1144c.bin      # Windows
```
```sh
./wchisp --retry 60 flash calnix-firmware-v2.4-b1144c.bin          # Linux
```

If flash mode has ended in the meantime, just repeat step 4 while this one waits.

It takes a few seconds and has to end with **`Verify OK`**. If it stops halfway, start flash mode again and repeat it: the
chip's flash mode can't be erased.

You don't need `wchisp config reset`, which some guides mention. We never used it.

## 7. Done

The badge starts with "CALNIX'S FIRMWARE VERSION (V.2.4)" and then shows its menu, as it has no messages yet. Press each
button once: that's how the firmware finds out how they are wired on your board, and it remembers it.

Then send it a first animation:

- **From a phone:** in the badge's menu, go down to BT-PAIRING with the lower button, and hold the upper one to choose it. Open
  the [phone app](https://calnix.dev/led-animation-app/phone/), pick **40C3** and press **Send to badge**. On an iPhone, open the
  page in the free app [Bluefy](https://apps.apple.com/app/id1492822055), as Safari can't use Bluetooth.
- **From a computer:** use the [LED badge app](https://github.com/calnix-dev/led-animation-app) over USB. This needs no driver.

Check that every column lights up, and close the case. While something plays, hold the lower button to get back to the menu.

## Updating later

No need to open the case again. Plug the badge in, start the command from step 6, and hold the **flash button from the
table for 5 seconds**. Nothing is erased, so if you don't flash, the badge just starts again after about 10 seconds.

- On v1.9 to v2.1, hold **both** buttons on the B1144C_260404.
- Coming from a version before v2.0, send your messages again. They moved to another place.
- To go back to Nick's firmware on a B1144C, flash
  [his file](https://github.com/Nixntric/nicks-badge-firmware/releases) the same way.

## If something doesn't work

| Problem | Try this |
|---|---|
| `No WCH ISP USB device found` | The badge wasn't in flash mode, or only after the time was up. Is the single dot lit? Try another cable: many only charge. |
| `Failed to open USB device` on Windows | You have the driver from WCH and `wchisp` 0.3.0. Use the nightly build. |
| `Failed to open USB device` on Linux | Check the udev rule, or try once with `sudo`. |
| Linux: is it in flash mode at all? | `sudo dmesg -w` shows `idVendor=4348, idProduct=55e0`. |
| Writing stops halfway | The USB connection dropped. Start flash mode again and repeat. |
| The badge stays dark after flashing | Start flash mode with C3 again and check that you have the right file. |
