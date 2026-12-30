#ifndef __UNPACK_H__
#define __UNPACK_H__

#include <stdint.h>

/* What the phone writes to characteristic FEE2, numbers in little endian:
 *   01 00 time[6] packed[4] size[4]   begin: the time for the clock, as in the upload's header, and the length
 *                                     of the upload when packed (zlib) and when unpacked
 *   02 at[3] data...                  the next part, which belongs at this place in the packed upload
 * It can read there how that goes, see unpack_status(). */
#define UNPACK_BEGIN       (1)
#define UNPACK_DATA        (2)
#define UNPACK_BEGIN_LEN   (16)
#define UNPACK_DATA_HEAD   (4)
#define UNPACK_STATUS_LEN  (16)
#define UNPACK_PATIENCE    (4)    // times 2 to 3 s
#define UNPACK_SPACE       (1408) // bytes to work with, borrowed

enum { UNPACK_IDLE, UNPACK_BUSY, UNPACK_DONE, UNPACK_FAILED };
enum { UNPACK_OK, UNPACK_BAD_DATA, UNPACK_BAD_SUM, UNPACK_FLASH, UNPACK_NOT_FOR_US, UNPACK_STOPPED };
enum { UNPACK_TAKEN, UNPACK_REFUSED, UNPACK_FULL };

void unpack_init(void *space);
int unpack_rx(const uint8_t *buf, uint16_t len);
void unpack_status(uint8_t *out, uint16_t part_max, int locked);
void unpack_stop(void);
int unpack_waits(void);
int unpack_ended(void);
int unpack_step(void);

#endif /* __UNPACK_H__ */
