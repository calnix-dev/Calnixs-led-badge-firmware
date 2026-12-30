# Install this firmware on a new badge

This procedure is for a badge that has its original firmware. It is approximately 15 minutes long. You do not solder.

You must have:

- A badge from the [table of supported boards](README.md#supported-boards)
- A USB cable that can move data
- A tool to open the case
- Metal tweezers
- A computer with Windows or Linux

> [!WARNING]
> - You cannot install the original firmware again. You cannot make a copy of it or of its animations.
> - The battery is always connected. Thus the board has power when the USB cable is disconnected.
> - Touch only C3 with the tweezers. A short circuit at a different position can cause damage to the board.
> - Never connect the two contacts of the battery to each other.

## 1. Identify the board

1. Open the case.
2. Look at the rear side of the board.
3. Make sure that the chip is a **CH582M**.
4. Make sure that the display has **44 columns** and 11 rows.
5. Find the board number in this table. Write down the file and the flash button for your board.

| Board | USB port | File | Flash button |
|---|---|---|---|
| B1144_220515 | Micro USB | `calnix-firmware-v2.4-b1144-microusb.bin` | The button near the USB port |
| B1144C_240525 | USB-C | `calnix-firmware-v2.4-b1144c.bin` | The button near the USB port |
| B1144C_250404 | USB-C | `calnix-firmware-v2.4-b1144c.bin` | The button **away from** the USB port |
| B1144C_250901 | USB-C | `calnix-firmware-v2.4-b1144c.bin` | The button near the USB port |
| B1144C_260404 | USB-C | `calnix-firmware-v2.4-b1144c.bin` | The button **away from** the USB port |

> [!WARNING]
> If the chip, the display or the board number is different, stop here. Do not use the data of a board with a similar number.

## 2. Download the files

1. Download the firmware file for your board:
   - USB-C: [calnix-firmware-v2.4-b1144c.bin](https://github.com/calnix-dev/Calnixs-led-badge-firmware/raw/main/firmware/calnix-firmware-v2.4-b1144c.bin)
   - Micro USB: [calnix-firmware-v2.4-b1144-microusb.bin](https://github.com/calnix-dev/Calnixs-led-badge-firmware/raw/main/firmware/calnix-firmware-v2.4-b1144-microusb.bin)
2. Download [SHA256SUMS](https://github.com/calnix-dev/Calnixs-led-badge-firmware/raw/main/firmware/SHA256SUMS).
3. Download the nightly version of [**wchisp**](https://github.com/ch32-rs/wchisp/releases/tag/nightly):
   - Windows: `wchisp-win-x64.zip`
   - Linux: `wchisp-linux-x64.tar.gz`
4. Extract the `wchisp` file.
5. Put the firmware file in the same folder as `wchisp`.
6. Open a terminal in that folder.
7. Calculate the checksum of the firmware file. If you have the Micro USB board, change the file name.

   ```powershell
   Get-FileHash calnix-firmware-v2.4-b1144c.bin      # Windows
   ```
   ```sh
   sha256sum calnix-firmware-v2.4-b1144c.bin         # Linux
   ```
8. Compare the result with the line in `SHA256SUMS`. The two must be the same. Capital letters are not important.

The files are also in the folder [firmware](firmware).

## 3. Prepare the computer

Do this step only one time.

### Windows

`wchisp` must have a driver for the flash mode of the chip. Install **one** of these drivers:

| Driver | Where to find it | Notes |
|---|---|---|
| **WCH driver** | In [WCHISPStudio](https://www.wch-ic.com/downloads/WCHISPTool_Setup_exe.html), or separately as [CH372DRV](https://www.wch-ic.com/downloads/CH372DRV_ZIP.html) | We used this driver for all our badges. Use the **nightly** version of `wchisp`. Version 0.3.0 cannot use this driver. |
| **WinUSB** | In [Zadig](https://zadig.akeo.ie/) | We did no test with this driver. |

To install WinUSB:

1. Start flash mode (step 4). The badge then shows as USB ID `4348:55E0` for approximately 10 seconds.
2. In Zadig, select WinUSB for this device. Do not change other devices.

If Windows tells you that a `VCRUNTIME` file is missing, install the
[Visual C++ runtime from Microsoft](https://learn.microsoft.com/en-US/cpp/windows/latest-supported-vc-redist).

### Linux

We installed the firmware on all our badges from Windows. The steps for Linux are from the instructions of `wchisp`. We started
`wchisp` on Ubuntu, but we did not install firmware on a badge from there.

The nightly version of `wchisp` operates on Ubuntu 24.04, Debian 13, or later versions.

1. Make the file executable:

   ```sh
   chmod +x wchisp
   ```
2. Give your user permission to use the flash mode of the chip:

   ```sh
   echo 'SUBSYSTEM=="usb", ATTRS{idVendor}=="4348", ATTRS{idProduct}=="55e0", MODE="0666"' | sudo tee /etc/udev/rules.d/50-wchisp.rules
   sudo udevadm control --reload-rules
   ```

On older systems, use [version 0.3.0](https://github.com/ch32-rs/wchisp/releases/tag/v0.3.0). This version does not have the
option `--retry`. Use a loop in the shell:

- In step 4: `until ./wchisp info; do sleep 1; done`
- In step 6: the same loop, with the `flash` command

## 4. Start flash mode

The chip reads the flash button only when it gets power. The battery always supplies power. Thus you must stop the power for a
moment. To do this, make a short circuit across the capacitor **C3**.

| USB-C boards | Micro USB board |
|---|---|
| ![C3 on USB-C boards](assets/c3-usb-c.jpg) | ![C3 on the Micro USB board](assets/c3-micro-usb.jpg) |
| C3 is at the end away from the USB port, between IC1 and RESET. | C3 is at the end with the USB port, below the outer button. |

The photo for USB-C shows a similar board. Your board has a RESET button at the position of the wires in the photo. The RESET
button does **not** start flash mode.

1. Connect the badge to the computer.
2. Run this command. It waits a maximum of one minute for the badge.

   ```powershell
   .\wchisp.exe --retry 60 info      # Windows
   ```
   ```sh
   ./wchisp --retry 60 info          # Linux
   ```
3. **Hold the flash button** from the table. Do not release it.
4. Touch the two ends of C3 with the tweezers for a moment.
5. Remove the tweezers from C3.
6. Release the flash button.

In flash mode, the display is dark and only **one dot near the center** is on.

If no program uses the chip, flash mode stops after approximately 10 seconds. The badge then starts again without changes.

**If the battery symbol shows again**, you held the incorrect button or released the button too early. This does not cause
damage. Look at the table and do this step again.

## 5. Examine the chip data

`wchisp` shows data about the chip. Compare these two lines:

| Line | USB-C boards | Micro USB board |
|---|---|---|
| `Chip` | `CH582` | `CH582` |
| `CFG_RESET_EN` | `0x1` | `0x0` |

> [!WARNING]
> If one of these values is different, stop here. Do not install the firmware.

## 6. Install the firmware

1. Immediately after step 5, run this command. If you have the Micro USB board, change the file name.

   ```powershell
   .\wchisp.exe --retry 60 flash calnix-firmware-v2.4-b1144c.bin      # Windows
   ```
   ```sh
   ./wchisp --retry 60 flash calnix-firmware-v2.4-b1144c.bin          # Linux
   ```
2. If flash mode stopped before this, do step 4 again while the command waits.
3. Wait some seconds. Make sure that the last message is **`Verify OK`**.

If the installation stops before the end, start flash mode and run the command again. It is not possible to erase the flash
mode of the chip.

Some instructions on the internet tell you to use `wchisp config reset`. This command is not necessary. We did not use it.

## 7. Do a test of the badge

1. Make sure that the badge shows "CALNIX'S FIRMWARE VERSION (V.2.4)". After this text, the badge shows its menu, because it has
   no messages.
2. Push each button one time. The firmware then finds out how the buttons are connected. It keeps this data.
3. Send an animation to the badge from a phone or from a computer. The two procedures are below.
4. Make sure that all columns of the display come on.
5. Close the case.

**From a phone:**

1. In the menu, push the lower button until BT-PAIRING shows.
2. Hold the upper button to select it.
3. Open this [web page](https://calnix.dev/led-animation-app/phone/) on the phone. On an iPhone, use the free browser
   [Bluefy](https://apps.apple.com/app/id1492822055). Safari cannot use Bluetooth.
4. Select **40C3**.
5. Tap **Send to badge**.

**From a computer:** Use the [LED badge program](https://github.com/calnix-dev/led-animation-app) with the USB cable. A driver is
not necessary.

To go back to the menu while an animation shows, hold the lower button.

## Install a new version

You do not open the case for this.

1. Connect the badge to the computer.
2. Run the command from step 6 with the new file.
3. Hold the **flash button from the table for 5 seconds**.

This does not erase data. If you do not install firmware, the badge starts again after approximately 10 seconds.

These exceptions apply:

- On the B1144C_260404 with v1.9 to v2.1, hold the **two** buttons.
- If the badge has a version before v2.0, send your messages again after the installation. The messages now have a different
  position in the memory.
- To install Nick's firmware on a B1144C, use the same procedure with
  [Nick's file](https://github.com/Nixntric/nicks-badge-firmware/releases).

## Problems and solutions

| Problem | Solution |
|---|---|
| `wchisp` shows `No WCH ISP USB device found` | The badge was not in flash mode, or it was too late. Make sure that the one dot is on. Use a different USB cable, because many cables only charge. |
| Windows: `wchisp` shows `Failed to open USB device` | You have the WCH driver and `wchisp` 0.3.0. Use the nightly version. |
| Linux: `wchisp` shows `Failed to open USB device` | Make sure that the udev rule is correct. As an alternative, use `sudo` one time. |
| Linux: You do not know if the badge is in flash mode | Run `sudo dmesg -w`. In flash mode, it shows `idVendor=4348, idProduct=55e0`. |
| The installation stops before the end | The USB connection stopped. Start flash mode and run the command again. |
| The display stays dark after the installation | Start flash mode with C3 again. Make sure that you have the correct file for your board. |
