# Data format

This document is for persons who write programs that send data to the badge.

The badge accepts the format of the original badges ("wang"). The data has a header of 64 bytes, and then the bitmaps. Refer to
[BadgeBLE.md](BadgeBLE.md) from FOSSASIA for a description.

- For USB, the badge is the HID device `0416:5020`. Send the data in steps of 64 bytes.
- The maximum quantity of data is 262144 bytes, with the header. Before v2.0, it was 32256 bytes.

## Additions to the header

The original firmware ignores some bytes of the header. This firmware uses them for more settings. They are applicable only if
bytes 44 and 45 are `TL`.

| Bytes | Function | Added by |
|---|---|---|
| 32–35, 56–63 | Borders. Refer to [Nick's table](README-upstream.md#upload-format-additions). | Nick |
| 46 | Bit n: message n is inverted | Nick |
| **47** | **Bit n: message n is an animation with shades** | v1.5 |
| 48–55 | Tall images: the number of bands in message n. Each band has 11 rows. | Nick |

## Animations with shades

A usual picture has 48×11 dots. It has 6 strips, and each strip has 8 columns. Each strip has 11 bytes, from the top to the
bottom. The highest bit is the left column. The badge shows the first 44 columns.

A picture with shades contains **three of these pictures, one after the other (198 bytes)**. They contain bit 0, bit 1 and bit 2
of the shade of each dot. A shade is a number from 0 (off) to 7 (maximum brightness). The steps between the shades look equal.

The header has these values:

- The length of the message is the number of strips, as usual. Each picture has 18 strips.
- The mode is 5 (animation).
- The speed is in the upper half of the mode byte. It starts at 0.

| Speed | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 |
|---|---|---|---|---|---|---|---|---|---|---|
| Pictures each second | 2 | 4 | 6 | 8 | 10 | 15 | 20 | 30 | 40 | 60 |

Speeds 8 and 9 are only in v2.0 and later. The badge can hold 1323 pictures. This is 22 seconds at 60 pictures each second.

## Compressed data through Bluetooth

This function is only in v2.4 and later. The Bluetooth service FEE0 has two characteristics for data:

| Characteristic | Data |
|---|---|
| FEE1 | The original format, 16 bytes in each step |
| **FEE2** | The same data, compressed with zlib (RFC 1950). You can use all compression levels. |

### Send the data

The first byte of a number is the lowest byte (little endian). Write to FEE2 with response.

| Command | Bytes | Function |
|---|---|---|
| Start | `01 00`, time (6 bytes), compressed length (4 bytes), initial length (4 bytes) | Starts the transfer. The display becomes dark. |
| Data | `02`, position (3 bytes), data | Sends the subsequent part of the compressed data. |

- The time is: year & 255, month, day, hour, minute, second.
- The position is the location of this part in the compressed data.
- You can send the same part again. The badge ignores it.
- Do not skip a part. The badge does not accept it.

### Errors

| Error | Cause | What to do |
|---|---|---|
| `11` | The badge is busy. | Send the same part again. |
| `08` | The badge must have the PIN. | Write 16 bytes to FEE1: the four digits, and then zeros. |
| Other errors | The badge did not accept the command. | Read FEE2. Continue from the quantity of data that the badge received. |

### Read the status

Read FEE2 to get these bytes:

| Byte | Contents |
|---|---|
| 0 | The version of this protocol: 1 |
| 1 | The status: 0 = not active, 1 = busy, 2 = completed, 3 = failed |
| 2 | The maximum number of bytes in one write command |
| 3 | 1 if the PIN is necessary |
| 4–7 | The quantity of data that the badge received |
| 8–11 | The compressed length |
| 12 | The cause of a failure: 1 = data error, 2 = incorrect checksum, 3 = flash memory error, 4 = not an animation, 5 = stopped |

### After the transfer

- The badge disconnects and shows the messages 1.5 seconds after the transfer is completed.
- If the connection stops, the badge waits approximately 10 seconds for a new connection.
- The badge keeps its old messages until it receives the first data.
- The badge shows the new messages only if the checksum is correct.

## Find the firmware version

The USB serial number has these parts:

1. `BM1144-C fw: ` for USB-C boards, or `BM1144 fw: ` for Micro USB boards
2. The version, for example `calnix-v2.4`
3. `id:` and the number of the chip. This number is also the Bluetooth address of the badge.

For Bluetooth, read the version from the characteristic 2A26 of the service 180A.
