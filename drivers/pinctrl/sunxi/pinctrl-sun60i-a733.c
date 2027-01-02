// SPDX-License-Identifier: GPL-2.0
/*
 * Allwinner A733 SoC pinctrl driver.
 *
 * Copyright (C) 2025 Arm Ltd.
 */

#include <linux/delay.h>
#include <linux/iopoll.h>
#include <linux/module.h>
#include <linux/regulator/driver.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/of_device.h>
#include <linux/pinctrl/pinctrl.h>

#include "pinctrl-sunxi.h"

static const u8 a733_nr_bank_pins[SUNXI_PINCTRL_MAX_BANKS] =
/*	  PA  PB  PC  PD  PE  PF  PG  PH  PI  PJ  PK */
	{  0, 11, 17, 24, 16,  7, 15, 20, 17, 28, 26 };

static const u8 a733_irq_bank_muxes[SUNXI_PINCTRL_MAX_BANKS] =
/*	  PA  PB  PC  PD  PE  PF  PG  PH  PI  PJ  PK */
	{  0, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14};

static struct sunxi_pinctrl_desc a733_pinctrl_data = {
	.irq_banks = 10,
	.irq_read_needs_mux = true,
	.io_bias_cfg_variant = BIAS_VOLTAGE_PIO_POW_MODE_SEL_2BIT,
};

/* Port F has a dedicated mux between the 1.8 V and 3.3 V supplies. */
#define A733_PF_STATUS	0x48
#define A733_PF_LEVEL	BIT(10)
#define A733_PF_SELECT	0x70

static const unsigned int a733_pf_voltages[] = { 1800000, 3300000 };

static int a733_pf_get_voltage_sel(struct regulator_dev *rdev)
{
	struct sunxi_pinctrl *pctl = rdev_get_drvdata(rdev);

	return readl(pctl->membase + A733_PF_SELECT) & 1;
}

static int a733_pf_set_voltage_sel(struct regulator_dev *rdev, unsigned int sel)
{
	struct sunxi_pinctrl *pctl = rdev_get_drvdata(rdev);
	void __iomem *base = pctl->membase;
	u32 before, val;
	int ret;

	if (sel == a733_pf_get_voltage_sel(rdev))
		return 0;

	/* Revisions A and B report opposite polarities. Wait for an edge. */
	before = readl(base + A733_PF_STATUS);
	writel(sel, base + A733_PF_SELECT);
	ret = readl_poll_timeout(base + A733_PF_STATUS, val,
				 (before ^ val) & A733_PF_LEVEL, 100, 10000);
	if (ret)
		writel(!sel, base + A733_PF_SELECT);
	udelay(10);

	return ret;
}

static const struct regulator_ops a733_pf_ops = {
	.list_voltage = regulator_list_voltage_table,
	.get_voltage_sel = a733_pf_get_voltage_sel,
	.set_voltage_sel = a733_pf_set_voltage_sel,
};

static const struct regulator_desc a733_pf_desc = {
	.name = "a733-vcc-pf",
	.of_match = "regulator-vcc-pf",
	.ops = &a733_pf_ops,
	.type = REGULATOR_VOLTAGE,
	.owner = THIS_MODULE,
	.volt_table = a733_pf_voltages,
	.n_voltages = ARRAY_SIZE(a733_pf_voltages),
};

static int a733_pinctrl_probe(struct platform_device *pdev)
{
	struct device_node *np __free(device_node) =
		of_get_child_by_name(pdev->dev.of_node, "regulator-vcc-pf");
	struct regulator_config cfg = { .dev = &pdev->dev };
	struct regulator_dev *rdev;
	int ret;

	ret = sunxi_pinctrl_dt_table_init(pdev, a733_nr_bank_pins,
					  a733_irq_bank_muxes, &a733_pinctrl_data,
					  SUNXI_PINCTRL_NCAT3_REG_LAYOUT |
					  SUNXI_PINCTRL_HAS_SET_CLEAR_REGS);
	if (ret || !np)
		return ret;

	cfg.driver_data = platform_get_drvdata(pdev);
	rdev = devm_regulator_register(&pdev->dev, &a733_pf_desc, &cfg);

	return PTR_ERR_OR_ZERO(rdev);
}

static const struct of_device_id a733_pinctrl_match[] = {
	{ .compatible = "allwinner,sun60i-a733-pinctrl", },
	{}
};

static struct platform_driver a733_pinctrl_driver = {
	.probe	= a733_pinctrl_probe,
	.driver	= {
		.name		= "sun60i-a733-pinctrl",
		.of_match_table	= a733_pinctrl_match,
	},
};
builtin_platform_driver(a733_pinctrl_driver);
