# Changelog

Versions with "calnix" are this project's. Below them are [Nick's versions](#nicks-versions), which they are based on.

## calnix-v2.4 (2026-12-30)
- Uploads over Bluetooth can be compressed (zlib), on the new characteristic FEE2, see [FORMAT.md](FORMAT.md). The badge
  unpacks them while they arrive. They also come in pieces of 57 bytes instead of 16, and can go on after a broken connection.
  A 48 KB animation took 4 seconds from an iPhone, instead of 4.6 minutes. Space for messages stays the same.
- Bluetooth is off again after leaving BT-PAIRING with a button. Before, it stayed on until the next restart or upload, and as
  long as the PIN is off, anyone nearby could send something.
- With the PIN turned off, uploads over Bluetooth work without sending 0000 first.
- After an upload over Bluetooth, the badge disconnects and plays.
- Tested on the B1144_220515, B1144C_250404, B1144C_250901 and B1144C_260404, except for turning Bluetooth off after BT-PAIRING:
  that was added last and has only run in the emulator so far.

## calnix-v2.3 (2026-12-29)
Only a test version, never released.
- **Badges that play the same show keep together by radio**, without a cable. Turned on at different times, they find each
  other within seconds. The lower button restarts the show on all of them. It counts as the same show if it has as many
  pictures at the same speed, and is the only message on the badge.

## calnix-v2.2 (2026-12-29)
- The flash button is the one on pin PB22 on every board: the upper one on the B1144C_250404 and B1144C_260404, the
  lower one on the others.
- Holding it for 5 seconds restarts the chip into flash mode on purpose. Before, the code meant to erase the first block of
  the firmware, but crashed at `csrci mstatus`, which is not allowed in user mode. The crash handler then did the restart.
  Nothing is erased now, so the badge starts again if nothing is flashed.
- Also tested on the B1144C_250404. It takes the same file as the other USB-C boards.

## calnix-v2.1 (2026-12-29)
- Animations with shades are timed by the crystal instead of the internal oscillator, which was about 3 seconds off per hour.
  Two badges started together stay together.

## calnix-v2.0 (2026-12-28)
- Messages are kept in program memory the firmware doesn't need: 256 KB from address 0x30000, instead of 32 KB of data
  memory. The linker script keeps the firmware below it. Messages from before have to be sent again.
- Speeds of 40 and 60 pictures a second for animations with shades.
- Faster uploads over USB.

## calnix-v1.9 (2026-12-28)
- Support for the B1144_220515 with Micro USB, as a file of its own.
- The upper and lower button do the same on the B1144C_250901 and the B1144C_260404. The firmware finds out at the first press
  how they are wired, and remembers it.

## calnix-v1.8 (2026-12-28)
- The display is dark during an upload, and a running animation is always stopped first.

## calnix-v1.7 (2026-12-28)
- Plays the messages right after an upload, instead of "WORD HOMIE" and the menu.
- Don't use this version: it did not always stop a running animation during an upload.

## calnix-v1.3 to v1.5 (2026-12-28)
- Real shades. v1.3 showed them while a computer sent the pictures, v1.4 plays them from the badge, and v1.5 has the final
  8 shades and up to 30 pictures a second. All parts of a picture are shown in every refresh, so shades don't flicker.

## calnix-v1.0 to v1.2 (2026-12-28)
- Plays the saved messages right after switching on. The lower button during the startup text opens the menu instead.
- Own startup text, without FOSSASIA's scrolling text.
- The display code runs from RAM, and the radio's interrupts go first, for a better Bluetooth connection.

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
