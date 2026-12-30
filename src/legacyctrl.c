/* Changed for Calnix's firmware, see CHANGELOG.md */
#include "data.h"
#include "power.h"
#include "leddrv.h"
#include "debug.h"
#include "legacyctrl.h"
#include "CH58x_common.h"
#include "usb/usb.h"
#ifdef BLE_UNPACK
#include "config.h"
/* No log over USB: it waits up to 10 ms for every packet, and takes space */
#define snprintf(...) 0
#define cdc_tx_poll(buf, len, wait) ((void)(buf), (void)(len))
#endif

static uint16_t auth_code = 0;
static uint8_t  authorized = 0;

void legacy_set_auth_code(uint16_t code)
{
	auth_code  = code;
	authorized = 0;
}

void legacy_reset_auth()
{
	authorized = 0;
}

#ifdef BLE_UNPACK
/* Whether a PIN has to come first */
int legacy_locked(void)
{
	return badge_cfg.ble_security && !authorized;
}
#endif

int legacy_ble_rx(uint8_t *val, uint16_t len)
{
	_TRACE();
	static uint16_t c;
	static int receiving;

	if (len != LEGACY_TRANSFER_WIDTH) {
		char buf[32];
		int blen = snprintf(buf, sizeof(buf), "BLE: width mismatch %d\n", len);
		cdc_tx_poll((uint8_t *)buf, blen, 10);
		return -1;
	}

#ifdef BLE_UNPACK
	if (legacy_locked()) {
#else
	if (!authorized) {
#endif
		if (!memcmp(val, "wang", 4)) {
			char buf[32];
			int blen = snprintf(buf, sizeof(buf), "BLE: rejected - not authed\n");
			cdc_tx_poll((uint8_t *)buf, blen, 10);
			return -4;
		}

		if (len >= 4
			&& val[0] >= '0' && val[0] <= '9'
			&& val[1] >= '0' && val[1] <= '9'
			&& val[2] >= '0' && val[2] <= '9'
			&& val[3] >= '0' && val[3] <= '9')
		{
			uint16_t attempt = (val[0] - '0') * 1000
			                 + (val[1] - '0') * 100
			                 + (val[2] - '0') * 10
			                 + (val[3] - '0');

			if (attempt == auth_code) {
				authorized = 1;
				char buf[32];
				int blen = snprintf(buf, sizeof(buf), "BLE: auth OK\n");
				cdc_tx_poll((uint8_t *)buf, blen, 10);
				return 0;
			} else {
				char buf[48];
				int blen = snprintf(buf, sizeof(buf), "BLE: wrong code got=%04d exp=%04d\n", attempt, auth_code);
				cdc_tx_poll((uint8_t *)buf, blen, 10);
				return -5;
			}
		}

		char buf[32];
		int blen = snprintf(buf, sizeof(buf), "BLE: invalid code attempt\n");
		cdc_tx_poll((uint8_t *)buf, blen, 10);
		return -5;
	}

	// Authorized path — log transfer progress over CDC
	{
		char buf[48];
		int blen = snprintf(buf, sizeof(buf), "BLE: rx packet c=%d len=%d\n", c, len);
		cdc_tx_poll((uint8_t *)buf, blen, 10);
	}

	if (!memcmp(val, "wang", 5)) {
		c = 0;
		receiving = 1;
		handle_before_rx();
		data_upload_start();
	} else if (!receiving) {
		char buf[32];
		int blen = snprintf(buf, sizeof(buf), "BLE: not a header\n");
		cdc_tx_poll((uint8_t *)buf, blen, 10);
		return -2;
	}
	c++;

	handle_rx();
	int r = data_upload_feed(val, len);
	if (r == 0)
		return 0;
	receiving = 0;

	char buf[32];
	int blen = snprintf(buf, sizeof(buf), r > 0 ? "BLE: transfer complete\n"
				: "BLE: upload failed %d\n", r);
	cdc_tx_poll((uint8_t *)buf, blen, 10);
	if (r > 0) {
		data_legacy_t *d = data_upload_header();
		RTC_InitTime(2000 + ((d->timestamp[0] - 208 + 256) % 256), d->timestamp[1], d->timestamp[2], d->timestamp[3], d->timestamp[4], d->timestamp[5]);
	}
	handle_after_rx();
	return r > 0 ? 0 : r;
}

/* Called for each USB packet. An upload is streamed into flash as it arrives,
 * see data_upload_feed(). A new header starts over, so an upload cut short
 * doesn't swallow the next one. */
int legacy_usb_rx(uint8_t *buf, uint16_t len)
{
	static int receiving;

	PRINT("dump first 8 bytes: %02x %02x %02x %02x %02x %02x %02x %02x\n",
				buf[0], buf[1], buf[2], buf[3],
				buf[4], buf[5], buf[6], buf[7]);

	if (len >= 5 && !memcmp(buf, "wang", 5)) {
		receiving = 1;
		handle_before_rx();
		data_upload_start();
	} else if (!receiving) {
		return -1;
	}

	handle_rx();
	int r = data_upload_feed(buf, len);
	if (r == 0)
		return 0;
	receiving = 0;
	handle_after_rx(); // also on failure, to show the messages again
	return r > 0 ? 0 : r;
}

void legacy_bypass_auth()
{
    authorized = 1;   // skip auth entirely if KEY4 is pressed
}