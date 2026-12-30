/* Uploads that come compressed over Bluetooth, which takes a piece of 60 bytes or less
 * at a time and an answer to each. Most dots stay as they are from one picture to the
 * next, so animations shrink to a tenth or less.
 *
 * The format is zlib's (RFC 1950 and 1951), which every browser can make. It refers to
 * the last 32 KB that were unpacked. RAM has no room for them, but they are in flash
 * already: data_upload_peek() reads them there.
 *
 * What arrives waits in a small ring, and is unpacked in short steps from a task of its
 * own, since erasing and writing flash take milliseconds and the radio has to be
 * answered in between. While an upload comes in the display is dark, so all this lives
 * in the memory for shaded pictures. unpack_stop() has to be called before anything
 * draws there again. */
#include <string.h>

#include "CH58x_common.h"
#include "CH58xBLE_LIB.h"

#include "data.h"
#include "legacyctrl.h"
#include "unpack.h"

#define STEP_BYTES   (256)  // at most this many come out of a step: a page of flash
#define RING         (256)  // has to be a power of 2
#define MAX_BITS     (15)
#define LITERALS     (288)
#define DISTANCES    (32)

#define UNPACK_STEP  (1 << 0)

enum { ZLIB_HEAD, BLOCK_HEAD, STORED_LEN, STORED, TABLE_HEAD, TABLE_ORDER, TABLE_LENGTHS, TABLE_REPEAT,
	SYMBOL, LENGTH_MORE, DISTANCE, DISTANCE_MORE, COPY, SUM };

typedef struct {
	uint16_t count[MAX_BITS + 1]; // codes of each length
} counts_t;

typedef struct {
	uint8_t ring[RING];
	uint32_t bits;                 // read from the ring but not used yet, the next one lowest
	uint32_t used;                 // bytes taken out of the ring so far
	uint32_t out;                  // bytes unpacked so far
	uint32_t sum_a, sum_b;         // zlib's checksum
	uint16_t length, distance;     // of the copy going on; length of a stored part
	uint16_t literals, distances;  // how many codes a table has
	uint16_t n;                    // the one that's read
	uint8_t have;                  // how many bits
	uint8_t state, last, symbol, complete;
	counts_t literal_count, distance_count;
	uint16_t literal[LITERALS];    // the symbols in the order of their codes
	uint8_t distance_symbol[DISTANCES];
	uint8_t lengths[LITERALS + DISTANCES];
} work_t;

_Static_assert(sizeof(work_t) <= UNPACK_SPACE, "the unpacker needs more memory");

static work_t *w;
static uint8_t task = INVALID_TASK_ID;
static volatile uint8_t state;     // may be stopped from interrupts
static uint8_t reason;
static uint8_t stamp[6];
static uint32_t packed, size, received;
static uint8_t quiet;              // how often unpack_waits() was asked since the last part
static uint8_t done;

static const uint8_t order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};

static int fail(int why)
{
	if (state == UNPACK_BUSY) {
		reason = why;
		state = UNPACK_FAILED;
	}
	return 0;
}

/* Have this many bits ready, at most 24. False if they didn't arrive yet. */
static int need(int count)
{
	while (w->have < count) {
		if (w->used == received)
			return 0;
		w->bits |= (uint32_t)w->ring[w->used++ % RING] << w->have;
		w->have += 8;
	}
	return 1;
}

static uint32_t take(int count)
{
	uint32_t v = w->bits & ((1u << count) - 1);
	w->bits >>= count;
	w->have -= count;
	return v;
}

/* Which symbol comes next, by the order of its code among those as long. Before the end
 * there are always MAX_BITS more bits, as the checksum follows the last code. Negative
 * for a code that isn't in use. */
static int decode(const counts_t *c)
{
	int code = 0, first = 0, index = 0;
	for (int len = 1; len <= MAX_BITS; len++) {
		code |= take(1);
		int count = c->count[len];
		if (code - count < first)
			return index + (code - first);
		index += count;
		first = (first + count) << 1;
		code <<= 1;
	}
	return -1;
}

/* From the length of each code to what decode() needs. The symbols go to wide or, for
 * the distances, to narrow. False if there are more codes than fit. */
static int build(counts_t *c, uint16_t *wide, uint8_t *narrow, const uint8_t *lengths, int n)
{
	uint16_t at[MAX_BITS + 2];
	int left = 1;

	memset(c, 0, sizeof(*c));
	for (int i = 0; i < n; i++)
		c->count[lengths[i]]++;
	c->count[0] = 0;
	at[1] = 0;
	for (int len = 1; len <= MAX_BITS; len++) {
		left = (left << 1) - c->count[len];
		if (left < 0)
			return 0;
		at[len + 1] = at[len] + c->count[len];
	}
	for (int i = 0; i < n; i++) {
		if (!lengths[i])
			continue;
		if (wide)
			wide[at[lengths[i]]++] = i;
		else
			narrow[at[lengths[i]]++] = i;
	}
	return 1;
}

static int build_both(void)
{
	return build(&w->literal_count, w->literal, NULL, w->lengths, w->literals)
		&& build(&w->distance_count, NULL, w->distance_symbol, w->lengths + w->literals, w->distances);
}

/* One more byte of the upload */
static int put(uint8_t b)
{
	if (w->out >= size)
		return fail(UNPACK_BAD_DATA);
	/* Its last byte would erase the messages stored now */
	if (w->out == LEGACY_HEADER_SIZE - 1 && memcmp(data_upload_header()->header, "wang", 5))
		return fail(UNPACK_NOT_FOR_US);
	if (!w->complete) { // else it's padding
		int r = data_upload_feed(&b, 1);
		if (r < 0)
			return fail(UNPACK_FLASH);
		w->complete = r;
	}
	w->out++;
	w->sum_a += b;
	if (w->sum_a >= 65521)
		w->sum_a -= 65521;
	w->sum_b += w->sum_a;
	if (w->sum_b >= 65521)
		w->sum_b -= 65521;
	return 1;
}

static int finish(void)
{
	if (w->n < 4) { // the sum starts at a whole byte, with its highest one
		if (!w->n)
			take(w->have % 8);
		if (!need(8))
			return 0;
		uint32_t want = w->n < 2 ? w->sum_b : w->sum_a;
		if (take(8) != (w->n % 2 ? want & 0xFF : want >> 8))
			return fail(UNPACK_BAD_SUM);
		w->n++;
		return 1;
	}
	if (w->out != size || !w->complete || received != packed || w->used != packed)
		return fail(UNPACK_BAD_DATA);
	memcpy(data_upload_header()->timestamp, stamp, sizeof(stamp));
	if (data_upload_commit())
		return fail(UNPACK_FLASH);
	if (state != UNPACK_BUSY)
		return 0;
	RTC_InitTime(2000 + (uint8_t)(stamp[0] - 208), stamp[1], stamp[2], stamp[3], stamp[4], stamp[5]);
	state = UNPACK_DONE;
	done = 1;
	handle_after_rx();
	return 0;
}

/* Get a little further. False if that takes more input, or it's over. */
static int advance(void)
{
	uint32_t v;
	int s;

	switch (w->state) {
	case ZLIB_HEAD:
		if (!need(16))
			return 0;
		v = take(16);
		if ((v & 0x0F) != 8 || (v & 0x2000) || ((v & 0xFF) << 8 | v >> 8) % 31)
			return fail(UNPACK_BAD_DATA);
		w->state = BLOCK_HEAD;
		return 1;

	case BLOCK_HEAD:
		if (w->last) {
			w->n = 0;
			w->state = SUM;
			return 1;
		}
		if (!need(3))
			return 0;
		w->last = take(1);
		v = take(2);
		if (v == 0) {
			take(w->have % 8);
			w->state = STORED_LEN;
			w->n = 0;
		} else if (v == 1) {
			for (int i = 0; i < LITERALS; i++)
				w->lengths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
			memset(w->lengths + LITERALS, 5, 30);
			w->literals = LITERALS;
			w->distances = 30;
			build_both();
			w->state = SYMBOL;
		} else if (v == 2) {
			w->state = TABLE_HEAD;
		} else {
			return fail(UNPACK_BAD_DATA);
		}
		return 1;

	case STORED_LEN:
		if (!need(16))
			return 0;
		v = take(16);
		if (w->n++ == 0) {
			w->length = v;
			return 1;
		}
		if (w->length != (uint16_t)~v)
			return fail(UNPACK_BAD_DATA);
		w->state = STORED;
		return 1;

	case STORED:
		if (!w->length) {
			w->state = BLOCK_HEAD;
			return 1;
		}
		if (!need(8))
			return 0;
		w->length--;
		return put(take(8));

	case TABLE_HEAD:
		if (!need(14))
			return 0;
		w->literals = take(5) + 257;
		w->distances = take(5) + 1;
		w->symbol = take(4) + 4; // how many of order[] follow
		if (w->literals > 286 || w->distances > 30)
			return fail(UNPACK_BAD_DATA);
		memset(w->lengths, 0, sizeof(w->lengths));
		w->n = 0;
		w->state = TABLE_ORDER;
		return 1;

	case TABLE_ORDER:
		if (w->n < w->symbol) {
			if (!need(3))
				return 0;
			w->lengths[order[w->n++]] = take(3);
			return 1;
		}
		/* The codes for the lengths. They use the tables for distances. */
		if (!build(&w->distance_count, NULL, w->distance_symbol, w->lengths, 19))
			return fail(UNPACK_BAD_DATA);
		memset(w->lengths, 0, sizeof(w->lengths));
		w->n = 0;
		w->state = TABLE_LENGTHS;
		return 1;

	case TABLE_LENGTHS:
		if (w->n == w->literals + w->distances) {
			if (!w->lengths[256] || !build_both())
				return fail(UNPACK_BAD_DATA);
			w->state = SYMBOL;
			return 1;
		}
		if (!need(MAX_BITS))
			return 0;
		s = decode(&w->distance_count);
		if (s < 0)
			return fail(UNPACK_BAD_DATA);
		w->symbol = w->distance_symbol[s];
		if (w->symbol < 16)
			w->lengths[w->n++] = w->symbol;
		else
			w->state = TABLE_REPEAT;
		return 1;

	case TABLE_REPEAT: {
		if (!need(7))
			return 0;
		int times = w->symbol == 16 ? take(2) + 3 : w->symbol == 17 ? take(3) + 3 : take(7) + 11;
		if ((w->symbol == 16 && !w->n) || w->n + times > w->literals + w->distances)
			return fail(UNPACK_BAD_DATA);
		uint8_t same = w->symbol == 16 ? w->lengths[w->n - 1] : 0;
		while (times--)
			w->lengths[w->n++] = same;
		w->state = TABLE_LENGTHS;
		return 1;
	}

	case SYMBOL:
		if (!need(MAX_BITS))
			return 0;
		s = decode(&w->literal_count);
		if (s < 0)
			return fail(UNPACK_BAD_DATA);
		s = w->literal[s];
		if (s < 256)
			return put(s);
		if (s == 256) {
			w->state = BLOCK_HEAD;
			return 1;
		}
		if (s > 285)
			return fail(UNPACK_BAD_DATA);
		w->symbol = s - 257;
		w->state = LENGTH_MORE;
		return 1;

	case LENGTH_MORE: // 3 to 10 on their own, then groups of 4 that double in size
		s = w->symbol < 8 || w->symbol == 28 ? 0 : (w->symbol >> 2) - 1;
		if (!need(s))
			return 0;
		w->length = w->symbol == 28 ? 258 : w->symbol < 8 ? w->symbol + 3
			: ((4 + (w->symbol & 3)) << s) + 3 + take(s);
		w->state = DISTANCE;
		return 1;

	case DISTANCE:
		if (!need(MAX_BITS))
			return 0;
		s = decode(&w->distance_count);
		if (s < 0 || w->distance_symbol[s] > 29)
			return fail(UNPACK_BAD_DATA);
		w->symbol = w->distance_symbol[s];
		w->state = DISTANCE_MORE;
		return 1;

	case DISTANCE_MORE: // likewise, in groups of 2
		s = w->symbol < 4 ? 0 : (w->symbol >> 1) - 1;
		if (!need(s))
			return 0;
		w->distance = (w->symbol < 4 ? w->symbol : ((2 + (w->symbol & 1)) << s) + take(s)) + 1;
		if (w->distance > w->out)
			return fail(UNPACK_BAD_DATA);
		w->state = COPY;
		return 1;

	case COPY:
		if (!w->length) {
			w->state = SYMBOL;
			return 1;
		}
		w->length--;
		return put(data_upload_peek(w->out - w->distance));

	default:
		return finish();
	}
}

/* Unpack a page's worth at most. True if there may be more to do now. */
int unpack_step(void)
{
	if (state != UNPACK_BUSY)
		return 0;
	handle_rx(); // keeps the display dark
	uint32_t enough = w->out + STEP_BYTES;
	while (state == UNPACK_BUSY && w->out < enough) {
		if (!advance()) {
			if (state == UNPACK_BUSY && received == packed)
				fail(UNPACK_BAD_DATA); // it ends too early
			return 0;
		}
	}
	return state == UNPACK_BUSY;
}

static uint16_t unpack_tasks(uint8_t id, uint16_t events)
{
	if (events & SYS_EVENT_MSG) {
		uint8_t *msg = tmos_msg_receive(task);
		if (msg)
			tmos_msg_deallocate(msg);
		return events ^ SYS_EVENT_MSG;
	}
	if (events & UNPACK_STEP) {
		/* Other tasks, like Bluetooth's, get their turn in between */
		if (unpack_step())
			tmos_start_task(task, UNPACK_STEP, 1);
		return events ^ UNPACK_STEP;
	}
	return 0;
}

static uint32_t number(const uint8_t *p, int bytes)
{
	uint32_t v = 0;
	while (bytes--)
		v = v << 8 | p[bytes];
	return v;
}

static int begin(const uint8_t *buf)
{
	uint32_t from = number(buf + 8, 4), to = number(buf + 12, 4);
	if (task == INVALID_TASK_ID || from < 8 || to <= LEGACY_HEADER_SIZE || to > DATA_MAX_UPLOAD)
		return UNPACK_REFUSED;

	handle_before_rx(); // stops drawing, and what was going on here
	data_upload_start();
	data_upload_hold();
	memset(w, 0, sizeof(*w));
	w->sum_a = 1;
	memcpy(stamp, buf + 2, sizeof(stamp));
	packed = from;
	size = to;
	received = 0;
	quiet = 0;
	reason = UNPACK_OK;
	state = UNPACK_BUSY;
	handle_rx();
	return UNPACK_TAKEN;
}

/* Something from the phone. If it's UNPACK_FULL, the same again later. */
int unpack_rx(const uint8_t *buf, uint16_t len)
{
	if (len == UNPACK_BEGIN_LEN && buf[0] == UNPACK_BEGIN)
		return begin(buf);
	if (len <= UNPACK_DATA_HEAD || buf[0] != UNPACK_DATA || state != UNPACK_BUSY)
		return UNPACK_REFUSED;

	uint32_t at = number(buf + 1, 3);
	len -= UNPACK_DATA_HEAD;
	if (at + len <= received)
		return UNPACK_TAKEN; // again, as its answer got lost
	if (at != received || at + len > packed)
		return UNPACK_REFUSED;
	if (received - w->used + len > RING)
		return UNPACK_FULL;
	for (int i = 0; i < len; i++)
		w->ring[(received + i) % RING] = buf[UNPACK_DATA_HEAD + i];
	received += len;
	quiet = 0;
	tmos_set_event(task, UNPACK_STEP);
	return UNPACK_TAKEN;
}

/* 01, UNPACK_IDLE and so on, how many bytes fit in a piece, 1 if it takes a PIN first,
 * the bytes received and expected (4 each), why it failed, 3 for later */
void unpack_status(uint8_t *out, uint16_t part_max, int locked)
{
	memset(out, 0, UNPACK_STATUS_LEN);
	out[0] = 1;
	out[1] = state;
	out[2] = part_max > 255 ? 255 : part_max;
	out[3] = locked;
	memcpy(out + 4, &received, 4);
	memcpy(out + 8, &packed, 4);
	out[12] = reason;
}

/* Something else needs the memory or the store. Also from interrupts. */
void unpack_stop(void)
{
	fail(UNPACK_STOPPED);
}

/* The connection may break and come back: whether to wait some more for the phone */
int unpack_waits(void)
{
	return state == UNPACK_BUSY && quiet++ < UNPACK_PATIENCE;
}

/* Whether the upload that just ended was one of these. Says so once. */
int unpack_ended(void)
{
	int yes = done;
	done = 0;
	return yes;
}

void unpack_init(void *space)
{
	w = space;
	task = TMOS_ProcessEventRegister(unpack_tasks);
}
