/* Changed for Calnix's firmware, see CHANGELOG.md */
#include "utils.h"

#include "../../legacyctrl.h"
#ifdef BLE_UNPACK
#include "../../unpack.h"
#endif

static const uint16_t ServiceUUID = 0xFEE0;
static const gattAttrType_t service = {2, (uint8_t *)&ServiceUUID};

static const uint16_t RxCharUUID = 0xFEE1;
static uint8 RxCharProps = GATT_PROP_WRITE;
static uint8 RxCharVal[16];

#ifdef BLE_UNPACK
/* Compressed uploads, see unpack.h */
static const uint16_t PackedCharUUID = 0xFEE2;
static uint8 PackedCharProps = GATT_PROP_WRITE | GATT_PROP_READ;
static uint8 PackedCharVal[1]; // not used, but it needs an address
#endif

static gattAttribute_t attr_table[] = {
	ATTR_DECLAR(primaryServiceUUID, 2, GATT_PERMIT_READ, &service),

	CHAR_DECLAR(&RxCharProps),
	CHAR_VAL_DECLAR(&RxCharUUID, 2, GATT_PERMIT_WRITE, RxCharVal),
#ifdef BLE_UNPACK

	CHAR_DECLAR(&PackedCharProps),
	CHAR_VAL_DECLAR(&PackedCharUUID, 2, GATT_PERMIT_READ | GATT_PERMIT_WRITE, PackedCharVal),
#endif
};

static bStatus_t write_handler(uint16 connHandle, gattAttribute_t *pAttr,
				uint8 *pValue, uint16 len, uint16 offset, uint8 method)
{
	if(gattPermitAuthorWrite(pAttr->permissions)) {
		return ATT_ERR_INSUFFICIENT_AUTHOR;
	}

	uint16_t uuid = BUILD_UINT16(pAttr->type.uuid[0], pAttr->type.uuid[1]);
	if(uuid == RxCharUUID) {
		if (legacy_ble_rx(pValue, len)) {
			return ATT_ERR_UNLIKELY;
		}
		return SUCCESS;
	}
#ifdef BLE_UNPACK
	if (uuid == PackedCharUUID) {
		if (offset)
			return ATT_ERR_ATTR_NOT_LONG;
		if (legacy_locked())
			return ATT_ERR_INSUFFICIENT_AUTHOR;
		int r = unpack_rx(pValue, len);
		return r == UNPACK_TAKEN ? SUCCESS
			: r == UNPACK_FULL ? ATT_ERR_INSUFFICIENT_RESOURCES : ATT_ERR_UNLIKELY;
	}
#endif
	return ATT_ERR_ATTR_NOT_FOUND;
}

#ifdef BLE_UNPACK
static bStatus_t read_handler(uint16 connHandle, gattAttribute_t *pAttr,
				uint8 *pValue, uint16 *pLen, uint16 offset, uint16 maxLen, uint8 method)
{
	uint8_t status[UNPACK_STATUS_LEN];
	uint16_t uuid = BUILD_UINT16(pAttr->type.uuid[0], pAttr->type.uuid[1]);
	if (uuid != PackedCharUUID)
		return ATT_ERR_ATTR_NOT_FOUND;
	if (offset || maxLen < sizeof(status))
		return ATT_ERR_ATTR_NOT_LONG;
	unpack_status(status, ATT_GetMTU(connHandle) - 3, legacy_locked());
	tmos_memcpy(pValue, status, sizeof(status));
	*pLen = sizeof(status);
	return SUCCESS;
}
#else
#define read_handler NULL
#endif

static gattServiceCBs_t service_handlers = {
	read_handler,
	write_handler,
	NULL
};

int legacy_registerService()
{
	uint8 status = SUCCESS;

	status = GATTServApp_RegisterService(attr_table,
				GATT_NUM_ATTRS(attr_table),
				GATT_MAX_ENCRYPT_KEY_SIZE,
				&service_handlers);
	return (status);
}