// SPDX-License-Identifier: GPL-2.0-only
/*
 * redwood m4: /sys/devices/soc0 for the ROM's HALs. The QTI audio HAL blocks
 * on the socinfo sysfs (ro.vendor.qti.soc_name never sets) and logs
 * "Cannot open soc id file" without /sys/devices/soc0/soc_id. The stock SMEM
 * socinfo (vajra-5.4 drivers/soc/qcom/socinfo.c) needs SMEM this kernel does
 * not map, so this is a static stand-in with the values the DT and the stock
 * tables give: qcom,msm-id = <0x1db ...> is soc id 475, which vajra's
 * soc_id[] names "YUPIK". The other names match the stock sysfs attributes;
 * the numeric/string values are the obvious placeholders of the stock
 * getters (vajra prints 0 / 0x0 / "0x0" when SMEM is absent).
 */
#include <linux/init.h>
#include <linux/module.h>
#include <linux/sys_soc.h>

#define REDWOOD_SOC_ID		"475"
#define REDWOOD_SOC_MACHINE	"YUPIK"
#define REDWOOD_SOC_FAMILY	"QTA"
#define REDWOOD_SOC_REVISION	"0.0"
#define REDWOOD_SOC_SERIAL	"0x0"
#define REDWOOD_RAW_DEVICE_FAMILY "0x0"
#define REDWOOD_HW_PLAT_SUBTYPE	"0"
#define REDWOOD_SOC_VENDOR	"Qualcomm"
#define REDWOOD_SOC_FOUNDRY	"TSMC"
/* stock vajra socinfo.c hw_platform[HW_PLATFORM_IDP]: libacdbloader picks
 * /vendor/etc/acdbdata/<value>/ (stock fs has IDP/lahaina-yupikidp-snd-card
 * with IDP_Yupik_*.acdb for our lahaina-yupikidp-snd-card; stock DT root
 * compatible is "qcom,yupik-idp","qcom,idp") */
#define REDWOOD_HW_PLATFORM	"IDP"
/* boot54: the ADSP sensor registry reads these three over FastRPC (sscrpcd apps_std stat/fopen) and
 * failed on 6.18. Values read from the ROM's /sys/devices/soc0 (5.4, 2026-11-07); note the ROM says
 * hw_platform QRD, we keep IDP above for the audio ACDB path. */
#define REDWOOD_PLATFORM_VERSION	"65536"
#define REDWOOD_PLATFORM_SUBTYPE	"QRD"
#define REDWOOD_PLATFORM_SUBTYPE_ID	"0"

/* sysfs attributes that soc_device_register() does not create itself */
#define SOCINFO_ATTR(param, value)					\
	static ssize_t param##_show(struct device *dev,			\
				    struct device_attribute *attr,	\
				    char *buf)				\
	{								\
		return sysfs_emit(buf, "%s\n", value);			\
	}								\
	static DEVICE_ATTR(param, 0444, param##_show, NULL)

SOCINFO_ATTR(soc_family, REDWOOD_SOC_FAMILY);
SOCINFO_ATTR(raw_device_family, REDWOOD_RAW_DEVICE_FAMILY);
SOCINFO_ATTR(hw_plat_subtype, REDWOOD_HW_PLAT_SUBTYPE);
SOCINFO_ATTR(vendor, REDWOOD_SOC_VENDOR);
SOCINFO_ATTR(foundry, REDWOOD_SOC_FOUNDRY);
SOCINFO_ATTR(machine_name, REDWOOD_SOC_MACHINE);
SOCINFO_ATTR(hw_platform, REDWOOD_HW_PLATFORM);
SOCINFO_ATTR(platform_version, REDWOOD_PLATFORM_VERSION);
SOCINFO_ATTR(platform_subtype, REDWOOD_PLATFORM_SUBTYPE);
SOCINFO_ATTR(platform_subtype_id, REDWOOD_PLATFORM_SUBTYPE_ID);

static struct attribute *redwood_soc_attrs[] = {
	&dev_attr_soc_family.attr,
	&dev_attr_raw_device_family.attr,
	&dev_attr_hw_plat_subtype.attr,
	&dev_attr_vendor.attr,
	&dev_attr_foundry.attr,
	&dev_attr_machine_name.attr,
	&dev_attr_hw_platform.attr,
	&dev_attr_platform_version.attr,
	&dev_attr_platform_subtype.attr,
	&dev_attr_platform_subtype_id.attr,
	NULL,
};

static const struct attribute_group redwood_soc_attr_group = {
	.attrs = redwood_soc_attrs,
};

/* soc core adds soc_id, serial_number, family, machine and revision */
static struct soc_device_attribute redwood_soc_attr = {
	.machine = REDWOOD_SOC_MACHINE,
	.family = REDWOOD_SOC_FAMILY,
	.revision = REDWOOD_SOC_REVISION,
	.serial_number = REDWOOD_SOC_SERIAL,
	.soc_id = REDWOOD_SOC_ID,
	.custom_attr_group = &redwood_soc_attr_group,
};

static struct soc_device *redwood_soc_dev;

static int __init redwood_socinfo_init(void)
{
	redwood_soc_dev = soc_device_register(&redwood_soc_attr);
	if (IS_ERR(redwood_soc_dev))
		return PTR_ERR(redwood_soc_dev);

	pr_info("redwood socinfo: soc0 soc_id=%s machine=%s\n",
		REDWOOD_SOC_ID, REDWOOD_SOC_MACHINE);
	return 0;
}
module_init(redwood_socinfo_init);

MODULE_DESCRIPTION("redwood: static /sys/devices/soc0 stand-in");
MODULE_LICENSE("GPL");
