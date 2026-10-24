#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "ISP583.h"

#include "data.h"
#include "leddrv.h"

#define MAX(x, y) (((x) > (y)) ? (x) : (y))
#define MIN(x, y) (((x) < (y)) ? (x) : (y))

uint32_t bigendian16_sum(uint16_t *s, int len)
{
	uint32_t sum = 0;
	while (len-- > 0) {
		sum += bswap16(s[len]);
	}
	return sum;
}

void data_get_header(data_legacy_t *buf)
{
	EEPROM_READ(0, buf, LEGACY_HEADER_SIZE);
}

/* Messages are read from data flash as they're shown, not loaded into RAM:
 * flash has room for over 30 KB of them, RAM for only a few. A message is
 * stored as 8-column strips of 11 bytes, one per row, the leftmost column in
 * the top bit. The strips read last are kept decoded, a column per uint16_t. */
#define STRIP_COLS   (8)
#define STRIP_BYTES  (LED_ROWS)
#define CACHE_STRIPS (16) // a frame spans up to 7 strips, a tall image's 2 bands 14

static struct {
	uint16_t addr; // 0 for none: strips start after the header
	uint16_t cols[STRIP_COLS];
} cache[CACHE_STRIPS];

/* For after flash changes. Not from interrupts: a column being read when
 * one came in would be cached again afterwards. */
void data_cache_clear(void)
{
	memset(cache, 0, sizeof(cache));
}

static void decode_strip(const uint8_t *rows, uint16_t *cols)
{
	for (int i = 0; i < STRIP_COLS; i++) {
		uint16_t c = 0;
		for (int j = 0; j < LED_ROWS; j++)
			c |= ((rows[j] >> (7 - i)) & 1) << j;
		cols[i] = c;
	}
}

/* Column x of a bitmap, bit n lighting row n */
uint16_t bm_col(bm_t *bm, int x)
{
	if (bm->buf)
		return bm->buf[x];

	uint16_t addr = bm->flash_offs + x / STRIP_COLS * STRIP_BYTES;
	int slot = (addr - LEGACY_HEADER_SIZE) / STRIP_BYTES % CACHE_STRIPS;
	if (cache[slot].addr != addr) {
		uint8_t rows[STRIP_BYTES];
		EEPROM_READ(addr, rows, STRIP_BYTES);
		decode_strip(rows, cache[slot].cols);
		cache[slot].addr = addr;
	}
	return cache[slot].cols[x % STRIP_COLS];
}

/* Columns up to the last lit one in any band, to center narrow tall images */
static uint16_t content_width(bm_t *bm)
{
	int strips = bm->width * MAX(bm->bands, 1) / STRIP_COLS;
	uint16_t w = 0;
	for (int s = 0; s < strips; s++) {
		uint8_t rows[STRIP_BYTES], lit = 0;
		EEPROM_READ(bm->flash_offs + s * STRIP_BYTES, rows, STRIP_BYTES);
		for (int j = 0; j < STRIP_BYTES; j++)
			lit |= rows[j];
		for (int i = STRIP_COLS - 1; i >= 0; i--) {
			if (lit & (1 << (7 - i))) {
				int x = (s * STRIP_COLS + i) % bm->width;
				w = MAX(w, x + 1);
				break;
			}
		}
	}
	return w;
}

bm_t *flash2newbm(uint32_t n)
{
	data_legacy_t header;
	data_get_header(&header);
	if (memcmp(header.header, "wang", 5))
		return NULL; // There is no bitmap stored in flash

	uint32_t strips = bswap16(header.sizes[n]);
	uint32_t offs = LEGACY_HEADER_SIZE + bigendian16_sum(header.sizes, n) * STRIP_BYTES;
	if (strips == 0 || offs + strips * STRIP_BYTES > DATA_MAX_UPLOAD)
		return NULL;

	bm_t *bm = calloc(1, sizeof(*bm));
	if (!bm)
		return NULL;
	bm->next = bm;
	bm->prev = bm;
	bm->width = strips * STRIP_COLS;
	bm->flash_offs = offs;

	if (!memcmp(header.ext_magic, "TL", 2)) {
		bm->is_inverted = (header.invert & (1 << n)) != 0;
		bm->border_style = header.border_style[n];
		bm->border_size = (header.border_size[n / 2] >> (n % 2 * 4)) & 0x0F;
		if (header.bands[n] > 1 && bm->width % header.bands[n] == 0) {
			bm->bands = header.bands[n];
			bm->width /= bm->bands;
			bm->content_width = content_width(bm);
		}
	}

	bm->is_flash = (header.flash & (1 << n)) != 0;
	bm->is_marquee = (header.marquee & (1 << n)) != 0;
	bm->modes = header.modes[n];

	return bm;
}

/* Uploads are written to data flash as they arrive, since RAM can't hold a
 * big one, erasing a page ahead of the writes. The header goes in last, so an
 * upload cut short leaves no messages rather than broken ones. */
static struct {
	uint8_t header[LEGACY_HEADER_SIZE];
	uint16_t pos, len, erased;
	int receiving;
} up;

void data_upload_start(void)
{
	memset(&up, 0, sizeof(up));
	up.receiving = 1;
}

data_legacy_t *data_upload_header(void)
{
	return (data_legacy_t *)up.header;
}

/* Takes the next part of an upload: returns 0 while more is to come, 1 once
 * it's saved, negative if it's too big or flash failed. */
int data_upload_feed(const uint8_t *buf, uint16_t n)
{
	if (!up.receiving)
		return -1;

	while (n && up.pos < LEGACY_HEADER_SIZE) {
		up.header[up.pos++] = *buf++;
		n--;
	}
	if (up.pos < LEGACY_HEADER_SIZE)
		return 0;

	if (!up.len) {
		uint32_t len = LEGACY_HEADER_SIZE
			+ bigendian16_sum(data_upload_header()->sizes, 8) * STRIP_BYTES;
		if (len > DATA_MAX_UPLOAD)
			goto fail;
		up.len = len;
		if (EEPROM_ERASE(0, EEPROM_PAGE_SIZE)) // the old header first
			goto fail;
		up.erased = EEPROM_PAGE_SIZE;
	}

	n = MIN(n, up.len - up.pos); // the last packet is padded
	if (n) {
		for (; up.erased < up.pos + n; up.erased += EEPROM_PAGE_SIZE)
			if (EEPROM_ERASE(up.erased, EEPROM_PAGE_SIZE))
				goto fail;
		if (EEPROM_WRITE(up.pos, (void *)buf, n))
			goto fail;
		up.pos += n;
	}
	if (up.pos < up.len)
		return 0;

	up.receiving = 0;
	if (EEPROM_WRITE(0, up.header, LEGACY_HEADER_SIZE))
		return -3;
	return 1;
fail:
	up.receiving = 0;
	return -2;
}

uint16_t data_read_highscore(void)
{
    uint16_t magic, hs;
    EEPROM_READ(HIGHSCORE_EEPROM_OFFSET, &magic, sizeof(magic));
    EEPROM_READ(HIGHSCORE_EEPROM_OFFSET + 2, &hs, sizeof(hs));
    if (magic != HIGHSCORE_MAGIC)
        return 0;
    return hs;
}

void data_write_highscore(uint16_t score)
{
    uint16_t buf[2];
    buf[0] = HIGHSCORE_MAGIC;
    buf[1] = score;
    data_tail_write(HIGHSCORE_EEPROM_OFFSET, buf, sizeof(buf));
}

/* Write into the settings pages at the end of data flash. Flash must be erased
 * before it's written again, a whole page at least, so read both pages, change
 * them and write them back: the rest of the settings survive. */
int data_tail_write(uint16_t offs, const void *buf, uint16_t len)
{
	const uint16_t size = EEPROM_MAX_SIZE - DATA_TAIL_START;
	if (offs < DATA_TAIL_START || offs + len > EEPROM_MAX_SIZE)
		return -1;

	uint8_t *tail = malloc(size); // heap, not the stack: flash calls need plenty of it
	if (!tail)
		return -1;
	int r = EEPROM_READ(DATA_TAIL_START, tail, size);
	if (!r) {
		memcpy(tail + (offs - DATA_TAIL_START), buf, len);
		r = EEPROM_ERASE(DATA_TAIL_START, size);
	}
	if (!r)
		r = EEPROM_WRITE(DATA_TAIL_START, tail, size);
	free(tail);
	return r;
}
