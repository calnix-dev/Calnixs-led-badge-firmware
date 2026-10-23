#ifndef __LEDDRV_H__
#define __LEDDRV_H__

#include "CH58x_common.h"

#define LED_COLS 44
#define LED_ROWS 11

#define BRIGHTNESS_LEVELS   (4)

enum led_park_mode {
	LED_PARK_FLOAT,    // pins left floating between columns (upstream)
	LED_PARK_PULLDOWN, // pulled to ground
	LED_PARK_MID,      // pull-up and pull-down together: near mid-supply
};
extern volatile uint8_t led_park_mode;
extern volatile uint8_t led_strong_thres; // 20 mA drive above this many lit LEDs

void led_init();
void leds_releaseall();
void led_write2dcol(int dcol, uint16_t col1_val, uint16_t col2_val);
void led_write2row_raw(int row, int which_half, uint32_t val);

#endif /* __LEDDRV_H__ */
