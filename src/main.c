/* Changed for Calnix's firmware, see CHANGELOG.md */
#include "CH58x_common.h"
#include "CH58x_sys.h"
#include "CH58xBLE_LIB.h"

#include "leddrv.h"
#include "button.h"
#include "bmlist.h"
#include "resource.h"
#include "animation.h"
#include "font.h"
#include "font3x5.h"
#if HW_KEY_COUNT == 4
#include "auxbtn.h"
#endif
#include "game.h"
#include "flappy.h"
#include "pong.h"

#include "power.h"
#include "data.h"
#include "config.h"
#include "debug.h"

#include "ble/setup.h"
#include "ble/profile.h"

#include "usb/usb.h"
#include "legacyctrl.h"
#ifdef BLE_UNPACK
#include "unpack.h"
#endif
#ifdef RADIO_SYNC
#include "sync.h"
#endif

#define NEXT_STATE(v, min, max) \
				(v)++; \
				if ((v) >= (max)) \
					(v) = (min)

enum MODES {
	MENU = 0,
    NORMAL,
    DOWNLOAD,
    CLOCK,
	GAME,
	POWER_OFF,
    MODES_COUNT,
};

static int menu_cursor=0;
#define MENU_ITEMS_COUNT 7
static const char *menu_labels[] = {
	"ANIMATION",
	"BT-PAIRING",
	"CLOCK MODE",
	"GAMES",
	"BRIGHTNESS",
	"SECURITY",
	"OFF"
};
#define MENU_IDX_ANIMATION 0
#define MENU_IDX_BLE       1
#define MENU_IDX_CLOCK     2
#define MENU_IDX_GAMES     3
#define MENU_IDX_BRIGHTNESS 4
#define MENU_IDX_SECURITY  5
#define MENU_IDX_OFF       6

#define LED_REFRESH_IRQ_HZ    (8000)
#define ANI_BASE_SPEED_T      (200000) // uS
#define ANI_MARQUE_SPEED_T    (100000) // uS
#define ANI_FLASH_SPEED_T     (500000) // uS
#define SCAN_BOOTLD_BTN_SPEED_T         (200000) // uS
#define BOOTLD_HOLD_TICKS     (5000000 / SCAN_BOOTLD_BTN_SPEED_T)
#define ANI_SPEED_STRATEGY(speed_level) \
				(ANI_BASE_SPEED_T - ((speed_level) \
				* ANI_BASE_SPEED_T / 8))

#define ANI_NEXT_STEP       (1 << 0)
#define ANI_MARQUE          (1 << 1)
#define ANI_FLASH           (1 << 2)
#define SCAN_BOOTLD_BTN     (1 << 3)
#define BLE_NEXT_STEP       (1 << 4)
#define CLOCK_TICK          (1 << 5)
#define STOPWATCH_TICK  	(1 << 6)
#define UPLOAD_DONE 		(1 << 7)
#define DIAG_REPLY          (1 << 8)

typedef enum {
    SW_STOPPED,
    SW_RUNNING,
} sw_state_t;

static sw_state_t sw_state = SW_STOPPED;
static uint32_t sw_centiseconds = 0;

static tmosTaskID common_taskid = INVALID_TASK_ID ;

volatile uint16_t fb[LED_COLS] = {0};
/* Set while showing an inverted message: the refresh interrupt flips every pixel,
 * so whatever an animation leaves blank shows lit. */
volatile uint16_t fb_invert;
/* Set while redrawing a whole screen in fb. The refresh interrupt shows a snapshot
 * of fb taken at the start of each refresh and skips taking a new one while this
 * is set, so half-drawn screens never appear. */
volatile int fb_busy;

/* Shades: a picture made of up to four planes, like fb but each lit for a different
 * part of a column's time (shade_weight, in thousandths). The planes a pixel is in
 * add up to its brightness: 15 levels with weights doubling from plane to plane.
 * All planes are shown in every refresh, so shades don't flicker. New pictures go
 * into the buffer that's not shown, as the pins to drive: working those out takes
 * too long for the refresh interrupt. */
#define SHADE_PLANES (4)
typedef led_phase_t shade_pic_t[LED_COLS / 2][SHADE_PLANES];
static shade_pic_t shade_pic[2];
/* Refresh rate, strong-drive threshold and brightness evening for shades, chosen by
 * eye: the least blotches and flicker. Bluetooth works better at the normal rate. */
#define SHADE_REFRESH_IRQ_HZ (12000)
static volatile uint32_t refresh_period = FREQ_SYS / LED_REFRESH_IRQ_HZ;
static volatile uint32_t shade_period = FREQ_SYS / SHADE_REFRESH_IRQ_HZ;
static volatile uint8_t shade_strong_thres = 0, shade_comp = 100;
static volatile uint8_t shade_on, shade_front;
/* Refresh interrupts to keep the display dark for, while an upload comes in. Writing
 * flash holds up the refresh for milliseconds, and the messages are half erased. */
#define RX_DARK_TICKS (24000) // 2 to 3 s, from the last packet
static volatile uint16_t rx_dark;
static volatile uint8_t shade_usb; // the PC is sending pictures: animations must not
static volatile uint16_t shade_weight[SHADE_PLANES] = {67, 133, 267, 533};

/* Refresh interrupt timing, in system clock cycles since the timer period
 * started; [0] for slots that light a column, [1] for the rest. Read and reset
 * over USB with diag.py. */
static volatile struct {
	uint32_t count, overruns;
	uint32_t entry_max[2], exit_max[2];
	uint32_t early_releases; // columns released early by TMR1
} isr_stats;
static uint8_t diag_reply[64];
volatile int mode, is_play_sequentially = 1;
static int clock_active = 0;

__HIGH_CODE

static void mode_setup_normal();
static void disp_clock();
static void disp_menu();
static void menu_up();
static void menu_down();
static void enter_clock_submenu();
static void disp_stopwatch();
void return_to_menu();
static void enter_games_submenu(void);
static void enter_security_submenu();
static void enter_brightness_submenu();
static void bt_pairing_bypass();
static int play_messages(void);

__HIGH_CODE
static void bm_transition()
{
#ifdef RADIO_SYNC
	sync_restart(); // with the badges that play along
#endif
	if (is_play_sequentially) {
		is_play_sequentially = 0;
		bmlist_gohead();
		return;
	}

	bmlist_current()->anim_step = 0;
	bmlist_gonext();
	if (bmlist_current() == bmlist_head()) {
		is_play_sequentially = 1;
		return;
	}
}
void load_bmlist()
{
	data_cache_clear(); // flash may have changed
	data_legacy_t header;
	data_get_header(&header);
	if (memcmp(header.header, "wang", 5))
		return; // There is no bitmap stored in flash

	bm_t *curr_bm = bmlist_current();

	for (int i=0; i<8; i++) {
		bm_t *bm = flash2newbm(i);
		if (bm == NULL)
			continue;
		bmlist_append(bm);
	}
	bmlist_gonext();

	bmlist_drop(curr_bm);
}

/* Time per frame of animations with shades, for speeds 1 to 10, in clock cycles: 2 to
 * 60 frames a second. Tasks are timed by the internal 32 kHz oscillator, which can be
 * off by seconds per hour. The system clock comes from the crystal, so two badges
 * started together stay together. */
#define SHADE_FPS(fps) (FREQ_SYS / (fps))
#define TASK_TICK (FREQ_SYS / 1600) // the 625 us tasks are timed in
static const uint32_t shade_time[] = {
	SHADE_FPS(2), SHADE_FPS(4), SHADE_FPS(6), SHADE_FPS(8), SHADE_FPS(10),
	SHADE_FPS(15), SHADE_FPS(20), SHADE_FPS(30), SHADE_FPS(40), SHADE_FPS(60),
};
#define SHADE_SPEEDS (sizeof(shade_time) / sizeof(shade_time[0]))

/* Frames shown and the longest time drawing one took, in 1/32768 s, for diag.py */
static uint16_t shade_frames, shade_draw_max;

/* Let the core's counter run freely with the system clock. Nothing else uses it. */
static void shade_clock_init(void)
{
	SysTick->CTLR = 0;
	SysTick->CNT = 0;
	SysTick->CTLR = SysTick_CTLR_STCLK | SysTick_CTLR_STE; // no interrupt, counts up
}

/* Ticks until the frame after this one. Counted from when this one was due, not from
 * now: otherwise the time drawing takes adds up. */
static uint32_t shade_wait(bm_t *bm)
{
	static uint32_t due;
	unsigned speed = LEGACY_GET_SPEED(bm->modes);
	int32_t time = shade_time[speed < SHADE_SPEEDS ? speed : SHADE_SPEEDS - 1];
	uint32_t now = SysTick->CNT; // the low half, only differences matter
	int32_t wait = due + time - now;

	if (wait > time || wait < -time) { // just started, or far behind
		due = now;
		wait = time;
	}
	due += time;
	return wait < TASK_TICK ? 1 : wait / TASK_TICK;
}

/* Show the next frame of an animation with shades. Returns 0 after the last one. */
static int ani_shaded(bm_t *bm)
{
	/* Stored shades to levels, 0 to 15: evenly spaced to the eye */
	static const uint8_t level[1 << SHADE_BITS] = {0, 1, 2, 3, 5, 8, 11, 15};
	int frames = bm->width / SHADE_FRAME_COLS;
	int start = bm->anim_step % frames * SHADE_FRAME_COLS;

	bm->anim_step = (bm->anim_step + 1) % frames;
	if (shade_usb)
		return bm->anim_step;
#ifdef BLE_UNPACK
	unpack_stop(); // it works in shade_pic
#endif

	uint16_t planes[SHADE_PLANES][2]; // of a double column
	for (int x = 0; x < LED_COLS; x++) {
		uint16_t bits[SHADE_BITS], out[SHADE_PLANES] = {0};
		for (int b = 0; b < SHADE_BITS; b++)
			bits[b] = bm_col(bm, start + b * 48 + x);
		for (int y = 0; y < LED_ROWS; y++) {
			int shade = 0;
			for (int b = 0; b < SHADE_BITS; b++)
				shade |= (bits[b] >> y & 1) << b;
			for (int p = 0; p < SHADE_PLANES; p++)
				out[p] |= (level[shade] >> p & 1) << y;
		}
		for (int p = 0; p < SHADE_PLANES; p++)
			planes[p][x & 1] = out[p];
		if (x & 1) {
			for (int p = 0; p < SHADE_PLANES; p++)
				led_prepare(x / 2, planes[p][0], planes[p][1],
					&shade_pic[!shade_front][x / 2][p]);
		}
	}
	shade_front = !shade_front;
	shade_on = 1;
	return bm->anim_step;
}

#ifdef RADIO_SYNC
/* Show the picture that's due by the time shared with the badges near, and return the
 * ticks until the next one. Woken a bit early, it's still the same picture. */
static uint32_t shade_synced(bm_t *bm)
{
	static int shown;
	unsigned speed = LEGACY_GET_SPEED(bm->modes);
	if (speed >= SHADE_SPEEDS)
		speed = SHADE_SPEEDS - 1;

	uint32_t wait;
	int frame = sync_frame(bm->width / SHADE_FRAME_COLS, speed, shade_time[speed],
				data_show_tag(), &wait);
	if (frame != shown || !shade_on) {
		uint32_t began = RTC_GetCycle32k();
		bm->anim_step = shown = frame;
		ani_shaded(bm);
		uint32_t took = RTC_GetCycle32k() - began;
		shade_frames++;
		if (took > shade_draw_max && took < 0x10000)
			shade_draw_max = took;
	}
	return wait;
}
#endif

static uint16_t common_tasks(tmosTaskID task_id, uint16_t events)
{
	static int marque_step, flash_step;

	if(events & SYS_EVENT_MSG) {
		uint8 *pMsg = tmos_msg_receive(common_taskid);
		if(pMsg != NULL)
		{
			tmos_msg_deallocate(pMsg);
		}
		return (events ^ SYS_EVENT_MSG);
	}

	if(events & ANI_NEXT_STEP) {
		/* An upload stops this task, but not if it came in during the last step,
		 * which then set up the next one */
		if (rx_dark)
			return events ^ ANI_NEXT_STEP;

		static int (*animations[])(bm_t *bm, uint16_t *fb) = {
			ani_scroll_left,
			ani_scroll_right,
			ani_scroll_up,
			ani_scroll_down,
			ani_fixed,
			ani_animation,
			ani_snowflake,
			ani_picture,
			ani_laser
		};

		bm_t *bm = bmlist_current();
#ifdef RADIO_SYNC
		/* A show, that is, an animation on its own */
		if (bm->is_shaded && bm->next == bm && !badge_cfg.ble_always_on) {
			tmos_start_task(common_taskid, ANI_NEXT_STEP, shade_synced(bm));
			return events ^ ANI_NEXT_STEP;
		}
#endif
		if (bm->is_shaded) {
			uint32_t began = RTC_GetCycle32k();
			if (ani_shaded(bm) == 0 && is_play_sequentially)
				bmlist_gonext();
			uint32_t took = RTC_GetCycle32k() - began;
			shade_frames++;
			if (took > shade_draw_max && took < 0x10000)
				shade_draw_max = took;
			tmos_start_task(common_taskid, ANI_NEXT_STEP, shade_wait(bm));
			return events ^ ANI_NEXT_STEP;
		}
		if (!shade_usb)
			shade_on = 0;
		/* Draw the frame and its overlays as one: the border and blink are drawn
		 * over it afterwards, and a refresh in between shows them flicker */
		fb_busy = 1;
		fb_invert = bm->is_inverted ? (1 << LED_ROWS) - 1 : 0;
		if (animations[LEGACY_GET_ANIMATION(bm->modes)])
			if (animations[LEGACY_GET_ANIMATION(bm->modes)](bm, fb) == 0
				&& is_play_sequentially) {
				bm->anim_step = 0;
				bmlist_gonext();
			}
		if (bm->is_flash) {
			ani_flash(bm, fb, flash_step);
		}
		if (bm->is_marquee) {
			ani_marque(bm, fb, marque_step);
		}
		fb_busy = 0;

		uint32_t t = ANI_SPEED_STRATEGY(LEGACY_GET_SPEED(bm->modes));
		tmos_start_task(common_taskid, ANI_NEXT_STEP, t / 625);

		return events ^ ANI_NEXT_STEP;
	}

	if (events & ANI_MARQUE) {
		bm_t *bm = bmlist_current();
		marque_step++;
		if (bm->is_marquee) {
			fb_busy = 1;
			ani_marque(bm, fb, marque_step);
			fb_busy = 0;
		}

		return events ^ ANI_MARQUE;
	}

	if (events & SCAN_BOOTLD_BTN) {
		/* Holding the key on PB22 for 5 s enters flash mode: the upper one on the
		 * B1144C_250404 and _260404, else the lower one. No other key will do, see
		 * enter_bootloader(). Longer than upstream's 2 s, as it's also a normal key. */
		static uint32_t hold;
		hold = pin_held[KEY2] ? hold + 1 : 0;
		if (hold >= BOOTLD_HOLD_TICKS) {
			enter_bootloader();
		}

		if (key1_wiring != KEY1_UNKNOWN && badge_cfg.key1_wiring != key1_wiring && !rx_dark) {
			badge_cfg.key1_wiring = key1_wiring;
			cfg_writeflash_def(&badge_cfg);
		}

		return events ^ SCAN_BOOTLD_BTN;
	}

	if (events & ANI_FLASH) {
		bm_t *bm = bmlist_current();
		flash_step++;

		fb_busy = 1;
		if (bm->is_flash) {
			ani_flash(bm, fb, flash_step);
		}
		if (bm->is_marquee) {
			ani_marque(bm, fb, marque_step);
		}
		fb_busy = 0;

		return events ^ ANI_FLASH;
	}

	if (events & BLE_NEXT_STEP) {
		ani_xbm_next_frame(&bluetooth, fb, 10, 0);

		return events ^ BLE_NEXT_STEP;
	}
	
	if (events & CLOCK_TICK) {
		disp_clock();
		return events ^ CLOCK_TICK;
	}

	if (events & STOPWATCH_TICK) {
		sw_centiseconds++;
		disp_stopwatch();
		return events ^ STOPWATCH_TICK;
	}

	if (events & DIAG_REPLY) {
		hiddev_fill_IN(diag_reply, sizeof(diag_reply));
		return events ^ DIAG_REPLY;
	}

	if (events & UPLOAD_DONE) {
#ifdef BLE_UNPACK
		if (unpack_waits()) {
			rx_dark = RX_DARK_TICKS;
			return events ^ UPLOAD_DONE;
		}
#endif
		ble_disable_advertise();
		return_to_menu(); // disconnects too, else the radio can't keep shows together
		play_messages();
		rx_dark = 0;
		return events ^ UPLOAD_DONE;
	}

	return 0;
}

void ble_setup()
{
	ble_hardwareInit();
	tmos_clockInit();

#ifdef RADIO_SYNC
	sync_init();
#endif
	peripheral_init();

	if (! badge_cfg.ble_always_on) {
		ble_disable_advertise();
	}

#ifdef BLE_UNPACK
	_Static_assert(sizeof(shade_pic) >= UNPACK_SPACE, "no room to unpack");
	unpack_init(shade_pic);
#endif
	devInfo_registerService();
	legacy_registerService();
	batt_registerService();
	ng_registerService();
}

static void spawn_tasks()
{
	common_taskid = TMOS_ProcessEventRegister(common_tasks);

	tmos_start_reload_task(common_taskid, ANI_MARQUE, ANI_MARQUE_SPEED_T / 625);
	tmos_start_reload_task(common_taskid, ANI_FLASH, ANI_FLASH_SPEED_T / 625);
	tmos_start_reload_task(common_taskid, SCAN_BOOTLD_BTN,
				SCAN_BOOTLD_BTN_SPEED_T / 625);
	tmos_start_task(common_taskid, ANI_NEXT_STEP, 500000 / 625);
}

static void start_ble_animation()
{
	tmos_stop_task(common_taskid, ANI_NEXT_STEP);
	tmos_stop_task(common_taskid, ANI_MARQUE);
	tmos_stop_task(common_taskid, ANI_FLASH);
	memset(fb, 0, sizeof(fb));
	fb_invert = 0;

	tmos_start_reload_task(common_taskid, BLE_NEXT_STEP, 500000 / 625);
}

static void start_normal_animation()
{
	tmos_start_reload_task(common_taskid, ANI_MARQUE, ANI_MARQUE_SPEED_T / 625);
	tmos_start_reload_task(common_taskid, ANI_FLASH, ANI_FLASH_SPEED_T / 625);
	tmos_start_task(common_taskid, ANI_NEXT_STEP, 500000 / 625);
	tmos_stop_task(common_taskid, BLE_NEXT_STEP);
}

static void resume_from_streaming()
{
	if (badge_cfg.ble_always_on) {
		start_normal_animation();
	} else {
		start_ble_animation();
	}
}

static void stop_all_animation()
{
#ifdef RADIO_SYNC
	sync_stop();
#endif
	if (!shade_usb)
		shade_on = 0;
	tmos_stop_task(common_taskid, ANI_NEXT_STEP);
	tmos_stop_task(common_taskid, ANI_MARQUE);
	tmos_stop_task(common_taskid, ANI_FLASH);
	tmos_stop_task(common_taskid, BLE_NEXT_STEP);
	memset(fb, 0, sizeof(fb));
	fb_invert = 0;
}

int streaming_enabled;

uint8_t streaming_setting(uint8_t *params, uint16_t len)
{
	if (params[0] == 0x00) { // enter streaming mode
		stop_all_animation();
		streaming_enabled = 1;
	} else if (params[0] == 0x01) { // return to normal mode
		resume_from_streaming();
		streaming_enabled = 0;
	}
	return 0;
}

uint8_t stream_bitmap(uint8_t *params, uint16_t len)
{
	if (! streaming_enabled) {
		return -1;
	}

	tmos_memcpy(fb, params, min(LED_COLS * 2, len));
	return 0;
}

static void debug_init()
{
	GPIOA_SetBits(GPIO_Pin_9);
	GPIOA_ModeCfg(GPIO_Pin_8, GPIO_ModeIN_PU);
	GPIOA_ModeCfg(GPIO_Pin_9, GPIO_ModeOut_PP_5mA);
	UART1_DefInit();
	UART1_BaudRateCfg(921600);
}

static void disp_bat_stt(int bat_percent, int col, int row)
{
	if (bat_percent < 0) {
		xbm2fb(&batwarn_xbm, fb, col, row);
		return;
	}

	xbm2fb(&bat_xbm, fb, col, row);
	bat_percent /= 10;
	for (int i=1; i <= bat_percent; i++) {
		fb[col + i] = fb[col];
	}
}

static void fb_putchar(char c, int col, int row)
{
	for (int i=0; i < 6; i++) {
		if (col + i >= LED_COLS) break;
		fb[col + i] = (fb[col + i] & ~(0x7f << row))
				| (font5x7[c - ' '][i] << row);
	}
}

static void fb_puts(char *s, int len, int col, int row)
{
	while (*s && len--) {
		fb_putchar(*s, col, row);
		col += 6;
		s++;
	}
}

static void fb_putchar_small(char c, int col, int row)
{
    for (int i = 0; i < 4; i++) {
        if (col + i >= LED_COLS) break;
        fb[col + i] = (fb[col + i] & ~(0x1f << row)) | (font3x5[c - ' '][i] << row);
    }
}

static void fb_puts_small(char *s, int len, int col, int row)
{
    while (*s && len--) {
        fb_putchar_small(*s, col, row);
        col += 4;
        s++;
    }
}

static void disp_auth_code(uint16_t code)
{
	memset(fb, 0, sizeof(fb));
	char buf[5];
	buf[0] = '0' + (code / 1000) % 10;
	buf[1] = '0' + (code / 100)  % 10;
	buf[2] = '0' + (code / 10)   % 10;
	buf[3] = '0' + (code)        % 10;
	buf[4] = '\0';
	fb_puts(buf, 4, 8, 2);   // centered on 44-col display, row 2
}

static void disp_clock()
{
	fb_busy = 1;
    uint16_t year, month, day, hour, minute, second;
    RTC_GetTime(&year, &month, &day, &hour, &minute, &second);
    memset(fb, 0, sizeof(fb));

    char buf[6];
    buf[0] = '0' + hour / 10;
    buf[1] = '0' + hour % 10;
    buf[2] = ':';
    buf[3] = '0' + minute / 10;
    buf[4] = '0' + minute % 10;
    buf[5] = '\0';

    fb_puts(buf, 5, 2, 2);
	fb_busy = 0;
}

static void disp_menu()
{
	fb_busy = 1;
    memset(fb, 0, sizeof(fb));

    int page = menu_cursor / 2;
    int item0 = page * 2;
    int item1 = page * 2 + 1;

    // top item
    if (menu_cursor == item0)
        fb_putchar_small('>', 0, 0);
    fb_puts_small((char *)menu_labels[item0],
                  strlen(menu_labels[item0]), 4, 0);

    // bottom item
    if (item1 < MENU_ITEMS_COUNT) {
        if (menu_cursor == item1)
            fb_putchar_small('>', 0, 6);
        fb_puts_small((char *)menu_labels[item1],
                      strlen(menu_labels[item1]), 4, 6);
    }
	fb_busy = 0;
}

static void menu_up(){
	menu_cursor--;
    if (menu_cursor < 0) menu_cursor = MENU_ITEMS_COUNT - 1;
    disp_menu();
}

static void menu_down(){
	menu_cursor++;
	if(menu_cursor > MENU_ITEMS_COUNT - 1) menu_cursor = 0;
	disp_menu();
}

static void menu_select(){
    switch (menu_cursor) {
        case MENU_IDX_ANIMATION:
            mode = NORMAL;
            btn_onOnePress(KEY1, NULL);
            btn_onOnePress(KEY2, bm_transition);
            mode_setup_normal();
            break;
        case MENU_IDX_BLE:
			mode = DOWNLOAD;
			btn_onOnePress(KEY2, NULL);
			btn_onLongPress(KEY1, NULL);
			btn_onLongPress(KEY2, return_to_menu);
			if (badge_cfg.ble_security) {
				uint16_t auth_code = tmos_rand() % 10000;
				legacy_set_auth_code(auth_code);
				ble_enable_advertise();
		#if HW_KEY_COUNT == 4
				auxbtn_onOnePress(KEY4, bt_pairing_bypass);
		#else
				btn_onLongPress(KEY1, bt_pairing_bypass);
		#endif
				disp_auth_code(auth_code);
			} else {
				ble_enable_advertise();
				start_ble_animation();
		#if HW_KEY_COUNT == 4
				auxbtn_onOnePress(KEY4, return_to_menu);
		#else
				btn_onLongPress(KEY1, return_to_menu);
		#endif
			}
			break;
        case MENU_IDX_CLOCK:
            enter_clock_submenu();
            break;
        case MENU_IDX_GAMES:
            enter_games_submenu();
            break;
        case MENU_IDX_SECURITY:
            enter_security_submenu();
            break;
        case MENU_IDX_BRIGHTNESS:
            enter_brightness_submenu();
            break;
        case MENU_IDX_OFF:
            mode = POWER_OFF;
            poweroff();
            break;
    }
}

static void disp_stopwatch()
{
	fb_busy = 1;
    uint32_t cs = sw_centiseconds;
    uint32_t minutes = cs / 6000;
    uint32_t seconds = (cs % 6000) / 100;
    uint32_t centis  = cs % 100;

    char buf[8];
    buf[0] = '0' + minutes % 10;  // M:SS:cs - to be able to fit it on the badge at the usual font size 5x7
    buf[1] = ':';
    buf[2] = '0' + seconds / 10;
    buf[3] = '0' + seconds % 10;
    buf[4] = ':';
    buf[5] = '0' + centis / 10;
    buf[6] = '0' + centis % 10;
    buf[7] = '\0';

    memset(fb, 0, sizeof(fb));
    fb_puts(buf, 7, 2, 2);  
	fb_busy = 0;
}

static void sw_startstop()
{
    if (sw_state == SW_STOPPED) {
        sw_state = SW_RUNNING;
        tmos_start_reload_task(common_taskid, STOPWATCH_TICK, 10000 / 625);
    } else {
        sw_state = SW_STOPPED;
        tmos_stop_task(common_taskid, STOPWATCH_TICK);
    }
}

static void sw_reset()
{
    sw_centiseconds = 0;
    disp_stopwatch();
}

static void sw_back()
{
    sw_state = SW_STOPPED;
    tmos_stop_task(common_taskid, STOPWATCH_TICK);
    enter_clock_submenu();
}

// Clock submenu: 0 = Time, 1 = Stopwatch
static int clock_submenu_sel = 0;

static void disp_clock_submenu()
{
	fb_busy = 1;
    memset(fb, 0, sizeof(fb));
    if (clock_submenu_sel == 0)
        fb_putchar_small('>', 0, 0);
    else
        fb_putchar_small('>', 0, 6);

    fb_puts_small("TIME", 4, 4, 0);
    fb_puts_small("STOPWATCH", 9, 4, 6);
	fb_busy = 0;
}

static void clock_submenu_nav()
{
    clock_submenu_sel ^= 1;
    disp_clock_submenu();
}

static void clock_submenu_select()
{
    if (clock_submenu_sel == 0) {
        // Enter Time mode
        clock_active = 1;
        tmos_start_reload_task(common_taskid, CLOCK_TICK, 1000000 / 625);
        btn_onOnePress(KEY1, NULL);
        btn_onOnePress(KEY2, NULL);
		btn_onLongPress(KEY1, NULL);
        btn_onLongPress(KEY2, enter_clock_submenu);
    } else {
        // Enter Stopwatch mode
        sw_state = SW_STOPPED;
        sw_centiseconds = 0;
        disp_stopwatch();
        btn_onOnePress(KEY1, sw_startstop);
        btn_onOnePress(KEY2, sw_reset);
		btn_onLongPress(KEY1, NULL);
        btn_onLongPress(KEY2, sw_back);
    }
}

static int security_submenu_sel = 0;  // 0 = ENABLE, 1 = DISABLE 

static void disp_security_submenu()
{
	fb_busy = 1;
    memset(fb, 0, sizeof(fb));
    if (security_submenu_sel == 0)
        fb_putchar_small('>', 0, 0);
    else
        fb_putchar_small('>', 0, 6);

    fb_puts_small("ENABLE", 6, 4, 0);
    fb_puts_small("DISABLE", 7, 4, 6);
	fb_busy = 0;
}

static void security_submenu_nav()
{
    security_submenu_sel ^= 1;
    disp_security_submenu();
}

static void security_submenu_select()
{
    badge_cfg.ble_security = (security_submenu_sel == 0) ? 1 : 0;
    cfg_writeflash_def(&badge_cfg);
    return_to_menu();
}

static void bt_pairing_bypass()
{
    legacy_bypass_auth();       // skip auth for this session
#if HW_KEY_COUNT == 4
    auxbtn_onOnePress(KEY4, return_to_menu);  // restore KEY4 to normal
#else
    btn_onLongPress(KEY1, return_to_menu);    // restore KEY1 long-press to normal
#endif
    start_ble_animation();      // drop PIN display, show BT animation
}

static void enter_security_submenu()
{
    stop_all_animation();
    // cursor starts on current state
    security_submenu_sel = badge_cfg.ble_security ? 0 : 1;
    btn_onOnePress(KEY1, security_submenu_nav);   // navigate up/down
    btn_onOnePress(KEY2, security_submenu_nav);   // navigate up/down
#if HW_KEY_COUNT == 4
    auxbtn_onOnePress(KEY3, security_submenu_select);  // confirm
    auxbtn_onOnePress(KEY4, return_to_menu);           // cancel
#else
    btn_onLongPress(KEY1, security_submenu_select);    // confirm
    btn_onLongPress(KEY2, return_to_menu);              // cancel
#endif
    disp_security_submenu();
}

/* Brightness: a block per level, lit up to the current one. Changes show at
 * once; confirming saves them, cancelling restores the saved level. */
static uint8_t brightness_saved;

static void disp_brightness_submenu()
{
	fb_busy = 1;
	memset(fb, 0, sizeof(fb));
	fb_puts_small("BRIGHTNESS", 10, 4, 0); // lined up with the menu text

	const uint16_t full = 0x1f << 6, edge = (1 << 6) | (1 << 10); // rows 6-10
	int level = badge_cfg.led_brightness & 3;
	for (int b = 0; b < BRIGHTNESS_LEVELS; b++) {
		int x = 4 + b * 10; // 8 wide, 2 apart
		for (int i = 0; i < 8; i++)
			fb[x + i] |= (b <= level || i == 0 || i == 7) ? full : edge; // under the label
	}
	fb_busy = 0;
}

static void brightness_up()
{
	if ((badge_cfg.led_brightness & 3) < BRIGHTNESS_LEVELS - 1)
		badge_cfg.led_brightness++;
	disp_brightness_submenu();
}

static void brightness_down()
{
	if ((badge_cfg.led_brightness & 3) > 0)
		badge_cfg.led_brightness--;
	disp_brightness_submenu();
}

static void brightness_confirm()
{
	cfg_writeflash_def(&badge_cfg);
	return_to_menu();
}

static void brightness_cancel()
{
	badge_cfg.led_brightness = brightness_saved;
	return_to_menu();
}

static void enter_brightness_submenu()
{
	stop_all_animation();
	badge_cfg.led_brightness &= 3;
	brightness_saved = badge_cfg.led_brightness;
	btn_onOnePress(KEY1, brightness_up);    // upper key: brighter
	btn_onOnePress(KEY2, brightness_down);  // lower key: dimmer
#if HW_KEY_COUNT == 4
	auxbtn_onOnePress(KEY3, brightness_confirm);
	auxbtn_onOnePress(KEY4, brightness_cancel);
#else
	btn_onLongPress(KEY1, brightness_confirm);
	btn_onLongPress(KEY2, brightness_cancel);
#endif
	disp_brightness_submenu();
}

static void enter_clock_submenu()
{
    clock_active = 0;
    tmos_stop_task(common_taskid, CLOCK_TICK);
    stop_all_animation();
    clock_submenu_sel = 0;

    btn_onOnePress(KEY1, clock_submenu_nav);
    btn_onOnePress(KEY2, clock_submenu_nav);
#if HW_KEY_COUNT == 4
	btn_onLongPress(KEY1, NULL);
    btn_onLongPress(KEY2, NULL);
    auxbtn_onOnePress(KEY3, clock_submenu_select);
    auxbtn_onOnePress(KEY4, return_to_menu);
#else
    btn_onLongPress(KEY1, clock_submenu_select);
    btn_onLongPress(KEY2, return_to_menu);
#endif

    disp_clock_submenu();
}

// Games submenu: 0 = Snake, 1 = Flappy, 2 = Pong
#define GAMES_COUNT 3
static int games_submenu_sel = 0;

static void disp_games_submenu(void)
{
	fb_busy = 1;
    memset(fb, 0, sizeof(fb));
    static const char *labels[] = { "SNAKE", "FLAPPY", "PONG" };

    int page  = games_submenu_sel / 2;
    int item0 = page * 2;
    int item1 = page * 2 + 1;

    if (games_submenu_sel == item0)
        fb_putchar_small('>', 0, 0);
    fb_puts_small((char *)labels[item0], strlen(labels[item0]), 4, 0);

    if (item1 < GAMES_COUNT) {
        if (games_submenu_sel == item1)
            fb_putchar_small('>', 0, 6);
        fb_puts_small((char *)labels[item1], strlen(labels[item1]), 4, 6);
    }
	fb_busy = 0;
}

static void games_submenu_nav(void)
{
    games_submenu_sel = (games_submenu_sel + 1) % GAMES_COUNT;
    disp_games_submenu();
}

static void games_submenu_select(void)
{
    mode = GAME;
    stop_all_animation();
    switch (games_submenu_sel) {
        case 0:
            game_start((uint16_t *)fb);
            break;
        case 1:
            flappy_start((uint16_t *)fb);
            break;
        case 2:
            pong_start((uint16_t *)fb);
            break;
    }
}

static void enter_games_submenu(void)
{
    games_submenu_sel = 0;
    stop_all_animation();

    btn_onOnePress(KEY1, games_submenu_nav);
    btn_onOnePress(KEY2, games_submenu_nav);
#if HW_KEY_COUNT == 4
    auxbtn_onOnePress(KEY3, games_submenu_select);
    auxbtn_onOnePress(KEY4, return_to_menu);
#else
    btn_onLongPress(KEY1, games_submenu_select);
    btn_onLongPress(KEY2, return_to_menu);
#endif

    disp_games_submenu();
}

void return_to_menu()
{
    shade_usb = 0;
#ifdef BLE_UNPACK
    unpack_stop();
    /* Bluetooth is only for BT-PAIRING: upstream left it on when leaving that */
    if (!badge_cfg.ble_always_on) {
        ble_disable_advertise();
        ble_disconnect();
    }
#endif
    stop_all_animation();
    tmos_stop_task(common_taskid, CLOCK_TICK);
    tmos_stop_task(common_taskid, STOPWATCH_TICK);
    sw_state = SW_STOPPED;
    clock_active = 0;

    mode = MENU;
    btn_onOnePress(KEY1, menu_up);
    btn_onOnePress(KEY2, menu_down);
#if HW_KEY_COUNT == 4
    btn_onLongPress(KEY1, NULL);
    btn_onLongPress(KEY2, NULL);
    auxbtn_onOnePress(KEY3, menu_select);
    auxbtn_onOnePress(KEY4, return_to_menu);
#else
    btn_onLongPress(KEY1, menu_select);
    btn_onLongPress(KEY2, NULL);
#endif
    disp_menu();
}

/* Startup screen: the battery beside the firmware name scrolling through once,
 * or until a key is pressed. The battery blinks while charging, otherwise it
 * shows the charge level. Returns whether the lower key was the one pressed. */
#ifdef BLE_UNPACK
#define CHARGING_TEXT       "CALNIX'S FIRMWARE VERSION (V.2.4)"
#elif defined(RADIO_SYNC)
#define CHARGING_TEXT       "CALNIX'S FIRMWARE VERSION (V.2.3 RADIO TEST)"
#else
#define CHARGING_TEXT       "CALNIX'S FIRMWARE VERSION (V.2.2)"
#endif
#define CHARGING_TEXT_COL   (15) // right of the battery icon
#define CHARGING_COL_MS     (20) // scroll speed, per column
#define CHARGING_BLINK_MS   (500)

/* Draw text in columns col to the right edge, starting pos columns before it
 * enters from the right */
static void fb_scroll_text(const char *s, int len, int col, int row, int pos)
{
	int width = LED_COLS - col;
	for (int j = 0; j < width; j++) {
		int tx = j + pos - width; // column within the text
		uint16_t bits = 0;
		if (tx >= 0 && tx < len * 6)
			bits = font5x7[s[tx / 6] - ' '][tx % 6];
		fb[col + j] = (fb[col + j] & ~(0x7f << row)) | (bits << row);
	}
}

static int disp_startup()
{
	const int len = sizeof(CHARGING_TEXT) - 1;
	const int steps = (LED_COLS - CHARGING_TEXT_COL) + len * 6;
	int percent = 0, blink = 0, lower_key = 0;
	// Not the press that woke the badge: only a new one skips this
	while (isPressed(KEY1) || isPressed(KEY2))
		DelayMs(10);
	for (int t = 0; t < steps; t++) {
		if (isPressed(KEY1) || isPressed(KEY2)) {
			lower_key = isPressed(KEY2);
			break;
		}
		fb_busy = 1;
		if (t % (CHARGING_BLINK_MS / CHARGING_COL_MS) == 0) {
			percent = batt_raw2percent(batt_raw());
			blink = charging_status() ? !blink : 1;
			disp_bat_stt(blink ? percent : 0, 1, 2);
		}
		fb_scroll_text(CHARGING_TEXT, len, CHARGING_TEXT_COL, 2, t);
		fb_busy = 0;
		DelayMs(CHARGING_COL_MS);
	}
	while (isPressed(KEY1) || isPressed(KEY2))
		DelayMs(10);
	return lower_key;
}

void clean_bmlist()
{
	bm_t *curr_bm = bmlist_current();
	while (curr_bm->next != curr_bm)
		bmlist_drop(curr_bm->next);
}

void reload_bmlist()
{
	clean_bmlist();
	load_bmlist();
}

static void mode_setup_normal()
{
	btn_onOnePress(KEY2, bm_transition);
	btn_onLongPress(KEY1, NULL);
	btn_onLongPress(KEY2, return_to_menu);
	reload_bmlist();
	start_normal_animation();
}

/* Play the messages in flash, as if ANIMATION was selected in the menu. Returns 0 if
 * there are none, also after an upload that failed. */
static int play_messages(void)
{
	data_cache_clear(); // flash may have changed
	/* Without a single usable message, loading the list would crash */
	bm_t *bm = NULL;
	for (int i = 0; i < 8 && !bm; i++)
		bm = flash2newbm(i);
	if (!bm)
		return 0;
	bm_free(bm);

	menu_cursor = MENU_IDX_ANIMATION;
	is_play_sequentially = 1;
	menu_select();
	return 1;
}

/* An upload overwrites the messages in flash, which are drawn from there: stop
 * drawing them until it's done. Called from the USB interrupt too.
 * Blank the display as well: writing flash holds up the refresh interrupt for
 * milliseconds at a time, leaving one column lit, which flashes brightly. */
void handle_before_rx()
{
#ifdef BLE_UNPACK
	unpack_stop();
#endif
#ifdef RADIO_SYNC
	sync_stop();
#endif
	tmos_stop_task(common_taskid, UPLOAD_DONE); // of an upload just before this one
	tmos_stop_task(common_taskid, ANI_NEXT_STEP);
	tmos_stop_task(common_taskid, ANI_MARQUE);
	tmos_stop_task(common_taskid, ANI_FLASH);
	memset(fb, 0, sizeof(fb));
	fb_invert = 0;
	shade_on = shade_usb = 0;
}

/* For each packet of an upload, before it's written */
void handle_rx()
{
	rx_dark = RX_DARK_TICKS;
	leds_releaseall(); // now: the refresh can't while flash is written
}

void handle_after_rx()
{
    if (badge_cfg.reset_rx) {
        SYS_ResetExecute();
    } else {
        tmos_stop_task(common_taskid, CLOCK_TICK);
        tmos_stop_task(common_taskid, STOPWATCH_TICK);
        sw_state = SW_STOPPED;
        clock_active = 0;
        stop_all_animation();
        /* Not right away: this may run in the USB interrupt, and over Bluetooth
         * the phone still has to hear that the last packet arrived */
#ifdef BLE_UNPACK
        /* The phone asks whether it's done, and then disconnects */
        tmos_start_task(common_taskid, UPLOAD_DONE, (unpack_ended() ? 1500000 : 200000) / 625);
#else
        tmos_start_task(common_taskid, UPLOAD_DONE, 200000 / 625);
#endif
    }
}

/* Let the radio's interrupts (priority 0, the highest) interrupt the display and
 * button timers. By default all have the same priority, and the display timer goes
 * first when several wait, so the radio often answers too late. Both display timers
 * need the same priority: they must not interrupt each other. */
static int radio_first;
static void set_radio_first(int on)
{
	uint8_t priority = on ? 0x80 : 0; // bit 7: may be interrupted by 0
	PFIC_SetPriority(TMR0_IRQn, priority);
	PFIC_SetPriority(TMR1_IRQn, priority);
	PFIC_SetPriority(TMR3_IRQn, priority);
	radio_first = on;
}

/* Diagnostics over USB HID (see diag.py): "DIAG" then a command byte.
 *   'R'                   report refresh settings and timing stats, reset stats
 *   'S' key value(u32 LE) set a refresh setting, then report:
 *        1 interrupt rate (Hz), 2 park mode, 3 strong-drive threshold, 4 brightness,
 *        6 brightness evening (percent, see release_after()),
 *        7 radio interrupts first (0 or 1, see set_radio_first()),
 *        8, 9, 10 as 1, 3 and 6, for shades,
 *        11 keep time with other badges by radio (0 or 1)
 *   'Y'                   report how that goes, see sync_report(); "DIAG", 'y', then
 *                         the values
 * Packets end in 0xA6 0xD1 so image data can't be mistaken for one. The report
 * goes back as a 64-byte input report: "DIAG", 'r', then u32 LE values. */
static void diag_command(uint8_t *buf, uint16_t len)
{
	if (buf[4] == 'S' && len >= 10) {
		uint32_t v = buf[6] | buf[7] << 8 | buf[8] << 16 | (uint32_t)buf[9] << 24;
		switch (buf[5]) {
		case 1:
			if (v >= 1000 && v <= 100000)
				refresh_period = FREQ_SYS / v;
			break;
		case 2: led_park_mode = v; break;
		case 3: led_strong_thres = v; break;
		case 4: badge_cfg.led_brightness = v & 3; break;
		case 6: led_comp = v > 100 ? 100 : v; break;
		case 7: set_radio_first(v != 0); break;
		case 8:
			if (v >= 1000 && v <= 20000)
				shade_period = FREQ_SYS / v;
			break;
		case 9: shade_strong_thres = v; break;
		case 10: shade_comp = v > 100 ? 100 : v; break;
#ifdef RADIO_SYNC
		case 11: sync_enable(v != 0); break;
#endif
		}
	}

#ifdef RADIO_SYNC
	if (buf[4] == 'Y') {
		uint32_t v[SYNC_REPORT_VALUES];
		_Static_assert(8 + sizeof(v) <= sizeof(diag_reply), "report too long");
		sync_report(v);
		memset(diag_reply, 0, sizeof(diag_reply));
		memcpy(diag_reply, "DIAGy", 5);
		memcpy(diag_reply + 8, v, sizeof(v));
		tmos_set_event(common_taskid, DIAG_REPLY);
		return;
	}
#endif

	uint32_t vals[] = {
		FREQ_SYS / R32_TMR0_CNT_END,
		key1_glitches | pin_held[0] << 16 | pin_held[1] << 17 | key1_wiring << 24,
		led_strong_thres,
		badge_cfg.led_brightness, shade_frames | (uint32_t)shade_draw_max << 16,
		isr_stats.count, isr_stats.overruns,
		isr_stats.entry_max[0], isr_stats.exit_max[0],
		isr_stats.entry_max[1], isr_stats.exit_max[1],
		led_comp, isr_stats.early_releases, radio_first,
	};
	_Static_assert(8 + sizeof(vals) <= sizeof(diag_reply), "report too long");
	memset(diag_reply, 0, sizeof(diag_reply));
	memcpy(diag_reply, "DIAGr", 5);
	memcpy(diag_reply + 8, vals, sizeof(vals)); // RISC-V is little-endian
	memset((void *)&isr_stats, 0, sizeof(isr_stats));
	shade_frames = shade_draw_max = 0;
	/* Not sent from here: this runs inside the USB OUT handler, which then
	 * resets the endpoint and would discard it. */
	tmos_set_event(common_taskid, DIAG_REPLY);
}

/* Shaded pictures over USB HID: "SHAD", a command byte, and 0xA6 0xD1 at the end.
 *   0                             back to normal
 *   1 plane col count, at 8: data columns of a plane as in fb, u16 LE. Column and
 *                                 count have to be even. Plane | 0x80
 *                                 shows the picture after this packet
 *   2 at 8: weights               thousandths of the time for each plane, u16 LE */
static void shade_command(uint8_t *buf)
{
	int plane = buf[5] & 0x7f, col = buf[6], count = buf[7];

	switch (buf[4]) {
	case 0:
		shade_on = shade_usb = 0;
		break;
	case 1:
		if (plane >= SHADE_PLANES || count > 27 || col + count > LED_COLS || ((col | count) & 1))
			break;
		shade_usb = 1;
#ifdef BLE_UNPACK
		unpack_stop();
#endif
		for (int k = 0; k < count; k += 2) {
			uint8_t *c = buf + 8 + 2 * k;
			led_prepare((col + k) / 2, c[0] | c[1] << 8, c[2] | c[3] << 8,
				&shade_pic[!shade_front][(col + k) / 2][plane]);
		}
		if (buf[5] & 0x80) {
			shade_front = !shade_front;
			shade_on = 1;
		}
		break;
	case 2: {
		uint32_t sum = 0;
		for (int p = 0; p < SHADE_PLANES; p++)
			sum += buf[8 + 2 * p] | buf[9 + 2 * p] << 8;
		if (sum > 1000)
			break;
		for (int p = 0; p < SHADE_PLANES; p++)
			shade_weight[p] = buf[8 + 2 * p] | buf[9 + 2 * p] << 8;
		break;
	}
	}
}

/* The USB layer expects a void callback, legacy_usb_rx() returns a status */
static void usb_rx(uint8_t *buf, uint16_t len)
{
	if (len == 64 && !memcmp(buf, "DIAG", 4) && buf[62] == 0xA6 && buf[63] == 0xD1) {
		diag_command(buf, len);
		return;
	}
	if (len == 64 && !memcmp(buf, "SHAD", 4) && buf[62] == 0xA6 && buf[63] == 0xD1) {
		shade_command(buf);
		return;
	}
	legacy_usb_rx(buf, len);
}

int main()
{
	SetSysClock(CLK_SOURCE_PLL_60MHz);
	shade_clock_init();
	
	debug_init();
	PRINT("\nDebug console is on UART%d\n", DEBUG);

	cdc_onWrite(usb_rx);
	hiddev_onWrite(usb_rx);
	usb_start();

	led_init();
	bmlist_init(LED_COLS * 4);

	cfg_init();
	if (badge_cfg.key1_wiring == KEY1_TO_GND || badge_cfg.key1_wiring == KEY1_TO_VCC)
		key1_wiring = badge_cfg.key1_wiring;
	btn_init();
	btn_onOnePress(KEY1, menu_up);
	btn_onOnePress(KEY2, menu_down);
	btn_onLongPress(KEY1, menu_select);

#if HW_KEY_COUNT == 4
	auxbtn_init();
	auxbtn_onOnePress(KEY3, menu_select);
	auxbtn_onOnePress(KEY4, return_to_menu);
#endif

	power_init();

	/* Start the refresh once pins are set up: configuring a pin rewrites its whole
	 * port's registers, and the refresh changing LED pins on the same port midway
	 * would be undone, lighting stray LEDs */
	/* Each full refresh takes 88 interrupts. Upstream ran at 4 kHz (~45 Hz refresh),
	 * which visibly flickers; 8 kHz gives ~90 Hz. Lighting a column takes up to
	 * ~85 us running from flash (measured with diag.py), so 16 kHz overruns. */
	set_radio_first(1);
	TMR0_TimerInit(FREQ_SYS / LED_REFRESH_IRQ_HZ);
	TMR0_ITCfg(ENABLE, TMR0_3_IT_CYC_END);
	PFIC_EnableIRQ(TMR0_IRQn);
	// One-shot that releases columns early, see release_after()
	R8_TMR1_CTRL_MOD = RB_TMR_ALL_CLEAR;
	TMR1_ITCfg(ENABLE, TMR0_3_IT_CYC_END);
	PFIC_EnableIRQ(TMR1_IRQn);
	int start_in_menu = disp_startup();
	load_bmlist();

	ble_setup();

	spawn_tasks();
	btn_init_task();
#if HW_KEY_COUNT == 4
	auxbtn_init_task();
#endif
	game_init();
	flappy_init();
	pong_init();
	stop_all_animation();

	/* Presses before now, like the one that woke the badge, mean nothing to the
	 * menu. Running their handlers earlier, before TMOS was set up, froze it. */
	btn_discard();
	mode = MENU;
	/* Play the messages right away, as if ANIMATION was selected. Start in the
	 * menu if there are none or if the lower key skipped the startup screen. */
	if (start_in_menu || !play_messages())
		disp_menu();
	while (1) {
		TMOS_SystemProcess();
	}
}

/* The double column lit now, plus one; 0 once released. TMR1 releases only the
 * column it was started for, in case its interrupt runs after the next one is lit. */
static volatile int col_lit, col_armed;

/* A column pin supplies all the lit LEDs in its column, and its current is
 * limited, so LEDs in a column with few lit share more of it and look brighter.
 * To even that out, such columns are released early by TMR1, as a one-shot
 * started once the column is on: lit time scales towards proportional to the
 * lit LED count as led_comp goes from 0 to 100 percent. */
__HIGH_CODE
static void release_after(int on_count, int slots)
{
	if (!led_comp || on_count >= LED_DCOL_LEDS)
		return;

	uint32_t now = R32_TMR0_COUNT; // the column has been on since about now
	uint32_t end = slots * R32_TMR0_CNT_END; // when TMR0 releases it anyway
	if (now >= end)
		return;
	uint32_t scale = 100 * LED_DCOL_LEDS - led_comp * (LED_DCOL_LEDS - on_count);
	uint32_t t = (end - now) * scale / (100 * LED_DCOL_LEDS);

	col_armed = col_lit;
	R32_TMR1_CNT_END = t ? t : 1;
	R8_TMR1_CTRL_MOD = RB_TMR_ALL_CLEAR;
	R8_TMR1_CTRL_MOD = RB_TMR_COUNT_EN;
}

/* Shades: the planes of the column lit now, how long each is lit, and how many are
 * still to come. The longest goes first. */
static const led_phase_t *phases;
static uint32_t phase_time[SHADE_PLANES];
static int phases_left;

/* Light the column's next plane, or release it after the last one */
__HIGH_CODE
static void shade_next(void)
{
	while (phases_left > 0) {
		int p = --phases_left;
		if (!phases[p].count || !phase_time[p])
			continue;
		led_show(col_lit - 1, &phases[p], shade_strong_thres);
		col_armed = col_lit;
		R32_TMR1_CNT_END = phase_time[p];
		R8_TMR1_CTRL_MOD = RB_TMR_ALL_CLEAR;
		R8_TMR1_CTRL_MOD = RB_TMR_COUNT_EN;
		return;
	}
	leds_releaseall();
	col_lit = 0;
}

/* Start double column dcol of a shaded picture. As in release_after(), a plane's
 * time also depends on how many LEDs share the column's current. */
__HIGH_CODE
static void shade_column(const led_phase_t *planes, int dcol, int slots)
{
	phases = planes;
	/* The same time however late this interrupt ran, or shades flicker. It may run
	 * into the dark slots after it. At full brightness there are none, so the last
	 * part of the time is kept free for that. */
	uint32_t t = slots * R32_TMR0_CNT_END;
	uint32_t most = R32_TMR0_CNT_END * 13 / 4;
	if (t > most)
		t = most;
	for (int p = 0; p < SHADE_PLANES; p++) {
		uint32_t scale = 100 * LED_DCOL_LEDS - shade_comp * (LED_DCOL_LEDS - phases[p].count);
		phase_time[p] = t * shade_weight[p] / 1000 * scale / (100 * LED_DCOL_LEDS);
	}
	phases_left = SHADE_PLANES;
	col_lit = dcol + 1;
	shade_next();
}

__INTERRUPT
__HIGH_CODE
void TMR1_IRQHandler(void)
{
	if (!TMR1_GetITFlag(TMR0_3_IT_CYC_END))
		return; // cleared by TMR0 after it was raised: stale
	R8_TMR1_CTRL_MOD = RB_TMR_ALL_CLEAR; // one-shot: stop
	TMR1_ClearITFlag(TMR0_3_IT_CYC_END); // before shade_next() starts it again
	if (col_lit && col_lit == col_armed) {
		shade_next(); // releases the column unless it has more planes
		isr_stats.early_releases++;
	}
}

__INTERRUPT
__HIGH_CODE
void TMR0_IRQHandler(void)
{
	static int i;
	static uint16_t shown[LED_COLS];
	static led_phase_t (*shaded)[SHADE_PLANES]; // the shaded picture shown, if any
	int state;

	if (TMR0_GetITFlag(TMR0_3_IT_CYC_END)) {
		if (rx_dark) {
			R8_TMR1_CTRL_MOD = RB_TMR_ALL_CLEAR;
			phases_left = 0;
			col_lit = 0;
			leds_releaseall();
			i = 2 * LED_COLS - 1; // start over with the first column afterwards
			if (--rx_dark == 0) // the upload broke off
				tmos_set_event(common_taskid, UPLOAD_DONE);
			TMR0_ClearITFlag(TMR0_3_IT_CYC_END);
			return;
		}
		uint32_t t_entry = R32_TMR0_COUNT;
		i++;
		state = i&3;

		if (state == 0) {
			if ((i >> 1) >= LED_COLS)
				i = 0;
			if (i == 0) {
				shaded = shade_on ? shade_pic[shade_front] : NULL;
				/* Not once the timer is past its new end: it would run on */
				uint32_t period = shaded ? shade_period : refresh_period;
				if (R32_TMR0_COUNT < period / 2)
					R32_TMR0_CNT_END = period;
			}
			if (i == 0 && !fb_busy) {
				for (int k = 0; k < LED_COLS; k++)
					shown[k] = fb[k] ^ fb_invert;
			}
			R8_TMR1_CTRL_MOD = RB_TMR_ALL_CLEAR; // stop a one-shot still pending
			TMR1_ClearITFlag(TMR0_3_IT_CYC_END);
			int slots = (badge_cfg.led_brightness & 3) + 1;
			phases_left = 0;
			if (shaded) {
				shade_column(shaded[i >> 2], i >> 2, slots);
			} else {
				int n = led_write2dcol(i >> 2, shown[i >> 1], shown[(i >> 1) + 1]);
				col_lit = (i >> 2) + 1;
				release_after(n, slots);
			}
		}
		/* Release once per column; repeating it in the remaining slots only
		 * wastes interrupt time, which shows as flicker at high refresh rates. */
		else if (col_lit && !shaded && state > (badge_cfg.led_brightness&3)) {
			leds_releaseall();
			col_lit = 0;
		}

		uint32_t t_exit = R32_TMR0_COUNT;
		int k = (state != 0);
		isr_stats.count++;
		if (t_exit < t_entry)
			isr_stats.overruns++; // ran past the end of its period
		if (t_entry > isr_stats.entry_max[k])
			isr_stats.entry_max[k] = t_entry;
		if (t_exit > isr_stats.exit_max[k])
			isr_stats.exit_max[k] = t_exit;

		TMR0_ClearITFlag(TMR0_3_IT_CYC_END);
	}
}