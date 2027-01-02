// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Goodix "Berlin" Touchscreen IC driver
 * Copyright (C) 2020 - 2021 Goodix, Inc.
 * Copyright (C) 2023 Linaro Ltd.
 *
 * Based on goodix_ts_berlin driver.
 *
 * This driver is distinct from goodix.c since hardware interface
 * is different enough to require a new driver.
 * None of the register address or data structure are close enough
 * to the previous generations.
 *
 * Currently the driver only handles Multitouch events with already
 * programmed firmware and "config" for "Revision A/D" Berlin IC.
 *
 * Support is missing for:
 * - ESD Management
 * - Firmware update/flashing
 * - "Config" update/flashing
 * - Stylus Events
 * - Gesture Events
 * - Support for revision B
 */

#include <linux/bitfield.h>
#include <linux/export.h>
#include <linux/gpio/consumer.h>
#include <linux/input.h>
#include <linux/input/mt.h>
#include <linux/input/touchscreen.h>
#include <linux/of.h>
#include <linux/power_supply.h>
#include <linux/workqueue.h>
#include <linux/property.h>
#include <linux/regmap.h>
#include <linux/regulator/consumer.h>
#include <linux/sizes.h>
#include <linux/unaligned.h>

#include "goodix_berlin.h"
#include "goodix_berlin_cfg_m20.h"

#define GOODIX_BERLIN_MAX_TOUCH			10

#define GOODIX_BERLIN_NORMAL_RESET_DELAY_MS	100

#define GOODIX_BERLIN_TOUCH_EVENT		BIT(7)
#define GOODIX_BERLIN_REQUEST_EVENT		BIT(6)
#define GOODIX_BERLIN_TOUCH_COUNT_MASK		GENMASK(3, 0)

#define GOODIX_BERLIN_REQUEST_CODE_RESET	3

#define GOODIX_BERLIN_POINT_TYPE_MASK		GENMASK(3, 0)
#define GOODIX_BERLIN_POINT_TYPE_STYLUS_HOVER	1
#define GOODIX_BERLIN_POINT_TYPE_STYLUS		3

#define GOODIX_BERLIN_TOUCH_ID_MASK		GENMASK(7, 4)

#define GOODIX_BERLIN_DEV_CONFIRM_VAL		0xAA
#define GOODIX_BERLIN_BOOTOPTION_ADDR		0x10000

#define GOODIX_BERLIN_IC_INFO_MAX_LEN		SZ_1K

#define GOODIX_BERLIN_CHECKSUM_SIZE		sizeof(u16)

struct goodix_berlin_fw_version {
	u8 rom_pid[6];
	u8 rom_vid[3];
	u8 rom_vid_reserved;
	u8 patch_pid[8];
	u8 patch_vid[4];
	u8 patch_vid_reserved;
	u8 sensor_id;
	u8 reserved[2];
	__le16 checksum;
};

struct goodix_berlin_ic_info_version {
	u8 info_customer_id;
	u8 info_version_id;
	u8 ic_die_id;
	u8 ic_version_id;
	__le32 config_id;
	u8 config_version;
	u8 frame_data_customer_id;
	u8 frame_data_version_id;
	u8 touch_data_customer_id;
	u8 touch_data_version_id;
	u8 reserved[3];
} __packed;

struct goodix_berlin_ic_info_feature {
	__le16 freqhop_feature;
	__le16 calibration_feature;
	__le16 gesture_feature;
	__le16 side_touch_feature;
	__le16 stylus_feature;
} __packed;

struct goodix_berlin_ic_info_misc {
	__le32 cmd_addr;
	__le16 cmd_max_len;
	__le32 cmd_reply_addr;
	__le16 cmd_reply_len;
	__le32 fw_state_addr;
	__le16 fw_state_len;
	__le32 fw_buffer_addr;
	__le16 fw_buffer_max_len;
	__le32 frame_data_addr;
	__le16 frame_data_head_len;
	__le16 fw_attr_len;
	__le16 fw_log_len;
	u8 pack_max_num;
	u8 pack_compress_version;
	__le16 stylus_struct_len;
	__le16 mutual_struct_len;
	__le16 self_struct_len;
	__le16 noise_struct_len;
	__le32 touch_data_addr;
	__le16 touch_data_head_len;
	__le16 point_struct_len;
	__le16 reserved1;
	__le16 reserved2;
	__le32 mutual_rawdata_addr;
	__le32 mutual_diffdata_addr;
	__le32 mutual_refdata_addr;
	__le32 self_rawdata_addr;
	__le32 self_diffdata_addr;
	__le32 self_refdata_addr;
	__le32 iq_rawdata_addr;
	__le32 iq_refdata_addr;
	__le32 im_rawdata_addr;
	__le16 im_readata_len;
	__le32 noise_rawdata_addr;
	__le16 noise_rawdata_len;
	__le32 stylus_rawdata_addr;
	__le16 stylus_rawdata_len;
	__le32 noise_data_addr;
	__le32 esd_addr;
} __packed;

struct goodix_berlin_touch {
	u8 status;
	u8 reserved;
	__le16 x;
	__le16 y;
	__le16 w;
};
#define GOODIX_BERLIN_TOUCH_SIZE	sizeof(struct goodix_berlin_touch)

struct goodix_berlin_header {
	u8 status;
	u8 reserved1;
	u8 request_type;
	u8 reserved2[3];
	__le16 checksum;
};
#define GOODIX_BERLIN_HEADER_SIZE	sizeof(struct goodix_berlin_header)

struct goodix_berlin_event {
	struct goodix_berlin_header hdr;
	/* The data below is u16/__le16 aligned */
	u8 data[GOODIX_BERLIN_TOUCH_SIZE * GOODIX_BERLIN_MAX_TOUCH +
		GOODIX_BERLIN_CHECKSUM_SIZE];
};

struct goodix_berlin_core {
	struct device *dev;
	struct regmap *regmap;
	struct regulator *avdd;
	struct regulator *vddio;
	struct gpio_desc *reset_gpio;
	struct touchscreen_properties props;
	struct goodix_berlin_fw_version fw_version;
	struct input_dev *input_dev;
	int irq;

	/* Runtime parameters extracted from IC_INFO buffer  */
	u32 touch_data_addr;
	u32 cmd_addr;
	u32 fw_buffer_addr;
	u16 fw_buffer_max_len;
	u32 config_id;		/* the chip's, from IC_INFO */
	bool cfg_needed;	/* send the ROM config after the next reset */

	/* goodix,sleep-enable: suspend via the sleep command, resume via reset */
	bool sleep_enable;
	bool asleep;

	/* redwood: vendor charger mode (cmd 0xAF): IC filters charger noise when told USB is in */
	struct notifier_block psy_nb;
	struct work_struct charger_work;
	struct mutex charger_lock;
	bool suspended;
	bool panel_blank;
	bool system_sleep;
	int charger_sent;	/* -1 unknown, 0 off, 1 on */

	const struct goodix_berlin_ic_data *ic_data;

	/* redwood: contacts held back because they began in the top edge strip */
	u16 edge_x0[GOODIX_BERLIN_MAX_TOUCH];
	u16 edge_y0[GOODIX_BERLIN_MAX_TOUCH];
	u8 edge_frames[GOODIX_BERLIN_MAX_TOUCH];
	unsigned long edge_held;
	unsigned long edge_seen;
	unsigned long edge_seen_prev;	/* ids present in the last frame */
	unsigned long jump_held;	/* new contact, second frame not checked yet */
	unsigned long ghost;		/* dropped until lifted */
	unsigned long burst_start;	/* jiffies of the first burst hit in the window */
	unsigned long burst_reset;	/* jiffies of the last burst reset */
	u16 still_x[GOODIX_BERLIN_MAX_TOUCH];	/* contacts that do not move at all */
	u16 still_y[GOODIX_BERLIN_MAX_TOUCH];
	unsigned long still_ids;
	unsigned long still_since;
	u8 burst_hits;
	bool burst_pending;

	bool full_frame;
	struct goodix_berlin_event event;
};

static bool goodix_berlin_checksum_valid(const u8 *data, int size)
{
	u32 cal_checksum = 0;
	u16 r_checksum;
	int i;

	if (size < GOODIX_BERLIN_CHECKSUM_SIZE)
		return false;

	for (i = 0; i < size - GOODIX_BERLIN_CHECKSUM_SIZE; i++)
		cal_checksum += data[i];

	r_checksum = get_unaligned_le16(&data[i]);

	return (u16)cal_checksum == r_checksum;
}

static bool goodix_berlin_is_dummy_data(struct goodix_berlin_core *cd,
					const u8 *data, int size)
{
	int i;

	/*
	 * If the device is missing or doesn't respond the buffer
	 * could be filled with bus default line state, 0x00 or 0xff,
	 * so declare success the first time we encounter neither.
	 */
	for (i = 0; i < size; i++)
		if (data[i] > 0 && data[i] < 0xff)
			return false;

	return true;
}

static int goodix_berlin_dev_confirm(struct goodix_berlin_core *cd)
{
	u8 tx_buf[8], rx_buf[8];
	int retry = 3;
	int error;

	memset(tx_buf, GOODIX_BERLIN_DEV_CONFIRM_VAL, sizeof(tx_buf));
	while (retry--) {
		error = regmap_raw_write(cd->regmap,
					 GOODIX_BERLIN_BOOTOPTION_ADDR,
					 tx_buf, sizeof(tx_buf));
		if (error)
			return error;

		error = regmap_raw_read(cd->regmap,
					GOODIX_BERLIN_BOOTOPTION_ADDR,
					rx_buf, sizeof(rx_buf));
		if (error)
			return error;

		if (!memcmp(tx_buf, rx_buf, sizeof(tx_buf)))
			return 0;

		usleep_range(5000, 5100);
	}

	dev_err(cd->dev, "device confirm failed, rx_buf: %*ph\n",
		(int)sizeof(rx_buf), rx_buf);

	return -EINVAL;
}

static int goodix_berlin_power_on(struct goodix_berlin_core *cd)
{
	int error;

	error = regulator_enable(cd->vddio);
	if (error) {
		dev_err(cd->dev, "Failed to enable vddio: %d\n", error);
		return error;
	}

	/* Vendor waits 3ms for VDDIO to settle */
	usleep_range(3000, 3100);

	error = regulator_enable(cd->avdd);
	if (error) {
		dev_err(cd->dev, "Failed to enable avdd: %d\n", error);
		goto err_vddio_disable;
	}

	/* Vendor waits 15ms for AVDD to settle */
	usleep_range(15000, 15100);

	gpiod_set_value_cansleep(cd->reset_gpio, 0);

	/* Vendor waits 4ms for Firmware to initialize */
	usleep_range(4000, 4100);

	error = goodix_berlin_dev_confirm(cd);
	if (error)
		goto err_dev_reset;

	/* Vendor waits 100ms for Firmware to fully boot */
	msleep(GOODIX_BERLIN_NORMAL_RESET_DELAY_MS);

	return 0;

err_dev_reset:
	gpiod_set_value_cansleep(cd->reset_gpio, 1);
	regulator_disable(cd->avdd);
err_vddio_disable:
	regulator_disable(cd->vddio);
	return error;
}

static void goodix_berlin_power_off(struct goodix_berlin_core *cd)
{
	gpiod_set_value_cansleep(cd->reset_gpio, 1);
	regulator_disable(cd->avdd);
	regulator_disable(cd->vddio);
}

static int goodix_berlin_read_version(struct goodix_berlin_core *cd)
{
	int error, attempt;

	/* Stock redwood brl_read_version retries three times: a bus read can
	 * complete before the firmware version block has a valid checksum.
	 */
	for (attempt = 0; attempt < 3; attempt++) {
		error = regmap_raw_read(cd->regmap, cd->ic_data->fw_version_info_addr,
					&cd->fw_version, sizeof(cd->fw_version));
		if (error) {
			if (attempt < 2)
				usleep_range(5000, 5100);
			continue;
		}
		if (goodix_berlin_checksum_valid((u8 *)&cd->fw_version,
						 sizeof(cd->fw_version))) {
			if (attempt)
				dev_info(cd->dev, "firmware version valid after %d reads\n",
					 attempt + 1);
			return 0;
		}
		error = -EINVAL;
		if (attempt < 2)
			usleep_range(10000, 11000);
	}
	dev_err(cd->dev, "invalid firmware version after 3 reads: %d, data=%*ph\n",
		error, (int)sizeof(cd->fw_version), &cd->fw_version);
	return error;
}

/* Only extract necessary data for runtime */
static int goodix_berlin_parse_ic_info(struct goodix_berlin_core *cd,
				       const u8 *data, u16 length)
{
	struct goodix_berlin_ic_info_misc *misc;
	unsigned int offset = 0;

	offset += sizeof(__le16); /* length */
	offset += sizeof(struct goodix_berlin_ic_info_version);
	offset += sizeof(struct goodix_berlin_ic_info_feature);

	/* IC_INFO Parameters, variable width structure */
	offset += 4 * sizeof(u8); /* drv_num, sen_num, button_num, force_num */
	if (offset >= length)
		goto invalid_offset;

#define ADVANCE_LE16_PARAMS()				\
	do {						\
		u8 param_num = data[offset++];		\
		offset += param_num * sizeof(__le16);	\
		if (offset >= length)			\
			goto invalid_offset;		\
	} while (0)
	ADVANCE_LE16_PARAMS(); /* active_scan_rate_num */
	ADVANCE_LE16_PARAMS(); /* mutual_freq_num*/
	ADVANCE_LE16_PARAMS(); /* self_tx_freq_num */
	ADVANCE_LE16_PARAMS(); /* self_rx_freq_num */
	ADVANCE_LE16_PARAMS(); /* stylus_freq_num */
#undef ADVANCE_LE16_PARAMS

	if (sizeof(*misc) > length - offset)
		goto invalid_offset;
	misc = (struct goodix_berlin_ic_info_misc *)&data[offset];
	cd->touch_data_addr = le32_to_cpu(misc->touch_data_addr);
	cd->cmd_addr = le32_to_cpu(misc->cmd_addr);
	cd->fw_buffer_addr = le32_to_cpu(misc->fw_buffer_addr);
	cd->fw_buffer_max_len = le16_to_cpu(misc->fw_buffer_max_len);
	cd->config_id = get_unaligned_le32(data + sizeof(__le16) +
		offsetof(struct goodix_berlin_ic_info_version, config_id));

	return 0;

invalid_offset:
	dev_err(cd->dev, "ic_info length is invalid (offset %d length %d)\n",
		offset, length);
	return -EINVAL;
}

static int goodix_berlin_read_ic_info(struct goodix_berlin_core *cd)
{
	u8 *afe_data __free(kfree) = NULL;
	__le16 length_raw;
	u16 length;
	int error;

	afe_data = kzalloc(GOODIX_BERLIN_IC_INFO_MAX_LEN, GFP_KERNEL);
	if (!afe_data)
		return -ENOMEM;

	error = regmap_raw_read(cd->regmap, cd->ic_data->ic_info_addr,
				&length_raw, sizeof(length_raw));
	if (error) {
		dev_err(cd->dev, "failed get ic info length, %d\n", error);
		return error;
	}

	length = le16_to_cpu(length_raw);
	if (length < sizeof(length_raw) || length >= GOODIX_BERLIN_IC_INFO_MAX_LEN) {
		dev_err(cd->dev, "invalid ic info length %d\n", length);
		return -EINVAL;
	}

	error = regmap_raw_read(cd->regmap, cd->ic_data->ic_info_addr, afe_data,
				length);
	if (error) {
		dev_err(cd->dev, "failed get ic info data, %d\n", error);
		return error;
	}

	/* check whether the data is valid (ex. bus default values) */
	if (goodix_berlin_is_dummy_data(cd, afe_data, length)) {
		dev_err(cd->dev, "fw info data invalid\n");
		return -EINVAL;
	}

	if (!goodix_berlin_checksum_valid(afe_data, length)) {
		dev_err(cd->dev, "fw info checksum error\n");
		return -EINVAL;
	}

	error = goodix_berlin_parse_ic_info(cd, afe_data, length);
	if (error)
		return error;

	/* check some key info */
	if (!cd->touch_data_addr) {
		dev_err(cd->dev, "touch_data_addr is null\n");
		return -EINVAL;
	}

	return 0;
}

static int goodix_berlin_get_ic_info(struct goodix_berlin_core *cd)
{
	int error, attempt;

	/* Stock brl_get_ic_info retries the complete length/data/checksum read. */
	for (attempt = 0; attempt < 3; attempt++) {
		error = goodix_berlin_read_ic_info(cd);
		if (!error)
			return 0;
		if (attempt < 2)
			usleep_range(5000, 5100);
	}
	return error;
}

static int goodix_berlin_get_remaining_contacts(struct goodix_berlin_core *cd,
						int n)
{
	size_t offset = 2 * GOODIX_BERLIN_TOUCH_SIZE +
				GOODIX_BERLIN_CHECKSUM_SIZE;
	u32 addr = cd->touch_data_addr + GOODIX_BERLIN_HEADER_SIZE + offset;
	int error;

	error = regmap_raw_read(cd->regmap, addr,
				&cd->event.data[offset],
				(n - 2) * GOODIX_BERLIN_TOUCH_SIZE);
	if (error) {
		dev_err_ratelimited(cd->dev, "failed to get touch data, %d\n",
				    error);
		return error;
	}

	return 0;
}

/*
 * redwood: with a charger in, the chip reports ghost contacts on the top sensor
 * row (y 40-52 px, mostly beside the camera hole). They stay on that row or
 * jump down within 4 frames; a real pull-down keeps moving. A contact that
 * starts in the top strip is reported only after 5 frames and 60 px of
 * downward travel, first at its start point so SystemUI sees a status bar
 * pull. Nothing on the panel's top 6 mm takes taps in portrait.
 */
#define GOODIX_BERLIN_EDGE_Y		600	/* 60 px, raw units are 0.1 px */
#define GOODIX_BERLIN_EDGE_TRAVEL	600
#define GOODIX_BERLIN_EDGE_FRAMES	5

/*
 * redwood: on a charger the chip also makes ghost contacts anywhere on the
 * panel that move 100-330 px between their first and second frame (8 ms),
 * then slide to fixed spots. A finger, even a fast flick, moved at most 75 px
 * there in every recording. A new contact is reported at once (waiting for the
 * second frame made every tap 8 ms late in games); if it then jumps more than
 * 90 px it is cancelled as a palm and dropped until lift. Contacts that
 * start at the bottom or side edges (navigation gestures enter moving) are
 * not checked.
 */
#define GOODIX_BERLIN_JUMP		900	/* 90 px */
#define GOODIX_BERLIN_GESTURE_Y		23000	/* bottom 100 px */
#define GOODIX_BERLIN_GESTURE_X		400	/* left/right 40 px */
#define GOODIX_BERLIN_MAX_X		10800

/*
 * Repeated four-finger gestures can trip the reset during normal use.
 * Count new arrivals at five or more contacts. Independent jump hits
 * still catch smaller bursts. Keep the three-hit window and cooldown.
 */
#define GOODIX_BERLIN_BURST_FINGERS	5
#define GOODIX_BERLIN_BURST_HITS	3
#define GOODIX_BERLIN_BURST_WINDOW	(3 * HZ)
#define GOODIX_BERLIN_BURST_GAP		(5 * HZ)

static void goodix_berlin_burst_hit(struct goodix_berlin_core *cd)
{
	unsigned long now = jiffies;

	if (!cd->burst_hits ||
	    time_after(now, cd->burst_start + GOODIX_BERLIN_BURST_WINDOW)) {
		cd->burst_start = now;
		cd->burst_hits = 0;
	}
	if (++cd->burst_hits >= GOODIX_BERLIN_BURST_HITS &&
	    (!cd->burst_reset ||
	     time_after(now, cd->burst_reset + GOODIX_BERLIN_BURST_GAP)))
		cd->burst_pending = true;
}

/*
 * redwood: in its locked-up state the chip can also report the same 4-9 contacts
 * at fixed spots with no new arrivals, which the burst count never sees. Four or
 * more contacts that all stay within 3 px for 5 s: reset the chip.
 */
#define GOODIX_BERLIN_STILL_FINGERS	4
#define GOODIX_BERLIN_STILL_MOVE	30	/* 3 px */
#define GOODIX_BERLIN_STILL_TIME	(5 * HZ)

static void goodix_berlin_still_check(struct goodix_berlin_core *cd,
				      const struct goodix_berlin_touch *t, int n,
				      unsigned long seen)
{
	bool moved = seen != cd->still_ids;
	int i, id;

	if (hweight_long(seen) < GOODIX_BERLIN_STILL_FINGERS) {
		cd->still_ids = 0;
		return;
	}
	for (i = 0; i < n && !moved; i++) {
		id = FIELD_GET(GOODIX_BERLIN_TOUCH_ID_MASK, t[i].status);
		if (id < GOODIX_BERLIN_MAX_TOUCH && test_bit(id, &seen))
			moved = abs(le16_to_cpu(t[i].x) - cd->still_x[id]) > GOODIX_BERLIN_STILL_MOVE ||
				abs(le16_to_cpu(t[i].y) - cd->still_y[id]) > GOODIX_BERLIN_STILL_MOVE;
	}
	if (moved) {
		for (i = 0; i < n; i++) {
			id = FIELD_GET(GOODIX_BERLIN_TOUCH_ID_MASK, t[i].status);
			if (id >= GOODIX_BERLIN_MAX_TOUCH)
				continue;
			cd->still_x[id] = le16_to_cpu(t[i].x);
			cd->still_y[id] = le16_to_cpu(t[i].y);
		}
		cd->still_ids = seen;
		cd->still_since = jiffies;
	} else if (time_after(jiffies, cd->still_since + GOODIX_BERLIN_STILL_TIME)) {
		cd->still_ids = 0;
		cd->burst_pending = true;
	}
}

#define GOODIX_BERLIN_CFG_ID_OFFSET	30

/* true: hold the contact back; *start: report it at its start point */
static bool goodix_berlin_edge_hold(struct goodix_berlin_core *cd, u8 id,
				    u16 x, u16 y, bool *start)
{
	*start = false;

	if (!test_bit(id, &cd->edge_seen)) {
		/* new contact */
		cd->edge_x0[id] = x;
		cd->edge_y0[id] = y;
		cd->edge_frames[id] = 0;
		if (y < GOODIX_BERLIN_EDGE_Y) {
			__set_bit(id, &cd->edge_held);
		} else if (y < GOODIX_BERLIN_GESTURE_Y &&
			   x >= GOODIX_BERLIN_GESTURE_X &&
			   x <= GOODIX_BERLIN_MAX_X - GOODIX_BERLIN_GESTURE_X) {
			__set_bit(id, &cd->jump_held);
			return false;
		} else {
			return false;
		}
	}

	if (test_bit(id, &cd->ghost))
		return true;

	if (test_bit(id, &cd->jump_held)) {
		int dx = x - cd->edge_x0[id], dy = y - cd->edge_y0[id];

		__clear_bit(id, &cd->jump_held);
		if (dx * dx + dy * dy > GOODIX_BERLIN_JUMP * GOODIX_BERLIN_JUMP) {
			__set_bit(id, &cd->ghost);
			goodix_berlin_burst_hit(cd);
			return true;
		}
		return false;
	}

	if (!test_bit(id, &cd->edge_held))
		return false;

	if (cd->edge_frames[id] < U8_MAX)
		cd->edge_frames[id]++;
	if (cd->edge_frames[id] >= GOODIX_BERLIN_EDGE_FRAMES &&
	    y >= cd->edge_y0[id] + GOODIX_BERLIN_EDGE_TRAVEL) {
		__clear_bit(id, &cd->edge_held);
		*start = true;
		return false;
	}

	return true;
}

static void goodix_berlin_report_state(struct goodix_berlin_core *cd, int n)
{
	unsigned long seen = 0, fresh;
	/* the original panel has no ghosts: report it unfiltered */
	bool filter = cd->config_id !=
		get_unaligned_le32(goodix_berlin_cfg_m20 + GOODIX_BERLIN_CFG_ID_OFFSET);
	unsigned long ghost = cd->ghost;
	bool held, start = false;
	struct goodix_berlin_touch *touch_data =
			(struct goodix_berlin_touch *)cd->event.data;
	struct goodix_berlin_touch *t;
	int i;
	u8 type, id;

	for (i = 0; i < n; i++) {
		t = &touch_data[i];

		type = FIELD_GET(GOODIX_BERLIN_POINT_TYPE_MASK, t->status);
		if (type == GOODIX_BERLIN_POINT_TYPE_STYLUS ||
		    type == GOODIX_BERLIN_POINT_TYPE_STYLUS_HOVER) {
			dev_warn_once(cd->dev, "Stylus event type not handled\n");
			continue;
		}

		id = FIELD_GET(GOODIX_BERLIN_TOUCH_ID_MASK, t->status);
		if (id >= GOODIX_BERLIN_MAX_TOUCH) {
			dev_warn_ratelimited(cd->dev, "invalid finger id %d\n", id);
			continue;
		}

		__set_bit(id, &seen);
		held = filter &&
		       goodix_berlin_edge_hold(cd, id, __le16_to_cpu(t->x),
					       __le16_to_cpu(t->y), &start);
		__set_bit(id, &cd->edge_seen);
		if (held && !(cd->ghost & ~ghost & BIT(id)))
			continue;

		input_mt_slot(cd->input_dev, id);
		if (held) {
			/* already reported: Android cancels a palm, a lift would be a tap */
			input_mt_report_slot_state(cd->input_dev, MT_TOOL_PALM, true);
			continue;
		}
		input_mt_report_slot_state(cd->input_dev, MT_TOOL_FINGER, true);

		if (start)
			touchscreen_report_pos(cd->input_dev, &cd->props,
					       cd->edge_x0[id], cd->edge_y0[id],
					       true);
		else
			touchscreen_report_pos(cd->input_dev, &cd->props,
					       __le16_to_cpu(t->x),
					       __le16_to_cpu(t->y), true);
		input_report_abs(cd->input_dev, ABS_MT_TOUCH_MAJOR,
				 __le16_to_cpu(t->w));
	}

	fresh = seen & ~cd->edge_seen_prev;
	if (fresh && hweight_long(seen) >= GOODIX_BERLIN_BURST_FINGERS)
		goodix_berlin_burst_hit(cd);
	cd->edge_seen_prev = seen;
	goodix_berlin_still_check(cd, touch_data, n, seen);

	/* lifted contacts start over */
	cd->edge_seen &= seen;
	cd->edge_held &= seen;
	cd->jump_held &= seen;
	cd->ghost &= seen;

	input_mt_sync_frame(cd->input_dev);
	input_sync(cd->input_dev);
}

static void goodix_berlin_touch_handler(struct goodix_berlin_core *cd)
{
	u8 touch_num;
	int error;

	touch_num = FIELD_GET(GOODIX_BERLIN_TOUCH_COUNT_MASK,
			      cd->event.hdr.request_type);
	if (touch_num > GOODIX_BERLIN_MAX_TOUCH) {
		dev_warn(cd->dev, "invalid touch num %d\n", touch_num);
		return;
	}

	if (!cd->full_frame && touch_num > 2) {
		/* read additional contact data if more than 2 touch events */
		error = goodix_berlin_get_remaining_contacts(cd, touch_num);
		if (error)
			return;
	}

	if (touch_num) {
		int len = touch_num * GOODIX_BERLIN_TOUCH_SIZE +
			  GOODIX_BERLIN_CHECKSUM_SIZE;
		if (!goodix_berlin_checksum_valid(cd->event.data, len)) {
			dev_err(cd->dev, "touch data checksum error: %*ph\n",
				len, cd->event.data);
			return;
		}
	}

	goodix_berlin_report_state(cd, touch_num);
}

/* a reset or power-off never reports the lift: do it here, or the contact stays down */
static void goodix_berlin_lift_all(struct goodix_berlin_core *cd)
{
	int i;

	for (i = 0; i < GOODIX_BERLIN_MAX_TOUCH; i++) {
		input_mt_slot(cd->input_dev, i);
		input_mt_report_slot_inactive(cd->input_dev);
	}
	input_mt_sync_frame(cd->input_dev);
	input_sync(cd->input_dev);

	cd->edge_seen = cd->edge_seen_prev = 0;
	cd->edge_held = cd->jump_held = cd->ghost = 0;
	cd->burst_pending = false;
	cd->burst_hits = 0;
	cd->still_ids = 0;
}

static int goodix_berlin_request_handle_reset(struct goodix_berlin_core *cd)
{
	goodix_berlin_lift_all(cd);

	mutex_lock(&cd->charger_lock);
	gpiod_set_value_cansleep(cd->reset_gpio, 1);
	usleep_range(2000, 2100);
	gpiod_set_value_cansleep(cd->reset_gpio, 0);

	msleep(GOODIX_BERLIN_NORMAL_RESET_DELAY_MS);

	cd->charger_sent = -1;
	cd->cfg_needed = true;
	mutex_unlock(&cd->charger_lock);
	schedule_work(&cd->charger_work);

	return 0;
}

/* checksums of the header and, when they came with it, of the reported points */
static bool goodix_berlin_event_valid(struct goodix_berlin_core *cd)
{
	const struct goodix_berlin_header *hdr = &cd->event.hdr;
	u8 n = FIELD_GET(GOODIX_BERLIN_TOUCH_COUNT_MASK, hdr->request_type);

	if (!goodix_berlin_checksum_valid((const u8 *)hdr, GOODIX_BERLIN_HEADER_SIZE))
		return false;
	if (!cd->full_frame || !(hdr->status & GOODIX_BERLIN_TOUCH_EVENT) ||
	    !n || n > GOODIX_BERLIN_MAX_TOUCH)
		return true;
	return goodix_berlin_checksum_valid(cd->event.data,
					    n * GOODIX_BERLIN_TOUCH_SIZE +
					    GOODIX_BERLIN_CHECKSUM_SIZE);
}

static irqreturn_t goodix_berlin_irq(int irq, void *data)
{
	struct goodix_berlin_core *cd = data;
	int error, tries = 0;

	/*
	 * GT9916 can return the previous read address on the next IRQ.
	 * Keep the address fixed, as in the Xiaomi 90-byte event read.
	 * Validate only the reported points and their trailing checksum.
	 */
	static_assert(sizeof(cd->event) == 90);
again:
	error = regmap_raw_read(cd->regmap, cd->touch_data_addr, &cd->event,
				cd->full_frame ? sizeof(cd->event) :
				GOODIX_BERLIN_HEADER_SIZE + 2 * GOODIX_BERLIN_TOUCH_SIZE +
				GOODIX_BERLIN_CHECKSUM_SIZE);
	if (error) {
		dev_warn_ratelimited(cd->dev,
				     "failed get event head data: %d\n", error);
		goto out;
	}

	if (cd->event.hdr.status == 0)
		goto out;

	/* clearing a frame that was only read badly loses it; a lost lift is a stuck contact */
	if (!goodix_berlin_event_valid(cd) && ++tries < 3)
		goto again;

	if (!goodix_berlin_checksum_valid((u8 *)&cd->event.hdr,
					  GOODIX_BERLIN_HEADER_SIZE)) {
		dev_warn_ratelimited(cd->dev,
				     "touch head checksum error: %*ph\n",
				     (int)GOODIX_BERLIN_HEADER_SIZE,
				     &cd->event.hdr);
		goto out_clear;
	}

	if (cd->event.hdr.status & GOODIX_BERLIN_TOUCH_EVENT)
		goodix_berlin_touch_handler(cd);

	if (cd->event.hdr.status & GOODIX_BERLIN_REQUEST_EVENT) {
		switch (cd->event.hdr.request_type) {
		case GOODIX_BERLIN_REQUEST_CODE_RESET:
			if (cd->reset_gpio)
				goodix_berlin_request_handle_reset(cd);
			break;

		default:
			dev_warn(cd->dev, "unsupported request code 0x%x\n",
				 cd->event.hdr.request_type);
		}
	}


out_clear:
	/* Clear up status field */
	regmap_write(cd->regmap, cd->touch_data_addr, 0);

	if (cd->burst_pending && cd->reset_gpio) {
		cd->burst_reset = jiffies;
		dev_info(cd->dev, "ghost contacts, resetting the chip\n");
		goodix_berlin_request_handle_reset(cd);
	}

out:
	return IRQ_HANDLED;
}

static int goodix_berlin_input_dev_config(struct goodix_berlin_core *cd,
					  const struct input_id *id)
{
	struct input_dev *input_dev;
	int error;

	input_dev = devm_input_allocate_device(cd->dev);
	if (!input_dev)
		return -ENOMEM;

	cd->input_dev = input_dev;
	input_set_drvdata(input_dev, cd);

	input_dev->name = "Goodix Berlin Capacitive TouchScreen";
	input_dev->phys = "input/ts";

	input_dev->id = *id;

	input_set_abs_params(cd->input_dev, ABS_MT_POSITION_X,
			     0, SZ_64K - 1, 0, 0);
	input_set_abs_params(cd->input_dev, ABS_MT_POSITION_Y,
			     0, SZ_64K - 1, 0, 0);
	input_set_abs_params(cd->input_dev, ABS_MT_TOUCH_MAJOR, 0, 255, 0, 0);
	input_set_abs_params(cd->input_dev, ABS_MT_TOOL_TYPE, 0, MT_TOOL_MAX, 0, 0);

	touchscreen_parse_properties(cd->input_dev, true, &cd->props);

	error = input_mt_init_slots(cd->input_dev, GOODIX_BERLIN_MAX_TOUCH,
				    INPUT_MT_DIRECT | INPUT_MT_DROP_UNUSED);
	if (error)
		return error;

	error = input_register_device(cd->input_dev);
	if (error)
		return error;

	return 0;
}

/*
 * Sleep command as sent by the vendor driver (state, 0, len, cmd 0x84,
 * le16 checksum). The IC stays powered; a reset pulse wakes it.
 */
static const u8 goodix_berlin_sleep_cmd[] = { 0x00, 0x00, 0x04, 0x84, 0x88, 0x00 };

/* Vendor brl_charger_on(): state 0, ack 0, len 5, cmd 0xAF, data on/off, le16 checksum */
static int goodix_berlin_send_charger(struct goodix_berlin_core *cd, bool on)
{
	u8 cmd[7] = { 0x00, 0x00, 0x05, 0xAF, on, 0, 0 };
	u16 sum = 0x05 + 0xAF + on;

	if (!cd->cmd_addr)
		return -ENODEV;
	put_unaligned_le16(sum, &cmd[5]);
	return regmap_raw_write(cd->regmap, cd->cmd_addr, cmd, sizeof(cmd));
}

static bool goodix_berlin_usb_online(void)
{
	static const char * const names[] = { "usb", "dc", "wireless" };
	union power_supply_propval val;
	struct power_supply *psy;
	bool online = false;
	int i;

	for (i = 0; i < ARRAY_SIZE(names) && !online; i++) {
		psy = power_supply_get_by_name(names[i]);
		if (!psy)
			continue;
		if (!power_supply_get_property(psy, POWER_SUPPLY_PROP_ONLINE, &val))
			online = val.intval;
		power_supply_put(psy);
	}
	return online;
}

/*
 * redwood: stock brl_send_config(). The chip boots with the config in its flash
 * (0x63806638 on this phone); stock and 5.4 send the ROM config (0x637f8483)
 * at boot. A reset drops it, so it is sent again after every reset here.
 */
#define GOODIX_BERLIN_CFG_START		0x04
#define GOODIX_BERLIN_CFG_WRITE		0x05
#define GOODIX_BERLIN_CFG_EXIT		0x06
#define GOODIX_BERLIN_CMD_OK		0x80

/* stock brl_send_cmd() + wait_cmd_status(): 16-byte command, ack OK, 40 ms, then state PASS */
static int goodix_berlin_cfg_cmd(struct goodix_berlin_core *cd, u8 cmd)
{
	u8 buf[16] = { 0x00, 0x00, 0x04, cmd, 0x04 + cmd, 0x00 };
	u8 ack[16];
	int error, retry, i;

	for (retry = 0; retry < 6; retry++) {
		error = regmap_raw_write(cd->regmap, cd->cmd_addr, buf, sizeof(buf));
		if (error)
			return error;
		for (i = 0; i < 6; i++) {
			error = regmap_raw_read(cd->regmap, cd->cmd_addr, ack, sizeof(ack));
			if (error)
				return error;
			if (ack[1] == GOODIX_BERLIN_CMD_OK)
				goto acked;
			if (ack[1] == 0x02 || ack[1] == 0x00) {	/* busy / not yet */
				usleep_range(1000, 1100);
				continue;
			}
			usleep_range(1000, 1100);
			break;
		}
	}
	dev_warn(cd->dev, "config cmd 0x%02x: no ack (0x%02x)\n", cmd, ack[1]);
	return -EIO;

acked:
	msleep(40);
	for (i = 0; i < 20; i++) {
		error = regmap_raw_read(cd->regmap, cd->cmd_addr, ack, sizeof(ack));
		if (!error && ack[0] == GOODIX_BERLIN_CMD_OK)
			return 0;
		msleep(20);
	}
	dev_warn(cd->dev, "config cmd 0x%02x: state 0x%02x ack 0x%02x\n",
		 cmd, ack[0], ack[1]);
	return -ETIMEDOUT;
}

static int goodix_berlin_send_config(struct goodix_berlin_core *cd)
{
	const u8 *cfg = goodix_berlin_cfg_m20;
	size_t len = sizeof(goodix_berlin_cfg_m20);
	u32 id = get_unaligned_le32(cfg + GOODIX_BERLIN_CFG_ID_OFFSET);
	int error, exit_error;

	if (!cd->cmd_addr || !cd->fw_buffer_addr || len > cd->fw_buffer_max_len)
		return -EINVAL;

	u8 *back __free(kfree) = kzalloc(len, GFP_KERNEL);
	if (!back)
		return -ENOMEM;

	error = goodix_berlin_cfg_cmd(cd, GOODIX_BERLIN_CFG_START);
	if (!error)
		error = regmap_raw_write(cd->regmap, cd->fw_buffer_addr, cfg, len);
	if (!error) {
		regmap_raw_read(cd->regmap, cd->fw_buffer_addr, back, len);
		error = regmap_raw_read(cd->regmap, cd->fw_buffer_addr, back, len);
		if (!error && memcmp(cfg, back, len))
			error = -EIO;
	}
	if (!error)
		error = goodix_berlin_cfg_cmd(cd, GOODIX_BERLIN_CFG_WRITE);

	exit_error = goodix_berlin_cfg_cmd(cd, GOODIX_BERLIN_CFG_EXIT);
	if (!error)
		error = exit_error;
	if (error) {
		dev_warn(cd->dev, "config 0x%x not sent: %d\n", id, error);
		return error;
	}

	msleep(100);
	dev_info(cd->dev, "config 0x%x sent (chip had 0x%x)\n", id, cd->config_id);
	cd->config_id = id;
	return 0;
}

static void goodix_berlin_charger_work(struct work_struct *work)
{
	struct goodix_berlin_core *cd =
		container_of(work, struct goodix_berlin_core, charger_work);
	bool on = goodix_berlin_usb_online();
	bool cfg = READ_ONCE(cd->cfg_needed);
	int error, i;

	/*
	 * Before the lock, as in suspend: disable_irq() waits for the irq thread,
	 * which takes charger_lock to reset the chip.
	 */
	if (cfg)
		disable_irq(cd->irq);
	mutex_lock(&cd->charger_lock);
	if (cd->suspended)
		goto out_unlock;
	if (cd->cfg_needed) {
		if (!cfg)	/* reset just now: it queued this work again */
			goto out_unlock;
		cd->cfg_needed = false;
		for (i = 0; i < 3 && goodix_berlin_send_config(cd); i++)
			msleep(50);
		/* leave the event address as the last one read, see goodix_berlin_irq() */
		regmap_raw_read(cd->regmap, cd->touch_data_addr, &cd->event,
				GOODIX_BERLIN_HEADER_SIZE);
	}
	if (cd->charger_sent == on)
		goto out_unlock;
	error = goodix_berlin_send_charger(cd, on);
	if (error) {
		dev_warn(cd->dev, "charger mode %d failed: %d\n", on, error);
		goto out_unlock;
	}
	cd->charger_sent = on;
	dev_info(cd->dev, "charger mode %s\n", on ? "on" : "off");

out_unlock:
	mutex_unlock(&cd->charger_lock);
	if (cfg)
		enable_irq(cd->irq);
}

static int goodix_berlin_psy_notify(struct notifier_block *nb,
				    unsigned long event, void *data)
{
	struct goodix_berlin_core *cd =
		container_of(nb, struct goodix_berlin_core, psy_nb);

	if (event == PSY_EVENT_PROP_CHANGED)
		schedule_work(&cd->charger_work);
	return NOTIFY_DONE;
}

static void goodix_berlin_psy_unreg(void *data)
{
	struct goodix_berlin_core *cd = data;

	power_supply_unreg_notifier(&cd->psy_nb);
	cancel_work_sync(&cd->charger_work);
}

static int goodix_berlin_wake_reset(struct goodix_berlin_core *cd)
{
	/*
	 * Vendor brl_resume(): 2ms reset pulse, then no bus access for the full
	 * 100ms firmware boot. Verify with a read-only firmware version read
	 * rather than writing the boot option register to a running firmware.
	 */
	gpiod_set_value_cansleep(cd->reset_gpio, 1);
	usleep_range(2000, 2100);
	gpiod_set_value_cansleep(cd->reset_gpio, 0);
	msleep(GOODIX_BERLIN_NORMAL_RESET_DELAY_MS);

	return goodix_berlin_read_version(cd);
}

static int goodix_berlin_sleep(struct device *dev)
{
	struct goodix_berlin_core *cd = dev_get_drvdata(dev);
	int error;

	/* the last resume failed: power and irq are still off */
	if (cd->suspended)
		return 0;

	disable_irq(cd->irq);
	goodix_berlin_lift_all(cd);
	mutex_lock(&cd->charger_lock);
	cd->suspended = true;

	if (cd->sleep_enable && cd->cmd_addr && cd->reset_gpio) {
		error = regmap_raw_write(cd->regmap, cd->cmd_addr,
					 goodix_berlin_sleep_cmd,
					 sizeof(goodix_berlin_sleep_cmd));
		if (!error) {
			cd->asleep = true;
			goto out_unlock;
		}
		dev_warn(dev, "sleep command failed (%d), powering off\n", error);
	}

	goodix_berlin_power_off(cd);

out_unlock:
	mutex_unlock(&cd->charger_lock);
	return 0;
}

static int goodix_berlin_wake(struct device *dev)
{
	struct goodix_berlin_core *cd = dev_get_drvdata(dev);
	int error, tries;

	mutex_lock(&cd->charger_lock);
	if (cd->asleep) {
		cd->asleep = false;
		error = goodix_berlin_wake_reset(cd);
		if (!error) {
			dev_info(dev, "woke from sleep mode\n");
			goto ready;
		}
		/* Fall back to a full power cycle with a real off time */
		dev_warn(dev, "wake from sleep failed (%d), power cycling\n", error);
		goodix_berlin_power_off(cd);
		msleep(50);
	}

	for (tries = 0; tries < 3; tries++) {
		error = goodix_berlin_power_on(cd);
		if (!error)
			break;
		msleep(50);
	}
	if (error) {
		mutex_unlock(&cd->charger_lock);
		return error;
	}

ready:
	cd->charger_sent = -1;
	/* Like Vajra, restore charger state without a config upload on wake. */
	cd->cfg_needed = !cd->full_frame;
	cd->suspended = false;
	mutex_unlock(&cd->charger_lock);
	enable_irq(cd->irq);
	schedule_work(&cd->charger_work);

	return 0;
}

/* Device PM and the panel worker both hold the SPI device lock. */
static int goodix_berlin_sync_sleep(struct device *dev)
{
	struct goodix_berlin_core *cd = dev_get_drvdata(dev);
	bool sleep = cd->panel_blank || cd->system_sleep;

	if (sleep == cd->suspended)
		return 0;
	return sleep ? goodix_berlin_sleep(dev) : goodix_berlin_wake(dev);
}

static int goodix_berlin_suspend(struct device *dev)
{
	struct goodix_berlin_core *cd = dev_get_drvdata(dev);

	cd->system_sleep = true;
	return goodix_berlin_sync_sleep(dev);
}

static int goodix_berlin_resume(struct device *dev)
{
	struct goodix_berlin_core *cd = dev_get_drvdata(dev);

	cd->system_sleep = false;
	return goodix_berlin_sync_sleep(dev);
}

int goodix_berlin_panel_blank(struct device *dev, bool blank)
{
	struct goodix_berlin_core *cd;
	int ret = -ENODEV;

	device_lock(dev);
	if (dev->driver && dev->driver->pm == &goodix_berlin_pm_ops) {
		cd = dev_get_drvdata(dev);
		if (cd && cd->full_frame) {
			cd->panel_blank = blank;
			ret = goodix_berlin_sync_sleep(dev);
		}
	}
	device_unlock(dev);
	return ret;
}
EXPORT_SYMBOL_GPL(goodix_berlin_panel_blank);

EXPORT_GPL_SIMPLE_DEV_PM_OPS(goodix_berlin_pm_ops,
			     goodix_berlin_suspend, goodix_berlin_resume);

static void goodix_berlin_power_off_act(void *data)
{
	struct goodix_berlin_core *cd = data;

	goodix_berlin_power_off(cd);
}

static ssize_t registers_read(struct file *filp, struct kobject *kobj,
			      const struct bin_attribute *bin_attr,
			      char *buf, loff_t off, size_t count)
{
	struct device *dev = kobj_to_dev(kobj);
	struct goodix_berlin_core *cd = dev_get_drvdata(dev);
	int error;

	error = regmap_raw_read(cd->regmap, off, buf, count);

	return error ? error : count;
}

static ssize_t registers_write(struct file *filp, struct kobject *kobj,
			       const struct bin_attribute *bin_attr,
			       char *buf, loff_t off, size_t count)
{
	struct device *dev = kobj_to_dev(kobj);
	struct goodix_berlin_core *cd = dev_get_drvdata(dev);
	int error;

	error = regmap_raw_write(cd->regmap, off, buf, count);

	return error ? error : count;
}

static const BIN_ATTR_ADMIN_RW(registers, 0);

static const struct bin_attribute *const goodix_berlin_bin_attrs[] = {
	&bin_attr_registers,
	NULL,
};

static const struct attribute_group goodix_berlin_attr_group = {
	.bin_attrs = goodix_berlin_bin_attrs,
};

const struct attribute_group *goodix_berlin_groups[] = {
	&goodix_berlin_attr_group,
	NULL,
};
EXPORT_SYMBOL_GPL(goodix_berlin_groups);

int goodix_berlin_probe(struct device *dev, int irq, const struct input_id *id,
			struct regmap *regmap,
			const struct goodix_berlin_ic_data *ic_data)
{
	struct goodix_berlin_core *cd;
	int error;

	if (irq <= 0) {
		dev_err(dev, "Missing interrupt number\n");
		return -EINVAL;
	}

	cd = devm_kzalloc(dev, sizeof(*cd), GFP_KERNEL);
	if (!cd)
		return -ENOMEM;

	cd->dev = dev;
	cd->regmap = regmap;
	cd->irq = irq;
	cd->ic_data = ic_data;
	cd->full_frame = of_device_is_compatible(dev->of_node, "goodix,gt9916");
	/* Use the full power sequence on Redwood after a warm-resume reset. */
	cd->sleep_enable = !of_machine_is_compatible("xiaomi,redwood") &&
		device_property_read_bool(dev, "goodix,sleep-enable");

	cd->reset_gpio = devm_gpiod_get_optional(dev, "reset", GPIOD_OUT_HIGH);
	if (IS_ERR(cd->reset_gpio))
		return dev_err_probe(dev, PTR_ERR(cd->reset_gpio),
				     "Failed to request reset gpio\n");

	cd->avdd = devm_regulator_get(dev, "avdd");
	if (IS_ERR(cd->avdd))
		return dev_err_probe(dev, PTR_ERR(cd->avdd),
				     "Failed to request avdd regulator\n");

	cd->vddio = devm_regulator_get(dev, "vddio");
	if (IS_ERR(cd->vddio))
		return dev_err_probe(dev, PTR_ERR(cd->vddio),
				     "Failed to request vddio regulator\n");

	error = goodix_berlin_power_on(cd);
	if (error) {
		dev_err(dev, "failed power on");
		return error;
	}

	error = devm_add_action_or_reset(dev, goodix_berlin_power_off_act, cd);
	if (error)
		return error;

	error = goodix_berlin_read_version(cd);
	if (error) {
		dev_err(dev, "failed to get version info");
		return error;
	}

	error = goodix_berlin_get_ic_info(cd);
	if (error) {
		dev_err(dev, "invalid ic info, abort");
		return error;
	}

	error = goodix_berlin_input_dev_config(cd, id);
	if (error) {
		dev_err(dev, "failed set input device");
		return error;
	}

	mutex_init(&cd->charger_lock);
	cd->charger_sent = -1;
	cd->cfg_needed = true;
	INIT_WORK(&cd->charger_work, goodix_berlin_charger_work);
	cd->psy_nb.notifier_call = goodix_berlin_psy_notify;
	error = power_supply_reg_notifier(&cd->psy_nb);
	if (error)
		return error;
	error = devm_add_action_or_reset(dev, goodix_berlin_psy_unreg, cd);
	if (error)
		return error;

	error = devm_request_threaded_irq(dev, cd->irq, NULL, goodix_berlin_irq,
					  IRQF_ONESHOT, "goodix-berlin", cd);
	if (error) {
		dev_err(dev, "request threaded irq failed: %d\n", error);
		return error;
	}

	dev_set_drvdata(dev, cd);

	schedule_work(&cd->charger_work);

	dev_dbg(dev, "Goodix Berlin %s Touchscreen Controller",
		cd->fw_version.patch_pid);

	return 0;
}
EXPORT_SYMBOL_GPL(goodix_berlin_probe);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Goodix Berlin Core Touchscreen driver");
MODULE_AUTHOR("Neil Armstrong <neil.armstrong@linaro.org>");
MODULE_VERSION("redwood-128");
