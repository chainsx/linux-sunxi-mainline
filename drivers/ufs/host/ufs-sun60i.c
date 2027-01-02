// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (c) 2024-2027 Allwinner Technology Co., Ltd.
// A733 UFS host. M-PHY calibration sequence by Lixiang, Allwinner.
#include <linux/bitfield.h>
#include <linux/delay.h>
#include <linux/iopoll.h>
#include <linux/module.h>
#include <linux/nvmem-consumer.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include <linux/reset.h>
#include "ufshcd-pltfrm.h"
#include "ufs-sun60i.h"

enum { AHB, AXI, CORE, PHY, NR_RESETS };

struct ufs_sunxi_priv {
	struct reset_control_bulk_data resets[NR_RESETS];
	u8 cal[8];
	u8 phy_hs_rate;
};

static int sunxi_ufs_get_cal_words(struct ufs_hba *hba, u32 *pll_rate_a, u32 *pll_rate_b,
				   u32 *att_lane0, u32 *ctle_lane0,
				   u32 *att_lane1, u32 *ctle_lane1)
{
	struct ufs_sunxi_priv *priv = ufshcd_get_variant(hba);
	u8 *cal = priv->cal;

	*pll_rate_a = cal[6];
	*pll_rate_b = cal[7];
	if (*pll_rate_a && *pll_rate_b) {
		if (*pll_rate_a < 0x14 || *pll_rate_a > 0x4b)
			*pll_rate_a = 0;
		if (*pll_rate_b < 0x4b || *pll_rate_b > 0x73)
			*pll_rate_b = 0;
	}
	*att_lane0 = cal[2];
	*ctle_lane0 = cal[3];
	*att_lane1 = cal[4];
	*ctle_lane1 = cal[5];
	if ((*att_lane0 && *ctle_lane0 && (*att_lane0 == 255 || *ctle_lane0 == 255)) ||
	    (*att_lane1 && *ctle_lane1 && (*att_lane1 == 255 || *ctle_lane1 == 255)))
		return -EINVAL;
	return 0;
}

static int ufshcd_sunxi_dme_set_attrs(struct ufs_hba *hba,
				const struct ufshcd_dme_attr_val *v, int n)
{
	int ret = 0;
	int attr_node = 0;

	for (attr_node = 0; attr_node < n; attr_node++) {
		ret = ufshcd_dme_set_attr(hba, v[attr_node].attr_sel,
			ATTR_SET_NOR, v[attr_node].mib_val, v[attr_node].peer);
		if (ret)
			return ret;
	}

	return 0;
}

static int tc_sunxi_cr_read(struct ufs_hba *hba, u16 reg, u16 *val)
{
	struct ufshcd_dme_attr_val data[] = {
		{ UIC_ARG_MIB(TC_CBC_REG_ADDR_LSB), TC_LSB(0), DME_LOCAL },
		{ UIC_ARG_MIB(TC_CBC_REG_ADDR_MSB), TC_MSB(0), DME_LOCAL },

		{ UIC_ARG_MIB(TC_CBC_REG_RD_WR_SEL), 0x0, DME_LOCAL },
		{ UIC_ARG_MIB(VS_MPHYCFGUPDT), 0x1, DME_LOCAL },
	};
	u32 tmp_rd_lsb = 0;
	u32 tmp_rd_msb = 0;
	int ret = 0;

	data[0].mib_val = TC_LSB(reg);
	data[1].mib_val = TC_MSB(reg);

	ret = ufshcd_sunxi_dme_set_attrs(hba, data, ARRAY_SIZE(data));

	ret |= ufshcd_dme_get_attr(hba, UIC_ARG_MIB(TC_CBC_REG_RD_LSB),
					&tmp_rd_lsb, DME_LOCAL);

	ret |= ufshcd_dme_get_attr(hba, UIC_ARG_MIB(TC_CBC_REG_RD_MSB),
					&tmp_rd_msb, DME_LOCAL);

	if (ret)
		return ret;

	*val = (tmp_rd_msb << 8) | tmp_rd_lsb;

	return ret;
}

static int tc_sunxi_cr_write(struct ufs_hba *hba, u16 reg, u16 val)
{
	struct ufshcd_dme_attr_val data[] = {
		{ UIC_ARG_MIB(TC_CBC_REG_ADDR_LSB), REG_16_LSB(0),
			DME_LOCAL },
		{ UIC_ARG_MIB(TC_CBC_REG_ADDR_MSB), REG_16_MSB(0),
			DME_LOCAL },
		{ UIC_ARG_MIB(TC_CBC_REG_WR_LSB), REG_16_LSB(0), DME_LOCAL },
		{ UIC_ARG_MIB(TC_CBC_REG_WR_MSB), REG_16_MSB(0), DME_LOCAL },
		{ UIC_ARG_MIB(CBC_REG_RD_WR_SEL), CBC_REG_WRITE, DME_LOCAL },
		{ UIC_ARG_MIB(VS_MPHYCFGUPDT), 0x1, DME_LOCAL },
	};

	data[0].mib_val = REG_16_LSB(reg);
	data[1].mib_val = REG_16_MSB(reg);
	data[2].mib_val = REG_16_LSB(val);
	data[3].mib_val = REG_16_MSB(val);

	return ufshcd_sunxi_dme_set_attrs(hba, data, ARRAY_SIZE(data));
}

static int sunxi_ufs_rmmi_config(struct ufs_hba *hba)
{
	u16 phy_val = 0;
	u32 state;
	int ret = 0;
	int i = 0;

	u32 pll_rate_a = 0;
	u32 pll_rate_b = 0;
	u32 att_lane0 = 0;
	u32 ctle_lane0 = 0;
	u32 att_lane1 = 0;
	u32 ctle_lane1 = 0;
	struct ufs_sunxi_priv *priv = hba->priv;

	struct ufshcd_dme_attr_val rmmi_config[] = {

		{ UIC_ARG_MIB(CBRATSEL), 0x1, DME_LOCAL },

		{ UIC_ARG_MIB(RMMI_CBREFCLKCTRL2), 0x90, DME_LOCAL },
		{ UIC_ARG_MIB_SEL(RMMI_RXSQCONTROL, SELIND_LN0_RX), 0x01,
					DME_LOCAL },
		{ UIC_ARG_MIB_SEL(RMMI_RXSQCONTROL, SELIND_LN1_RX), 0x01,
					DME_LOCAL },
		{ UIC_ARG_MIB_SEL(RMMI_RXRHOLDCTRLOPT, SELIND_LN0_RX), 0x02,
					DME_LOCAL },
		{ UIC_ARG_MIB_SEL(RMMI_RXRHOLDCTRLOPT, SELIND_LN1_RX), 0x02,
					DME_LOCAL },

		{ UIC_ARG_MIB(EXT_COARSE_TUNE_RATEA), 0x2,
					DME_LOCAL },
		{ UIC_ARG_MIB(EXT_COARSE_TUNE_RATEB), 0x80,
					DME_LOCAL },

		{ UIC_ARG_MIB(RMMI_CBCRCTRL), 0x01, DME_LOCAL },
		{ UIC_ARG_MIB(VS_MPHYCFGUPDT), 0x01, DME_LOCAL },
	};

	static const struct ufshcd_dme_attr_val rmmi_config_1[] = {
		{ UIC_ARG_MIB(VS_MPHYCFGUPDT), 0x1, DME_LOCAL },
		};

	struct pair_addr phy_cr_data_coarse_tune[] = {
		{RAWAONLANEN_DIG_MPLLA_COARSE_TUNE, 0x0},
		{MPLL_SKIPCAL_COARSE_TUNE, 0x0},
	};

	static const struct pair_addr phy_cr_data_afe_flags[] = {
		{RAWAONLANEN_DIG_FAST_FLAGS0, 0x0004},
		{RAWAONLANEN_DIG_FAST_FLAGS1, 0x0004},
	};

	static const struct pair_addr phy_cr_data_pll_auto_cal[] = {

		{MPLL_PWR_CTL_CAL_CTRL, 0x0008},
	};

	struct pair_addr phy_cr_data_afe_cal_words[] = {
		{RAWAONLANEN_DIG_AFE_ATT_IDAC_OFST0, 0x80},
		{RAWAONLANEN_DIG_AFE_ATT_IDAC_OFST1, 0x80},
		{RAWAONLANEN_DIG_AFE_CTLE_IDAC_OFST0, 0x80},
		{RAWAONLANEN_DIG_AFE_CTLE_IDAC_OFST1, 0x80},
		{RAWAONLANEN_DIG_RX_ADPT_DFE_TAP3_0, 0xa00},
		{RAWAONLANEN_DIG_RX_ADPT_DFE_TAP3_1, 0xa00},
	};

	ret = sunxi_ufs_get_cal_words(hba, &pll_rate_a, &pll_rate_b, \
										&att_lane0, &ctle_lane0, \
										&att_lane1, &ctle_lane1);
	if (ret)
		return ret;

	if (pll_rate_a || pll_rate_b) {
		if ((rmmi_config[6].attr_sel != UIC_ARG_MIB(EXT_COARSE_TUNE_RATEA))
		   && (rmmi_config[7].attr_sel != UIC_ARG_MIB(EXT_COARSE_TUNE_RATEB))) {
				dev_err(hba->dev, "ext coarse tune arrary setting failed\n");
				return -EINVAL;
		   }
		if (pll_rate_a)
			rmmi_config[6].mib_val = pll_rate_a;
		if (pll_rate_b)
			rmmi_config[7].mib_val = pll_rate_b;
		dev_dbg(hba->dev, "update ext coarse tune rate ok,"
				"rate a(0x%08x) 0x%08x, rate b(0x%08x) 0x%08x\n",\
				rmmi_config[6].attr_sel, rmmi_config[6].mib_val,\
				rmmi_config[7].attr_sel, rmmi_config[7].mib_val);

	}

	if (!pll_rate_b && pll_rate_a) {
		rmmi_config[0].mib_val = 0;
		priv->phy_hs_rate = PA_HS_MODE_A;
	}

	ret = ufshcd_sunxi_dme_set_attrs(hba, rmmi_config,
				       ARRAY_SIZE(rmmi_config));
	if (ret) {
		dev_err(hba->dev, "set rmmi_config failed\n");
		return ret;
	}

	ret = reset_control_deassert(priv->resets[PHY].rstc);
	if (ret)
		return ret;

	ret = readl_poll_timeout(hba->mmio_base + REG_UFS_CFG, state,
				 state & MPHY_SRAM_INIT_DONE_BIT, 10, 10000);
	if (ret) {
		dev_err(hba->dev, "%s: wait sram init done timeout\n", __func__);
		return ret;
	}

	ret = tc_sunxi_cr_read(hba, RAWMEM_DIG_RAM_CMN0_B0_R0 + 2, &phy_val);
	if (ret) {
			dev_err(hba->dev,
				"Failed to read  RAWMEM_DIG_RAM_CMN0_B0_R0 + 2results\n");
			return ret;
	}

	ret = tc_sunxi_cr_write(hba, RAWMEM_DIG_RAM_CMN0_B0_R0 + 2, phy_val);
	if (ret) {
			dev_err(hba->dev,
				"Failed to write  RAWMEM_DIG_RAM_CMN0_B0_R0 +2 results\n");
			return ret;
	}

	if (pll_rate_b || pll_rate_a) {
		phy_cr_data_coarse_tune[0].value = pll_rate_b?pll_rate_b:pll_rate_a;
		phy_cr_data_coarse_tune[1].value = pll_rate_b?pll_rate_b:pll_rate_a;
		dev_dbg(hba->dev, "update coarse tune for rate b ok,"
				"addr 0x%08x value 0x%08x,"
				"addr 0x%08x, value 0x%08x\n",\
				phy_cr_data_coarse_tune[0].addr, phy_cr_data_coarse_tune[0].value, \
				phy_cr_data_coarse_tune[1].addr, phy_cr_data_coarse_tune[1].value);

		for (i = 0; i < ARRAY_SIZE(phy_cr_data_coarse_tune); i++) {
			const struct pair_addr *data = &phy_cr_data_coarse_tune[i];
			ret = tc_sunxi_cr_write(hba, data->addr, data->value);
			if (ret) {
				dev_err(hba->dev, "%s: c10 write failed\n", __func__);
				return ret;
			}
		}

	}

	for (i = 0; i < ARRAY_SIZE(phy_cr_data_afe_flags); i++) {
		const struct pair_addr *data = &phy_cr_data_afe_flags[i];
		ret = tc_sunxi_cr_write(hba, data->addr, data->value);
		if (ret) {
			dev_err(hba->dev, "%s: c10 write failed\n", __func__);
			return ret;
		}
	}

	if (att_lane0 && ctle_lane0 && att_lane1 && ctle_lane1) {
		phy_cr_data_afe_cal_words[0].value = att_lane0;
		phy_cr_data_afe_cal_words[1].value = att_lane1;
		phy_cr_data_afe_cal_words[2].value = ctle_lane0;
		phy_cr_data_afe_cal_words[3].value = ctle_lane1;
		dev_dbg(hba->dev, "update pll cal words, att_lane0(0x%08x) 0x%x,att_lane1(0x%08x) 0x%08x,"
				"ctle_lane0(0x%08x) 0x%08x, ctle_lane1(0x%08x) 0x%08x\n", \
				phy_cr_data_afe_cal_words[0].addr, phy_cr_data_afe_cal_words[0].value,
				phy_cr_data_afe_cal_words[1].addr, phy_cr_data_afe_cal_words[1].value,\
				phy_cr_data_afe_cal_words[2].addr, phy_cr_data_afe_cal_words[2].value,\
				phy_cr_data_afe_cal_words[3].addr, phy_cr_data_afe_cal_words[3].value);

		for (i = 0; i < ARRAY_SIZE(phy_cr_data_afe_cal_words); i++) {
			const struct pair_addr *data = &phy_cr_data_afe_cal_words[i];
			ret = tc_sunxi_cr_write(hba, data->addr, data->value);
			if (ret) {
				dev_err(hba->dev, "%s: c10 write failed\n", __func__);
				return ret;
			}
		}

	}
	if (!pll_rate_b && !pll_rate_a) {

		for (i = 0; i < ARRAY_SIZE(phy_cr_data_pll_auto_cal); i++) {
			const struct pair_addr *data = &phy_cr_data_pll_auto_cal[i];
			ret = tc_sunxi_cr_write(hba, data->addr, data->value);
			if (ret) {
				dev_err(hba->dev, "%s: c10 write failed\n", __func__);
				return ret;
			}
		}
		dev_info(hba->dev, "auto pll cal\n");

	}

	ufshcd_writel(hba, ufshcd_readl(hba, REG_UFS_CFG) | MPHY_SRAM_EXT_LD_DONE_BIT, REG_UFS_CFG);

	ret = ufshcd_sunxi_dme_set_attrs(hba, rmmi_config_1,
				       ARRAY_SIZE(rmmi_config_1));
	if (ret) {
		dev_err(hba->dev, "set rmmi_config1 failed\n");
		return ret;
	}

	return ret;
}

static int sunxi_ufs_phy_config(struct ufs_hba *hba)
{
	int ret = 0;

	ret = sunxi_ufs_rmmi_config(hba);
	if (ret) {
		dev_err(hba->dev, "Failed to config rmmi");
		return ret;
	}

	ret = ufshcd_dme_set(hba, UIC_ARG_MIB(VS_MPHY_DISABLE), 0x00);
	if (ret) {
		dev_err(hba->dev, "VS_MPHY_DISABLE failed\n");
		return ret;
	}

	ret = ufshcd_dme_set(hba, UIC_ARG_MIB(VS_DEBUG_SAVE_CONFIG_TIME), 0x1b);
	if (ret) {
		dev_err(hba->dev, "VS_DEBUG_SAVE_CONFIG_TIME failed\n");
		return ret;
	} else {
		dev_dbg(hba->dev, "%s:VS_DEBUG_SAVE_CONFIG_TIME 1b\n", __FUNCTION__);
	}

	ret = ufshcd_dme_set(hba, UIC_ARG_MIB(VS_CLK_MUX_SWITCHING_TIMER), 0xa);
	if (ret) {
		dev_err(hba->dev, "VS_CLK_MUX_SWITCHING_TIMER failed\n");
		return ret;
	}

	return ret;
}

static int ufshcd_sunxi_connection_setup(struct ufs_hba *hba)
{
	int ret = 0;
	u32 val = 0;
	static const struct ufshcd_dme_attr_val setup_attrs[] = {
		{ UIC_ARG_MIB(T_CONNECTIONSTATE), 0, DME_LOCAL },

		{ UIC_ARG_MIB(T_CPORTFLAGS), 0x6, DME_LOCAL },

		{ UIC_ARG_MIB(T_CONNECTIONSTATE), 1, DME_LOCAL },

	};

	ret = ufshcd_sunxi_dme_set_attrs(hba, setup_attrs, ARRAY_SIZE(setup_attrs));
	if (ret) {
		dev_err(hba->dev, "connection set up failed\n");
		return ret;
	}

	ret = ufshcd_dme_get_attr(hba, UIC_ARG_MIB(T_CONNECTIONSTATE),
					&val, DME_LOCAL);
	if (ret) {
		dev_err(hba->dev, "read  T_CONNECTIONSTATE)failed\n");
		return ret;
	}
	if (val != 1) {
		dev_err(hba->dev, "T_CONNECTIONSTATE invalid\n");
		return -EIO;
	}

	return ret;
}


static int sunxi_ufs_link(struct ufs_hba *hba, enum ufs_notify_change_status status)
{
	u32 state;
	int ret;

	if (status == PRE_CHANGE)
		return sunxi_ufs_phy_config(hba);
	ret = ufshcd_dme_get(hba, UIC_ARG_MIB(VS_POWERSTATE), &state);
	if (ret)
		return ret;
	if (state != UFSHCD_LINK_IS_UP)
		return -ENOLINK;
	return ufshcd_sunxi_connection_setup(hba);
}

static int sunxi_ufs_reset(struct ufs_hba *hba)
{
	ufshcd_rmwl(hba, HW_RST_N, 0, REG_UFS_CFG);
	udelay(15);
	ufshcd_rmwl(hba, HW_RST_N, HW_RST_N, REG_UFS_CFG);
	usleep_range(15000, 16000);
	return 0;
}

static int sunxi_ufs_negotiate(struct ufs_hba *hba, const struct ufs_pa_layer_attr *desired,
			       struct ufs_pa_layer_attr *final)
{
	struct ufs_sunxi_priv *priv = ufshcd_get_variant(hba);
	struct ufs_host_params host;

	ufshcd_init_host_params(&host);
	host.hs_rx_gear = UFS_HS_G4;
	host.hs_tx_gear = UFS_HS_G4;
	host.hs_rate = priv->phy_hs_rate;
	ufshcd_parse_gear_limits(hba, &host);
	return ufshcd_negotiate_pwr_params(&host, desired, final);
}

static int sunxi_ufs_pwr(struct ufs_hba *hba, enum ufs_notify_change_status status,
			 struct ufs_pa_layer_attr *final)
{
	if (status == PRE_CHANGE)
		return ufshcd_dme_configure_adapt(hba, final->gear_tx, PA_INITIAL_ADAPT);
	return 0;
}

static void sunxi_ufs_exit(struct ufs_hba *hba)
{
	struct ufs_sunxi_priv *priv = ufshcd_get_variant(hba);

	reset_control_bulk_assert(NR_RESETS, priv->resets);
}

static int sunxi_ufs_init(struct ufs_hba *hba)
{
	struct device *dev = hba->dev;
	struct ufs_sunxi_priv *priv;
	struct nvmem_cell *cell;
	size_t len;
	void *data;
	int ret;

	priv = devm_kzalloc(dev, sizeof(*priv), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;
	priv->phy_hs_rate = PA_HS_MODE_B;
	priv->resets[AHB].id = "ahb";
	priv->resets[AXI].id = "axi";
	priv->resets[CORE].id = "core";
	priv->resets[PHY].id = "phy";
	ret = devm_reset_control_bulk_get_exclusive(dev, NR_RESETS, priv->resets);
	if (ret)
		return ret;
	cell = devm_nvmem_cell_get(dev, "calibration");
	if (IS_ERR(cell))
		return PTR_ERR(cell);
	data = nvmem_cell_read(cell, &len);
	if (IS_ERR(data))
		return PTR_ERR(data);
	if (len == sizeof(priv->cal))
		memcpy(priv->cal, data, len);
	kfree(data);
	if (len != sizeof(priv->cal))
		return -EINVAL;
	ufshcd_set_variant(hba, priv);
	ret = reset_control_bulk_assert(NR_RESETS, priv->resets);
	if (ret)
		return ret;
	udelay(2);
	ret = reset_control_bulk_deassert(2, priv->resets);
	if (ret)
		return ret;
	ufshcd_rmwl(hba, MPHY_SRAM_BYPASS_BIT | MPHY_SRAM_EXT_LD_DONE_BIT, 0, REG_UFS_CFG);
	ufshcd_rmwl(hba, MPHY_CFGCLK_GATE_BIT | CLK24M_GATE_BIT, 0, REG_UFS_CLK_GATE);
	ufshcd_rmwl(hba, CFG_CLK_FREQ_MASK | REF_CLK_FREQ_SEL_MASK |
		    REF_CLK_UNIPRO_SEL_BIT | REF_CLK_APP_SEL_BIT | SUNXI_UFS_REF_CLK_EN_APP_EN,
		    CFG_CLK_19_2M | REF_CLK_FREQ_SEL_26M | SUNXI_UFS_REF_CLK_EN_APP_EN, REG_UFS_CFG);
	ufshcd_rmwl(hba, PPU_ACTIVE_EN, 0, REG_UFS_PPU_ACTIVE);
	ufshcd_rmwl(hba, 0x800003ff, 0x800003ff, REG_UFS_CLK_GATE);
	ret = reset_control_deassert(priv->resets[CORE].rstc);
	if (ret)
		sunxi_ufs_exit(hba);
	return ret;
}

static const struct ufs_hba_variant_ops sunxi_ufs_ops = {
	.name = "sun60i-a733",
	.init = sunxi_ufs_init,
	.exit = sunxi_ufs_exit,
	.link_startup_notify = sunxi_ufs_link,
	.negotiate_pwr_mode = sunxi_ufs_negotiate,
	.pwr_change_notify = sunxi_ufs_pwr,
	.device_reset = sunxi_ufs_reset,
};

static int sunxi_ufs_probe(struct platform_device *pdev)
{
	return ufshcd_pltfrm_init(pdev, &sunxi_ufs_ops);
}

static const struct of_device_id sunxi_ufs_match[] = {
	{ .compatible = "allwinner,sun60i-a733-ufs" },
	{}
};
MODULE_DEVICE_TABLE(of, sunxi_ufs_match);

static const struct dev_pm_ops sunxi_ufs_pm = {
	SET_SYSTEM_SLEEP_PM_OPS(ufshcd_system_suspend, ufshcd_system_resume)
	SET_RUNTIME_PM_OPS(ufshcd_runtime_suspend, ufshcd_runtime_resume, NULL)
	.prepare = ufshcd_suspend_prepare,
	.complete = ufshcd_resume_complete,
};

static struct platform_driver sunxi_ufs_driver = {
	.probe = sunxi_ufs_probe,
	.remove = ufshcd_pltfrm_remove,
	.driver = {
		.name = "ufs-sun60i",
		.of_match_table = sunxi_ufs_match,
		.pm = &sunxi_ufs_pm,
	},
};
module_platform_driver(sunxi_ufs_driver);
MODULE_DESCRIPTION("Allwinner A733 UFS host");
MODULE_LICENSE("GPL");
