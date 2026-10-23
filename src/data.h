#ifndef __DATA_H__
#define __DATA_H__

/* The last two 256-byte pages of data flash hold settings: the high score at
 * their start, the config (config.c) at their end. Uploads stay below them. */
#define DATA_TAIL_START          (EEPROM_MAX_SIZE - 2 * EEPROM_PAGE_SIZE)
#define HIGHSCORE_EEPROM_OFFSET  DATA_TAIL_START
#define HIGHSCORE_MAGIC          0xA55A

#include <stdint.h>

#include "ISP583.h"
#include "bmlist.h"

typedef struct {
	uint8_t header[6]; // magic
	uint8_t flash;
	uint8_t marquee;
	uint8_t modes[8];

	uint16_t sizes[8]; // big endian

	/* Marching border thickness, a nibble per message (message 2k in the low
	 * nibble of byte k): bits 0-1 rows at top and bottom minus 1, bits 2-3
	 * columns at the sides minus 1 */
	uint8_t border_size[4];
	uint8_t pad2[2];
	uint8_t timestamp[6];
	uint8_t ext_magic[2]; // "TL" when the extension fields (invert, bands) are valid
	uint8_t invert;       // bitmask: show message n inverted, lighting the empty space too
	uint8_t pad1;

	/* Tall images: message n is bands[n] 11-row bands stacked top to bottom, stored
	 * one after another as if side by side. 0 or 1 means a normal 11-row bitmap. */
	uint8_t bands[8];
	/* Marching border style per message; 0 for the default (1 on, 3 off,
	 * counterclockwise), else BORDER_CUSTOM with the fields below */
	uint8_t border_style[8];

	uint8_t *bitmapdata;
}  __attribute__((packed)) data_legacy_t;

#define BORDER_CUSTOM         (1 << 7)
#define BORDER_CW             (1 << 6)
#define BORDER_ON(style)      (((style) & 7) + 1)        // lit pixels per dash
#define BORDER_GAP(style)     ((((style) >> 3) & 7) + 1) // dark pixels between dashes
#define BORDER_ROWS(size)     (((size) & 3) + 1)
#define BORDER_COLS(size)     ((((size) >> 2) & 3) + 1)

#define LEGACY_TRANSFER_WIDTH (16)
#define LEGACY_HEADER_SIZE (sizeof(data_legacy_t) - sizeof(uint8_t *))
#define LEGACY_GET_SPEED(mode) ((mode) >> 4)
#define LEGACY_GET_ANIMATION(mode) ((mode) & 0x0F)

enum ANIMATION_MODES {
	LEFT = 0,
	RIGHT,
	UP,
	DOWN,
	FIXED,
	ANIMATION,
	SNOWFLAKE,
	PICTURE,
	LASER,
};

static inline uint16_t bswap16(uint16_t i) {
	return (i >> 8) | (i << 8);
}
uint32_t bigendian16_sum(uint16_t *s, int len);

uint32_t data_flatSave(uint8_t *data, uint32_t len);
uint16_t data_flash2newmem(uint8_t **chunk, uint32_t n);

void data_get_header(data_legacy_t *buf);

void chunk2buffer(uint8_t *chunk, uint16_t size, uint16_t *buf);
void chunk2bm(uint8_t *chunk, uint16_t size, bm_t *bm);

bm_t *chunk2newbm(uint8_t *chunk, uint16_t size);
bm_t *flash2newbm(uint32_t n);

int data_tail_write(uint16_t offs, const void *buf, uint16_t len);

uint16_t data_read_highscore(void);
void     data_write_highscore(uint16_t score);

#endif /* __DATA_H__ */
