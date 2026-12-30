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

## Compressed, over Bluetooth

Since v2.4. The service FEE0 has the characteristic FEE1 for uploads in the original format, 16 bytes at a time, and **FEE2**
for the same upload compressed with zlib (RFC 1950, any level). Numbers are little endian. Write with response:

| Write to FEE2 | |
|---|---|
| `01 00`, time (6), packed length (4), unpacked length (4) | begin. The time is year & 255, month, day, hour, minute, second. The display goes dark |
| `02`, place (3), data | the next part, and where in the packed upload it belongs. Sending one again does no harm, a gap is refused |

An error `11` means that the badge is still busy: send the same part again. `08` means that it wants its PIN, which goes to
FEE1 as 16 bytes: four digits, then zeros. After any other error, read FEE2 and go on from what has arrived:

| Byte | Reading FEE2 |
|---|---|
| 0 | 1, the version of this protocol |
| 1 | 0 idle, 1 busy, 2 done, 3 failed |
| 2 | the most bytes to write at once |
| 3 | 1 if the PIN is needed |
| 4–7 | how much has arrived |
| 8–11 | the packed length |
| 12 | why it failed: 1 damaged, 2 wrong checksum, 3 flash, 4 not an animation, 5 stopped |

The badge plays and disconnects 1.5 seconds after it is done. If the connection breaks, it waits about 10 seconds for the
phone to come back. What was on the badge is only overwritten once data arrives, and a new upload only plays if its checksum
is right.

## Which firmware is it?

The USB serial number starts with `BM1144-C fw: ` (USB-C) or `BM1144 fw: ` (Micro USB), followed by the version, such as
`calnix-v2.4`, and `id:` with the chip's number. That number is also the badge's Bluetooth address. Over Bluetooth, the version is in the characteristic 2A26 of the service 180A.
