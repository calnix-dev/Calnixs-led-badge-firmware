/* Changed for Calnix's firmware, see CHANGELOG.md */
#ifndef __BUTTON_H__
#define __BUTTON_H__

#include "CH58x_common.h"

enum keys {
	KEY1 = 0,
	KEY2,
	KEY3,
	KEY4,
	KEY_INDEX,
};

/* KEY1 is the upper key everywhere, KEY2 the lower one. The pins are named after the
 * B1144C_250901. The B1144C_250404 and B1144C_260404 have them the other way round:
 * PB22, which also starts flash mode after a power-on, is the upper key there. */
#define KEY2_PIN (GPIO_Pin_22) // PB
#define KEY1_PIN (GPIO_Pin_1) // PA

/* From key to pin and back: 0 for KEY1_PIN, 1 for KEY2_PIN */
#ifdef HARDWARE_REV1
#define KEY_SWAP(key)		(key) // KEY2 is always next to the Micro USB port
#else
#define KEY_SWAP(key)		((key) <= KEY2 && key1_wiring == KEY1_TO_GND ? \
				KEY2 - (key) : (key))
#endif
#define PIN_PRESSED(n)		((n) ? \
				!GPIOB_ReadPortPin(KEY2_PIN) : \
				key1_down)
#define isPressed(key)		PIN_PRESSED(KEY_SWAP(key))
/* The same, filtered: a single bad reading doesn't end a long press */
#define isHeld(key)		(pin_held[KEY_SWAP(key)])

/* KEY1_PIN's key connects it to ground on the B1144C_260404 and to the supply on the
 * B1144C_250901. The key timer finds out at its first press, which also tells which
 * board this is. It's kept in the settings. */
enum key1_wiring { KEY1_UNKNOWN = 0, KEY1_TO_GND, KEY1_TO_VCC };
extern volatile uint8_t key1_down;
extern volatile uint8_t key1_wiring;
extern volatile uint8_t pin_held[KEY_INDEX];
extern volatile uint16_t key1_glitches; // readings of KEY1_PIN that missed its key while held

void btn_onOnePress(int key, void (*handler)(void));
void btn_onLongPress(int key, void (*handler)(void));
void btn_init();
void btn_init_task(void);
void btn_tick(void);
void btn_discard(void);

#endif /* __BUTTON_H__ */
