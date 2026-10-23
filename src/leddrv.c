#include "leddrv.h"

#define LED_PINCOUNT (23)

/*
 * Charlieplexing and ghost pixels
 *
 * To light a column, its pin (the anode) drives high, the pins of its lit
 * pixels drive low, and every other LED pin floats. A floating pin connects
 * through an LED to the anode and through another to each low pin, so it only
 * stays dark while its voltage sits in the middle, below an LED's forward
 * voltage away from either side. Whatever voltage a floating pin starts a
 * column at, it moves there through an LED, which flashes: faint ghost
 * pixels, more visible the shorter each column is lit.
 *
 * So between columns, every LED pin is parked as an input with its pull-up and
 * pull-down both enabled. The pair acts as a divider holding it near
 * mid-supply, where all its LEDs stay dark however the next column is driven.
 * The pulls are switched off again while a column is lit, so they never feed
 * a steady current through an LED.
 *
 * The two GPIO banks are written one after the other, so the anode is switched
 * on last and off first, each with a single register write. Otherwise LEDs
 * between it and a bank that's not yet updated light briefly.
 */

#define REG32(bank, offset) (*(volatile uint32_t *)((bank)->base + (offset)))

typedef struct pinbank {
	volatile uint8_t *base;
	uint32_t bankpins_mask;
} pinbank_t;

typedef struct pindesc {
	pinbank_t *bank;
	uint32_t pin_mask;
} pindesc_t;

static struct pinbanks {
	pinbank_t A;
	pinbank_t B;
} g_PinBanks;

static const pindesc_t *g_lit_col; // column pin currently switched on, if any

volatile uint8_t led_park_mode = LED_PARK_MID;
volatile uint8_t led_strong_thres = 5;
volatile uint8_t led_comp = 50;

/* Park this bank's LED pins: inputs with pull-up and pull-down (PD_DRV is a
 * pull-down enable on inputs) holding them near mid-supply. */
static void bank_park(pinbank_t *bank)
{
	uint32_t m = bank->bankpins_mask;
	uint32_t pu = (led_park_mode == LED_PARK_MID) ? m : 0;
	uint32_t pd = (led_park_mode != LED_PARK_FLOAT) ? m : 0;

	REG32(bank, GPIO_PU) = (REG32(bank, GPIO_PU) & ~m) | pu;
	REG32(bank, GPIO_PD_DRV) = (REG32(bank, GPIO_PD_DRV) & ~m) | pd;
	REG32(bank, GPIO_DIR) &= ~m;
}

/* Drive this bank's LED pins: those in dir as outputs at their level in out
 * (PD_DRV selecting 20 mA drive where strong), the rest floating with their
 * pulls off, still at the level they were parked at. */
static void bank_drive(pinbank_t *bank, uint32_t out, uint32_t dir, uint32_t strong)
{
	uint32_t m = bank->bankpins_mask;

	REG32(bank, GPIO_OUT) = (REG32(bank, GPIO_OUT) & ~m) | out;
	REG32(bank, GPIO_PU) &= ~m;
	REG32(bank, GPIO_PD_DRV) = (REG32(bank, GPIO_PD_DRV) & ~m) | (dir & strong);
	REG32(bank, GPIO_DIR) = (REG32(bank, GPIO_DIR) & ~m) | dir;
}

#define PINDESC(bank_, pinnr_) { \
	&g_PinBanks.bank_ , \
	GPIO_Pin_##pinnr_ \
}

static const pindesc_t led_pins[LED_PINCOUNT] = {
	PINDESC(A, 15), // A
	PINDESC(B, 18), // B
	PINDESC(B, 0),  // C
	PINDESC(B, 7),  // D
	PINDESC(A, 12), // E
	PINDESC(A, 10), // F
	PINDESC(A, 11), // G
	PINDESC(B, 9),  // H
	PINDESC(B, 8),  // I
#ifdef HARDWARE_REV3
	PINDESC(B, 17), // J
#else
	PINDESC(B, 15), // J
#endif
#ifdef HARDWARE_REV3
	PINDESC(B, 16), // K
#else
	PINDESC(B, 14), // K
#endif
	PINDESC(B, 13), // L
	PINDESC(B, 12), // M
	PINDESC(B, 5),  // N
	PINDESC(A, 4),  // O
	PINDESC(B, 3),  // P
	PINDESC(B, 4),  // Q
	PINDESC(B, 2),  // R
	PINDESC(B, 1),  // S
#if defined(HARDWARE_REV3) || defined(HARDWARE_B1133C)
	PINDESC(B, 6), // T (PB23 is the reset pin on B1133C)
#else
	PINDESC(B, 23), // T
#endif
	PINDESC(B, 21), // U
	PINDESC(B, 20), // V
	PINDESC(B, 19), // W
};

void led_init()
{
	int i;

	g_PinBanks.A.base = BA_PA;
	g_PinBanks.B.base = BA_PB;
	for (i = 0; i < LED_PINCOUNT; i++) {
		led_pins[i].bank->bankpins_mask |= led_pins[i].pin_mask;
	}
	bank_park(&g_PinBanks.A);
	bank_park(&g_PinBanks.B);
}

void leds_releaseall() {
	if (g_lit_col) {
		REG32(g_lit_col->bank, GPIO_DIR) &= ~g_lit_col->pin_mask;
		g_lit_col = NULL;
	}
	bank_park(&g_PinBanks.A);
	bank_park(&g_PinBanks.B);
}

/* Light column dcol's lit pixels; returns how many there are */
static int led_write2dcol_raw(int dcol, uint32_t val)
{
	const pindesc_t *col = &led_pins[dcol];
	uint32_t dir_A = 0, dir_B = 0;
	int on_count = 0;

	if (g_lit_col) // no release since the last column (full brightness)
		leds_releaseall();

	for (int i=0; i<LED_PINCOUNT; i++) {
		if (i == dcol) continue;
		if (val & 0x01) {
			on_count++;
			if (led_pins[i].bank == &g_PinBanks.A)
				dir_A |= led_pins[i].pin_mask;
			else
				dir_B |= led_pins[i].pin_mask;
		}
		val >>= 1;
	}

	uint32_t strong = (on_count > led_strong_thres) ? 0xFFFFFFFF : 0;

	// Lit pixels' pins low; the column pin set high but still floating
	uint32_t out_A = (col->bank == &g_PinBanks.A) ? col->pin_mask : 0;
	uint32_t out_B = (col->bank == &g_PinBanks.B) ? col->pin_mask : 0;
	bank_drive(&g_PinBanks.A, out_A, dir_A, strong);
	bank_drive(&g_PinBanks.B, out_B, dir_B, strong);

	// Switch the column on
	REG32(col->bank, GPIO_PD_DRV) |= strong & col->pin_mask;
	REG32(col->bank, GPIO_DIR) |= col->pin_mask;
	g_lit_col = col;
	return on_count;
}

static uint32_t combine_cols(uint16_t col1_val, uint16_t col2_val)
{
	uint32_t dval = 0;
	dval |= ((col1_val & 0x01) << (LED_ROWS*2));
	dval |= ((col2_val & 0x01) << (LED_ROWS*2+1));
	for (int i=0; i<LED_ROWS; i++) {
		col1_val >>= 1;
		col2_val >>= 1;

		dval >>= 2;
		dval |= ((col1_val & 0x01) << (LED_ROWS*2));
		dval |= ((col2_val & 0x01) << (LED_ROWS*2+1));
	}
	return dval;
}

int led_write2dcol(int dcol, uint16_t col1_val, uint16_t col2_val)
{
	// first leds in first two columns are switched
	if (dcol == 0) {
		uint16_t b1 = col1_val & 0x01;
		uint16_t b2 = col2_val & 0x01;
		col1_val = (col1_val & 0xFFFE) | b2;
		col2_val = (col2_val & 0xFFFE) | b1;
	}
	return led_write2dcol_raw(dcol, combine_cols(col1_val, col2_val));
}

void led_write2row_raw(int row, int which_half, uint32_t val)
{
	int on_count = 0;
	uint32_t out_A = 0, dir_A = 0;
	uint32_t out_B = 0, dir_B = 0;

	row = row*2 + (which_half != 0);

	if (led_pins[row].bank == &g_PinBanks.A) {
		dir_A |= led_pins[row].pin_mask;
	} else {
		dir_B |= led_pins[row].pin_mask;
	}

	for (int i=0; i<LED_PINCOUNT; i++) {
		if (i == row) continue;
		if (val & 0x01) {
			on_count++;
			if (led_pins[i].bank == &g_PinBanks.A) {
				dir_A |= led_pins[i].pin_mask;
				out_A |= led_pins[i].pin_mask;
			} else {
				dir_B |= led_pins[i].pin_mask;
				out_B |= led_pins[i].pin_mask;
			}
		}
		val >>= 1;
	}

	uint32_t strong = (on_count > 5) ? 0xFFFFFFFF : 0;

	leds_releaseall();
	bank_drive(&g_PinBanks.A, out_A, dir_A, strong);
	bank_drive(&g_PinBanks.B, out_B, dir_B, strong);
}
