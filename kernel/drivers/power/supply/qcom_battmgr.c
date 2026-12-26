// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2019-2020, The Linux Foundation. All rights reserved.
 * Copyright (c) 2022, Linaro Ltd
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */
#include <linux/auxiliary_bus.h>
#include <linux/ctype.h>
#include <linux/hex.h>
#include <linux/unaligned.h>
#include <linux/workqueue.h>
#include <linux/device.h>
#include <linux/devm-helpers.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/nvmem-consumer.h>
#include <linux/of.h>
#include <linux/of_device.h>
#include <linux/pm_wakeup.h>
#include <linux/power_supply.h>
#include <linux/thermal.h>
#include <linux/property.h>
#include <linux/soc/qcom/pdr.h>
#include <linux/soc/qcom/pmic_glink.h>
#include <linux/math.h>
#include <linux/units.h>

#define BATTMGR_CHEMISTRY_LEN	4
#define BATTMGR_STRING_LEN	128

enum qcom_battmgr_variant {
	QCOM_BATTMGR_SC8280XP,
	QCOM_BATTMGR_SM8350,
	QCOM_BATTMGR_SM8550,
	QCOM_BATTMGR_X1E80100,
};

#define BATTMGR_BAT_STATUS		0x1

#define BATTMGR_REQUEST_NOTIFICATION	0x4

#define BATTMGR_NOTIFICATION		0x7
#define NOTIF_BAT_PROPERTY		0x30
#define NOTIF_USB_PROPERTY		0x32
#define NOTIF_WLS_PROPERTY		0x34
#define NOTIF_BAT_STATUS		0x80
#define NOTIF_BAT_INFO			0x81
#define NOTIF_BAT_CHARGING_STATE	0x83

#define BATTMGR_BAT_INFO		0x9

#define BATTMGR_BAT_DISCHARGE_TIME	0xc

#define BATTMGR_BAT_CHARGE_TIME		0xd

#define BATTMGR_BAT_PROPERTY_GET	0x30
#define BATTMGR_BAT_PROPERTY_SET	0x31
#define BATT_STATUS			0
#define BATT_HEALTH			1
#define BATT_PRESENT			2
#define BATT_CHG_TYPE			3
#define BATT_CAPACITY			4
#define BATT_SOH			5
#define BATT_VOLT_OCV			6
#define BATT_VOLT_NOW			7
#define BATT_VOLT_MAX			8
#define BATT_CURR_NOW			9
#define BATT_CHG_CTRL_LIM		10
#define BATT_CHG_CTRL_LIM_MAX		11
#define BATT_TEMP			12
#define BATT_TECHNOLOGY			13
#define BATT_CHG_COUNTER		14
#define BATT_CYCLE_COUNT		15
#define BATT_CHG_FULL_DESIGN		16
#define BATT_CHG_FULL			17
#define BATT_MODEL_NAME			18
#define BATT_TTF_AVG			19
#define BATT_TTE_AVG			20
#define BATT_RESISTANCE			21
#define BATT_POWER_NOW			22
#define BATT_POWER_AVG			23
#define BATT_CHG_CTRL_EN		24
#define BATT_CHG_CTRL_START_THR		25
#define BATT_CHG_CTRL_END_THR		26

#define BATTMGR_USB_PROPERTY_GET	0x32
#define BATTMGR_USB_PROPERTY_SET	0x33
#define USB_ONLINE			0
#define USB_VOLT_NOW			1
#define USB_VOLT_MAX			2
#define USB_CURR_NOW			3
#define USB_CURR_MAX			4
#define USB_INPUT_CURR_LIMIT		5
#define USB_TYPE			6
#define USB_ADAP_TYPE			7
#define USB_MOISTURE_DET_EN		8
#define USB_MOISTURE_DET_STS		9

#define BATTMGR_WLS_PROPERTY_GET	0x34
#define BATTMGR_WLS_PROPERTY_SET	0x35
#define WLS_ONLINE			0
#define WLS_VOLT_NOW			1
#define WLS_VOLT_MAX			2
#define WLS_CURR_NOW			3
#define WLS_CURR_MAX			4
#define WLS_TYPE			5
#define WLS_BOOST_EN			6

#define BATTMGR_CHG_CTRL_LIMIT_EN	0x48
#define CHARGE_CTRL_START_THR_MIN	50
#define CHARGE_CTRL_START_THR_MAX	95
#define CHARGE_CTRL_END_THR_MIN		55
#define CHARGE_CTRL_END_THR_MAX		100
#define CHARGE_CTRL_DELTA_SOC		5

struct qcom_battmgr_enable_request {
	struct pmic_glink_hdr hdr;
	__le32 battery_id;
	__le32 power_state;
	__le32 low_capacity;
	__le32 high_capacity;
};

struct qcom_battmgr_property_request {
	struct pmic_glink_hdr hdr;
	__le32 battery;
	__le32 property;
	__le32 value;
};

struct qcom_battmgr_update_request {
	struct pmic_glink_hdr hdr;
	__le32 battery_id;
};

struct qcom_battmgr_charge_time_request {
	struct pmic_glink_hdr hdr;
	__le32 battery_id;
	__le32 percent;
	__le32 reserved;
};

struct qcom_battmgr_discharge_time_request {
	struct pmic_glink_hdr hdr;
	__le32 battery_id;
	__le32 rate; /* 0 for current rate */
	__le32 reserved;
};

struct qcom_battmgr_charge_ctrl_request {
	struct pmic_glink_hdr hdr;
	__le32 enable;
	__le32 target_soc;
	__le32 delta_soc;
};

struct qcom_battmgr_message {
	struct pmic_glink_hdr hdr;
	union {
		struct {
			__le32 property;
			__le32 value;
			__le32 result;
		} intval;
		struct {
			__le32 property;
			char model[BATTMGR_STRING_LEN];
		} strval;
		struct {
			/*
			 * 0: mWh
			 * 1: mAh
			 */
			__le32 power_unit;
			__le32 design_capacity;
			__le32 last_full_capacity;
			/*
			 * 0 nonrechargable
			 * 1 rechargable
			 */
			__le32 battery_tech;
			__le32 design_voltage; /* mV */
			__le32 capacity_low;
			__le32 capacity_warning;
			__le32 cycle_count;
			/* thousandth of percent */
			__le32 accuracy;
			__le32 max_sample_time_ms;
			__le32 min_sample_time_ms;
			__le32 max_average_interval_ms;
			__le32 min_average_interval_ms;
			/* granularity between low and warning */
			__le32 capacity_granularity1;
			/* granularity between warning and full */
			__le32 capacity_granularity2;
			/*
			 * 0: no
			 * 1: cold
			 * 2: hot
			 */
			__le32 swappable;
			__le32 capabilities;
			char model_number[BATTMGR_STRING_LEN];
			char serial_number[BATTMGR_STRING_LEN];
			char battery_type[BATTMGR_STRING_LEN];
			char oem_info[BATTMGR_STRING_LEN];
			char battery_chemistry[BATTMGR_CHEMISTRY_LEN];
			char uid[BATTMGR_STRING_LEN];
			__le32 critical_bias;
			u8 day;
			u8 month;
			__le16 year;
			__le32 battery_id;
		} info;
		struct {
			/*
			 * BIT(0) discharging
			 * BIT(1) charging
			 * BIT(2) critical low
			 */
			__le32 battery_state;
			/* mWh or mAh, based on info->power_unit */
			__le32 capacity;
			__le32 rate;
			/* mv */
			__le32 battery_voltage;
			/*
			 * BIT(0) power online
			 * BIT(1) discharging
			 * BIT(2) charging
			 * BIT(3) battery critical
			 */
			__le32 power_state;
			/*
			 * 1: AC
			 * 2: USB
			 * 3: Wireless
			 */
			__le32 charging_source;
			__le32 temperature;
		} status;
		__le32 time;
		__le32 notification;
	};
};

#define BATTMGR_CHARGING_SOURCE_AC	1
#define BATTMGR_CHARGING_SOURCE_USB	2
#define BATTMGR_CHARGING_SOURCE_WIRELESS 3

enum qcom_battmgr_unit {
	QCOM_BATTMGR_UNIT_mWh = 0,
	QCOM_BATTMGR_UNIT_mAh = 1
};

struct qcom_battmgr_info {
	bool valid;

	bool present;
	unsigned int charge_type;
	unsigned int design_capacity;
	unsigned int last_full_capacity;
	unsigned int voltage_max_design;
	unsigned int voltage_max;
	unsigned int capacity_low;
	unsigned int capacity_warning;
	unsigned int cycle_count;
	unsigned int charge_count;
	bool charge_ctrl_enable;
	unsigned int charge_ctrl_start;
	unsigned int charge_ctrl_end;
	char model_number[BATTMGR_STRING_LEN];
	char serial_number[BATTMGR_STRING_LEN];
	char oem_info[BATTMGR_STRING_LEN];
	unsigned char technology;
	unsigned char day;
	unsigned char month;
	unsigned short year;
};

struct qcom_battmgr_status {
	unsigned int status;
	unsigned int health;
	unsigned int capacity;
	unsigned int percent;
	int current_now;
	int power_now;
	unsigned int voltage_now;
	unsigned int voltage_ocv;
	int temperature;
	unsigned int resistance;
	unsigned int soh_percent;

	unsigned int discharge_time;
	unsigned int charge_time;
};

struct qcom_battmgr_ac {
	bool online;
};

struct qcom_battmgr_usb {
	bool online;
	unsigned int voltage_now;
	unsigned int voltage_max;
	unsigned int current_now;
	unsigned int current_max;
	unsigned int current_limit;
	unsigned int usb_type;
};

struct qcom_battmgr_wireless {
	bool online;
	unsigned int voltage_now;
	unsigned int voltage_max;
	unsigned int current_now;
	unsigned int current_max;
};

struct qcom_battmgr {
	struct device *dev;
	struct pmic_glink_client *client;

	enum qcom_battmgr_variant variant;

	/*
	 * Xiaomi battery firmware has an extra BATT_CONSTANT_CURRENT at id 12,
	 * so battery property ids from BATT_TEMP up are one higher.
	 */
	bool xiaomi_bat_ids;

	struct power_supply *ac_psy;
	struct power_supply *bat_psy;
	struct power_supply *usb_psy;
	struct power_supply *wls_psy;

	enum qcom_battmgr_unit unit;

	int error;
	struct completion ack;
	/* Xiaomi extension, see qcom_battmgr_xm_transfer() */
	struct completion xm_ack;
	bool xm_active;
	u32 xm_opcode;
	u32 xm_prop;
	u32 xm_value;
	int xm_error;
	u8 xm_digest[32];
	u32 xm_ss[4];
	bool xm_slave_fg;
	bool xm_class_registered;
	struct work_struct xm_uevent_work;
	/* fast charge supervisor, protected by xm_fc_lock (taken before @lock) */
	struct mutex xm_fc_lock;
	struct delayed_work xm_fc_work;
	bool xm_fc_active;
	bool xm_fc_tripped;
	unsigned long xm_fc_start;
	unsigned long xm_fc_watch_until;
	char xm_fc_reason[64];
	bool xm_fc_verified;	/* userspace vouches for the plugged adapter */
	bool xm_fc_resumable;	/* the trip may end by itself, once cool */
	bool xm_fc_insusp;	/* we set input_suspend=1 */
	bool xm_fc_unsent;	/* the firmware did not take the stop yet: send it again */
	struct mutex xm_cool_lock;	/* xm_thermal_level, taken before @lock */
	unsigned long xm_thermal_level;

	bool service_up;
	struct power_supply_desc xm_bat_desc;

	struct qcom_battmgr_info info;
	struct qcom_battmgr_status status;
	struct qcom_battmgr_ac ac;
	struct qcom_battmgr_usb usb;
	struct qcom_battmgr_wireless wireless;

	struct work_struct enable_work;

	/*
	 * @lock is used to prevent concurrent power supply requests to the
	 * firmware, as it then stops responding.
	 */
	struct mutex lock;

	/* Set under @lock once @client is about to be released */
	bool client_gone;
};

/*
 * Xiaomi charger extension for redwood (SM7325): the /sys/class/qcom-battery
 * files that batterysecret uses, and a supervisor for the 67 W fast charge.
 *
 * Wire format, as spoken by the charger firmware on the ADSP:
 *
 *  - XM GET 0x50 / XM SET 0x51, owner 32778, type 1 (REQ_RESP)
 *  - scalar request 24 bytes: hdr, battery_id(0), property, value
 *  - scalar reply 24 bytes: hdr, property, value, result
 *  - battery digest frame 52 bytes: hdr, property(1), digest[32], slave_fg, pad
 *  - session-seed / authentication frame 32 bytes: hdr, property, u32 data[4]
 *
 * Writes (opcode 0x51 and the raw battery constant current, 0x31) are refused
 * unless a module parameter allows them. Fast charge (pd_verifed=1) also needs
 * xm_fastchg_enable=1 and is supervised: it ends on battery or connector
 * temperature, VBUS, IBUS, input power or session time.
 */
#define BATTMGR_XM_PROPERTY_GET		0x50
#define BATTMGR_XM_PROPERTY_SET		0x51
#define NOTIF_XM_PROPERTY		0x50

/* XM property ids */
#define XM_RESISTANCE_ID		0
#define XM_VERIFY_DIGEST		1
#define XM_CONNECTOR_TEMP		2
#define XM_AUTHENTIC			3
#define XM_CHIP_OK			4
#define XM_SOC_DECIMAL			5
#define XM_SOC_DECIMAL_RATE		6
#define XM_INPUT_SUSPEND		45
#define XM_REAL_TYPE			46
#define XM_VERIFY_PROCESS		47
#define XM_VDM_CHARGER_VERSION		48
#define XM_VDM_CHARGER_VOLTAGE		49
#define XM_VDM_CHARGER_TEMP		50
#define XM_VDM_SESSION_SEED		51
#define XM_VDM_AUTHENTICATION		52
#define XM_VDM_VERIFIED			53
#define XM_VDM_REMOVE_COMPENSATION	54
#define XM_VDM_REVERSE_AUTHEN		55
#define XM_CURRENT_STATE		56
#define XM_ADAPTER_ID			57
#define XM_ADAPTER_SVID			58
#define XM_PD_VERIFIED			59
#define XM_PDO2				60
#define XM_UVDM_STATE			61
#define XM_FASTCHG_MODE			63
#define XM_APDO_MAX			64

/* raw (unshifted) Xiaomi battery property: BATT_CONSTANT_CURRENT, value in uA */
#define BATT_RAW_CONSTANT_CURRENT	12

#define XM_FG1_RM			80	/* uAh */
#define XM_FG1_FCC			81	/* uAh */

#define XM_DIGEST_LEN			32
#define XM_SS_WORDS			4

enum xm_uvdm_state {
	XM_UVDM_DISCONNECT,
	XM_UVDM_CHARGER_VERSION,
	XM_UVDM_CHARGER_VOLTAGE,
	XM_UVDM_CHARGER_TEMP,
	XM_UVDM_SESSION_SEED,
	XM_UVDM_AUTHENTICATION,
	XM_UVDM_VERIFIED,
	XM_UVDM_REMOVE_COMPENSATION,
	XM_UVDM_REVERSE_AUTHEN,
	XM_UVDM_CONNECT,
};

struct xm_digest_msg {
	struct pmic_glink_hdr hdr;
	__le32 property;
	u8 digest[XM_DIGEST_LEN];
	u8 slave_fg;
	u8 reserved[3];
} __packed;

struct xm_ss_auth_msg {
	struct pmic_glink_hdr hdr;
	__le32 property;
	__le32 data[XM_SS_WORDS];
} __packed;

static_assert(sizeof(struct qcom_battmgr_property_request) == 0x18);
static_assert(sizeof(struct xm_digest_msg) == 0x34);
static_assert(sizeof(struct xm_ss_auth_msg) == 0x20);

struct xm_result {
	u32 value;
	u8 digest[XM_DIGEST_LEN];
	u32 ss[XM_SS_WORDS];
};

/* ---- module parameters (all charge-changing paths default off) ---- */
static bool xm_sysfs_class = true;
module_param(xm_sysfs_class, bool, 0444);
MODULE_PARM_DESC(xm_sysfs_class, "Create /sys/class/qcom-battery; writes need the parameters below");

static bool xm_auth_enable;
module_param(xm_auth_enable, bool, 0644);
MODULE_PARM_DESC(xm_auth_enable, "Allow batterysecret writes: verify_digest, authentic, verify_process, request_vdm_cmd, pd_verifed=0 (default 0)");

static bool xm_fastchg_enable;
module_param(xm_fastchg_enable, bool, 0644);
MODULE_PARM_DESC(xm_fastchg_enable, "Allow pd_verifed=1 / VDM VERIFIED=1, i.e. let the ADSP start Xiaomi fast charge (default 0)");

static bool xm_usb_uevent;
module_param(xm_usb_uevent, bool, 0644);
MODULE_PARM_DESC(xm_usb_uevent, "On USB notifications emit a change uevent with POWER_SUPPLY_NAME=usb for batterysecret (default 0)");

static bool xm_legacy_battery_name;
module_param(xm_legacy_battery_name, bool, 0444);
MODULE_PARM_DESC(xm_legacy_battery_name, "Register the Xiaomi system battery under the Android vendor name battery");

static bool xm_legacy_usb_name;
module_param(xm_legacy_usb_name, bool, 0444);
MODULE_PARM_DESC(xm_legacy_usb_name, "Register the USB supply as \"usb\" (stock name, batterysecret reads usb/online) (default 0)");

/*
 * No fast charge on a freezing battery (lithium plating). Not a parameter on
 * purpose. Fast charge ends below XM_TBAT_MIN_DC and may start again from
 * XM_TBAT_START_DC (both 0.1 C).
 */
#define XM_TBAT_MIN_DC		0
#define XM_TBAT_START_DC	20

static int xm_tbat_max_dc = 420;
module_param(xm_tbat_max_dc, int, 0644);
MODULE_PARM_DESC(xm_tbat_max_dc, "Battery temperature (0.1 C) that revokes fast charge (default 420, max 450)");

static int xm_tbat_suspend_dc = 450;
module_param(xm_tbat_suspend_dc, int, 0644);
MODULE_PARM_DESC(xm_tbat_suspend_dc, "Battery temperature (0.1 C) that also sets input_suspend=1 (default 450, max 480)");

static int xm_tconn_max_dc = 500;
module_param(xm_tconn_max_dc, int, 0644);
MODULE_PARM_DESC(xm_tconn_max_dc, "Connector temperature (XM prop 2, assumed 0.1 C) that revokes fast charge; 0 = ignore (default 500, max 700)");

static int xm_vbus_max_mv = 12000;
module_param(xm_vbus_max_mv, int, 0644);
MODULE_PARM_DESC(xm_vbus_max_mv, "VBUS limit in mV while fast charging (default 12000, max 12500)");

static int xm_ibus_max_ma = 6200;
module_param(xm_ibus_max_ma, int, 0644);
MODULE_PARM_DESC(xm_ibus_max_ma, "IBUS limit in mA while fast charging (default 6200, max 6500)");

static int xm_pin_max_mw = 69000;
module_param(xm_pin_max_mw, int, 0644);
MODULE_PARM_DESC(xm_pin_max_mw, "Input power limit in mW while fast charging (default 69000, max 70000)");

static int xm_pin_fallback_mw = 27000;
module_param(xm_pin_fallback_mw, int, 0644);
MODULE_PARM_DESC(xm_pin_fallback_mw, "After a revoke, input power (mW) still above this after 6 s sets input_suspend=1 (default 27000)");

static int xm_fastchg_max_s = 600;
module_param(xm_fastchg_max_s, int, 0644);
MODULE_PARM_DESC(xm_fastchg_max_s, "Fast charge session limit in s, then revoke (default 600, 0 = 3600 max)");

static int xm_fcc_cap_ua;
module_param(xm_fcc_cap_ua, int, 0644);
MODULE_PARM_DESC(xm_fcc_cap_ua, "If >0, write battery constant current (raw prop 12, uA) before pd_verifed=1 (500000..12000000, default 0 = no write)");

static int xm_poll_ms = 2000;
module_param(xm_poll_ms, int, 0644);
MODULE_PARM_DESC(xm_poll_ms, "Fast charge monitor period in ms (500..5000, default 2000)");

/* single battmgr instance owns /sys/class/qcom-battery */
static struct qcom_battmgr *xm_bm;

/* ---- GLINK transport ---- */

static int qcom_battmgr_xm_transfer(struct qcom_battmgr *battmgr, void *req,
				    size_t len, u32 property,
				    struct xm_result *out)
{
	struct pmic_glink_hdr *hdr = req;
	int ret;

	mutex_lock(&battmgr->lock);
	if (battmgr->client_gone) {
		ret = -ENODEV;
		goto unlock;
	}
	if (!READ_ONCE(battmgr->service_up)) {
		ret = -ENOTCONN;
		goto unlock;
	}

	reinit_completion(&battmgr->xm_ack);
	battmgr->xm_error = -EPROTO;
	battmgr->xm_opcode = le32_to_cpu(hdr->opcode);
	battmgr->xm_prop = property;
	/* publish opcode/property before the callback may look at them */
	smp_store_release(&battmgr->xm_active, true);

	ret = pmic_glink_send(battmgr->client, req, len);
	if (ret >= 0) {
		if (!wait_for_completion_timeout(&battmgr->xm_ack, HZ))
			ret = -ETIMEDOUT;
		else
			ret = battmgr->xm_error;
	}
	WRITE_ONCE(battmgr->xm_active, false);

	if (!ret && out) {
		out->value = battmgr->xm_value;
		memcpy(out->digest, battmgr->xm_digest, sizeof(out->digest));
		memcpy(out->ss, battmgr->xm_ss, sizeof(out->ss));
	}
unlock:
	mutex_unlock(&battmgr->lock);
	return ret;
}

static int qcom_battmgr_xm_scalar(struct qcom_battmgr *battmgr, u32 opcode,
				  u32 property, u32 value, u32 *out)
{
	struct qcom_battmgr_property_request req = {
		.hdr.owner = cpu_to_le32(PMIC_GLINK_OWNER_BATTMGR),
		.hdr.type = cpu_to_le32(PMIC_GLINK_REQ_RESP),
		.hdr.opcode = cpu_to_le32(opcode),
		.battery = cpu_to_le32(0),
		.property = cpu_to_le32(property),
		.value = cpu_to_le32(value),
	};
	struct xm_result res;
	int ret;

	ret = qcom_battmgr_xm_transfer(battmgr, &req, sizeof(req), property, &res);
	if (!ret && out)
		*out = res.value;
	return ret;
}

static int xm_get(struct qcom_battmgr *battmgr, u32 property, u32 *val)
{
	return qcom_battmgr_xm_scalar(battmgr, BATTMGR_XM_PROPERTY_GET, property, 0, val);
}

/* Every XM SET goes through here so it is logged. Callers check the gates. */
static int xm_set(struct qcom_battmgr *battmgr, u32 property, u32 val)
{
	int ret = qcom_battmgr_xm_scalar(battmgr, BATTMGR_XM_PROPERTY_SET, property, val, NULL);

	dev_info(battmgr->dev, "xm: SET prop %u = %u -> %d\n", property, val, ret);
	return ret;
}

/*
 * Consume replies that belong to a pending Xiaomi request. Returns true if the
 * message was handled here (all 0x50/0x51 traffic, and the matching raw battery
 * reply), false if the normal sm8350 path should see it.
 */
static bool qcom_battmgr_xm_callback(struct qcom_battmgr *battmgr,
				     const void *data, size_t len)
{
	const struct pmic_glink_hdr *hdr = data;
	const __le32 *p = (const __le32 *)(hdr + 1);
	u32 opcode = le32_to_cpu(hdr->opcode);
	bool xm_op = opcode == BATTMGR_XM_PROPERTY_GET ||
		     opcode == BATTMGR_XM_PROPERTY_SET;
	int i;

	if (!smp_load_acquire(&battmgr->xm_active) ||
	    opcode != battmgr->xm_opcode ||
	    len < sizeof(*hdr) + sizeof(__le32) ||
	    le32_to_cpu(p[0]) != battmgr->xm_prop) {
		if (xm_op)
			/*
			 * Unsolicited 0x50 frames: 0x28 = ADSP DFX/mievent report,
			 * 0x40 = 48-byte string reply.
			 */
			dev_dbg_ratelimited(battmgr->dev,
					    "xm: dropped opcode %#x len %zu\n",
					    opcode, len);
		return xm_op;
	}

	switch (len) {
	case sizeof(struct qcom_battmgr_property_request):	/* 0x18 scalar */
		battmgr->xm_value = le32_to_cpu(p[1]);
		battmgr->xm_error = p[2] ? -EIO : 0;
		break;
	case sizeof(struct xm_digest_msg):			/* 0x34 digest */
		memcpy(battmgr->xm_digest, &p[1], XM_DIGEST_LEN);
		battmgr->xm_error = 0;
		break;
	case sizeof(struct xm_ss_auth_msg):			/* 0x20 auth */
		for (i = 0; i < XM_SS_WORDS; i++)
			battmgr->xm_ss[i] = le32_to_cpu(p[1 + i]);
		battmgr->xm_error = 0;
		break;
	default:
		dev_warn_ratelimited(battmgr->dev,
				     "xm: unexpected reply len %zu for opcode %#x prop %u\n",
				     len, opcode, battmgr->xm_prop);
		battmgr->xm_error = -EPROTO;
		break;
	}
	complete(&battmgr->xm_ack);
	return true;
}

/* ---- gates ---- */

static int xm_need_auth(struct qcom_battmgr *battmgr, const char *node)
{
	if (READ_ONCE(xm_auth_enable))
		return 0;
	dev_info_ratelimited(battmgr->dev,
			     "xm: write to %s refused (xm_auth_enable=0)\n", node);
	return -EPERM;
}

/* ---- fast charge supervision ---- */

static int xm_psy_int(struct power_supply *psy, enum power_supply_property prop,
		      int *out)
{
	union power_supply_propval val = {};
	int ret;

	if (!psy)
		return -ENODEV;
	ret = power_supply_get_property(psy, prop, &val);
	if (!ret)
		*out = val.intval;
	return ret;
}

struct xm_sample {
	int online;
	int tbat_dc;
	int tconn_dc;	/* -1 = not read */
	int vbus_mv;
	int ibus_ma;
	int pin_mw;
};

static int xm_take_sample(struct qcom_battmgr *battmgr, struct xm_sample *s)
{
	u32 tconn;
	int uv, ua, ret;

	memset(s, 0, sizeof(*s));
	s->tconn_dc = -1;

	ret = xm_psy_int(battmgr->usb_psy, POWER_SUPPLY_PROP_ONLINE, &s->online);
	if (ret)
		return ret;
	ret = xm_psy_int(battmgr->bat_psy, POWER_SUPPLY_PROP_TEMP, &s->tbat_dc);
	if (ret)
		return ret;
	ret = xm_psy_int(battmgr->usb_psy, POWER_SUPPLY_PROP_VOLTAGE_NOW, &uv);
	if (ret)
		return ret;
	ret = xm_psy_int(battmgr->usb_psy, POWER_SUPPLY_PROP_CURRENT_NOW, &ua);
	if (ret)
		return ret;
	s->vbus_mv = uv / 1000;
	s->ibus_ma = abs(ua) / 1000;
	s->pin_mw = (int)div_s64((s64)s->vbus_mv * s->ibus_ma, 1000);

	if (!xm_get(battmgr, XM_CONNECTOR_TEMP, &tconn) && tconn <= 1500)
		s->tconn_dc = tconn;
	return 0;
}

static int xm_lim(int v, int def, int max)
{
	if (v <= 0)
		return def;
	return min(v, max);
}

/* pd_verifed=0 and input_suspend=1. Called with xm_fc_lock held. */
static void xm_fc_stop_input(struct qcom_battmgr *battmgr)
{
	int pd = xm_set(battmgr, XM_PD_VERIFIED, 0);
	int input = xm_set(battmgr, XM_INPUT_SUSPEND, 1);

	battmgr->xm_fc_insusp = true;
	battmgr->xm_fc_unsent = pd || input;
	battmgr->xm_fc_watch_until = 0;
}

/* called with xm_fc_lock held */
static void xm_fc_revoke(struct qcom_battmgr *battmgr, const char *why,
			 bool suspend)
{
	int ret;

	strscpy(battmgr->xm_fc_reason, why, sizeof(battmgr->xm_fc_reason));
	battmgr->xm_fc_tripped = true;
	battmgr->xm_fc_resumable = false;
	ret = xm_set(battmgr, XM_PD_VERIFIED, 0);
	dev_warn(battmgr->dev, "xm-fc: revoked (%s), pd_verifed=0 rc=%d\n", why, ret);
	if (ret || suspend) {
		xm_fc_stop_input(battmgr);
	} else {
		/* keep sampling: if the ADSP does not drop the power, suspend input */
		battmgr->xm_fc_watch_until = jiffies + 6 * HZ;
	}
	battmgr->xm_fc_active = false;
}

static int xm_fc_start(struct qcom_battmgr *battmgr, bool commit_pd);

/* Undo our own input_suspend=1. Called with xm_fc_lock held. */
static int xm_fc_release_input(struct qcom_battmgr *battmgr)
{
	int ret;

	if (!battmgr->xm_fc_insusp)
		return 0;
	if (battmgr->xm_fc_unsent)
		return -EAGAIN;
	ret = xm_set(battmgr, XM_INPUT_SUSPEND, 0);
	dev_info(battmgr->dev, "xm-fc: input_suspend=0 rc=%d\n", ret);
	if (!ret)
		battmgr->xm_fc_insusp = false;
	return ret;
}

/*
 * Called with xm_fc_lock held while tripped and not active. An unplug ends the
 * trip: the next adapter is a new session. A temperature or telemetry trip also
 * ends by itself, 3 C below its limit: the input comes back, and fast charge too
 * while the same adapter stays plugged in.
 */
static void xm_fc_trip_check(struct qcom_battmgr *battmgr, const struct xm_sample *s,
			     int tbat_max, int tconn_max)
{
	bool cool = s->tbat_dc <= tbat_max - 30 &&
		    (!tconn_max || s->tconn_dc <= tconn_max - 30);

	if (!s->online) {
		/*
		 * A suspended input can itself read as offline: do not hand the charger
		 * back while hot. Keep the trip until the release worked, the next poll
		 * retries.
		 */
		if (battmgr->xm_fc_insusp && !cool)
			return;
		if (xm_fc_release_input(battmgr))
			return;
		battmgr->xm_fc_tripped = false;
		battmgr->xm_fc_verified = false;
		battmgr->xm_fc_resumable = false;
		strscpy(battmgr->xm_fc_reason, "usb offline", sizeof(battmgr->xm_fc_reason));
		dev_info(battmgr->dev, "xm-fc: unplugged, trip cleared\n");
		return;
	}
	if (!battmgr->xm_fc_resumable || battmgr->xm_fc_watch_until || !cool)
		return;
	/* normal charging goes on whether or not fast charge may start again */
	if (xm_fc_release_input(battmgr))
		return;
	/* the adapter was withdrawn or swapped meanwhile: it has to be verified first */
	if (!battmgr->xm_fc_verified || !READ_ONCE(xm_fastchg_enable) ||
	    s->tbat_dc < XM_TBAT_START_DC)
		return;
	dev_info(battmgr->dev, "xm-fc: back in range (tbat=%d tconn=%d), resuming\n",
		 s->tbat_dc, s->tconn_dc);
	battmgr->xm_fc_tripped = false;
	if (xm_fc_start(battmgr, true))
		battmgr->xm_fc_tripped = true;	/* reason kept, retry on the next poll */
}

/*
 * The monitor and its time limit stand still while the system is suspended: stay
 * awake as long as fast charge runs or a pause has to be ended. Called with
 * xm_fc_lock held after a change of the state.
 */
static void xm_fc_update_wake(struct qcom_battmgr *battmgr)
{
	bool resume = battmgr->xm_fc_tripped && battmgr->xm_fc_resumable &&
		      (battmgr->xm_fc_insusp ||
		       (battmgr->xm_fc_verified && READ_ONCE(xm_fastchg_enable)));

	if (battmgr->xm_fc_active || battmgr->xm_fc_watch_until ||
	    battmgr->xm_fc_unsent || resume)
		pm_stay_awake(battmgr->dev);
	else
		pm_relax(battmgr->dev);
}

static void xm_fc_worker(struct work_struct *work)
{
	struct qcom_battmgr *battmgr = container_of(to_delayed_work(work),
						    struct qcom_battmgr,
						    xm_fc_work);
	int tbat_max = xm_lim(READ_ONCE(xm_tbat_max_dc), 420, 450);
	int tbat_susp = xm_lim(READ_ONCE(xm_tbat_suspend_dc), 450, 480);
	int tconn_max = READ_ONCE(xm_tconn_max_dc);
	int vbus_max = xm_lim(READ_ONCE(xm_vbus_max_mv), 12000, 12500);
	int ibus_max = xm_lim(READ_ONCE(xm_ibus_max_ma), 6200, 6500);
	int pin_max = xm_lim(READ_ONCE(xm_pin_max_mw), 69000, 70000);
	int max_s = xm_lim(READ_ONCE(xm_fastchg_max_s), 3600, 3600);
	int poll = clamp(READ_ONCE(xm_poll_ms), 500, 5000);
	struct xm_sample s;
	char why[64];
	int ret;

	tconn_max = tconn_max > 0 ? min(tconn_max, 700) : 0;

	mutex_lock(&battmgr->xm_fc_lock);

	if (!battmgr->xm_fc_active && !battmgr->xm_fc_watch_until &&
	    !battmgr->xm_fc_tripped)
		goto out;

	ret = xm_take_sample(battmgr, &s);

	if (!battmgr->xm_fc_active) {
		if (battmgr->xm_fc_unsent)
			xm_fc_stop_input(battmgr);
		/* post-revoke watch */
		if (!ret && s.online && s.pin_mw > READ_ONCE(xm_pin_fallback_mw) &&
		    battmgr->xm_fc_watch_until &&
		    time_after(jiffies, battmgr->xm_fc_watch_until)) {
			dev_warn(battmgr->dev, "xm-fc: %d mW still flowing after revoke\n",
				 s.pin_mw);
			xm_fc_stop_input(battmgr);
			battmgr->xm_fc_resumable = false;
		} else if (ret || !s.online || s.pin_mw <= READ_ONCE(xm_pin_fallback_mw)) {
			battmgr->xm_fc_watch_until = 0;
		}
		if (!ret && battmgr->xm_fc_tripped)
			xm_fc_trip_check(battmgr, &s, tbat_max, tconn_max);
		if (battmgr->xm_fc_watch_until || battmgr->xm_fc_tripped)
			schedule_delayed_work(&battmgr->xm_fc_work, msecs_to_jiffies(poll));
		goto out;
	}

	if (ret) {
		snprintf(why, sizeof(why), "telemetry read failed %d", ret);
		xm_fc_revoke(battmgr, why, false);
		battmgr->xm_fc_resumable = true;
	} else if (!s.online) {
		/* unplug: the ADSP drops the contract itself; clear our state */
		xm_set(battmgr, XM_PD_VERIFIED, 0);
		battmgr->xm_fc_active = false;
		battmgr->xm_fc_verified = false;
		strscpy(battmgr->xm_fc_reason, "usb offline", sizeof(battmgr->xm_fc_reason));
		dev_info(battmgr->dev, "xm-fc: usb offline, session ended\n");
		goto out;
	} else if (!READ_ONCE(xm_fastchg_enable)) {
		xm_fc_revoke(battmgr, "xm_fastchg_enable cleared", false);
		battmgr->xm_fc_resumable = true;
	} else if (s.tbat_dc >= tbat_susp) {
		snprintf(why, sizeof(why), "tbat %d >= %d", s.tbat_dc, tbat_susp);
		xm_fc_revoke(battmgr, why, true);
		/* back on once cooled down, or a phone left plugged in would run empty */
		battmgr->xm_fc_resumable = true;
	} else if (s.tbat_dc >= tbat_max) {
		snprintf(why, sizeof(why), "tbat %d >= %d", s.tbat_dc, tbat_max);
		xm_fc_revoke(battmgr, why, false);
		battmgr->xm_fc_resumable = true;
	} else if (s.tbat_dc < XM_TBAT_MIN_DC) {
		snprintf(why, sizeof(why), "tbat %d < %d", s.tbat_dc, XM_TBAT_MIN_DC);
		xm_fc_revoke(battmgr, why, false);
		battmgr->xm_fc_resumable = true;
	} else if (tconn_max && s.tconn_dc >= tconn_max) {
		snprintf(why, sizeof(why), "tconn %d >= %d", s.tconn_dc, tconn_max);
		xm_fc_revoke(battmgr, why, false);
		battmgr->xm_fc_resumable = true;
	} else if (s.vbus_mv > vbus_max) {
		snprintf(why, sizeof(why), "vbus %d > %d mV", s.vbus_mv, vbus_max);
		xm_fc_revoke(battmgr, why, false);
	} else if (s.ibus_ma > ibus_max) {
		snprintf(why, sizeof(why), "ibus %d > %d mA", s.ibus_ma, ibus_max);
		xm_fc_revoke(battmgr, why, false);
	} else if (s.pin_mw > pin_max) {
		snprintf(why, sizeof(why), "pin %d > %d mW", s.pin_mw, pin_max);
		xm_fc_revoke(battmgr, why, false);
	} else if (time_after(jiffies, battmgr->xm_fc_start + max_s * HZ)) {
		xm_fc_revoke(battmgr, "session time limit", false);
	}

	/* a trip with the input suspended has to be polled too, or nothing ends it */
	if (battmgr->xm_fc_active || battmgr->xm_fc_watch_until || battmgr->xm_fc_tripped)
		schedule_delayed_work(&battmgr->xm_fc_work, msecs_to_jiffies(poll));
out:
	xm_fc_update_wake(battmgr);
	mutex_unlock(&battmgr->xm_fc_lock);
}

/*
 * Called with xm_fc_lock held: preconditions, optional FCC cap, then
 * pd_verifed=1 if @commit_pd, and start the monitor.  Also used before the
 * VDM VERIFIED=1 command (commit_pd=false), in case the ADSP raises power on
 * that message alone.
 */
static int xm_fc_start(struct qcom_battmgr *battmgr, bool commit_pd)
{
	int tbat_max = xm_lim(READ_ONCE(xm_tbat_max_dc), 420, 450);
	int tconn_max = READ_ONCE(xm_tconn_max_dc);
	int fcc = READ_ONCE(xm_fcc_cap_ua);
	struct xm_sample s;
	int ret;

	if (!READ_ONCE(xm_fastchg_enable)) {
		dev_info(battmgr->dev,
			 "xm-fc: adapter verified by userspace, fast charge disabled (xm_fastchg_enable=0)\n");
		return -EPERM;
	}
	if (battmgr->xm_fc_tripped) {
		dev_warn(battmgr->dev,
			 "xm-fc: refused, tripped earlier (%s); write xm_fastchg_rearm=1 to rearm\n",
			 battmgr->xm_fc_reason);
		return -EPERM;
	}
	if (battmgr->xm_fc_active) {
		if (!commit_pd)
			return 0;
		ret = xm_set(battmgr, XM_PD_VERIFIED, 1);
		return ret;
	}

	ret = xm_take_sample(battmgr, &s);
	if (ret)
		return ret;
	if (!s.online)
		return -ENODEV;
	/* 2 C margin below the revoke point */
	if (s.tbat_dc >= tbat_max - 20) {
		dev_warn(battmgr->dev, "xm-fc: refused, tbat %d too close to %d\n",
			 s.tbat_dc, tbat_max);
		return -EBUSY;
	}
	if (s.tbat_dc < XM_TBAT_START_DC) {
		dev_warn(battmgr->dev, "xm-fc: refused, battery too cold (tbat %d)\n",
			 s.tbat_dc);
		return -EBUSY;
	}
	if (tconn_max > 0 && s.tconn_dc >= min(tconn_max, 700) - 20) {
		dev_warn(battmgr->dev, "xm-fc: refused, tconn %d\n", s.tconn_dc);
		return -EBUSY;
	}

	if (fcc > 0) {
		fcc = clamp(fcc, 500000, 12000000);
		ret = qcom_battmgr_xm_scalar(battmgr, BATTMGR_BAT_PROPERTY_SET,
					     BATT_RAW_CONSTANT_CURRENT, fcc, NULL);
		dev_info(battmgr->dev, "xm-fc: battery constant current cap %d uA rc=%d\n",
			 fcc, ret);
		if (ret)
			return ret;
	}

	if (commit_pd) {
		ret = xm_set(battmgr, XM_PD_VERIFIED, 1);
		if (ret == -ETIMEDOUT) {
			/* it may have started all the same: stop it, and try again from the worker */
			xm_fc_revoke(battmgr, "no answer to pd_verifed=1", false);
			battmgr->xm_fc_resumable = true;
			schedule_delayed_work(&battmgr->xm_fc_work, msecs_to_jiffies(500));
		}
		if (ret)
			return ret;
	}

	battmgr->xm_fc_active = true;
	battmgr->xm_fc_watch_until = 0;
	battmgr->xm_fc_start = jiffies;
	strscpy(battmgr->xm_fc_reason, "active", sizeof(battmgr->xm_fc_reason));
	dev_warn(battmgr->dev,
		 "xm-fc: supervisor started (%s), tbat=%d tconn=%d vbus=%dmV ibus=%dmA\n",
		 commit_pd ? "pd_verifed=1" : "VDM VERIFIED",
		 s.tbat_dc, s.tconn_dc, s.vbus_mv, s.ibus_ma);
	schedule_delayed_work(&battmgr->xm_fc_work, msecs_to_jiffies(500));
	return 0;
}

static int xm_rearm_set(const char *val, const struct kernel_param *kp)
{
	struct qcom_battmgr *battmgr = READ_ONCE(xm_bm);
	int ret = param_set_bool(val, kp);

	/* writing xm_fastchg_rearm (any value) clears an earlier trip */
	if (!ret && battmgr) {
		mutex_lock(&battmgr->xm_fc_lock);
		/* only the trip check releases a suspended input: leave that trip to it */
		if (!battmgr->xm_fc_insusp)
			battmgr->xm_fc_tripped = false;
		xm_fc_update_wake(battmgr);
		mutex_unlock(&battmgr->xm_fc_lock);
		if (!xm_fastchg_enable)
			mod_delayed_work(system_wq, &battmgr->xm_fc_work, 0);
	}
	return ret;
}

static const struct kernel_param_ops xm_rearm_ops = {
	.set = xm_rearm_set,
	.get = param_get_bool,
};
module_param_cb(xm_fastchg_rearm, &xm_rearm_ops, &xm_fastchg_enable, 0644);
MODULE_PARM_DESC(xm_fastchg_rearm, "Same variable as xm_fastchg_enable; writing it also clears a monitor trip");

/* ---- /sys/class/qcom-battery ---- */

static struct qcom_battmgr *xm_dev(void)
{
	return READ_ONCE(xm_bm);
}

#define XM_SCALAR_RO(_name, _prop, _fmt)					\
static ssize_t _name##_show(const struct class *c,				\
			    const struct class_attribute *a, char *buf)		\
{										\
	struct qcom_battmgr *battmgr = xm_dev();				\
	u32 v;									\
	int ret;								\
										\
	if (!battmgr)								\
		return -ENODEV;							\
	ret = xm_get(battmgr, _prop, &v);					\
	return ret ? ret : sysfs_emit(buf, _fmt, v);				\
}										\
static CLASS_ATTR_RO(_name)

/* formats as in the vendor driver: batterysecret parses them */
XM_SCALAR_RO(resistance_id, XM_RESISTANCE_ID, "%u\n");
XM_SCALAR_RO(chip_ok, XM_CHIP_OK, "%u\n");
XM_SCALAR_RO(soc_decimal, XM_SOC_DECIMAL, "%u\n");
XM_SCALAR_RO(soc_decimal_rate, XM_SOC_DECIMAL_RATE, "%u\n");
XM_SCALAR_RO(connector_temp, XM_CONNECTOR_TEMP, "%u\n");
XM_SCALAR_RO(adapter_id, XM_ADAPTER_ID, "%08x");
XM_SCALAR_RO(adapter_svid, XM_ADAPTER_SVID, "%04x");
XM_SCALAR_RO(pdo2, XM_PDO2, "%08x\n");
XM_SCALAR_RO(fastchg_mode, XM_FASTCHG_MODE, "%u\n");
XM_SCALAR_RO(apdo_max, XM_APDO_MAX, "%u\n");

static const char * const xm_usb_type_text[] = {
	"Unknown", "USB", "USB_DCP", "USB_CDP", "USB_ACA", "USB_C",
	"USB_PD", "PD_DRP", "PD_PPS", "BrickID", "USB_HVDCP",
	"USB_HVDCP3", "USB_HVDCP3P5", "USB_FLOAT"
};

static ssize_t real_type_show(const struct class *c,
			      const struct class_attribute *a, char *buf)
{
	struct qcom_battmgr *battmgr = xm_dev();
	u32 v;
	int ret;

	if (!battmgr)
		return -ENODEV;
	ret = xm_get(battmgr, XM_REAL_TYPE, &v);
	if (ret)
		return ret;
	if (v >= ARRAY_SIZE(xm_usb_type_text))
		v = 0;
	return sysfs_emit(buf, "%s\n", xm_usb_type_text[v]);
}
static CLASS_ATTR_RO(real_type);

static ssize_t current_state_show(const struct class *c,
				  const struct class_attribute *a, char *buf)
{
	struct qcom_battmgr *battmgr = xm_dev();
	const char *s;
	u32 v;
	int ret;

	if (!battmgr)
		return -ENODEV;
	ret = xm_get(battmgr, XM_CURRENT_STATE, &v);
	if (ret)
		return ret;
	switch (v) {
	case 5:
		s = "SRC_Ready";
		break;
	case 25:
		s = "SNK_Startup";
		break;
	case 31:
		s = "SNK_Ready";
		break;
	default:
		s = "UNKNOWN";
		break;
	}
	return sysfs_emit(buf, "%s", s);
}
static CLASS_ATTR_RO(current_state);

static ssize_t power_max_show(const struct class *c,
			      const struct class_attribute *a, char *buf)
{
	struct qcom_battmgr *battmgr = xm_dev();
	int online = 0;
	u32 v = 0;
	int ret;

	if (!battmgr)
		return -ENODEV;
	if (!xm_psy_int(battmgr->usb_psy, POWER_SUPPLY_PROP_ONLINE, &online) && online) {
		ret = xm_get(battmgr, XM_APDO_MAX, &v);
		if (ret)
			return ret;
	}
	return sysfs_emit(buf, "%u", v);
}
static CLASS_ATTR_RO(power_max);

/* RW scalar whose store is an auth-path write (xm_auth_enable) */
#define XM_AUTH_RW_BOOL(_name, _prop)						\
static ssize_t _name##_show(const struct class *c,				\
			    const struct class_attribute *a, char *buf)		\
{										\
	struct qcom_battmgr *battmgr = xm_dev();				\
	u32 v;									\
	int ret;								\
										\
	if (!battmgr)								\
		return -ENODEV;							\
	ret = xm_get(battmgr, _prop, &v);					\
	return ret ? ret : sysfs_emit(buf, "%u\n", v);				\
}										\
static ssize_t _name##_store(const struct class *c,				\
			     const struct class_attribute *a,			\
			     const char *buf, size_t count)			\
{										\
	struct qcom_battmgr *battmgr = xm_dev();				\
	bool val;								\
	int ret;								\
										\
	if (!battmgr)								\
		return -ENODEV;							\
	if (kstrtobool(buf, &val))						\
		return -EINVAL;							\
	ret = xm_need_auth(battmgr, #_name);					\
	if (!ret)								\
		ret = xm_set(battmgr, _prop, val);				\
	return ret ? ret : count;						\
}										\
static CLASS_ATTR_RW(_name)

XM_AUTH_RW_BOOL(authentic, XM_AUTHENTIC);
XM_AUTH_RW_BOOL(verify_process, XM_VERIFY_PROCESS);

static ssize_t pd_verifed_show(const struct class *c,
			       const struct class_attribute *a, char *buf)
{
	struct qcom_battmgr *battmgr = xm_dev();
	u32 v;
	int ret;

	if (!battmgr)
		return -ENODEV;
	ret = xm_get(battmgr, XM_PD_VERIFIED, &v);
	return ret ? ret : sysfs_emit(buf, "%u\n", v);
}

static ssize_t pd_verifed_store(const struct class *c,
				const struct class_attribute *a,
				const char *buf, size_t count)
{
	struct qcom_battmgr *battmgr = xm_dev();
	bool val;
	int ret;

	if (!battmgr)
		return -ENODEV;
	if (kstrtobool(buf, &val))
		return -EINVAL;
	dev_info(battmgr->dev, "xm: userspace pd_verifed=%d (batterysecret auth result)\n", val);
	ret = xm_need_auth(battmgr, "pd_verifed");
	if (ret)
		return ret;

	mutex_lock(&battmgr->xm_fc_lock);
	if (!val) {
		ret = xm_set(battmgr, XM_PD_VERIFIED, 0);
		/* not taken: keep watching */
		if (!ret)
			battmgr->xm_fc_active = false;
		battmgr->xm_fc_verified = false;
	} else {
		battmgr->xm_fc_verified = true;
		ret = xm_fc_start(battmgr, true);
	}
	xm_fc_update_wake(battmgr);
	mutex_unlock(&battmgr->xm_fc_lock);
	return ret ? ret : count;
}
static CLASS_ATTR_RW(pd_verifed);

static ssize_t input_suspend_show(const struct class *c,
				  const struct class_attribute *a, char *buf)
{
	struct qcom_battmgr *battmgr = xm_dev();
	u32 v;
	int ret;

	if (!battmgr)
		return -ENODEV;
	ret = xm_get(battmgr, XM_INPUT_SUSPEND, &v);
	return ret ? ret : sysfs_emit(buf, "%u\n", v);
}

/* 1 (stop charging) is always allowed; 0 (resume) needs a write gate */
static ssize_t input_suspend_store(const struct class *c,
				   const struct class_attribute *a,
				   const char *buf, size_t count)
{
	struct qcom_battmgr *battmgr = xm_dev();
	bool val;
	int ret;

	if (!battmgr)
		return -ENODEV;
	if (kstrtobool(buf, &val))
		return -EINVAL;
	if (!val && !READ_ONCE(xm_auth_enable) && !READ_ONCE(xm_fastchg_enable)) {
		dev_info_ratelimited(battmgr->dev,
				     "xm: input_suspend=0 refused (write gates off)\n");
		return -EPERM;
	}
	ret = xm_set(battmgr, XM_INPUT_SUSPEND, val);
	return ret ? ret : count;
}
static CLASS_ATTR_RW(input_suspend);

/* local flag only, sent inside the next digest frame */
static ssize_t verify_slave_flag_show(const struct class *c,
				      const struct class_attribute *a, char *buf)
{
	struct qcom_battmgr *battmgr = xm_dev();

	if (!battmgr)
		return -ENODEV;
	return sysfs_emit(buf, "%u\n", READ_ONCE(battmgr->xm_slave_fg));
}

static ssize_t verify_slave_flag_store(const struct class *c,
				       const struct class_attribute *a,
				       const char *buf, size_t count)
{
	struct qcom_battmgr *battmgr = xm_dev();
	bool val;

	if (!battmgr)
		return -ENODEV;
	if (kstrtobool(buf, &val))
		return -EINVAL;
	WRITE_ONCE(battmgr->xm_slave_fg, val);
	return count;
}
static CLASS_ATTR_RW(verify_slave_flag);

/* hex string -> bytes, upper or lower case */
static int xm_parse_hex(const char *s, size_t slen, u8 *out, size_t outlen)
{
	size_t n = 0;

	while (slen >= 2 && n < outlen && isxdigit(s[0]) && isxdigit(s[1])) {
		out[n++] = (hex_to_bin(s[0]) << 4) | hex_to_bin(s[1]);
		s += 2;
		slen -= 2;
	}
	return n;
}

static ssize_t verify_digest_show(const struct class *c,
				  const struct class_attribute *a, char *buf)
{
	struct qcom_battmgr *battmgr = xm_dev();
	struct xm_digest_msg req = {
		.hdr.owner = cpu_to_le32(PMIC_GLINK_OWNER_BATTMGR),
		.hdr.type = cpu_to_le32(PMIC_GLINK_REQ_RESP),
		.hdr.opcode = cpu_to_le32(BATTMGR_XM_PROPERTY_GET),
		.property = cpu_to_le32(XM_VERIFY_DIGEST),
	};
	struct xm_result res;
	int ret;

	if (!battmgr)
		return -ENODEV;
	req.slave_fg = READ_ONCE(battmgr->xm_slave_fg);
	ret = qcom_battmgr_xm_transfer(battmgr, &req, sizeof(req),
				       XM_VERIFY_DIGEST, &res);
	if (ret)
		return ret;
	/* 64 hex chars, no newline: batterysecret expects exactly that */
	return sysfs_emit(buf, "%*phN", XM_DIGEST_LEN, res.digest);
}

static ssize_t verify_digest_store(const struct class *c,
				   const struct class_attribute *a,
				   const char *buf, size_t count)
{
	struct qcom_battmgr *battmgr = xm_dev();
	struct xm_digest_msg req = {
		.hdr.owner = cpu_to_le32(PMIC_GLINK_OWNER_BATTMGR),
		.hdr.type = cpu_to_le32(PMIC_GLINK_REQ_RESP),
		.hdr.opcode = cpu_to_le32(BATTMGR_XM_PROPERTY_SET),
		.property = cpu_to_le32(XM_VERIFY_DIGEST),
	};
	int ret;

	if (!battmgr)
		return -ENODEV;
	ret = xm_need_auth(battmgr, "verify_digest");
	if (ret)
		return ret;
	req.slave_fg = READ_ONCE(battmgr->xm_slave_fg);
	xm_parse_hex(buf, strnlen(buf, count), req.digest, XM_DIGEST_LEN);
	ret = qcom_battmgr_xm_transfer(battmgr, &req, sizeof(req),
				       XM_VERIFY_DIGEST, NULL);
	dev_info(battmgr->dev, "xm: verify_digest challenge sent (slave=%u) rc=%d\n",
		 req.slave_fg, ret);
	return ret ? ret : count;
}
static CLASS_ATTR_RW(verify_digest);

/*
 * Write "<cmd>,<hex>"; cmd 1..3 -> scalar SET 48..50 (value 0), 4/5/8 -> 32-byte
 * frame SET 51/52/55 with each 32-bit word taken big-endian, 6/7 -> scalar SET
 * 53/54 with the first word little-endian ("6,01000000" == 1).
 */
static ssize_t request_vdm_cmd_store(const struct class *c,
				     const struct class_attribute *a,
				     const char *buf, size_t count)
{
	struct qcom_battmgr *battmgr = xm_dev();
	struct xm_ss_auth_msg ss = {
		.hdr.owner = cpu_to_le32(PMIC_GLINK_OWNER_BATTMGR),
		.hdr.type = cpu_to_le32(PMIC_GLINK_REQ_RESP),
		.hdr.opcode = cpu_to_le32(BATTMGR_XM_PROPERTY_SET),
	};
	u8 data[32] = {};
	const char *comma;
	u32 prop, val = 0;
	int cmd, i, ret;

	if (!battmgr)
		return -ENODEV;
	ret = xm_need_auth(battmgr, "request_vdm_cmd");
	if (ret)
		return ret;

	comma = strnchr(buf, count, ',');
	if (!comma || sscanf(buf, "%d,", &cmd) != 1)
		return -EINVAL;
	comma++;
	xm_parse_hex(comma, strnlen(comma, count - (comma - buf)), data, sizeof(data));

	switch (cmd) {
	case XM_UVDM_CHARGER_VERSION:
	case XM_UVDM_CHARGER_VOLTAGE:
	case XM_UVDM_CHARGER_TEMP:
		prop = XM_VDM_CHARGER_VERSION + cmd - XM_UVDM_CHARGER_VERSION;
		ret = xm_set(battmgr, prop, 0);
		break;
	case XM_UVDM_SESSION_SEED:
	case XM_UVDM_AUTHENTICATION:
	case XM_UVDM_REVERSE_AUTHEN:
		prop = cmd == XM_UVDM_SESSION_SEED ? XM_VDM_SESSION_SEED :
		       cmd == XM_UVDM_AUTHENTICATION ? XM_VDM_AUTHENTICATION :
		       XM_VDM_REVERSE_AUTHEN;
		ss.property = cpu_to_le32(prop);
		for (i = 0; i < XM_SS_WORDS; i++)
			ss.data[i] = cpu_to_le32(get_unaligned_be32(&data[4 * i]));
		ret = qcom_battmgr_xm_transfer(battmgr, &ss, sizeof(ss), prop, NULL);
		dev_info(battmgr->dev, "xm: VDM cmd %d (prop %u, 16 bytes) rc=%d\n",
			 cmd, prop, ret);
		break;
	case XM_UVDM_VERIFIED:
	case XM_UVDM_REMOVE_COMPENSATION:
		val = get_unaligned_le32(data);
		prop = cmd == XM_UVDM_VERIFIED ? XM_VDM_VERIFIED :
		       XM_VDM_REMOVE_COMPENSATION;
		if (cmd == XM_UVDM_VERIFIED && val) {
			if (!READ_ONCE(xm_fastchg_enable)) {
				dev_info(battmgr->dev,
					 "xm: VDM VERIFIED=%u to adapter refused (xm_fastchg_enable=0)\n",
					 val);
				return -EPERM;
			}
			mutex_lock(&battmgr->xm_fc_lock);
			battmgr->xm_fc_verified = true;
			ret = xm_fc_start(battmgr, false);
			if (!ret)
				ret = xm_set(battmgr, prop, val);
			xm_fc_update_wake(battmgr);
			mutex_unlock(&battmgr->xm_fc_lock);
			break;
		}
		ret = xm_set(battmgr, prop, val);
		break;
	default:
		return -EINVAL;
	}
	return ret ? ret : count;
}

static ssize_t request_vdm_cmd_show(const struct class *c,
				    const struct class_attribute *a, char *buf)
{
	struct qcom_battmgr *battmgr = xm_dev();
	struct xm_ss_auth_msg ss = {
		.hdr.owner = cpu_to_le32(PMIC_GLINK_OWNER_BATTMGR),
		.hdr.type = cpu_to_le32(PMIC_GLINK_REQ_RESP),
		.hdr.opcode = cpu_to_le32(BATTMGR_XM_PROPERTY_GET),
		.property = cpu_to_le32(XM_VDM_AUTHENTICATION),
	};
	struct xm_result res;
	u32 state, v;
	int ret;

	if (!battmgr)
		return -ENODEV;
	ret = xm_get(battmgr, XM_UVDM_STATE, &state);
	if (ret)
		return ret;

	switch (state) {
	case XM_UVDM_CHARGER_VERSION:
	case XM_UVDM_CHARGER_VOLTAGE:
	case XM_UVDM_CHARGER_TEMP:
		ret = xm_get(battmgr, XM_VDM_CHARGER_VERSION + state - 1, &v);
		return ret ? ret : sysfs_emit(buf, "%u,%u", state, v);
	case XM_UVDM_AUTHENTICATION:
		ret = qcom_battmgr_xm_transfer(battmgr, &ss, sizeof(ss),
					       XM_VDM_AUTHENTICATION, &res);
		if (ret)
			return ret;
		return sysfs_emit(buf, "%u,%08x%08x%08x%08x", state,
				  res.ss[0], res.ss[1], res.ss[2], res.ss[3]);
	case XM_UVDM_DISCONNECT:
	case XM_UVDM_SESSION_SEED:
	case XM_UVDM_VERIFIED:
	case XM_UVDM_REMOVE_COMPENSATION:
	case XM_UVDM_REVERSE_AUTHEN:
	case XM_UVDM_CONNECT:
		return sysfs_emit(buf, "%u,Null", state);
	default:
		return sysfs_emit(buf, "%u\n", state);
	}
}
static CLASS_ATTR_RW(request_vdm_cmd);

/* driver-side state of the fast charge supervisor */
static ssize_t redwood_fastchg_show(const struct class *c,
				    const struct class_attribute *a, char *buf)
{
	struct qcom_battmgr *battmgr = xm_dev();
	ssize_t n;

	if (!battmgr)
		return -ENODEV;
	mutex_lock(&battmgr->xm_fc_lock);
	n = sysfs_emit(buf, "auth_enable=%d fastchg_enable=%d active=%d tripped=%d reason=%s\n",
		       READ_ONCE(xm_auth_enable), READ_ONCE(xm_fastchg_enable),
		       battmgr->xm_fc_active, battmgr->xm_fc_tripped,
		       battmgr->xm_fc_reason[0] ? battmgr->xm_fc_reason : "none");
	mutex_unlock(&battmgr->xm_fc_lock);
	return n;
}
static CLASS_ATTR_RO(redwood_fastchg);

/* raw Xiaomi battery prop 12 (BATT_CONSTANT_CURRENT, uA): the ADSP FCC vote; read only */
static ssize_t redwood_constant_current_show(const struct class *c,
					     const struct class_attribute *a,
					     char *buf)
{
	struct qcom_battmgr *battmgr = xm_dev();
	u32 v;
	int ret;

	if (!battmgr)
		return -ENODEV;
	ret = qcom_battmgr_xm_scalar(battmgr, BATTMGR_BAT_PROPERTY_GET,
				     BATT_RAW_CONSTANT_CURRENT, 0, &v);
	return ret ? ret : sysfs_emit(buf, "%u\n", v);
}
static CLASS_ATTR_RO(redwood_constant_current);

static struct attribute *xm_class_attrs[] = {
	&class_attr_real_type.attr,
	&class_attr_current_state.attr,
	&class_attr_adapter_id.attr,
	&class_attr_adapter_svid.attr,
	&class_attr_pdo2.attr,
	&class_attr_pd_verifed.attr,
	&class_attr_verify_process.attr,
	&class_attr_request_vdm_cmd.attr,
	&class_attr_fastchg_mode.attr,
	&class_attr_apdo_max.attr,
	&class_attr_power_max.attr,
	&class_attr_authentic.attr,
	&class_attr_verify_digest.attr,
	&class_attr_verify_slave_flag.attr,
	&class_attr_resistance_id.attr,
	&class_attr_chip_ok.attr,
	&class_attr_connector_temp.attr,
	&class_attr_soc_decimal.attr,
	&class_attr_soc_decimal_rate.attr,
	&class_attr_input_suspend.attr,
	&class_attr_redwood_fastchg.attr,
	&class_attr_redwood_constant_current.attr,
	NULL,
};
ATTRIBUTE_GROUPS(xm_class);

static struct class xm_battery_class = {
	.name = "qcom-battery",
	.class_groups = xm_class_groups,
};

/* ---- read-only charging state on the auxiliary device ---- */

static ssize_t qcom_battmgr_xm_show(struct device *dev,
				    struct device_attribute *attr, char *buf)
{
	struct dev_ext_attribute *xm_attr =
		container_of(attr, struct dev_ext_attribute, attr);
	struct qcom_battmgr *battmgr = dev_get_drvdata(dev);
	u32 v;
	int ret;

	ret = xm_get(battmgr, (unsigned long)xm_attr->var, &v);
	return ret ? ret : sysfs_emit(buf, "%u\n", v);
}

static struct dev_ext_attribute xm_pd_verified_attr = {
	.attr = __ATTR(pd_verifed, 0444, qcom_battmgr_xm_show, NULL),
	.var = (void *)XM_PD_VERIFIED,
};
static struct dev_ext_attribute xm_fastchg_mode_attr = {
	.attr = __ATTR(fastchg_mode, 0444, qcom_battmgr_xm_show, NULL),
	.var = (void *)XM_FASTCHG_MODE,
};
static struct dev_ext_attribute xm_apdo_max_attr = {
	.attr = __ATTR(apdo_max, 0444, qcom_battmgr_xm_show, NULL),
	.var = (void *)XM_APDO_MAX,
};

static struct attribute *qcom_battmgr_xm_attrs[] = {
	&xm_pd_verified_attr.attr.attr,
	&xm_fastchg_mode_attr.attr.attr,
	&xm_apdo_max_attr.attr.attr,
	NULL,
};
static const struct attribute_group qcom_battmgr_xm_group = {
	.name = "xiaomi_charging",
	.attrs = qcom_battmgr_xm_attrs,
};

static void xm_uevent_worker(struct work_struct *work)
{
	struct qcom_battmgr *battmgr = container_of(work, struct qcom_battmgr,
						    xm_uevent_work);
	char name[] = "POWER_SUPPLY_NAME=usb";
	char *envp[] = { name, NULL };

	/* batterysecret battery_parse_uevent() only string-matches this line */
	kobject_uevent_env(&battmgr->dev->kobj, KOBJ_CHANGE, envp);
}

/*
 * Thermal cooling device of type "battery", which mi_thermald looks for. The
 * level index goes to the battery property BATT_CHG_CTRL_LIM and the firmware
 * maps it to a current. Throttling only: it never raises the charge current.
 */
#define XM_THERMAL_LEVELS	16
#define BATT_RAW_CHG_CTRL_LIM	10
static int xm_thermal_levels = XM_THERMAL_LEVELS;
module_param(xm_thermal_levels, int, 0444);
MODULE_PARM_DESC(xm_thermal_levels, "Levels of the \"battery\" cooling device (default 16 as on 5.4; 0 = no cooling device)");

static int xm_cool_get_max(struct thermal_cooling_device *cdev, unsigned long *state)
{
	*state = xm_thermal_levels;
	return 0;
}

static int xm_cool_get_cur(struct thermal_cooling_device *cdev, unsigned long *state)
{
	struct qcom_battmgr *battmgr = cdev->devdata;

	*state = battmgr->xm_thermal_level;
	return 0;
}

/* called with xm_cool_lock held */
static int xm_cool_send(struct qcom_battmgr *battmgr, unsigned long level)
{
	int ret = qcom_battmgr_xm_scalar(battmgr, BATTMGR_BAT_PROPERTY_SET,
					 BATT_RAW_CHG_CTRL_LIM, level, NULL);

	dev_info(battmgr->dev, "xm: thermal level %lu -> %d\n", level, ret);
	return ret;
}

static int xm_cool_set_cur(struct thermal_cooling_device *cdev, unsigned long state)
{
	struct qcom_battmgr *battmgr = cdev->devdata;
	int ret = 0;

	if (state >= xm_thermal_levels)
		return -EINVAL;

	mutex_lock(&battmgr->xm_cool_lock);
	if (state != battmgr->xm_thermal_level) {
		ret = xm_cool_send(battmgr, state);
		if (!ret)
			battmgr->xm_thermal_level = state;
	}
	mutex_unlock(&battmgr->xm_cool_lock);
	return ret;
}

/* The charger firmware (re)started without a limit: give it the current one. */
static void xm_cool_restore(struct qcom_battmgr *battmgr)
{
	mutex_lock(&battmgr->xm_cool_lock);
	if (battmgr->xm_thermal_level)
		xm_cool_send(battmgr, battmgr->xm_thermal_level);
	mutex_unlock(&battmgr->xm_cool_lock);
}

static const struct thermal_cooling_device_ops xm_cool_ops = {
	.get_max_state = xm_cool_get_max,
	.get_cur_state = xm_cool_get_cur,
	.set_cur_state = xm_cool_set_cur,
};

static void qcom_battmgr_xm_teardown(void *data)
{
	struct qcom_battmgr *battmgr = data;
	bool was_active;

	if (battmgr->xm_class_registered) {
		class_unregister(&xm_battery_class);
		battmgr->xm_class_registered = false;
	}
	WRITE_ONCE(xm_bm, NULL);
	/* disable, not cancel: a firmware notification could queue them again */
	disable_work_sync(&battmgr->xm_uevent_work);
	disable_delayed_work_sync(&battmgr->xm_fc_work);

	mutex_lock(&battmgr->xm_fc_lock);
	was_active = battmgr->xm_fc_active;
	battmgr->xm_fc_active = false;
	if (was_active)
		xm_set(battmgr, XM_PD_VERIFIED, 0);
	pm_relax(battmgr->dev);
	mutex_unlock(&battmgr->xm_fc_lock);
}

static int qcom_battmgr_xm_init(struct qcom_battmgr *battmgr)
{
	struct device *dev = battmgr->dev;
	int ret;

	dev_set_drvdata(dev, battmgr);
	ret = devm_device_init_wakeup(dev);
	if (ret)
		return ret;
	ret = devm_device_add_group(dev, &qcom_battmgr_xm_group);
	if (ret)
		dev_warn(dev, "failed to register Xiaomi charging status: %d\n", ret);

	if (xm_sysfs_class && !xm_bm) {
		WRITE_ONCE(xm_bm, battmgr);
		ret = class_register(&xm_battery_class);
		if (ret) {
			WRITE_ONCE(xm_bm, NULL);
			dev_warn(dev, "failed to register qcom-battery class: %d\n", ret);
		} else {
			battmgr->xm_class_registered = true;
		}
	}

	ret = devm_add_action_or_reset(dev, qcom_battmgr_xm_teardown, battmgr);
	if (ret)
		return ret;

	dev_info(dev, "xm: qcom-battery class %s, auth=%d fastchg=%d usb_uevent=%d\n",
		 battmgr->xm_class_registered ? "on" : "off",
		 xm_auth_enable, xm_fastchg_enable, xm_usb_uevent);
	return 0;
}

static int qcom_battmgr_request(struct qcom_battmgr *battmgr, void *data, size_t len)
{
	unsigned long left;
	int ret;

	lockdep_assert_held(&battmgr->lock);

	if (battmgr->client_gone)
		return -ENODEV;

	reinit_completion(&battmgr->ack);

	battmgr->error = 0;

	ret = pmic_glink_send(battmgr->client, data, len);
	if (ret < 0)
		return ret;

	left = wait_for_completion_timeout(&battmgr->ack, HZ);
	if (!left)
		return -ETIMEDOUT;

	return battmgr->error;
}

static int qcom_battmgr_request_property(struct qcom_battmgr *battmgr, int opcode,
					 int property, u32 value)
{
	if (battmgr->xiaomi_bat_ids && property >= BATT_TEMP &&
	    (opcode == BATTMGR_BAT_PROPERTY_GET || opcode == BATTMGR_BAT_PROPERTY_SET))
		property++;

	struct qcom_battmgr_property_request request = {
		.hdr.owner = cpu_to_le32(PMIC_GLINK_OWNER_BATTMGR),
		.hdr.type = cpu_to_le32(PMIC_GLINK_REQ_RESP),
		.hdr.opcode = cpu_to_le32(opcode),
		.battery = cpu_to_le32(0),
		.property = cpu_to_le32(property),
		.value = cpu_to_le32(value),
	};

	return qcom_battmgr_request(battmgr, &request, sizeof(request));
}

static int qcom_battmgr_update_status(struct qcom_battmgr *battmgr)
{
	struct qcom_battmgr_update_request request = {
		.hdr.owner = cpu_to_le32(PMIC_GLINK_OWNER_BATTMGR),
		.hdr.type = cpu_to_le32(PMIC_GLINK_REQ_RESP),
		.hdr.opcode = cpu_to_le32(BATTMGR_BAT_STATUS),
		.battery_id = cpu_to_le32(0),
	};

	return qcom_battmgr_request(battmgr, &request, sizeof(request));
}

static int qcom_battmgr_update_info(struct qcom_battmgr *battmgr)
{
	struct qcom_battmgr_update_request request = {
		.hdr.owner = cpu_to_le32(PMIC_GLINK_OWNER_BATTMGR),
		.hdr.type = cpu_to_le32(PMIC_GLINK_REQ_RESP),
		.hdr.opcode = cpu_to_le32(BATTMGR_BAT_INFO),
		.battery_id = cpu_to_le32(0),
	};

	return qcom_battmgr_request(battmgr, &request, sizeof(request));
}

static int qcom_battmgr_update_charge_time(struct qcom_battmgr *battmgr)
{
	struct qcom_battmgr_charge_time_request request = {
		.hdr.owner = cpu_to_le32(PMIC_GLINK_OWNER_BATTMGR),
		.hdr.type = cpu_to_le32(PMIC_GLINK_REQ_RESP),
		.hdr.opcode = cpu_to_le32(BATTMGR_BAT_CHARGE_TIME),
		.battery_id = cpu_to_le32(0),
		.percent = cpu_to_le32(100),
	};

	return qcom_battmgr_request(battmgr, &request, sizeof(request));
}

static int qcom_battmgr_update_discharge_time(struct qcom_battmgr *battmgr)
{
	struct qcom_battmgr_discharge_time_request request = {
		.hdr.owner = cpu_to_le32(PMIC_GLINK_OWNER_BATTMGR),
		.hdr.type = cpu_to_le32(PMIC_GLINK_REQ_RESP),
		.hdr.opcode = cpu_to_le32(BATTMGR_BAT_DISCHARGE_TIME),
		.battery_id = cpu_to_le32(0),
		.rate = cpu_to_le32(0),
	};

	return qcom_battmgr_request(battmgr, &request, sizeof(request));
}

static const u8 sm8350_bat_prop_map[] = {
	[POWER_SUPPLY_PROP_STATUS] = BATT_STATUS,
	[POWER_SUPPLY_PROP_HEALTH] = BATT_HEALTH,
	[POWER_SUPPLY_PROP_PRESENT] = BATT_PRESENT,
	[POWER_SUPPLY_PROP_CHARGE_TYPE] = BATT_CHG_TYPE,
	[POWER_SUPPLY_PROP_CAPACITY] = BATT_CAPACITY,
	[POWER_SUPPLY_PROP_VOLTAGE_OCV] = BATT_VOLT_OCV,
	[POWER_SUPPLY_PROP_VOLTAGE_NOW] = BATT_VOLT_NOW,
	[POWER_SUPPLY_PROP_VOLTAGE_MAX] = BATT_VOLT_MAX,
	[POWER_SUPPLY_PROP_CURRENT_NOW] = BATT_CURR_NOW,
	[POWER_SUPPLY_PROP_TEMP] = BATT_TEMP,
	[POWER_SUPPLY_PROP_TECHNOLOGY] = BATT_TECHNOLOGY,
	[POWER_SUPPLY_PROP_CHARGE_COUNTER] =  BATT_CHG_COUNTER,
	[POWER_SUPPLY_PROP_CYCLE_COUNT] = BATT_CYCLE_COUNT,
	[POWER_SUPPLY_PROP_CHARGE_FULL_DESIGN] =  BATT_CHG_FULL_DESIGN,
	[POWER_SUPPLY_PROP_CHARGE_FULL] = BATT_CHG_FULL,
	[POWER_SUPPLY_PROP_MODEL_NAME] = BATT_MODEL_NAME,
	[POWER_SUPPLY_PROP_TIME_TO_FULL_AVG] = BATT_TTF_AVG,
	[POWER_SUPPLY_PROP_TIME_TO_EMPTY_AVG] = BATT_TTE_AVG,
	[POWER_SUPPLY_PROP_INTERNAL_RESISTANCE] = BATT_RESISTANCE,
	[POWER_SUPPLY_PROP_STATE_OF_HEALTH] = BATT_SOH,
	[POWER_SUPPLY_PROP_POWER_NOW] = BATT_POWER_NOW,
	[POWER_SUPPLY_PROP_CHARGE_CONTROL_START_THRESHOLD] = BATT_CHG_CTRL_START_THR,
	[POWER_SUPPLY_PROP_CHARGE_CONTROL_END_THRESHOLD] = BATT_CHG_CTRL_END_THR,
};

static int qcom_battmgr_bat_sm8350_update(struct qcom_battmgr *battmgr,
					  enum power_supply_property psp)
{
	unsigned int prop;
	int ret;

	if (psp >= ARRAY_SIZE(sm8350_bat_prop_map))
		return -EINVAL;

	prop = sm8350_bat_prop_map[psp];

	mutex_lock(&battmgr->lock);
	ret = qcom_battmgr_request_property(battmgr, BATTMGR_BAT_PROPERTY_GET, prop, 0);
	mutex_unlock(&battmgr->lock);

	return ret;
}

static int qcom_battmgr_bat_sc8280xp_update(struct qcom_battmgr *battmgr,
					    enum power_supply_property psp)
{
	int ret;

	mutex_lock(&battmgr->lock);

	if (!battmgr->info.valid) {
		ret = qcom_battmgr_update_info(battmgr);
		if (ret < 0)
			goto out_unlock;
		battmgr->info.valid = true;
	}

	ret = qcom_battmgr_update_status(battmgr);
	if (ret < 0)
		goto out_unlock;

	if (psp == POWER_SUPPLY_PROP_TIME_TO_FULL_AVG) {
		ret = qcom_battmgr_update_charge_time(battmgr);
		if (ret < 0) {
			ret = -ENODATA;
			goto out_unlock;
		}
	}

	if (psp == POWER_SUPPLY_PROP_TIME_TO_EMPTY_AVG) {
		ret = qcom_battmgr_update_discharge_time(battmgr);
		if (ret < 0) {
			ret = -ENODATA;
			goto out_unlock;
		}
	}

out_unlock:
	mutex_unlock(&battmgr->lock);
	return ret;
}

/*
 * On battery the charger firmware refreshes its percentage only every 5-10 min
 * and then moves it by 1 %, so under load it shows up to 24 % too much. Use the
 * fuel gauge's remaining / full charge, which is right at every refresh; 97 % of
 * full is the firmware's own 100 %. The firmware keeps the last word on empty
 * and full.
 */
static unsigned int xm_percent(unsigned int fw, u32 rm, u32 fcc)
{
	unsigned int soc;

	if (!fw || fw > 100 || fcc < 1000000 || fcc > 10000000 || rm > fcc + fcc / 10)
		return fw;

	soc = DIV_ROUND_CLOSEST(rm / 1000 * 100, fcc / 1000 * 97 / 100);
	return clamp(soc, 1U, fw == 100 ? 100U : 99U);
}

static int qcom_battmgr_bat_get_property(struct power_supply *psy,
					 enum power_supply_property psp,
					 union power_supply_propval *val)
{
	struct qcom_battmgr *battmgr = power_supply_get_drvdata(psy);
	enum qcom_battmgr_unit unit = battmgr->unit;
	int ret;

	if (!battmgr->service_up)
		return -EAGAIN;

	if (battmgr->variant == QCOM_BATTMGR_SC8280XP ||
	    battmgr->variant == QCOM_BATTMGR_X1E80100)
		ret = qcom_battmgr_bat_sc8280xp_update(battmgr, psp);
	else
		ret = qcom_battmgr_bat_sm8350_update(battmgr, psp);
	if (ret < 0)
		return ret;

	switch (psp) {
	case POWER_SUPPLY_PROP_STATUS:
		val->intval = battmgr->status.status;
		break;
	case POWER_SUPPLY_PROP_CHARGE_TYPE:
		val->intval = battmgr->info.charge_type;
		break;
	case POWER_SUPPLY_PROP_HEALTH:
		val->intval = battmgr->status.health;
		break;
	case POWER_SUPPLY_PROP_PRESENT:
		val->intval = battmgr->info.present;
		break;
	case POWER_SUPPLY_PROP_TECHNOLOGY:
		val->intval = battmgr->info.technology;
		break;
	case POWER_SUPPLY_PROP_CYCLE_COUNT:
		val->intval = battmgr->info.cycle_count;
		break;
	case POWER_SUPPLY_PROP_VOLTAGE_MAX_DESIGN:
		val->intval = battmgr->info.voltage_max_design;
		break;
	case POWER_SUPPLY_PROP_VOLTAGE_MAX:
		val->intval = battmgr->info.voltage_max;
		break;
	case POWER_SUPPLY_PROP_VOLTAGE_NOW:
		val->intval = battmgr->status.voltage_now;
		break;
	case POWER_SUPPLY_PROP_VOLTAGE_OCV:
		val->intval = battmgr->status.voltage_ocv;
		break;
	case POWER_SUPPLY_PROP_CURRENT_NOW:
		val->intval = battmgr->status.current_now;
		break;
	case POWER_SUPPLY_PROP_POWER_NOW:
		val->intval = battmgr->status.power_now;
		break;
	case POWER_SUPPLY_PROP_CHARGE_FULL_DESIGN:
		if (unit != QCOM_BATTMGR_UNIT_mAh)
			return -ENODATA;
		val->intval = battmgr->info.design_capacity;
		break;
	case POWER_SUPPLY_PROP_CHARGE_FULL:
		if (unit != QCOM_BATTMGR_UNIT_mAh)
			return -ENODATA;
		val->intval = battmgr->info.last_full_capacity;
		break;
	case POWER_SUPPLY_PROP_CHARGE_EMPTY:
		if (unit != QCOM_BATTMGR_UNIT_mAh)
			return -ENODATA;
		val->intval = battmgr->info.capacity_low;
		break;
	case POWER_SUPPLY_PROP_CHARGE_NOW:
		if (unit != QCOM_BATTMGR_UNIT_mAh)
			return -ENODATA;
		val->intval = battmgr->status.capacity;
		break;
	case POWER_SUPPLY_PROP_CHARGE_COUNTER:
		val->intval = battmgr->info.charge_count;
		break;
	case POWER_SUPPLY_PROP_ENERGY_FULL_DESIGN:
		if (unit != QCOM_BATTMGR_UNIT_mWh)
			return -ENODATA;
		val->intval = battmgr->info.design_capacity;
		break;
	case POWER_SUPPLY_PROP_ENERGY_FULL:
		if (unit != QCOM_BATTMGR_UNIT_mWh)
			return -ENODATA;
		val->intval = battmgr->info.last_full_capacity;
		break;
	case POWER_SUPPLY_PROP_ENERGY_EMPTY:
		if (unit != QCOM_BATTMGR_UNIT_mWh)
			return -ENODATA;
		val->intval = battmgr->info.capacity_low;
		break;
	case POWER_SUPPLY_PROP_ENERGY_NOW:
		if (unit != QCOM_BATTMGR_UNIT_mWh)
			return -ENODATA;
		val->intval = battmgr->status.capacity;
		break;
	case POWER_SUPPLY_PROP_CAPACITY:
		if (battmgr->status.percent == (unsigned int)-1)
			return -ENODATA;
		val->intval = battmgr->status.percent;
		if (battmgr->xiaomi_bat_ids && battmgr->variant == QCOM_BATTMGR_SM8350) {
			u32 rm, fcc;

			if (!xm_get(battmgr, XM_FG1_RM, &rm) && !xm_get(battmgr, XM_FG1_FCC, &fcc))
				val->intval = xm_percent(val->intval, rm, fcc);
		}
		break;
	case POWER_SUPPLY_PROP_TEMP:
		val->intval = battmgr->status.temperature;
		break;
	case POWER_SUPPLY_PROP_INTERNAL_RESISTANCE:
		val->intval = battmgr->status.resistance;
		break;
	case POWER_SUPPLY_PROP_STATE_OF_HEALTH:
		val->intval = battmgr->status.soh_percent;
		break;
	case POWER_SUPPLY_PROP_TIME_TO_EMPTY_AVG:
		val->intval = battmgr->status.discharge_time;
		break;
	case POWER_SUPPLY_PROP_TIME_TO_FULL_AVG:
		val->intval = battmgr->status.charge_time;
		break;
	case POWER_SUPPLY_PROP_CHARGE_CONTROL_START_THRESHOLD:
		val->intval = battmgr->info.charge_ctrl_start;
		break;
	case POWER_SUPPLY_PROP_CHARGE_CONTROL_END_THRESHOLD:
		val->intval = battmgr->info.charge_ctrl_end;
		break;
	case POWER_SUPPLY_PROP_MANUFACTURE_YEAR:
		val->intval = battmgr->info.year;
		break;
	case POWER_SUPPLY_PROP_MANUFACTURE_MONTH:
		val->intval = battmgr->info.month;
		break;
	case POWER_SUPPLY_PROP_MANUFACTURE_DAY:
		val->intval = battmgr->info.day;
		break;
	case POWER_SUPPLY_PROP_MODEL_NAME:
		val->strval = battmgr->info.model_number;
		break;
	case POWER_SUPPLY_PROP_MANUFACTURER:
		val->strval = battmgr->info.oem_info;
		break;
	case POWER_SUPPLY_PROP_SERIAL_NUMBER:
		val->strval = battmgr->info.serial_number;
		break;
	default:
		return -EINVAL;
	}

	return 0;
}

static int qcom_battmgr_set_charge_control(struct qcom_battmgr *battmgr,
					   bool enable, u32 target_soc, u32 delta_soc)
{
	struct qcom_battmgr_charge_ctrl_request request = {
		.hdr.owner = cpu_to_le32(PMIC_GLINK_OWNER_BATTMGR),
		.hdr.type = cpu_to_le32(PMIC_GLINK_REQ_RESP),
		.hdr.opcode = cpu_to_le32(BATTMGR_CHG_CTRL_LIMIT_EN),
		.enable = cpu_to_le32(enable),
		.target_soc = cpu_to_le32(target_soc),
		.delta_soc = cpu_to_le32(delta_soc),
	};

	return qcom_battmgr_request(battmgr, &request, sizeof(request));
}

static int qcom_battmgr_set_charge_start_threshold(struct qcom_battmgr *battmgr, int start_soc)
{
	u32 target_soc, delta_soc;
	int ret;
	bool enable = start_soc != 0;

	start_soc = clamp(start_soc, CHARGE_CTRL_START_THR_MIN, CHARGE_CTRL_START_THR_MAX);

	/*
	 * If the new start threshold is larger than the old end threshold,
	 * move the end threshold one step (DELTA_SOC) after the new start
	 * threshold.
	 */
	if (start_soc > battmgr->info.charge_ctrl_end) {
		target_soc = start_soc + CHARGE_CTRL_DELTA_SOC;
		target_soc = min_t(u32, target_soc, CHARGE_CTRL_END_THR_MAX);
		delta_soc = target_soc - start_soc;
		delta_soc = min_t(u32, delta_soc, CHARGE_CTRL_DELTA_SOC);
	} else {
		target_soc =  battmgr->info.charge_ctrl_end;
		delta_soc = battmgr->info.charge_ctrl_end - start_soc;
	}

	mutex_lock(&battmgr->lock);
	ret = qcom_battmgr_set_charge_control(battmgr, enable, target_soc, delta_soc);
	mutex_unlock(&battmgr->lock);
	if (!ret) {
		battmgr->info.charge_ctrl_enable = enable;
		battmgr->info.charge_ctrl_start = start_soc;
		battmgr->info.charge_ctrl_end = target_soc;
	}

	return ret;
}

static int qcom_battmgr_set_charge_end_threshold(struct qcom_battmgr *battmgr, int end_soc)
{
	u32 delta_soc = CHARGE_CTRL_DELTA_SOC;
	int ret;
	bool enable = battmgr->info.charge_ctrl_enable;

	end_soc = clamp(end_soc, CHARGE_CTRL_END_THR_MIN, CHARGE_CTRL_END_THR_MAX);

	if (battmgr->info.charge_ctrl_start && end_soc > battmgr->info.charge_ctrl_start)
		delta_soc = end_soc - battmgr->info.charge_ctrl_start;

	mutex_lock(&battmgr->lock);
	ret = qcom_battmgr_set_charge_control(battmgr, enable, end_soc, delta_soc);
	mutex_unlock(&battmgr->lock);
	if (!ret) {
		battmgr->info.charge_ctrl_start = end_soc - delta_soc;
		battmgr->info.charge_ctrl_end = end_soc;
	}

	return ret;
}

static int qcom_battmgr_charge_control_thresholds_init(struct qcom_battmgr *battmgr)
{
	int ret;
	u8 en, end_soc, start_soc, delta_soc;

	ret = nvmem_cell_read_u8(battmgr->dev->parent, "charge_limit_en", &en);
	if (!ret && en != 0) {
		ret = nvmem_cell_read_u8(battmgr->dev->parent, "charge_limit_end", &end_soc);
		if (ret < 0)
			return ret;

		ret = nvmem_cell_read_u8(battmgr->dev->parent, "charge_limit_delta", &delta_soc);
		if (ret < 0)
			return ret;

		if (delta_soc >= end_soc)
			return -EINVAL;

		start_soc = end_soc - delta_soc;
		end_soc = clamp(end_soc, CHARGE_CTRL_END_THR_MIN, CHARGE_CTRL_END_THR_MAX);
		start_soc = clamp(start_soc, CHARGE_CTRL_START_THR_MIN, CHARGE_CTRL_START_THR_MAX);

		battmgr->info.charge_ctrl_start = start_soc;
		battmgr->info.charge_ctrl_end = end_soc;
	}

	return 0;
}

static int qcom_battmgr_bat_is_writeable(struct power_supply *psy,
					 enum power_supply_property psp)
{
	switch (psp) {
	case POWER_SUPPLY_PROP_CHARGE_CONTROL_START_THRESHOLD:
	case POWER_SUPPLY_PROP_CHARGE_CONTROL_END_THRESHOLD:
		return 1;
	default:
		return 0;
	}

	return 0;
}

static int qcom_battmgr_bat_set_property(struct power_supply *psy,
					 enum power_supply_property psp,
					 const union power_supply_propval *pval)
{
	struct qcom_battmgr *battmgr = power_supply_get_drvdata(psy);

	if (!battmgr->service_up)
		return -EAGAIN;

	switch (psp) {
	case POWER_SUPPLY_PROP_CHARGE_CONTROL_START_THRESHOLD:
		return qcom_battmgr_set_charge_start_threshold(battmgr, pval->intval);
	case POWER_SUPPLY_PROP_CHARGE_CONTROL_END_THRESHOLD:
		return qcom_battmgr_set_charge_end_threshold(battmgr, pval->intval);
	default:
		return -EINVAL;
	}

	return 0;
}

static const enum power_supply_property sc8280xp_bat_props[] = {
	POWER_SUPPLY_PROP_STATUS,
	POWER_SUPPLY_PROP_PRESENT,
	POWER_SUPPLY_PROP_TECHNOLOGY,
	POWER_SUPPLY_PROP_CAPACITY,
	POWER_SUPPLY_PROP_CYCLE_COUNT,
	POWER_SUPPLY_PROP_VOLTAGE_MAX_DESIGN,
	POWER_SUPPLY_PROP_VOLTAGE_NOW,
	POWER_SUPPLY_PROP_POWER_NOW,
	POWER_SUPPLY_PROP_CHARGE_FULL_DESIGN,
	POWER_SUPPLY_PROP_CHARGE_FULL,
	POWER_SUPPLY_PROP_CHARGE_EMPTY,
	POWER_SUPPLY_PROP_CHARGE_NOW,
	POWER_SUPPLY_PROP_ENERGY_FULL_DESIGN,
	POWER_SUPPLY_PROP_ENERGY_FULL,
	POWER_SUPPLY_PROP_ENERGY_EMPTY,
	POWER_SUPPLY_PROP_ENERGY_NOW,
	POWER_SUPPLY_PROP_TEMP,
	POWER_SUPPLY_PROP_MANUFACTURE_YEAR,
	POWER_SUPPLY_PROP_MANUFACTURE_MONTH,
	POWER_SUPPLY_PROP_MANUFACTURE_DAY,
	POWER_SUPPLY_PROP_MODEL_NAME,
	POWER_SUPPLY_PROP_MANUFACTURER,
	POWER_SUPPLY_PROP_SERIAL_NUMBER,
};

static const struct power_supply_desc sc8280xp_bat_psy_desc = {
	.name = "qcom-battmgr-bat",
	.type = POWER_SUPPLY_TYPE_BATTERY,
	.properties = sc8280xp_bat_props,
	.num_properties = ARRAY_SIZE(sc8280xp_bat_props),
	.get_property = qcom_battmgr_bat_get_property,
};

static const enum power_supply_property x1e80100_bat_props[] = {
	POWER_SUPPLY_PROP_STATUS,
	POWER_SUPPLY_PROP_PRESENT,
	POWER_SUPPLY_PROP_TECHNOLOGY,
	POWER_SUPPLY_PROP_CAPACITY,
	POWER_SUPPLY_PROP_CYCLE_COUNT,
	POWER_SUPPLY_PROP_VOLTAGE_MAX_DESIGN,
	POWER_SUPPLY_PROP_VOLTAGE_NOW,
	POWER_SUPPLY_PROP_POWER_NOW,
	POWER_SUPPLY_PROP_CHARGE_FULL_DESIGN,
	POWER_SUPPLY_PROP_CHARGE_FULL,
	POWER_SUPPLY_PROP_CHARGE_EMPTY,
	POWER_SUPPLY_PROP_CHARGE_NOW,
	POWER_SUPPLY_PROP_ENERGY_FULL_DESIGN,
	POWER_SUPPLY_PROP_ENERGY_FULL,
	POWER_SUPPLY_PROP_ENERGY_EMPTY,
	POWER_SUPPLY_PROP_ENERGY_NOW,
	POWER_SUPPLY_PROP_TEMP,
	POWER_SUPPLY_PROP_MANUFACTURE_YEAR,
	POWER_SUPPLY_PROP_MANUFACTURE_MONTH,
	POWER_SUPPLY_PROP_MANUFACTURE_DAY,
	POWER_SUPPLY_PROP_MODEL_NAME,
	POWER_SUPPLY_PROP_MANUFACTURER,
	POWER_SUPPLY_PROP_SERIAL_NUMBER,
	POWER_SUPPLY_PROP_CHARGE_CONTROL_START_THRESHOLD,
	POWER_SUPPLY_PROP_CHARGE_CONTROL_END_THRESHOLD,
};

static const struct power_supply_desc x1e80100_bat_psy_desc = {
	.name = "qcom-battmgr-bat",
	.type = POWER_SUPPLY_TYPE_BATTERY,
	.properties = x1e80100_bat_props,
	.num_properties = ARRAY_SIZE(x1e80100_bat_props),
	.get_property = qcom_battmgr_bat_get_property,
	.set_property = qcom_battmgr_bat_set_property,
	.property_is_writeable = qcom_battmgr_bat_is_writeable,
};

static const enum power_supply_property sm8350_bat_props[] = {
	POWER_SUPPLY_PROP_STATUS,
	POWER_SUPPLY_PROP_HEALTH,
	POWER_SUPPLY_PROP_PRESENT,
	POWER_SUPPLY_PROP_CHARGE_TYPE,
	POWER_SUPPLY_PROP_CAPACITY,
	POWER_SUPPLY_PROP_VOLTAGE_OCV,
	POWER_SUPPLY_PROP_VOLTAGE_NOW,
	POWER_SUPPLY_PROP_VOLTAGE_MAX,
	POWER_SUPPLY_PROP_CURRENT_NOW,
	POWER_SUPPLY_PROP_TEMP,
	POWER_SUPPLY_PROP_TECHNOLOGY,
	POWER_SUPPLY_PROP_CHARGE_COUNTER,
	POWER_SUPPLY_PROP_CYCLE_COUNT,
	POWER_SUPPLY_PROP_CHARGE_FULL_DESIGN,
	POWER_SUPPLY_PROP_CHARGE_FULL,
	POWER_SUPPLY_PROP_MODEL_NAME,
	POWER_SUPPLY_PROP_TIME_TO_FULL_AVG,
	POWER_SUPPLY_PROP_TIME_TO_EMPTY_AVG,
	POWER_SUPPLY_PROP_INTERNAL_RESISTANCE,
	POWER_SUPPLY_PROP_STATE_OF_HEALTH,
	POWER_SUPPLY_PROP_POWER_NOW,
};

static const struct power_supply_desc sm8350_bat_psy_desc = {
	.name = "qcom-battmgr-bat",
	.type = POWER_SUPPLY_TYPE_BATTERY,
	.properties = sm8350_bat_props,
	.num_properties = ARRAY_SIZE(sm8350_bat_props),
	.get_property = qcom_battmgr_bat_get_property,
};

static const enum power_supply_property sm8550_bat_props[] = {
	POWER_SUPPLY_PROP_STATUS,
	POWER_SUPPLY_PROP_HEALTH,
	POWER_SUPPLY_PROP_PRESENT,
	POWER_SUPPLY_PROP_CHARGE_TYPE,
	POWER_SUPPLY_PROP_CAPACITY,
	POWER_SUPPLY_PROP_VOLTAGE_OCV,
	POWER_SUPPLY_PROP_VOLTAGE_NOW,
	POWER_SUPPLY_PROP_VOLTAGE_MAX,
	POWER_SUPPLY_PROP_CURRENT_NOW,
	POWER_SUPPLY_PROP_TEMP,
	POWER_SUPPLY_PROP_TECHNOLOGY,
	POWER_SUPPLY_PROP_CHARGE_COUNTER,
	POWER_SUPPLY_PROP_CYCLE_COUNT,
	POWER_SUPPLY_PROP_CHARGE_FULL_DESIGN,
	POWER_SUPPLY_PROP_CHARGE_FULL,
	POWER_SUPPLY_PROP_MODEL_NAME,
	POWER_SUPPLY_PROP_TIME_TO_FULL_AVG,
	POWER_SUPPLY_PROP_TIME_TO_EMPTY_AVG,
	POWER_SUPPLY_PROP_INTERNAL_RESISTANCE,
	POWER_SUPPLY_PROP_STATE_OF_HEALTH,
	POWER_SUPPLY_PROP_POWER_NOW,
	POWER_SUPPLY_PROP_CHARGE_CONTROL_START_THRESHOLD,
	POWER_SUPPLY_PROP_CHARGE_CONTROL_END_THRESHOLD,
};

static const struct power_supply_desc sm8550_bat_psy_desc = {
	.name = "qcom-battmgr-bat",
	.type = POWER_SUPPLY_TYPE_BATTERY,
	.properties = sm8550_bat_props,
	.num_properties = ARRAY_SIZE(sm8550_bat_props),
	.get_property = qcom_battmgr_bat_get_property,
	.set_property = qcom_battmgr_bat_set_property,
	.property_is_writeable = qcom_battmgr_bat_is_writeable,
};

static int qcom_battmgr_ac_get_property(struct power_supply *psy,
					enum power_supply_property psp,
					union power_supply_propval *val)
{
	struct qcom_battmgr *battmgr = power_supply_get_drvdata(psy);
	int ret;

	if (!battmgr->service_up)
		return -EAGAIN;

	ret = qcom_battmgr_bat_sc8280xp_update(battmgr, psp);
	if (ret)
		return ret;

	switch (psp) {
	case POWER_SUPPLY_PROP_ONLINE:
		val->intval = battmgr->ac.online;
		break;
	default:
		return -EINVAL;
	}

	return 0;
}

static const enum power_supply_property sc8280xp_ac_props[] = {
	POWER_SUPPLY_PROP_ONLINE,
};

static const struct power_supply_desc sc8280xp_ac_psy_desc = {
	.name = "qcom-battmgr-ac",
	.type = POWER_SUPPLY_TYPE_MAINS,
	.properties = sc8280xp_ac_props,
	.num_properties = ARRAY_SIZE(sc8280xp_ac_props),
	.get_property = qcom_battmgr_ac_get_property,
};

static const u8 sm8350_usb_prop_map[] = {
	[POWER_SUPPLY_PROP_ONLINE] = USB_ONLINE,
	[POWER_SUPPLY_PROP_VOLTAGE_NOW] = USB_VOLT_NOW,
	[POWER_SUPPLY_PROP_VOLTAGE_MAX] = USB_VOLT_MAX,
	[POWER_SUPPLY_PROP_CURRENT_NOW] = USB_CURR_NOW,
	[POWER_SUPPLY_PROP_CURRENT_MAX] = USB_CURR_MAX,
	[POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT] = USB_INPUT_CURR_LIMIT,
	[POWER_SUPPLY_PROP_USB_TYPE] = USB_ADAP_TYPE,
};

static int qcom_battmgr_usb_sm8350_update(struct qcom_battmgr *battmgr,
					  enum power_supply_property psp)
{
	unsigned int prop;
	int ret;

	if (psp >= ARRAY_SIZE(sm8350_usb_prop_map))
		return -EINVAL;

	prop = sm8350_usb_prop_map[psp];

	mutex_lock(&battmgr->lock);
	ret = qcom_battmgr_request_property(battmgr, BATTMGR_USB_PROPERTY_GET, prop, 0);
	mutex_unlock(&battmgr->lock);

	return ret;
}

static int qcom_battmgr_usb_get_property(struct power_supply *psy,
					 enum power_supply_property psp,
					 union power_supply_propval *val)
{
	struct qcom_battmgr *battmgr = power_supply_get_drvdata(psy);
	int ret;

	if (!battmgr->service_up)
		return -EAGAIN;

	if (battmgr->variant == QCOM_BATTMGR_SC8280XP ||
	    battmgr->variant == QCOM_BATTMGR_X1E80100)
		ret = qcom_battmgr_bat_sc8280xp_update(battmgr, psp);
	else
		ret = qcom_battmgr_usb_sm8350_update(battmgr, psp);
	if (ret)
		return ret;

	switch (psp) {
	case POWER_SUPPLY_PROP_ONLINE:
		val->intval = battmgr->usb.online;
		break;
	case POWER_SUPPLY_PROP_VOLTAGE_NOW:
		val->intval = battmgr->usb.voltage_now;
		break;
	case POWER_SUPPLY_PROP_VOLTAGE_MAX:
		val->intval = battmgr->usb.voltage_max;
		break;
	case POWER_SUPPLY_PROP_CURRENT_NOW:
		val->intval = battmgr->usb.current_now;
		break;
	case POWER_SUPPLY_PROP_CURRENT_MAX:
		val->intval = battmgr->usb.current_max;
		break;
	case POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT:
		val->intval = battmgr->usb.current_limit;
		break;
	case POWER_SUPPLY_PROP_USB_TYPE:
		val->intval = battmgr->usb.usb_type;
		break;
	default:
		return -EINVAL;
	}

	return 0;
}

static const enum power_supply_property sc8280xp_usb_props[] = {
	POWER_SUPPLY_PROP_ONLINE,
};

static const struct power_supply_desc sc8280xp_usb_psy_desc = {
	.name = "qcom-battmgr-usb",
	.type = POWER_SUPPLY_TYPE_USB,
	.properties = sc8280xp_usb_props,
	.num_properties = ARRAY_SIZE(sc8280xp_usb_props),
	.get_property = qcom_battmgr_usb_get_property,
	.usb_types = BIT(POWER_SUPPLY_USB_TYPE_UNKNOWN) |
		     BIT(POWER_SUPPLY_USB_TYPE_SDP)     |
		     BIT(POWER_SUPPLY_USB_TYPE_DCP)     |
		     BIT(POWER_SUPPLY_USB_TYPE_CDP)     |
		     BIT(POWER_SUPPLY_USB_TYPE_ACA)     |
		     BIT(POWER_SUPPLY_USB_TYPE_C)       |
		     BIT(POWER_SUPPLY_USB_TYPE_PD)      |
		     BIT(POWER_SUPPLY_USB_TYPE_PD_DRP)  |
		     BIT(POWER_SUPPLY_USB_TYPE_PD_PPS)  |
		     BIT(POWER_SUPPLY_USB_TYPE_APPLE_BRICK_ID),
};

static const enum power_supply_property sm8350_usb_props[] = {
	POWER_SUPPLY_PROP_ONLINE,
	POWER_SUPPLY_PROP_VOLTAGE_NOW,
	POWER_SUPPLY_PROP_VOLTAGE_MAX,
	POWER_SUPPLY_PROP_CURRENT_NOW,
	POWER_SUPPLY_PROP_CURRENT_MAX,
	POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT,
	POWER_SUPPLY_PROP_USB_TYPE,
};

static const struct power_supply_desc sm8350_usb_psy_desc = {
	.name = "qcom-battmgr-usb",
	.type = POWER_SUPPLY_TYPE_USB,
	.properties = sm8350_usb_props,
	.num_properties = ARRAY_SIZE(sm8350_usb_props),
	.get_property = qcom_battmgr_usb_get_property,
	.usb_types = BIT(POWER_SUPPLY_USB_TYPE_UNKNOWN) |
		     BIT(POWER_SUPPLY_USB_TYPE_SDP)     |
		     BIT(POWER_SUPPLY_USB_TYPE_DCP)     |
		     BIT(POWER_SUPPLY_USB_TYPE_CDP)     |
		     BIT(POWER_SUPPLY_USB_TYPE_ACA)     |
		     BIT(POWER_SUPPLY_USB_TYPE_C)       |
		     BIT(POWER_SUPPLY_USB_TYPE_PD)      |
		     BIT(POWER_SUPPLY_USB_TYPE_PD_DRP)  |
		     BIT(POWER_SUPPLY_USB_TYPE_PD_PPS)  |
		     BIT(POWER_SUPPLY_USB_TYPE_APPLE_BRICK_ID),
};

static const u8 sm8350_wls_prop_map[] = {
	[POWER_SUPPLY_PROP_ONLINE] = WLS_ONLINE,
	[POWER_SUPPLY_PROP_VOLTAGE_NOW] = WLS_VOLT_NOW,
	[POWER_SUPPLY_PROP_VOLTAGE_MAX] = WLS_VOLT_MAX,
	[POWER_SUPPLY_PROP_CURRENT_NOW] = WLS_CURR_NOW,
	[POWER_SUPPLY_PROP_CURRENT_MAX] = WLS_CURR_MAX,
};

static int qcom_battmgr_wls_sm8350_update(struct qcom_battmgr *battmgr,
					  enum power_supply_property psp)
{
	unsigned int prop;
	int ret;

	if (psp >= ARRAY_SIZE(sm8350_wls_prop_map))
		return -EINVAL;

	prop = sm8350_wls_prop_map[psp];

	mutex_lock(&battmgr->lock);
	ret = qcom_battmgr_request_property(battmgr, BATTMGR_WLS_PROPERTY_GET, prop, 0);
	mutex_unlock(&battmgr->lock);

	return ret;
}

static int qcom_battmgr_wls_get_property(struct power_supply *psy,
					 enum power_supply_property psp,
					 union power_supply_propval *val)
{
	struct qcom_battmgr *battmgr = power_supply_get_drvdata(psy);
	int ret;

	if (!battmgr->service_up)
		return -EAGAIN;

	if (battmgr->variant == QCOM_BATTMGR_SC8280XP ||
	    battmgr->variant == QCOM_BATTMGR_X1E80100)
		ret = qcom_battmgr_bat_sc8280xp_update(battmgr, psp);
	else
		ret = qcom_battmgr_wls_sm8350_update(battmgr, psp);
	if (ret < 0)
		return ret;

	switch (psp) {
	case POWER_SUPPLY_PROP_ONLINE:
		val->intval = battmgr->wireless.online;
		break;
	case POWER_SUPPLY_PROP_VOLTAGE_NOW:
		val->intval = battmgr->wireless.voltage_now;
		break;
	case POWER_SUPPLY_PROP_VOLTAGE_MAX:
		val->intval = battmgr->wireless.voltage_max;
		break;
	case POWER_SUPPLY_PROP_CURRENT_NOW:
		val->intval = battmgr->wireless.current_now;
		break;
	case POWER_SUPPLY_PROP_CURRENT_MAX:
		val->intval = battmgr->wireless.current_max;
		break;
	default:
		return -EINVAL;
	}

	return 0;
}

static const enum power_supply_property sc8280xp_wls_props[] = {
	POWER_SUPPLY_PROP_ONLINE,
};

static const struct power_supply_desc sc8280xp_wls_psy_desc = {
	.name = "qcom-battmgr-wls",
	.type = POWER_SUPPLY_TYPE_WIRELESS,
	.properties = sc8280xp_wls_props,
	.num_properties = ARRAY_SIZE(sc8280xp_wls_props),
	.get_property = qcom_battmgr_wls_get_property,
};

static const enum power_supply_property sm8350_wls_props[] = {
	POWER_SUPPLY_PROP_ONLINE,
	POWER_SUPPLY_PROP_VOLTAGE_NOW,
	POWER_SUPPLY_PROP_VOLTAGE_MAX,
	POWER_SUPPLY_PROP_CURRENT_NOW,
	POWER_SUPPLY_PROP_CURRENT_MAX,
};

static const struct power_supply_desc sm8350_wls_psy_desc = {
	.name = "qcom-battmgr-wls",
	.type = POWER_SUPPLY_TYPE_WIRELESS,
	.properties = sm8350_wls_props,
	.num_properties = ARRAY_SIZE(sm8350_wls_props),
	.get_property = qcom_battmgr_wls_get_property,
};

static void qcom_battmgr_notification(struct qcom_battmgr *battmgr,
				      const struct qcom_battmgr_message *msg,
				      int len)
{
	size_t payload_len = len - sizeof(struct pmic_glink_hdr);
	unsigned int notification;

	if (payload_len != sizeof(msg->notification)) {
		dev_warn(battmgr->dev, "ignoring notification with invalid length\n");
		return;
	}

	notification = le32_to_cpu(msg->notification);
	notification &= 0xff;
	switch (notification) {
	case NOTIF_BAT_INFO:
		battmgr->info.valid = false;
		fallthrough;
	case NOTIF_BAT_STATUS:
	case NOTIF_BAT_PROPERTY:
	case NOTIF_BAT_CHARGING_STATE:
		power_supply_changed(battmgr->bat_psy);
		break;
	case NOTIF_USB_PROPERTY:
		power_supply_changed(battmgr->usb_psy);
		if (battmgr->xiaomi_bat_ids && READ_ONCE(xm_usb_uevent))
			schedule_work(&battmgr->xm_uevent_work);
		/* see an unplug at once: it ends a trip and the session of this adapter */
		if (READ_ONCE(battmgr->xm_fc_tripped) || READ_ONCE(battmgr->xm_fc_active))
			mod_delayed_work(system_wq, &battmgr->xm_fc_work, 0);
		break;
	case NOTIF_XM_PROPERTY:
		dev_dbg(battmgr->dev, "xm notification\n");
		break;
	case NOTIF_WLS_PROPERTY:
		power_supply_changed(battmgr->wls_psy);
		break;
	default:
		dev_err(battmgr->dev, "unknown notification: %#x\n", notification);
		break;
	}
}

static void qcom_battmgr_sc8280xp_strcpy(char *dest, const char *src)
{
	size_t len = src[0];

	/* Some firmware versions return Pascal-style strings */
	if (len < BATTMGR_STRING_LEN && len == strnlen(src + 1, BATTMGR_STRING_LEN - 1)) {
		memcpy(dest, src + 1, len);
		dest[len] = '\0';
	} else {
		strscpy(dest, src, BATTMGR_STRING_LEN);
	}
}

static unsigned int qcom_battmgr_sc8280xp_parse_technology(const char *chemistry)
{
	if ((!strncmp(chemistry, "LIO", BATTMGR_CHEMISTRY_LEN)) ||
	    (!strncmp(chemistry, "OOI", BATTMGR_CHEMISTRY_LEN)))
		return POWER_SUPPLY_TECHNOLOGY_LION;
	if (!strncmp(chemistry, "LIP", BATTMGR_CHEMISTRY_LEN) ||
	    !strncmp(chemistry, "LiP", BATTMGR_CHEMISTRY_LEN))
		return POWER_SUPPLY_TECHNOLOGY_LIPO;

	pr_err("Unknown battery technology '%s'\n", chemistry);
	return POWER_SUPPLY_TECHNOLOGY_UNKNOWN;
}

static int qcom_battmgr_sc8280xp_convert_temp(int temperature)
{
	return DIV_ROUND_CLOSEST(temperature, 10);
}

/*
 * The charger supplies' online state comes from the battery status response,
 * and the firmware sends no notification of its own when it changes, so
 * announce the change here. A supply that is not registered yet announces its
 * state when it is.
 */
static void qcom_battmgr_sc8280xp_set_online(struct power_supply *psy,
					     bool *online, bool value)
{
	if (*online == value)
		return;

	*online = value;
	if (psy)
		power_supply_changed(psy);
}

static void qcom_battmgr_sc8280xp_callback(struct qcom_battmgr *battmgr,
					   const struct qcom_battmgr_message *resp,
					   size_t len)
{
	unsigned int opcode = le32_to_cpu(resp->hdr.opcode);
	unsigned int power_state;
	unsigned int source;
	unsigned int state;
	size_t payload_len = len - sizeof(struct pmic_glink_hdr);

	if (payload_len < sizeof(__le32)) {
		dev_warn(battmgr->dev, "invalid payload length for %#x: %zd\n",
			 opcode, len);
		battmgr->error = -ENODATA;
		goto out_complete;
	}

	switch (opcode) {
	case BATTMGR_REQUEST_NOTIFICATION:
		battmgr->error = 0;
		break;
	case BATTMGR_BAT_INFO:
		/* some firmware versions report an extra __le32 at the end of the payload */
		if (payload_len != sizeof(resp->info) &&
		    payload_len != (sizeof(resp->info) + sizeof(__le32))) {
			dev_warn(battmgr->dev,
				 "invalid payload length for battery information request: %zd\n",
				 payload_len);
			battmgr->error = -ENODATA;
			goto out_complete;
		}

		battmgr->unit = le32_to_cpu(resp->info.power_unit);

		battmgr->info.present = true;
		battmgr->info.design_capacity = le32_to_cpu(resp->info.design_capacity) * 1000;
		battmgr->info.last_full_capacity = le32_to_cpu(resp->info.last_full_capacity) * 1000;
		battmgr->info.voltage_max_design = le32_to_cpu(resp->info.design_voltage) * 1000;
		battmgr->info.capacity_low = le32_to_cpu(resp->info.capacity_low) * 1000;
		battmgr->info.cycle_count = le32_to_cpu(resp->info.cycle_count);
		qcom_battmgr_sc8280xp_strcpy(battmgr->info.model_number, resp->info.model_number);
		qcom_battmgr_sc8280xp_strcpy(battmgr->info.serial_number, resp->info.serial_number);
		battmgr->info.technology = qcom_battmgr_sc8280xp_parse_technology(resp->info.battery_chemistry);
		qcom_battmgr_sc8280xp_strcpy(battmgr->info.oem_info, resp->info.oem_info);
		battmgr->info.day = resp->info.day;
		battmgr->info.month = resp->info.month;
		battmgr->info.year = le16_to_cpu(resp->info.year);
		break;
	case BATTMGR_BAT_STATUS:
		if (payload_len != sizeof(resp->status)) {
			dev_warn(battmgr->dev,
				 "invalid payload length for battery status request: %zd\n",
				 payload_len);
			battmgr->error = -ENODATA;
			goto out_complete;
		}

		battmgr->status.capacity = le32_to_cpu(resp->status.capacity) * 1000;
		battmgr->status.power_now = le32_to_cpu(resp->status.rate) * 1000;
		battmgr->status.voltage_now = le32_to_cpu(resp->status.battery_voltage) * 1000;
		battmgr->status.temperature = qcom_battmgr_sc8280xp_convert_temp(le32_to_cpu(resp->status.temperature));

		state = le32_to_cpu(resp->status.battery_state);
		power_state = le32_to_cpu(resp->status.power_state);
		if (state & BIT(0))
			battmgr->status.status = POWER_SUPPLY_STATUS_DISCHARGING;
		else if (state & BIT(1))
			battmgr->status.status = POWER_SUPPLY_STATUS_CHARGING;
		else if ((power_state & BIT(0)) &&
			 battmgr->info.last_full_capacity &&
			 battmgr->status.capacity >= battmgr->info.last_full_capacity)
			battmgr->status.status = POWER_SUPPLY_STATUS_FULL;
		else
			battmgr->status.status = POWER_SUPPLY_STATUS_NOT_CHARGING;

		source = le32_to_cpu(resp->status.charging_source);
		qcom_battmgr_sc8280xp_set_online(battmgr->ac_psy, &battmgr->ac.online,
						 source == BATTMGR_CHARGING_SOURCE_AC);
		qcom_battmgr_sc8280xp_set_online(battmgr->usb_psy, &battmgr->usb.online,
						 source == BATTMGR_CHARGING_SOURCE_USB);
		qcom_battmgr_sc8280xp_set_online(battmgr->wls_psy, &battmgr->wireless.online,
						 source == BATTMGR_CHARGING_SOURCE_WIRELESS);
		if (battmgr->info.last_full_capacity != 0) {
			/*
			 * 100 * battmgr->status.capacity can overflow a 32bit
			 * unsigned integer. FW readings are in m{W/A}h, which
			 * are multiplied by 1000 converting them to u{W/A}h,
			 * the format the power_supply API expects.
			 * To avoid overflow use the original value for dividend
			 * and convert the divider back to m{W/A}h, which can be
			 * done without any loss of precision.
			 */
			battmgr->status.percent =
				(100 * le32_to_cpu(resp->status.capacity)) /
				(battmgr->info.last_full_capacity / 1000);
		} else {
			/*
			 * Let the sysfs handler know no data is available at
			 * this time.
			 */
			battmgr->status.percent = (unsigned int)-1;
		}
		break;
	case BATTMGR_BAT_DISCHARGE_TIME:
		battmgr->status.discharge_time = le32_to_cpu(resp->time);
		break;
	case BATTMGR_BAT_CHARGE_TIME:
		battmgr->status.charge_time = le32_to_cpu(resp->time);
		break;
	case BATTMGR_CHG_CTRL_LIMIT_EN:
		battmgr->error = 0;
		break;
	default:
		dev_warn(battmgr->dev, "unknown message %#x\n", opcode);
		break;
	}

out_complete:
	complete(&battmgr->ack);
}

static void qcom_battmgr_sm8350_callback(struct qcom_battmgr *battmgr,
					 const struct qcom_battmgr_message *resp,
					 size_t len)
{
	unsigned int property;
	unsigned int opcode = le32_to_cpu(resp->hdr.opcode);
	size_t payload_len = len - sizeof(struct pmic_glink_hdr);
	unsigned int val;

	if (payload_len < sizeof(__le32)) {
		dev_warn(battmgr->dev, "invalid payload length for %#x: %zd\n",
			 opcode, len);
		battmgr->error = -ENODATA;
		goto out_complete;
	}

	switch (opcode) {
	case BATTMGR_BAT_PROPERTY_GET:
		property = le32_to_cpu(resp->intval.property);
		if (battmgr->xiaomi_bat_ids && property >= BATT_TEMP) {
			if (property == BATT_TEMP)
				break;	/* BATT_CONSTANT_CURRENT */
			property--;
		}
		if (property == BATT_MODEL_NAME) {
			if (payload_len != sizeof(resp->strval)) {
				dev_warn(battmgr->dev,
					 "invalid payload length for BATT_MODEL_NAME request: %zd\n",
					 payload_len);
				battmgr->error = -ENODATA;
				goto out_complete;
			}
		} else {
			if (payload_len != sizeof(resp->intval)) {
				dev_warn(battmgr->dev,
					 "invalid payload length for %#x request: %zd\n",
					 property, payload_len);
				battmgr->error = -ENODATA;
				goto out_complete;
			}

			battmgr->error = le32_to_cpu(resp->intval.result);
			if (battmgr->error)
				goto out_complete;
		}

		switch (property) {
		case BATT_STATUS:
			battmgr->status.status = le32_to_cpu(resp->intval.value);
			break;
		case BATT_HEALTH:
			battmgr->status.health = le32_to_cpu(resp->intval.value);
			break;
		case BATT_PRESENT:
			battmgr->info.present = le32_to_cpu(resp->intval.value);
			break;
		case BATT_CHG_TYPE:
			battmgr->info.charge_type = le32_to_cpu(resp->intval.value);
			break;
		case BATT_CAPACITY:
			battmgr->status.percent = le32_to_cpu(resp->intval.value) / 100;
			break;
		case BATT_SOH:
			battmgr->status.soh_percent = le32_to_cpu(resp->intval.value);
			break;
		case BATT_VOLT_OCV:
			battmgr->status.voltage_ocv = le32_to_cpu(resp->intval.value);
			break;
		case BATT_VOLT_NOW:
			battmgr->status.voltage_now = le32_to_cpu(resp->intval.value);
			break;
		case BATT_VOLT_MAX:
			battmgr->info.voltage_max = le32_to_cpu(resp->intval.value);
			break;
		case BATT_CURR_NOW:
			battmgr->status.current_now = le32_to_cpu(resp->intval.value);
			break;
		case BATT_TEMP:
			val = le32_to_cpu(resp->intval.value);
			battmgr->status.temperature = DIV_ROUND_CLOSEST((s32)val, 10);
			break;
		case BATT_TECHNOLOGY:
			battmgr->info.technology = le32_to_cpu(resp->intval.value);
			break;
		case BATT_CHG_COUNTER:
			battmgr->info.charge_count = le32_to_cpu(resp->intval.value);
			break;
		case BATT_CYCLE_COUNT:
			battmgr->info.cycle_count = le32_to_cpu(resp->intval.value);
			break;
		case BATT_CHG_FULL_DESIGN:
			battmgr->info.design_capacity = le32_to_cpu(resp->intval.value);
			break;
		case BATT_CHG_FULL:
			battmgr->info.last_full_capacity = le32_to_cpu(resp->intval.value);
			break;
		case BATT_MODEL_NAME:
			strscpy(battmgr->info.model_number, resp->strval.model, BATTMGR_STRING_LEN);
			break;
		case BATT_TTF_AVG:
			battmgr->status.charge_time = le32_to_cpu(resp->intval.value);
			break;
		case BATT_TTE_AVG:
			battmgr->status.discharge_time = le32_to_cpu(resp->intval.value);
			break;
		case BATT_RESISTANCE:
			battmgr->status.resistance = le32_to_cpu(resp->intval.value);
			break;
		case BATT_POWER_NOW:
			battmgr->status.power_now = le32_to_cpu(resp->intval.value);
			break;
		case BATT_CHG_CTRL_START_THR:
			battmgr->info.charge_ctrl_start = le32_to_cpu(resp->intval.value);
			break;
		case BATT_CHG_CTRL_END_THR:
			battmgr->info.charge_ctrl_end = le32_to_cpu(resp->intval.value);
			break;
		default:
			dev_warn(battmgr->dev, "unknown property %#x\n", property);
			break;
		}
		break;
	case BATTMGR_USB_PROPERTY_GET:
		property = le32_to_cpu(resp->intval.property);
		if (payload_len != sizeof(resp->intval)) {
			dev_warn(battmgr->dev,
				 "invalid payload length for %#x request: %zd\n",
				 property, payload_len);
			battmgr->error = -ENODATA;
			goto out_complete;
		}

		battmgr->error = le32_to_cpu(resp->intval.result);
		if (battmgr->error)
			goto out_complete;

		switch (property) {
		case USB_ONLINE:
			battmgr->usb.online = le32_to_cpu(resp->intval.value);
			break;
		case USB_VOLT_NOW:
			battmgr->usb.voltage_now = le32_to_cpu(resp->intval.value);
			break;
		case USB_VOLT_MAX:
			battmgr->usb.voltage_max = le32_to_cpu(resp->intval.value);
			break;
		case USB_CURR_NOW:
			battmgr->usb.current_now = le32_to_cpu(resp->intval.value);
			break;
		case USB_CURR_MAX:
			battmgr->usb.current_max = le32_to_cpu(resp->intval.value);
			break;
		case USB_INPUT_CURR_LIMIT:
			battmgr->usb.current_limit = le32_to_cpu(resp->intval.value);
			break;
		case USB_ADAP_TYPE:
			battmgr->usb.usb_type = le32_to_cpu(resp->intval.value);
			break;
		default:
			dev_warn(battmgr->dev, "unknown property %#x\n", property);
			break;
		}
		break;
	case BATTMGR_WLS_PROPERTY_GET:
		property = le32_to_cpu(resp->intval.property);
		if (payload_len != sizeof(resp->intval)) {
			dev_warn(battmgr->dev,
				 "invalid payload length for %#x request: %zd\n",
				 property, payload_len);
			battmgr->error = -ENODATA;
			goto out_complete;
		}

		battmgr->error = le32_to_cpu(resp->intval.result);
		if (battmgr->error)
			goto out_complete;

		switch (property) {
		case WLS_ONLINE:
			battmgr->wireless.online = le32_to_cpu(resp->intval.value);
			break;
		case WLS_VOLT_NOW:
			battmgr->wireless.voltage_now = le32_to_cpu(resp->intval.value);
			break;
		case WLS_VOLT_MAX:
			battmgr->wireless.voltage_max = le32_to_cpu(resp->intval.value);
			break;
		case WLS_CURR_NOW:
			battmgr->wireless.current_now = le32_to_cpu(resp->intval.value);
			break;
		case WLS_CURR_MAX:
			battmgr->wireless.current_max = le32_to_cpu(resp->intval.value);
			break;
		default:
			dev_warn(battmgr->dev, "unknown property %#x\n", property);
			break;
		}
		break;
	case BATTMGR_REQUEST_NOTIFICATION:
	case BATTMGR_CHG_CTRL_LIMIT_EN:
		battmgr->error = 0;
		break;
	default:
		dev_warn(battmgr->dev, "unknown message %#x\n", opcode);
		break;
	}

out_complete:
	complete(&battmgr->ack);
}

static void qcom_battmgr_callback(const void *data, size_t len, void *priv)
{
	const struct qcom_battmgr_message *resp = data;
	struct qcom_battmgr *battmgr = priv;
	unsigned int opcode;

	if (len < sizeof(resp->hdr))
		return;

	opcode = le32_to_cpu(resp->hdr.opcode);
	if (opcode != BATTMGR_NOTIFICATION &&
	    qcom_battmgr_xm_callback(battmgr, data, len))
		return;

	if (opcode == BATTMGR_NOTIFICATION)
		qcom_battmgr_notification(battmgr, data, len);
	else if (battmgr->variant == QCOM_BATTMGR_SC8280XP ||
		 battmgr->variant == QCOM_BATTMGR_X1E80100)
		qcom_battmgr_sc8280xp_callback(battmgr, data, len);
	else
		qcom_battmgr_sm8350_callback(battmgr, data, len);
}

static void qcom_battmgr_enable_worker(struct work_struct *work)
{
	struct qcom_battmgr *battmgr = container_of(work, struct qcom_battmgr, enable_work);
	struct qcom_battmgr_enable_request req = {
		.hdr.owner = cpu_to_le32(PMIC_GLINK_OWNER_BATTMGR),
		.hdr.type = cpu_to_le32(PMIC_GLINK_NOTIFY),
		.hdr.opcode = cpu_to_le32(BATTMGR_REQUEST_NOTIFICATION),
	};
	int ret;

	mutex_lock(&battmgr->lock);
	ret = qcom_battmgr_request(battmgr, &req, sizeof(req));
	mutex_unlock(&battmgr->lock);
	if (ret)
		dev_err(battmgr->dev, "failed to request power notifications\n");

	xm_cool_restore(battmgr);
}

static void qcom_battmgr_release_client(void *data)
{
	struct qcom_battmgr *battmgr = data;

	disable_work_sync(&battmgr->enable_work);

	mutex_lock(&battmgr->lock);
	battmgr->client_gone = true;
	mutex_unlock(&battmgr->lock);
}

static void qcom_battmgr_pdr_notify(void *priv, int state)
{
	struct qcom_battmgr *battmgr = priv;

	if (state == SERVREG_SERVICE_STATE_UP) {
		battmgr->service_up = true;
		schedule_work(&battmgr->enable_work);
	} else {
		battmgr->service_up = false;
	}
}

static const struct of_device_id qcom_battmgr_of_variants[] = {
	{ .compatible = "qcom,sc8180x-pmic-glink", .data = (void *)QCOM_BATTMGR_SC8280XP },
	{ .compatible = "qcom,sc8280xp-pmic-glink", .data = (void *)QCOM_BATTMGR_SC8280XP },
	{ .compatible = "qcom,sm8550-pmic-glink", .data = (void *)QCOM_BATTMGR_SM8550 },
	{ .compatible = "qcom,x1e80100-pmic-glink", .data = (void *)QCOM_BATTMGR_X1E80100 },
	/* Unmatched devices falls back to QCOM_BATTMGR_SM8350 */
	{}
};

static char *qcom_battmgr_battery[] = { "qcom-battmgr-bat" };
static char *xm_legacy_battery[] = { "battery" };

static int qcom_battmgr_probe(struct auxiliary_device *adev,
			      const struct auxiliary_device_id *id)
{
	const struct power_supply_desc *psy_desc;
	struct power_supply_config psy_cfg_supply = {};
	struct power_supply_config psy_cfg = {};
	const struct of_device_id *match;
	struct qcom_battmgr *battmgr;
	struct device *dev = &adev->dev;
	int ret;

	battmgr = devm_kzalloc(dev, sizeof(*battmgr), GFP_KERNEL);
	if (!battmgr)
		return -ENOMEM;

	battmgr->dev = dev;

	psy_cfg.drv_data = battmgr;
	psy_cfg.fwnode = dev_fwnode(&adev->dev);

	psy_cfg_supply.drv_data = battmgr;
	psy_cfg_supply.fwnode = dev_fwnode(&adev->dev);
	psy_cfg_supply.supplied_to = qcom_battmgr_battery;
	psy_cfg_supply.num_supplicants = 1;

	mutex_init(&battmgr->lock);
	init_completion(&battmgr->ack);
	init_completion(&battmgr->xm_ack);
	mutex_init(&battmgr->xm_fc_lock);
	mutex_init(&battmgr->xm_cool_lock);
	INIT_WORK(&battmgr->xm_uevent_work, xm_uevent_worker);
	INIT_DELAYED_WORK(&battmgr->xm_fc_work, xm_fc_worker);

	match = of_match_device(qcom_battmgr_of_variants, dev->parent);
	if (match)
		battmgr->variant = (unsigned long)match->data;
	else
		battmgr->variant = QCOM_BATTMGR_SM8350;
	battmgr->xiaomi_bat_ids = of_property_read_bool(dev->parent->of_node,
							"xiaomi,battmgr-constant-current-id");

	ret = qcom_battmgr_charge_control_thresholds_init(battmgr);
	if (ret < 0)
		return dev_err_probe(dev, ret,
				     "failed to init battery charge control thresholds\n");

	if (battmgr->variant == QCOM_BATTMGR_SC8280XP ||
	    battmgr->variant == QCOM_BATTMGR_X1E80100) {
		if (battmgr->variant == QCOM_BATTMGR_X1E80100)
			psy_desc = &x1e80100_bat_psy_desc;
		else
			psy_desc = &sc8280xp_bat_psy_desc;

		battmgr->bat_psy = devm_power_supply_register(dev, psy_desc, &psy_cfg);
		if (IS_ERR(battmgr->bat_psy))
			return dev_err_probe(dev, PTR_ERR(battmgr->bat_psy),
					     "failed to register battery power supply\n");

		battmgr->ac_psy = devm_power_supply_register(dev, &sc8280xp_ac_psy_desc, &psy_cfg_supply);
		if (IS_ERR(battmgr->ac_psy))
			return dev_err_probe(dev, PTR_ERR(battmgr->ac_psy),
					     "failed to register AC power supply\n");

		battmgr->usb_psy = devm_power_supply_register(dev, &sc8280xp_usb_psy_desc, &psy_cfg_supply);
		if (IS_ERR(battmgr->usb_psy))
			return dev_err_probe(dev, PTR_ERR(battmgr->usb_psy),
					     "failed to register USB power supply\n");

		battmgr->wls_psy = devm_power_supply_register(dev, &sc8280xp_wls_psy_desc, &psy_cfg_supply);
		if (IS_ERR(battmgr->wls_psy))
			return dev_err_probe(dev, PTR_ERR(battmgr->wls_psy),
					     "failed to register wireless charing power supply\n");
	} else {
		if (battmgr->variant == QCOM_BATTMGR_SM8550)
			psy_desc = &sm8550_bat_psy_desc;
		else
			psy_desc = &sm8350_bat_psy_desc;

		if (battmgr->variant == QCOM_BATTMGR_SM8350 &&
		    battmgr->xiaomi_bat_ids && xm_legacy_battery_name) {
			battmgr->xm_bat_desc = *psy_desc;
			battmgr->xm_bat_desc.name = xm_legacy_battery[0];
			psy_desc = &battmgr->xm_bat_desc;
			psy_cfg_supply.supplied_to = xm_legacy_battery;
		}

		battmgr->bat_psy = devm_power_supply_register(dev, psy_desc, &psy_cfg);
		if (IS_ERR(battmgr->bat_psy))
			return dev_err_probe(dev, PTR_ERR(battmgr->bat_psy),
					     "failed to register battery power supply\n");

		if (battmgr->xiaomi_bat_ids && xm_thermal_levels > 0) {
			struct thermal_cooling_device *cdev;

			xm_thermal_levels = min(xm_thermal_levels, 32);
			cdev = devm_thermal_of_cooling_device_register(dev, NULL, "battery",
								       battmgr, &xm_cool_ops);
			if (IS_ERR(cdev))
				dev_warn(dev, "xm: battery cooling device failed %ld\n", PTR_ERR(cdev));
			else
				dev_info(dev, "xm: battery cooling device, %d levels\n", xm_thermal_levels);
		}

		const struct power_supply_desc *usb_desc = &sm8350_usb_psy_desc;
		static struct power_supply_desc xm_usb_desc;

		if (battmgr->xiaomi_bat_ids && xm_legacy_usb_name) {
			/* batterysecret reads /sys/class/power_supply/usb/online */
			xm_usb_desc = sm8350_usb_psy_desc;
			xm_usb_desc.name = "usb";
			usb_desc = &xm_usb_desc;
		}
		battmgr->usb_psy = devm_power_supply_register(dev, usb_desc, &psy_cfg_supply);
		if (IS_ERR(battmgr->usb_psy))
			return dev_err_probe(dev, PTR_ERR(battmgr->usb_psy),
					     "failed to register USB power supply\n");

		battmgr->wls_psy = devm_power_supply_register(dev, &sm8350_wls_psy_desc, &psy_cfg_supply);
		if (IS_ERR(battmgr->wls_psy))
			return dev_err_probe(dev, PTR_ERR(battmgr->wls_psy),
					     "failed to register wireless charing power supply\n");
	}

	ret = devm_work_autocancel(dev, &battmgr->enable_work,
				   qcom_battmgr_enable_worker);
	if (ret)
		return ret;

	battmgr->client = devm_pmic_glink_client_alloc(dev, PMIC_GLINK_OWNER_BATTMGR,
						       qcom_battmgr_callback,
						       qcom_battmgr_pdr_notify,
						       battmgr);
	if (IS_ERR(battmgr->client))
		return PTR_ERR(battmgr->client);

	/*
	 * Registered after the client, so that on unbind it runs before the
	 * client is released. The client callbacks may fire until then, so
	 * disable rather than cancel enable_work to keep it from being
	 * requeued, and stop the power supplies, which are unregistered only
	 * after the client is gone, from using it.
	 */
	ret = devm_add_action_or_reset(dev, qcom_battmgr_release_client, battmgr);
	if (ret)
		return ret;

	pmic_glink_client_register(battmgr->client);

	if (battmgr->xiaomi_bat_ids && battmgr->variant == QCOM_BATTMGR_SM8350) {
		ret = qcom_battmgr_xm_init(battmgr);
		if (ret)
			return ret;
	}

	return 0;
}

static const struct auxiliary_device_id qcom_battmgr_id_table[] = {
	{ .name = "pmic_glink.power-supply", },
	{},
};
MODULE_DEVICE_TABLE(auxiliary, qcom_battmgr_id_table);

static struct auxiliary_driver qcom_battmgr_driver = {
	.name = "pmic_glink_power_supply",
	.probe = qcom_battmgr_probe,
	.id_table = qcom_battmgr_id_table,
};

module_auxiliary_driver(qcom_battmgr_driver);

MODULE_DESCRIPTION("Qualcomm PMIC GLINK battery manager driver");
MODULE_LICENSE("GPL");
