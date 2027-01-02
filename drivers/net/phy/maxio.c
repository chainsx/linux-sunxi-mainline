// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Maxio MAE0621A-Q3C Gigabit Ethernet PHY.
 * Analog tuning from Maxio v1.8.1.13 in zuyih/linux-cubie c5ea47e5f899.
 */
#include <linux/module.h>
#include <linux/phy.h>

#define MAE0621A_Q3C_ID	0x7b744412
#define MAXIO_PAGE	0x1f

static int maxio_read_page(struct phy_device *phydev)
{
	return __phy_read(phydev, MAXIO_PAGE);
}

static int maxio_write_page(struct phy_device *phydev, int page)
{
	return __phy_write(phydev, MAXIO_PAGE, page);
}

static int mae0621a_config_init(struct phy_device *phydev)
{
	static const struct {
		u16 page;
		u8 reg;
		u16 val;
	} init[] = {
		{ 0xa43, 0x19, 0x0823 },
		{ 0xdab, 0x17, 0x0c13 },
		{ 0xd96, 0x15, 0xc08a },
		{ 0xda4, 0x12, 0x07bc },
		{ 0xd8f, 0x16, 0x2500 },
		{ 0xd90, 0x16, 0x1555 },
		{ 0xd92, 0x11, 0x2b15 },
		{ 0xd96, 0x16, 0x4010 },
		{ 0xda5, 0x11, 0x4a12 },
		{ 0xda5, 0x12, 0x4a12 },
		{ 0xd99, 0x16, 0x000a },
		{ 0xd95, 0x13, 0x5b00 },
		{ 0xd8f, 0x10, 0x0300 },
		{ 0xd98, 0x17, 0x8506 },
		{ 0xd95, 0x12, 0x6870 },
		{ 0xd93, 0x15, 0x0940 },
		{ 0xdad, 0x12, 0x0303 },
		{ 0xdad, 0x13, 0x050d },
		{ 0xdad, 0x14, 0x0d05 },
		{ 0xdad, 0x15, 0x0505 },
		{ 0xdad, 0x17, 0x0001 },
		{ 0xda8, 0x11, 0x0177 },
		{ 0xda8, 0x10, 0x09a9 },
		{ 0xda8, 0x12, 0x0868 },
		{ 0xa42, 0x12, 0x0028 },
	};
	unsigned int i;
	int ret;

	for (i = 0; i < ARRAY_SIZE(init); i++) {
		ret = phy_write_paged(phydev, init[i].page, init[i].reg,
				      init[i].val);
		if (ret < 0)
			return ret;
	}

	/* Latch the analog settings. Phylib manages advertisement. */
	return genphy_soft_reset(phydev);
}

static int mae0621a_suspend(struct phy_device *phydev)
{
	int ret;

	ret = phy_write_paged(phydev, 0xdaa, 0x17, 0x1011);
	if (ret < 0)
		return ret;
	ret = phy_write_paged(phydev, 0xdab, 0x15, 0x5550);
	if (ret < 0)
		return ret;
	return genphy_suspend(phydev);
}

static int mae0621a_resume(struct phy_device *phydev)
{
	int ret;

	ret = genphy_resume(phydev);
	if (ret < 0)
		return ret;
	ret = phy_write_paged(phydev, 0xdaa, 0x17, 0x1001);
	if (ret < 0)
		return ret;
	return phy_write_paged(phydev, 0xdab, 0x15, 0);
}

static struct phy_driver maxio_drivers[] = {
	{
		PHY_ID_MATCH_EXACT(MAE0621A_Q3C_ID),
		.name		= "Maxio MAE0621A-Q3C",
		.read_page	= maxio_read_page,
		.write_page	= maxio_write_page,
		.config_init	= mae0621a_config_init,
		.suspend	= mae0621a_suspend,
		.resume		= mae0621a_resume,
	},
};
module_phy_driver(maxio_drivers);

static const struct mdio_device_id maxio_tbl[] = {
	{ PHY_ID_MATCH_EXACT(MAE0621A_Q3C_ID) },
	{ }
};
MODULE_DEVICE_TABLE(mdio, maxio_tbl);

MODULE_DESCRIPTION("Maxio MAE0621A-Q3C Ethernet PHY");
MODULE_LICENSE("GPL");
