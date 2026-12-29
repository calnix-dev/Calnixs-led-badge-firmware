# What to send to the badge

Uploads use the format of the original badges ("wang"): a header of 64 bytes, then the bitmaps. FOSSASIA describes it in
[BadgeBLE.md](BadgeBLE.md). Over USB, the badge is HID device `0416:5020` and takes it in pieces of 64 bytes.

Bytes that the original firmware ignores hold extra settings. They only count when bytes 44 and 45 are `TL`:

| Bytes | Meaning | Since |
|---|---|---|
| 32–35, 56–63 | Borders, see [Nick's table](README-upstream.md#upload-format-additions) | Nick |
| 46 | Bit n: show message n inverted | Nick |
| **47** | **Bit n: message n is an animation with shades** | v1.5 |
| 48–55 | Tall images: message n has this many bands of 11 rows | Nick |

An upload can have 262144 bytes, header included (32256 before v2.0).

## Animations with shades

- A normal picture is 48×11 dots: 6 strips of 8 columns, each 11 bytes from top to bottom, with the leftmost column in the
  highest bit. The badge shows the first 44 columns.
- A picture with shades is **three of these in a row, 198 bytes**: bit 0, bit 1 and bit 2 of every dot's shade, from 0 (off)
  to 7 (brightest). The shades look evenly spaced.
- The length of the message, in the header, counts strips as usual: 18 for each picture.
- The mode is 5 (animation). The speed is the upper half of the mode byte, from 0:

| Speed | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 |
|---|---|---|---|---|---|---|---|---|---|---|
| Pictures a second | 2 | 4 | 6 | 8 | 10 | 15 | 20 | 30 | 40 | 60 |

Speeds 8 and 9 need v2.0. 1323 pictures fit: 22 seconds at 60 a second.

## Which firmware is it?

The USB serial number starts with `BM1144-C fw: ` (USB-C) or `BM1144 fw: ` (Micro USB), followed by the version, such as
`calnix-v2.2`, and `id:` with the chip's number. That number is also the badge's Bluetooth address.
