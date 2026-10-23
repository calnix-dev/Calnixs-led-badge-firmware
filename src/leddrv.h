#ifndef __LEDDRV_H__
#define __LEDDRV_H__

#include "CH58x_common.h"

#define LED_COLS 44
#define LED_ROWS 11

#define BRIGHTNESS_LEVELS   (4)
#define LED_DCOL_LEDS       (22) // LEDs lit through one column pin

enum led_park_mode {
	LED_PARK_FLOAT,    // pins left floating between columns (upstream)
	LED_PARK_PULLDOWN, // pulled to ground
	LED_PARK_MID,      // pull-up and pull-down together: near mid-supply
};
extern volatile uint8_t led_park_mode;
extern volatile uint8_t led_strong_thres; // 20 mA drive above this many lit LEDs
/* How much columns with few lit LEDs are shortened to even out brightness, in
 * percent: at 100 a column's lit time is proportional to its lit LED count. */
extern volatile uint8_t led_comp;

void led_init();
void leds_releaseall();
int led_write2dcol(int dcol, uint16_t col1_val, uint16_t col2_val);
void led_write2row_raw(int row, int which_half, uint32_t val);

#endif /* __LEDDRV_H__ */
