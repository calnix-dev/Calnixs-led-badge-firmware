/* Play an animation together with other badges, without a cable.
 *
 * Every badge that plays the same show says a few times a second how long it has been
 * playing it, in clock cycles. The one that has played longest is right: badges that
 * hear of a longer time take it over, and jump to that picture. So a badge joins the
 * others when it's turned on, and since the crystals differ by only millionths, later
 * corrections are far too small to see.
 *
 * Pressing the key that restarts the show begins a new round. A newer round always
 * wins, however short it has been played, so the others restart too.
 *
 * What counts as the same show: as many pictures, at the same speed. Badges with
 * different shows as long as each other keep time together too, which does no harm.
 *
 * It uses the radio directly (RF_... in the library), not Bluetooth, and only while a
 * show plays. Bluetooth is off then. The library calls on_radio() from its main loop,
 * not from an interrupt. A packet waits while something else is drawing, and so looks
 * older than it is. That never makes a badge run ahead, and other packets don't wait. */
#include <string.h>

#include "CH58x_common.h"
#include "CH58xBLE_LIB.h"

#include "sync.h"

#define SYNC_SEND      (1 << 0)
#define SYNC_LISTEN    (1 << 1)
#define SYNC_OFF       (1 << 2)

/* In the 625 us that tasks are timed in */
#define SEND_EVERY     (320) // 200 ms, and up to 80 ms more so that two badges don't
#define SEND_SPREAD    (127) // keep talking at the same time
#define BURST          (8)   // after a restart, say so this often
#define BURST_EVERY    (16)  // 10 to 20 ms apart
#define BURST_SPREAD   (15)
#define SEND_TAKES     (8)   // a packet is out long before this

#define CHANNEL        (36)  // 2478 MHz: above Wi-Fi's channel 11, below Bluetooth's advertising at 2480
#define ADDRESS        (0x5B9A3C72)
#define CRC_START      (0x555555)
#define POWER_SYNC     LL_TX_POWEER_0_DBM // the badges are close
#define POWER_BLE      LL_TX_POWEER_6_DBM // as in ble/setup.c

#define TASK_TICK      (FREQ_SYS / 1600)
#define US(cycles)     ((int32_t)((cycles) / (int32_t)(FREQ_SYS / 1000000)))
#define JUMP_US        (17000) // corrections of a picture and more are counted

typedef struct {
	uint8_t  magic[4];
	uint16_t frames;
	uint8_t  speed;
	uint8_t  spare;
	uint16_t tag;
	uint16_t round;
	uint32_t age[2]; // cycles since the show began, low half first
} __attribute__((packed)) packet_t;

static const uint8_t magic[4] = {'C', 'N', 'X', '1'};

/* The time a packet is in the air: preamble, address, header, the packet and its
 * checksum, 8 us a byte. It takes a bit longer than this until it's handled. Never
 * overestimate: two badges would then push each other ahead forever. */
#define AIR_TIME       ((1 + 4 + 2 + sizeof(packet_t) + 3) * 8 * (FREQ_SYS / 1000000))

/* A longer age than this is nonsense: 54 days */
#define AGE_HIGH_MAX   (1 << 16)

static uint8_t task = INVALID_TASK_ID;
static volatile uint8_t playing; // cleared from interrupts too
static uint8_t enabled = 1, radio_on, listening, burst;
static packet_t mine;            // the show played here and its round
static uint64_t began;           // when it began, by our clock

static struct {
	uint32_t sent, heard, same, broken, jumps;
	int32_t last_fix, most_fix; // in us, how far behind we were
	int8_t rssi;
} stats;

/* Cycles since the badge started. The counter is read in two halves. */
static uint64_t now(void)
{
	volatile uint32_t *half = (volatile uint32_t *)&SysTick->CNT;
	uint32_t high, low;
	do {
		high = half[1];
		low = half[0];
	} while (high != half[1]);
	return (uint64_t)high << 32 | low;
}

/* Has to differ between badges, or they'd talk at the same time again and again */
static uint32_t seed;
static uint32_t dice(void)
{
	uint32_t x = seed;
	x += (uint32_t)now();
	x |= !x;
	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	return seed = x;
}

static void listen(void)
{
	if (listening)
		return;
	RF_Shut();
	listening = RF_Rx(NULL, 0, 0xFF, 0xFF) == SUCCESS;
}

static void send(void)
{
	listening = 0;
	RF_Shut();
	uint64_t age = now() - began;
	mine.age[0] = (uint32_t)age;
	mine.age[1] = age >> 32;
	if (RF_Tx((uint8_t *)&mine, sizeof(mine), 0xFF, 0xFF) == SUCCESS)
		stats.sent++;
	/* Normally on_radio() does this as soon as it's out */
	tmos_start_task(task, SYNC_LISTEN, SEND_TAKES);
}

static void received(const uint8_t *data, int len)
{
	packet_t p;
	if (len != sizeof(p) || memcmp(data, magic, sizeof(magic)))
		return;
	memcpy(&p, data, sizeof(p));
	stats.heard++;
	if (p.frames != mine.frames || p.speed != mine.speed || p.tag != mine.tag
		|| p.age[1] >= AGE_HIGH_MAX)
		return;
	stats.same++;

	int16_t newer = p.round - mine.round; // also right once the number wraps around
	uint64_t age = ((uint64_t)p.age[1] << 32 | p.age[0]) + AIR_TIME;
	int64_t behind = age - (now() - began);
	if (newer < 0 || (newer == 0 && behind <= 0))
		return; // the other one will follow us

	began -= behind;
	mine.round = p.round;
	int32_t fix = behind > INT32_MAX || behind < INT32_MIN ? INT32_MAX : US((int32_t)behind);
	if (newer || fix >= JUMP_US) {
		stats.jumps++;
	} else {
		stats.last_fix = fix;
		if (fix > stats.most_fix)
			stats.most_fix = fix;
	}
}

/* The library reports here what the radio did. A received packet is its signal
 * strength, its length, and then the data. */
static void on_radio(uint8_t what, uint8_t broken, uint8_t *data)
{
	if (what == RX_MODE_RX_DATA) {
		listening = 0;
		if (broken) {
			stats.broken++;
		} else if (playing && enabled && data) {
			stats.rssi = data[0];
			received(data + 2, data[1]);
		}
	}
	tmos_set_event(task, SYNC_LISTEN); // not from here, says the library's example
}

static uint16_t sync_tasks(uint8_t id, uint16_t events)
{
	if (events & SYS_EVENT_MSG) {
		uint8_t *msg = tmos_msg_receive(task);
		if (msg)
			tmos_msg_deallocate(msg);
		return events ^ SYS_EVENT_MSG;
	}

	if (!playing || !enabled) {
		tmos_stop_task(task, SYNC_SEND);
		tmos_stop_task(task, SYNC_LISTEN);
		if (radio_on) {
			RF_Shut();
			LL_SetTxPowerLevel(POWER_BLE);
		}
		radio_on = listening = 0;
		return 0;
	}

	if (!radio_on) {
		LL_SetTxPowerLevel(POWER_SYNC);
		radio_on = 1;
	}

	if (events & SYNC_SEND) {
		send();
		if (burst) {
			burst--;
			tmos_start_task(task, SYNC_SEND, BURST_EVERY + (dice() & BURST_SPREAD));
		} else {
			tmos_start_task(task, SYNC_SEND, SEND_EVERY + (dice() & SEND_SPREAD));
		}
		return events ^ SYNC_SEND;
	}

	if (events & SYNC_LISTEN) {
		listen();
		return events ^ SYNC_LISTEN;
	}

	return 0;
}

/* After the library is set up, and before Bluetooth uses it */
void sync_init(void)
{
	rfConfig_t cfg;
	uint8_t mac[6];

	GetMACAddress(mac);
	for (int i = 0; i < 6; i++)
		seed = seed * 31 + mac[i];

	RF_RoleInit();
	memset(&cfg, 0, sizeof(cfg));
	cfg.LLEMode = LLE_MODE_BASIC | LLE_WHITENING_ON | LLE_MODE_PHY_1M;
	cfg.Channel = CHANNEL;
	cfg.accessAddress = ADDRESS;
	cfg.CRCInit = CRC_START;
	cfg.rfStatusCB = on_radio;
	cfg.RxMaxlen = cfg.TxMaxlen = sizeof(packet_t);
	uint8_t id = TMOS_ProcessEventRegister(sync_tasks);
	if (RF_Config(&cfg) == SUCCESS)
		task = id;
}

static void radio_start(void)
{
	if (task == INVALID_TASK_ID)
		return;
	tmos_set_event(task, SYNC_LISTEN);
	tmos_start_task(task, SYNC_SEND, 1 + (dice() & SEND_SPREAD));
}

/* The picture to show now, of a show with that many, each lasting time cycles. Sets
 * wait to the ticks until the next one. The first call starts the show. */
int sync_frame(int frames, int speed, uint32_t time, uint16_t tag, uint32_t *wait)
{
	if (!playing || mine.frames != frames || mine.speed != speed || mine.tag != tag) {
		memcpy(mine.magic, magic, sizeof(magic));
		mine.frames = frames;
		mine.speed = speed;
		mine.spare = 0;
		mine.tag = tag;
		mine.round = 0;
		began = now();
		burst = 0;
		playing = 1;
		radio_start();
	}

	uint64_t age = now() - began;
	uint32_t n = age / time;
	uint32_t left = time - (uint32_t)(age - (uint64_t)n * time);
	*wait = (left + TASK_TICK - 1) / TASK_TICK;
	return n % frames;
}

/* Begin again, here and on the badges that play along */
void sync_restart(void)
{
	if (!playing)
		return;
	mine.round++;
	began = now();
	burst = BURST;
	if (task != INVALID_TASK_ID && enabled)
		tmos_set_event(task, SYNC_SEND);
}

/* The show ends. Also from interrupts, so the radio is turned off a bit later. */
void sync_stop(void)
{
	playing = 0;
	if (task != INVALID_TASK_ID)
		tmos_set_event(task, SYNC_OFF);
}

/* For comparing: without the radio, the show just plays on */
void sync_enable(int on)
{
	enabled = on != 0;
	if (task == INVALID_TASK_ID)
		return;
	if (enabled && playing)
		radio_start();
	else
		tmos_set_event(task, SYNC_OFF);
}

void sync_report(uint32_t *vals)
{
	uint64_t age = playing ? now() - began : 0;
	uint32_t v[SYNC_REPORT_VALUES] = {
		playing | enabled << 1 | radio_on << 2 | listening << 3
			| (task != INVALID_TASK_ID) << 4,
		stats.sent, stats.heard, stats.same, stats.broken, stats.jumps,
		stats.last_fix, stats.most_fix, stats.rssi,
		mine.round, (uint32_t)age, age >> 32,
		mine.frames | mine.speed << 16, sizeof(packet_t),
	};
	memcpy(vals, v, sizeof(v));
	stats.most_fix = 0;
}
