# Changelog

The versions with "calnix" are the versions of this project. Their base is [Nick's versions](#nicks-versions), which are below.

## calnix-v2.4 (2026-12-30)
- The badge accepts compressed data (zlib) through Bluetooth, with the new characteristic FEE2. Refer to [FORMAT.md](FORMAT.md).
  - The badge decompresses the data while it receives the data.
  - Each step contains 57 bytes. Before, it contained 16 bytes.
  - The transfer can continue after the connection stops.
  - An animation of 48 KB from an iPhone was completed in 4 seconds. Before, the time was 4.6 minutes.
  - The memory for messages did not change.
- When you go out of BT-PAIRING with a button, Bluetooth goes off. Before, Bluetooth stayed on until the subsequent start or
  transfer. If the PIN was off, all persons near the badge could send data to it.
- When the PIN is off, it is not necessary to send 0000 before the data.
- After a transfer through Bluetooth, the badge disconnects and shows the messages.
- We did tests on the B1144_220515, B1144C_250404, B1144C_250901 and B1144C_260404. The test of the Bluetooth correction was only
  on the B1144C_260404.

## calnix-v2.3 (2026-12-29)
This was only a test version. We did not release it.
- **Badges that show the same animation stay synchronized through radio.** A cable is not necessary.
  - You can start the badges at different times. They find each other after some seconds.
  - The lower button starts the animation again on all badges.
  - The badges synchronize if their animations have the same number of pictures and the same speed. The animation must be the
    only message on the badge.

## calnix-v2.2 (2026-12-29)
- On all boards, the flash button is the button on pin PB22. This is the upper button on the B1144C_250404 and B1144C_260404. It
  is the lower button on the other boards.
- When you hold the flash button for 5 seconds, the chip starts flash mode correctly. This does not erase data. If you do not
  install firmware, the badge starts again.
  - Before, the code tried to erase the first block of the firmware. It failed at the instruction `csrci mstatus`, which is not
    permitted in user mode. The error handler then started the chip again.
- We did a test on the B1144C_250404. It uses the same file as the other USB-C boards.

## calnix-v2.1 (2026-12-29)
- Animations with shades use the crystal as their clock. Before, they used the internal oscillator, which had an error of
  approximately 3 seconds each hour. Two badges that start at the same time stay synchronized.

## calnix-v2.0 (2026-12-28)
- The messages are now in program memory that the firmware does not use. This is 256 KB from address 0x30000. Before, the
  messages were in 32 KB of data memory. The linker script keeps the firmware below this address.
- You must send your messages again after you install this version.
- Animations with shades can have 40 or 60 pictures each second.
- Transfers through USB are faster.

## calnix-v1.9 (2026-12-28)
- The firmware supports the B1144_220515 with Micro USB. This board has a different file.
- The upper button and the lower button have the same functions on the B1144C_250901 and the B1144C_260404. When you push a button
  for the first time, the firmware finds out how the buttons are connected. It keeps this data.

## calnix-v1.8 (2026-12-28)
- The display is dark during a transfer. The badge always stops the animation before a transfer.

## calnix-v1.7 (2026-12-28)
- The badge shows the messages immediately after a transfer. Before, it showed "WORD HOMIE" and the menu.
- Do not use this version. It did not always stop the animation during a transfer.

## calnix-v1.3 to v1.5 (2026-12-28)
- The badge shows shades.
  - In v1.3, a computer sent each picture.
  - In v1.4, the badge shows the pictures from its memory.
  - In v1.5, there are 8 shades and a maximum of 30 pictures each second.
- The badge shows all parts of a picture in each refresh. Thus the shades do not flicker.

## calnix-v1.0 to v1.2 (2026-12-28)
- The badge shows the messages immediately after it starts. To open the menu, push the lower button while the start text shows.
- The start text is new. The text from FOSSASIA does not show.
- The display code operates from RAM, and the radio has the highest priority. This makes the Bluetooth connection better.

# Nick's versions

## v1.4.0
- Uploads of up to 32,256 bytes, four times the stock 8 KB: about 450 animation frames.
  Messages are now drawn straight from data flash, not copied into RAM, which only had
  room for about 2 KB per message, so bigger GIFs crashed. Uploads are written to flash
  as they arrive.
- An upload cut short leaves no messages, instead of broken ones.
- The display goes blank during an upload.
- Tall images up to 2,805 pixels (255 bands), with Nick's Badge app.
- The splash is FOSSASIA's logo again, as in their firmware.
- The board is the B1144C, as printed on it: the build flag is now `HARDWARE_B1144C=1`.
- Fixes a memory leak each time the messages were reloaded.

## v1.3.3
- Fixes the badge freezing on startup after waking it with the upper key. The startup
  screen handed the waking press to the menu before the badge was set up: holding the
  key half a second or more selected the first menu item and froze it. Presses made
  before the menu appears are now ignored.

## v1.3.2
- OFF wakes on the upper key only. On USB, the charger's status changing by itself used
  to wake the badge straight back up.

## v1.3.1
- No stray LEDs during the startup screen: checking the charger no longer reconfigures
  its pin while the display is refreshing.
- BRIGHTNESS now comes before SECURITY in the menu.

## v1.3.0
- The USB serial number includes the chip ID (`BM1144-C fw: <version> id:<MAC>`), so
  apps can tell badges apart.

## v1.2.1
- The startup screen also shows after waking with a key.

## v1.2.0
- The firmware name and version scroll beside the battery on every startup, not only
  while charging.

## v1.1.3
- OFF waits for the keys to be released. On two-key badges, letting go of the upper key
  used to wake the badge again.

## v1.1.2
- The brightness label lines up with the menu text.

## v1.1.1
- The brightness label shows above the level bars.

## v1.1.0
- BRIGHTNESS in the badge menu: four levels, shown live, saved.
- Settings survive being saved more than once: flash is now erased before rewriting.
- The Snake high score no longer overwrites the settings.

## v1.0.1
- "WORD HOMIE" after an upload, instead of "BLUETOOTH OFF".
- Builds when the version is just a tag.

## v1.0.0
First release. Starting from FOSSASIA's firmware for the B1144C board:
- Hold the lower key for 5 seconds to enter flash mode, by erasing the firmware's first
  block. Before, the badge's case had to be opened.
- PIPR / PIXE splash, and a scrolling firmware name on the charging screen.
- Tall images, inverted messages, and a marching border with per-message dash, gap,
  thickness and direction.
- About 90 Hz refresh, with LED pins parked between columns so there are no ghost pixels.
- Frames are drawn whole, so the border doesn't flicker.
- Small images are centered; USB diagnostics for refresh timing.
