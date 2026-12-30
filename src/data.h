/* Changed for Calnix's firmware, see CHANGELOG.md */
#ifndef __DATA_H__
#define __DATA_H__

/* Messages are kept in the part of program flash the firmware doesn't need: 256 KB,
 * against 32 KB of data flash, and readable like memory. Link.ld keeps the firmware
 * below it. It can only be erased in blocks of 4 KB, and written in 4-byte words. */
#define STORE_START              (192 * 1024)
#define DATA_MAX_UPLOAD          (FLASH_ROM_MAX_SIZE - STORE_START) // header included
#define STORE(offs)              ((const uint8_t *)(STORE_START + (offs)))

/* The last two 256-byte pages of data flash hold settings: the high score at
 * their start, the config (config.c) at their end. */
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
	uint8_t pad2[2]; // for radio sync: which show this is, or 0
	uint8_t timestamp[6];
	uint8_t ext_magic[2]; // "TL" when the extension fields (invert, shaded, bands) are valid
	uint8_t invert;       // bitmask: show message n inverted, lighting the empty space too
	/* Bitmask: message n is an animation with shades. A frame is three planes side by
	 * side, 48 columns each like normal frames: bits 0, 1 and 2 of every pixel's
	 * shade, 0 (off) to 7. Its speeds are faster too, see shade_time in main.c */
	uint8_t shaded;

	/* Tall images: message n is bands[n] 11-row bands stacked top to bottom, stored
	 * one after another as if side by side. 0 or 1 means a normal 11-row bitmap. */
	uint8_t bands[8];
	/* Marching border style per message; 0 for the default (1 on, 3 off,
	 * counterclockwise), else BORDER_CUSTOM with the fields below */
	uint8_t border_style[8];

	uint8_t *bitmapdata;
}  __attribute__((packed)) data_legacy_t;

#define SHADE_BITS            (3)
#define SHADE_FRAME_COLS      (48 * SHADE_BITS)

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

void data_get_header(data_legacy_t *buf);
#ifdef RADIO_SYNC
uint16_t data_show_tag(void);
#endif

void data_cache_clear(void);
uint16_t bm_col(bm_t *bm, int x);
bm_t *flash2newbm(uint32_t n);

void data_upload_start(void);
int data_upload_feed(const uint8_t *buf, uint16_t n);
data_legacy_t *data_upload_header(void);
#ifdef BLE_UNPACK
void data_upload_hold(void);
int data_upload_commit(void);
uint8_t data_upload_peek(uint32_t pos);
#endif

int data_tail_write(uint16_t offs, const void *buf, uint16_t len);

uint16_t data_read_highscore(void);
void     data_write_highscore(uint16_t score);

#endif /* __DATA_H__ */
