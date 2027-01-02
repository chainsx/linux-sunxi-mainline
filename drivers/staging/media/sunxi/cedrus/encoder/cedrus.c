// SPDX-License-Identifier: GPL-2.0
/*
 * Cedrus Video Engine Driver
 *
 * Copyright 2016 Florent Revest <florent.revest@free-electrons.com>
 * Copyright 2018 Paul Kocialkowski <paul.kocialkowski@bootlin.com>
 * Copyright 2018-2023 Bootlin
 * Author: Paul Kocialkowski <paul.kocialkowski@bootlin.com>
 */

#include <linux/clk.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_reserved_mem.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include <linux/reset.h>
#include <linux/types.h>
#include <media/v4l2-device.h>
#include <media/v4l2-mem2mem.h>

#include "cedrus.h"
#include "cedrus_context.h"
#include "cedrus_enc.h"
#include "cedrus_engine.h"
#include "cedrus_proc.h"
#include "cedrus_regs.h"

/* V4L2 */

static void cedrus_v4l2_m2m_device_run(void *private)
{
	cedrus_context_job_run(private);
}

static const struct v4l2_m2m_ops cedrus_v4l2_m2m_ops = {
	.device_run	= cedrus_v4l2_m2m_device_run,
};

static int cedrus_v4l2_setup(struct cedrus_device *cedrus_dev)
{
	struct device *dev = cedrus_dev->dev;
	struct cedrus_v4l2 *v4l2 = &cedrus_dev->v4l2;
	struct v4l2_device *v4l2_dev = &v4l2->v4l2_dev;
	struct media_device *media_dev = &v4l2->media_dev;
	int ret;

	/* Media Device */

	strscpy(media_dev->model, CEDRUS_NAME, sizeof(media_dev->model));
	strscpy(media_dev->bus_info, "platform:" CEDRUS_NAME,
		sizeof(media_dev->bus_info));
	media_dev->dev = dev;

	media_device_init(media_dev);

	/* V4L2 Device */

	v4l2_dev->mdev = media_dev;

	ret = v4l2_device_register(dev, v4l2_dev);
	if (ret) {
		dev_err(dev, "failed to register V4L2 device\n");
		goto error_media;
	}

	/* V4L2 M2M */

	v4l2->m2m_dev = v4l2_m2m_init(&cedrus_v4l2_m2m_ops);
	if (IS_ERR(v4l2->m2m_dev)) {
		v4l2_err(v4l2_dev, "failed to initialize V4L2 M2M device\n");
		ret = PTR_ERR(v4l2->m2m_dev);
		goto error_v4l2;
	}

	return 0;

error_v4l2:
	v4l2_device_unregister(v4l2_dev);

error_media:
	media_device_cleanup(media_dev);

	return ret;
}

static void cedrus_v4l2_cleanup(struct cedrus_device *cedrus_dev)
{
	struct cedrus_v4l2 *v4l2 = &cedrus_dev->v4l2;
	struct media_device *media_dev = &v4l2->media_dev;

	v4l2_m2m_release(v4l2->m2m_dev);
	v4l2_device_unregister(&v4l2->v4l2_dev);
	media_device_cleanup(media_dev);
}

/* Platform */

static void cedrus_watchdog(struct work_struct *work)
{
	struct cedrus_device *cedrus_dev =
		container_of(to_delayed_work(work), struct cedrus_device,
			     watchdog_work);
	struct v4l2_device *v4l2_dev = &cedrus_dev->v4l2.v4l2_dev;
	struct v4l2_m2m_dev *m2m_dev = cedrus_dev->v4l2.m2m_dev;
	struct cedrus_context *ctx = v4l2_m2m_get_curr_priv(m2m_dev);

	if (!ctx)
		return;

	v4l2_err(v4l2_dev, "frame processing timed out!\n");
	reset_control_reset(cedrus_dev->reset);

	cedrus_context_job_finish(ctx, VB2_BUF_STATE_ERROR);
}

static void cedrus_irq_disable_clear(struct cedrus_context *ctx)
{
	/* Disable and clear IRQ on the current engine. */
	cedrus_engine_irq_disable(ctx);
	cedrus_engine_irq_clear(ctx);
}

static void cedrus_irq_spurious(struct cedrus_device *dev)
{
	struct cedrus_proc *proc;

	proc = &dev->enc;
	spin_lock(&proc->ctx_active_lock);

	if (proc->ctx_active)
		cedrus_irq_disable_clear(proc->ctx_active);

	spin_unlock(&proc->ctx_active_lock);
}

static irqreturn_t cedrus_irq(int irq, void *private)
{
	struct cedrus_device *cedrus_dev = private;
	struct cedrus_context *ctx;
	int status;
	int state;

	ctx = v4l2_m2m_get_curr_priv(cedrus_dev->v4l2.m2m_dev);
	if (!ctx) {
		cedrus_irq_spurious(cedrus_dev);
		return IRQ_NONE;
	}

	status = cedrus_engine_irq_status(ctx);
	if (status == CEDRUS_IRQ_NONE)
		return IRQ_NONE;

	/* The watchdog owns the job once it starts. */
	if (!cancel_delayed_work(&cedrus_dev->watchdog_work)) {
		cedrus_irq_spurious(cedrus_dev);
		return IRQ_HANDLED;
	}

	cedrus_irq_disable_clear(ctx);

	if (status == CEDRUS_IRQ_ERROR)
		state = VB2_BUF_STATE_ERROR;
	else
		state = VB2_BUF_STATE_DONE;

	cedrus_context_job_finish(ctx, state);

	return IRQ_HANDLED;
}

static int cedrus_suspend(struct device *dev)
{
	struct cedrus_device *cedrus_dev = dev_get_drvdata(dev);

	clk_bulk_disable_unprepare(ARRAY_SIZE(cedrus_dev->clocks), cedrus_dev->clocks);
	reset_control_assert(cedrus_dev->reset);

	return 0;
}

static int cedrus_resume(struct device *dev)
{
	struct cedrus_device *cedrus_dev = dev_get_drvdata(dev);
	int ret;

	ret = reset_control_reset(cedrus_dev->reset);
	if (ret) {
		dev_err(dev, "failed to reset\n");
		return ret;
	}

	ret = clk_bulk_prepare_enable(ARRAY_SIZE(cedrus_dev->clocks), cedrus_dev->clocks);
	if (ret) {
		reset_control_assert(cedrus_dev->reset);
		return ret;
	}

	if (cedrus_dev->top_reg_offset) {
		u32 mode_reg = cedrus_dev->top_reg_offset + VE_MODE_REG;
		u32 reset_reg = cedrus_dev->top_reg_offset + VE_RESET_REG;
		u32 val = cedrus_read(cedrus_dev, reset_reg);

		val |= VE_RESET_GLOBAL_RESET | VE_RESET_MEM_SYNC_MASK;
		cedrus_write(cedrus_dev, reset_reg, val);
		val = cedrus_read(cedrus_dev, reset_reg);
		val &= ~(VE_RESET_GLOBAL_RESET | VE_RESET_MEM_SYNC_MASK);
		cedrus_write(cedrus_dev, reset_reg, val);

		/* Clear RAMPD (bits 31, 30) and enable encoder mode */
		val = cedrus_read(cedrus_dev, mode_reg);
		val &= ~(BIT(31) | BIT(30));
		val |= VE_MODE_ENC_ENABLE | VE_MODE_ENC_ISP_ENABLE | VE_MODE_DEC_DISABLED;
		cedrus_write(cedrus_dev, mode_reg, val);
	}

	return 0;
}

static const struct dev_pm_ops cedrus_pm_ops = {
	.runtime_suspend	= cedrus_suspend,
	.runtime_resume		= cedrus_resume,
};

static int cedrus_resources_setup(struct cedrus_device *cedrus_dev,
				  struct platform_device *platform_dev)
{
	const struct cedrus_variant *variant;
	struct device *dev = cedrus_dev->dev;
	int ret;

	/* Variant */

	variant = of_device_get_match_data(dev);
	if (!variant)
		return -EINVAL;

	cedrus_dev->capabilities = variant->capabilities;
	cedrus_dev->top_reg_offset = variant->top_reg_offset;
	cedrus_dev->enc_addr_shift = variant->enc_addr_shift;

	/* Registers */

	cedrus_dev->io_base = devm_platform_ioremap_resource(platform_dev, 0);
	if (IS_ERR(cedrus_dev->io_base)) {
		dev_err(dev, "failed to map registers\n");
		return PTR_ERR(cedrus_dev->io_base);
	}

	cedrus_dev->clocks[0].id = "ahb-master";
	cedrus_dev->clocks[1].id = "mbus-master";
	cedrus_dev->clocks[2].id = "ahb";
	cedrus_dev->clocks[3].id = "mod";
	cedrus_dev->clocks[4].id = "ram";
	ret = devm_clk_bulk_get(dev, ARRAY_SIZE(cedrus_dev->clocks),
				cedrus_dev->clocks);
	if (ret)
		return dev_err_probe(dev, ret, "failed to get clocks\n");

	ret = clk_set_rate(cedrus_dev->clocks[3].clk, variant->clock_mod_rate);
	if (ret) {
		dev_err(dev, "failed to set module clock rate\n");
		return ret;
	}

	/* Reset */

	cedrus_dev->reset = devm_reset_control_get(dev, NULL);
	if (IS_ERR(cedrus_dev->reset)) {
		dev_err(dev, "failed to get reset\n");
		return PTR_ERR(cedrus_dev->reset);
	}

	/* Memory */

	ret = of_reserved_mem_device_init(dev);
	if (ret && ret != -ENODEV) {
		dev_err(dev, "failed to reserve memory\n");
		return ret;
	}

	/* Runtime PM */

	pm_runtime_enable(dev);

	return 0;
}

static void cedrus_resources_cleanup(struct cedrus_device *cedrus_dev)
{
	struct device *dev = cedrus_dev->dev;

	pm_runtime_disable(dev);
	of_reserved_mem_device_release(dev);
}

static int cedrus_probe(struct platform_device *platform_dev)
{
	struct cedrus_device *cedrus_dev;
	struct device *dev = &platform_dev->dev;
	int irq, ret;

	cedrus_dev = devm_kzalloc(dev, sizeof(*cedrus_dev), GFP_KERNEL);
	if (!cedrus_dev)
		return -ENOMEM;

	cedrus_dev->dev = dev;
	platform_set_drvdata(platform_dev, cedrus_dev);

	INIT_DELAYED_WORK(&cedrus_dev->watchdog_work, cedrus_watchdog);

	ret = cedrus_resources_setup(cedrus_dev, platform_dev);
	if (ret)
		return ret;

	ret = cedrus_v4l2_setup(cedrus_dev);
	if (ret)
		goto error_resources;

	irq = platform_get_irq(platform_dev, 0);
	if (irq < 0) {
		ret = irq;
		goto error_v4l2;
	}

	ret = devm_request_irq(dev, irq, cedrus_irq, 0, dev_name(dev), cedrus_dev);
	if (ret)
		goto error_v4l2;

	ret = cedrus_enc_setup(cedrus_dev);
	if (ret) {
		devm_free_irq(dev, irq, cedrus_dev);
		goto error_v4l2;
	}

	return 0;

error_v4l2:
	cedrus_v4l2_cleanup(cedrus_dev);

error_resources:
	cedrus_resources_cleanup(cedrus_dev);

	return ret;
}

static void cedrus_remove(struct platform_device *platform_dev)
{
	struct cedrus_device *cedrus_dev = platform_get_drvdata(platform_dev);

	devm_free_irq(cedrus_dev->dev, platform_get_irq(platform_dev, 0), cedrus_dev);
	cancel_delayed_work_sync(&cedrus_dev->watchdog_work);

	cedrus_enc_cleanup(cedrus_dev);
	cedrus_v4l2_cleanup(cedrus_dev);
	cedrus_resources_cleanup(cedrus_dev);
}

static const struct cedrus_variant cedrus_variant_sun60i_a733_enc = {
	.capabilities	= CEDRUS_CAPABILITY_H264_ENC |
			  CEDRUS_CAPABILITY_H265_ENC,
	.clock_mod_rate	= 400000000,
	.top_reg_offset	= 0x800,
	/*
	 * The A733 encoder takes its output-side buffer addresses (bitstream,
	 * reconstruction, reference, subpixel, MB info) in 256-byte units;
	 * the ENCPP input addresses stay byte addresses. Seen in the vendor
	 * libcedarc register image on the A7A (Radxa r6, 2026-11-14).
	 */
	.enc_addr_shift	= 8,
};

static const struct of_device_id cedrus_of_match[] = {
	{
		.compatible	= "allwinner,sun60i-a733-video-engine-enc",
		.data		= &cedrus_variant_sun60i_a733_enc,
	},
	{ /* sentinel */ }
};

MODULE_DEVICE_TABLE(of, cedrus_of_match);

static struct platform_driver cedrus_driver = {
	.probe		= cedrus_probe,
	.remove		= cedrus_remove,
	.driver		= {
		.name		= CEDRUS_NAME,
		.of_match_table	= cedrus_of_match,
		.pm		= &cedrus_pm_ops,
	},
};

module_platform_driver(cedrus_driver);

MODULE_DESCRIPTION("Allwinner A733 video encoder");
MODULE_AUTHOR("Florent Revest <florent.revest@free-electrons.com>");
MODULE_AUTHOR("Paul Kocialkowski <paul.kocialkowski@bootlin.com>");
MODULE_AUTHOR("Maxime Ripard <maxime.ripard@bootlin.com>");
MODULE_LICENSE("GPL");
