#include <CH58x_common.h>

#include "power.h"
#include "button.h"
#include "debug.h"
#include "leddrv.h"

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

	// Stop wasting energy
	GPIOA_ModeCfg(GPIO_Pin_All, GPIO_ModeIN_Floating);
	GPIOB_ModeCfg(GPIO_Pin_All, GPIO_ModeIN_Floating);

	/* Wake up on the upper key only. Upstream also woke on the charger's status
	 * changing, to show charging when plugged in, but on USB that changes by
	 * itself once the badge is off, waking it straight back up. */
	GPIOA_ModeCfg(KEY1_PIN, GPIO_ModeIN_PD);
	GPIOA_ITModeCfg(KEY1_PIN, GPIO_ITMode_RiseEdge);
	GPIOA_ClearITFlagBit(KEY1_PIN); // from configuring it
	PFIC_EnableIRQ(GPIO_A_IRQn);
	PWR_PeriphWakeUpCfg(ENABLE, RB_SLP_GPIO_WAKE, Long_Delay);

	/* Good bye */
	LowPower_Shutdown(0);
}

/* Restart into the ROM bootloader (flash mode) and stay there until new
 * firmware is written.
 *
 * The bootloader only checks the lower button (PB22) after a power-on reset,
 * which the soldered battery prevents, so holding it through a software or
 * watchdog reset does nothing. It also stays in flash mode when the first word
 * of the firmware is blank, after any reset: so erase the first 4 KB block and
 * reset. This is WCH's own method ("CH573 CH582 用户程序跳转进BOOT").
 *
 * This erases the start of the firmware: the badge stays in flash mode (a
 * ~10 s window, longer once a flasher has talked to it) until it's reflashed.
 * Runs from RAM, as does the flash library, since the code it would run from
 * flash is being erased; interrupts are off for the same reason. */
__HIGH_CODE
void enter_bootloader(void)
{
	asm volatile("csrci mstatus, 0x8"); // interrupts off: handlers call into flash
	leds_releaseall(); // still intact: block 0 holds only startup and RAM code copies

	while (FLASH_ROM_ERASE(0, EEPROM_BLOCK_SIZE))
		;
	FLASH_ROM_SW_RESET();

	R8_SAFE_ACCESS_SIG = SAFE_ACCESS_SIG1;
	R8_SAFE_ACCESS_SIG = SAFE_ACCESS_SIG2;
	SAFEOPERATE;
	R16_INT32K_TUNE = 0xFFFF; // as WCH's example does
	R8_RST_WDOG_CTRL |= RB_SOFTWARE_RESET;
	R8_SAFE_ACCESS_SIG = 0;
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
