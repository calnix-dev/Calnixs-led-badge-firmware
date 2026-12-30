/* Changed for Calnix's firmware, see CHANGELOG.md */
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
	memcpy(buf, STORE(0), LEGACY_HEADER_SIZE);
}

#ifdef RADIO_SYNC
/* Tells apart shows as long as each other, if whoever sent them filled it in */
uint16_t data_show_tag(void)
{
	const uint8_t *tag = STORE(offsetof(data_legacy_t, pad2));
	return tag[0] | tag[1] << 8;
}
#endif

/* Messages are read from flash as they're shown, not loaded into RAM: flash has
 * room for 256 KB of them, RAM for only a few. A message is
 * stored as 8-column strips of 11 bytes, one per row, the leftmost column in
 * the top bit. The strips read last are kept decoded, a column per uint16_t. */
#define STRIP_COLS   (8)
#define STRIP_BYTES  (LED_ROWS)
#define CACHE_STRIPS (16) // a frame spans up to 7 strips, a tall image's 2 bands 14

static struct {
	uint32_t addr; // 0 for none: strips start after the header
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

	uint32_t addr = bm->flash_offs + x / STRIP_COLS * STRIP_BYTES;
	int slot = (addr - LEGACY_HEADER_SIZE) / STRIP_BYTES % CACHE_STRIPS;
	if (cache[slot].addr != addr) {
		decode_strip(STORE(addr), cache[slot].cols);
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
		const uint8_t *rows = STORE(bm->flash_offs + s * STRIP_BYTES);
		uint8_t lit = 0;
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
		bm->is_shaded = (header.shaded & (1 << n)) && bm->width % SHADE_FRAME_COLS == 0;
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

/* Uploads are written to flash as they arrive, since RAM can't hold a big one: a
 * page at a time, erasing a block ahead of the writes. The header goes in last, so
 * an upload cut short leaves no messages rather than broken ones. */
static struct {
	uint8_t header[LEGACY_HEADER_SIZE] __attribute__((aligned(4)));
	uint8_t page[EEPROM_PAGE_SIZE] __attribute__((aligned(4)));
	uint32_t pos, len, erased;
	uint32_t written; // up to here; the bytes from here to pos wait in page
	int receiving;
#ifdef BLE_UNPACK
	int hold; // leave the header to data_upload_commit()
#endif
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

/* The store begins after the firmware. Whatever goes wrong, never touch that. */
static int store_erase_block(uint32_t offs)
{
	if (offs % EEPROM_BLOCK_SIZE || offs >= DATA_MAX_UPLOAD)
		return -1;
	return FLASH_ROM_ERASE(STORE_START + offs, EEPROM_BLOCK_SIZE);
}

static int store_write(uint32_t offs, void *buf, uint32_t len)
{
	len = (len + 3) & ~3u;
	if (offs % 4 || offs + len > DATA_MAX_UPLOAD)
		return -1;
	if (FLASH_ROM_WRITE(STORE_START + offs, buf, len))
		return -1;
	return FLASH_ROM_VERIFY(STORE_START + offs, buf, len);
}

/* Write what waits in the page buffer */
static int store_flush(void)
{
	uint32_t in_page = up.written % EEPROM_PAGE_SIZE;
	if (up.pos == up.written)
		return 0;
	if (up.written >= up.erased) {
		if (store_erase_block(up.erased))
			return -1;
		up.erased += EEPROM_BLOCK_SIZE;
	}
	if (store_write(up.written, up.page + in_page, up.pos - up.written))
		return -1;
	up.written = up.pos;
	memset(up.page, 0, sizeof(up.page));
	return 0;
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
		if (store_erase_block(0)) // with the old header
			goto fail;
		up.erased = EEPROM_BLOCK_SIZE;
		up.written = up.pos;
	}

	while (n && up.pos < up.len) { // the last packet is padded
		up.page[up.pos++ % EEPROM_PAGE_SIZE] = *buf++;
		n--;
		if (up.pos % EEPROM_PAGE_SIZE == 0 && store_flush())
			goto fail;
	}
	if (up.pos < up.len)
		return 0;

	if (store_flush())
		goto fail;
	up.receiving = 0;
#ifdef BLE_UNPACK
	if (up.hold)
		return 1;
#endif
	if (store_write(0, up.header, LEGACY_HEADER_SIZE))
		return -3;
	return 1;
fail:
	up.receiving = 0;
	return -2;
}

#ifdef BLE_UNPACK
/* After data_upload_start(): once all is there, wait for data_upload_commit() */
void data_upload_hold(void)
{
	up.hold = 1;
}

int data_upload_commit(void)
{
	return store_write(0, up.header, LEGACY_HEADER_SIZE);
}

/* A byte of the upload going on that already came in, 0 beyond them */
uint8_t data_upload_peek(uint32_t pos)
{
	if (pos >= up.pos)
		return 0;
	if (pos < LEGACY_HEADER_SIZE)
		return up.header[pos];
	return pos < up.written ? *STORE(pos) : up.page[pos % EEPROM_PAGE_SIZE];
}
#endif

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
