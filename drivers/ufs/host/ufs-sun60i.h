/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2024-2027 Allwinner Technology Co., Ltd. */
#ifndef _UFS_SUN60I_H
#define _UFS_SUN60I_H
struct ufshcd_dme_attr_val {
	u32 attr_sel;
	u32 mib_val;
	u8 peer;
};

struct pair_addr {
	u16 addr;
	u16 value;
};

#define REG_UFS_CFG 0x200
#define MPHY_SRAM_BYPASS_BIT			BIT(20)
#define MPHY_SRAM_INIT_DONE_BIT			(0x1U<<24)
#define MPHY_SRAM_EXT_LD_DONE_BIT		(0x1U<<19)
#define CFG_CLK_FREQ_MASK 			(0x3f<<8)
#define CFG_CLK_19_2M 				(0x13<<8)
#define REF_CLK_UNIPRO_SEL_BIT 			(0x1U<<5)
#define REF_CLK_APP_SEL_BIT 			(0x1U<<4)
#define SUNXI_UFS_REF_CLK_EN_APP_EN 		(1U<<3)
#define REF_CLK_FREQ_SEL_MASK 			(0x3U)
#define REF_CLK_FREQ_SEL_26M 			(0x1U)
#define REG_UFS_CLK_GATE 0x204
#define MPHY_CFGCLK_GATE_BIT 			(1U<<16)
#define CLK24M_GATE_BIT 			(1U<<17)
#define HW_RST_N 	 			(0x1U<<2)
#define REG_UFS_PPU_ACTIVE 0x32c
#define PPU_ACTIVE_EN				(1U << 0)
#define SELIND_LN0_RX 0x04
#define SELIND_LN1_RX 0x05
#define TC_CBC_REG_ADDR_LSB			0x8116
#define TC_CBC_REG_ADDR_MSB			0x8117
#define TC_CBC_REG_WR_LSB			0x8118
#define TC_CBC_REG_WR_MSB			0x8119
#define TC_CBC_REG_RD_LSB			0x811a
#define TC_CBC_REG_RD_MSB			0x811b
#define TC_CBC_REG_RD_WR_SEL			0x811c
#define	TC_LSB(x)				(((x) >> 0) & 0xff)
#define	TC_MSB(x)				(((x) >> 8) & 0xff)
#define CBRATSEL			0x8114
#define CBC_REG_RD_WR_SEL			0x811c
#define CBC_REG_WRITE			0x01
#define MPLL_PWR_CTL_CAL_CTRL			0x20
#define MPLL_SKIPCAL_COARSE_TUNE		0x28
#define RAWAONLANEN_DIG_FAST_FLAGS0		0x401c
#define RAWAONLANEN_DIG_AFE_ATT_IDAC_OFST0	0x4000
#define RAWAONLANEN_DIG_AFE_CTLE_IDAC_OFST0 	0x4001
#define RAWAONLANEN_DIG_RX_ADPT_DFE_TAP3_0 	0x401e
#define RAWAONLANEN_DIG_RX_ADPT_DFE_TAP3_1 	0x411e
#define RAWAONLANEN_DIG_AFE_ATT_IDAC_OFST1	0x4100
#define RAWAONLANEN_DIG_AFE_CTLE_IDAC_OFST1 	0x4101
#define RAWAONLANEN_DIG_FAST_FLAGS1		0x411c
#define RAWAONLANEN_DIG_MPLLA_COARSE_TUNE	0x7014
#define RAWMEM_DIG_RAM_CMN0_B0_R0 		(0xc000)
#define RMMI_CBCRCTRL			0x811f
#define RMMI_RXSQCONTROL		0x8009
#define RMMI_RXRHOLDCTRLOPT		0x8013
#define RMMI_CBREFCLKCTRL2		0x8132
#define EXT_COARSE_TUNE_RATEB		0x814e
#define EXT_COARSE_TUNE_RATEA		0x814d
#define REG_16_LSB(x)				((x) & 0xff)
#define REG_16_MSB(x)				(((x) >> 8) & 0x00ff)
#define VS_MPHYCFGUPDT		0xD085
#define VS_POWERSTATE		0xD083
#define VS_MPHY_DISABLE         0xd0c1
#define VS_DEBUG_SAVE_CONFIG_TIME 0xd0a0
#define VS_CLK_MUX_SWITCHING_TIMER 0xd0fb
#define PA_HS_MODE_A 1
#define PA_HS_MODE_B 2
#define T_CONNECTIONSTATE	0x4020
#define T_CPORTFLAGS		0x4025
#endif
