/* Changed for Calnix's firmware, see CHANGELOG.md */
#include <CH58x_common.h>

#include "power.h"
#include "button.h"
#include "debug.h"
#include "leddrv.h"

/* A key's edge just before the shutdown must not end in the startup code's default
 * handlers, which hang: the badge would stay dark until a reset */
__INTERRUPT
__HIGH_CODE
void GPIOA_IRQHandler(void)
{
	R16_PA_INT_IF = 0xFFFF;
}

__INTERRUPT
__HIGH_CODE
void GPIOB_IRQHandler(void)
{
	R16_PB_INT_IF = 0xFFFF;
}

void poweroff()
{
	/* Wait for the keys to be let go: the 2-key badge selects OFF by holding
	 * the upper key, which also wakes it, so letting go (bouncing) would wake
	 * it straight away */
	while (isPressed(KEY1) || isPressed(KEY2))
		DelayMs(10);
	DelayMs(100);

	// Stop the LED refresh first: it would re-enable the pull resistors it
	// parks LED pins with (see leddrv.c), costing ~1 mA while off
	PFIC_DisableIRQ(TMR0_IRQn);
	PFIC_DisableIRQ(TMR1_IRQn); // releases columns early, see main.c
	PFIC_DisableIRQ(TMR3_IRQn); // turns the upper key's pull around, see button.c

	// Stop wasting energy
	GPIOA_ModeCfg(GPIO_Pin_All, GPIO_ModeIN_Floating);
	GPIOB_ModeCfg(GPIO_Pin_All, GPIO_ModeIN_Floating);

	/* Wake up on the upper key only. Upstream also woke on the charger's status
	 * changing, to show charging when plugged in, but on USB that changes by
	 * itself once the badge is off, waking it straight back up. */
	int to_gnd = key1_wiring == KEY1_TO_GND;
	GPIOA_ModeCfg(KEY1_PIN, to_gnd ? GPIO_ModeIN_PU : GPIO_ModeIN_PD);
	GPIOA_ITModeCfg(KEY1_PIN, to_gnd ? GPIO_ITMode_FallEdge : GPIO_ITMode_RiseEdge);
	if (key1_wiring != KEY1_TO_VCC) {
		/* The upper key is on the other pin, or it's not known yet which one it's
		 * on. Then both keys wake the badge. */
		GPIOB_ModeCfg(KEY2_PIN, GPIO_ModeIN_PU);
		GPIOPinRemap(ENABLE, RB_PIN_INTX); // its interrupt is shared with PB8
		GPIOB_ITModeCfg(KEY2_PIN, GPIO_ITMode_FallEdge);
	}
	DelayMs(5); // for the pulls
	R16_PA_INT_IF = 0xFFFF; // from configuring them
	R16_PB_INT_IF = 0xFFFF;
	PFIC_EnableIRQ(GPIO_A_IRQn);
	PFIC_EnableIRQ(GPIO_B_IRQn);
	PWR_PeriphWakeUpCfg(ENABLE, RB_SLP_GPIO_WAKE, Long_Delay);

	/* Good bye */
	LowPower_Shutdown(0);
}

/* Restart into the ROM bootloader (flash mode). Call it while the key on PB22 is held.
 *
 * After a power-on reset, the bootloader checks PB22 and stays in flash mode if it's
 * low, for about 10 s if no flasher talks to it. The soldered battery prevents a real
 * power-on reset. With R16_INT32K_TUNE set to 0xFFFF, a software reset counts as one:
 * the library's HardFault_Handler() does the same.
 *
 * Nothing is erased, so the badge just starts again if nothing gets flashed. Upstream
 * meant to erase the first block here, but crashed before that, at an instruction only
 * allowed in machine mode. It worked because of the crash: that ends in
 * HardFault_Handler(). */
__HIGH_CODE
void enter_bootloader(void)
{
	PFIC->IRER[0] = PFIC->IRER[1] = 0xFFFFFFFF; // all interrupts off
	leds_releaseall();

	FLASH_ROM_SW_RESET();
	sys_safe_access_enable();
	R16_INT32K_TUNE = 0xFFFF;
	sys_safe_access_enable();
	R8_RST_WDOG_CTRL |= RB_SOFTWARE_RESET;
	sys_safe_access_disable();
	while (1)
		;
}

void power_init()
{
	Calibration_LSI(Level_128);
	GPIOA_ModeCfg(GPIO_Pin_5, GPIO_ModeIN_Floating);
	GPIOA_ModeCfg(CHARGE_STT_PIN, GPIO_ModeIN_PU);
	ADC_ExtSingleChSampInit(SampleFreq_3_2, ADC_PGA_0);

	int16_t adc_calib = ADC_DataCalib_Rough();
	PRINT("RoughCalib_Value = %d \n", adc_calib);

	ADC_ChannelCfg(1);
}

int batt_raw()
{
	int ret = 0;

	PRINT("ADC reading: \n");
	uint16_t buf[20];
	for(int i = 0; i < 20; i++) {
		uint16_t adc = ADC_ExcutSingleConver();
		ret += adc;
		PRINT("%d \n", adc);
	}

	return ret / 20;
}

/* The pin is set up by power_init(): setting it up here, while the display
 * refreshes, could light stray LEDs (see main()) */
int charging_status()
{
	return GPIOA_ReadPortPin(CHARGE_STT_PIN) == 0;
}

#define ZERO_PERCENT_THRES      (3.3)
#define _100_PERCENT_THRES      (4.2)
#define ADC_MAX_VAL             (4096.0) // 12 bit
#define ADC_MAX_VOLT            (2.1)   // Volt
#define R1                      (182.0) // kOhm
#define R2                      (100.0) // kOhm
#define PERCENT_RANGE           (_100_PERCENT_THRES - ZERO_PERCENT_THRES)
#define VOLT_DIV(v)             ((v) / (R1 + R2) * R2) // Voltage divider
#define VOLT_DIV_INV(v)         ((v) / R2 * (R1 + R2)) // .. Inverse
#define ADC2VOLT(raw)           ((raw) / ADC_MAX_VAL * ADC_MAX_VOLT)
#define VOLT2ADC(volt)          ((volt) / ADC_MAX_VOLT * ADC_MAX_VAL)

int batt_raw2percent(int r)
{
	float vadc = ADC2VOLT(r);
	float vbat = VOLT_DIV_INV(vadc);
	float strip = vbat - ZERO_PERCENT_THRES;
	if (strip < PERCENT_RANGE) {
		// Negative values meaning the battery is not connected or died
		return (int)(strip / PERCENT_RANGE * 100.0);
	}
	return 100;
}
