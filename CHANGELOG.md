# Changelog

Nick's badge firmware, for the B1144C badge. Versions follow [semantic versioning](https://semver.org).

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
