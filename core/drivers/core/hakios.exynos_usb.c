/*
 * The Galaxy S9's USB port, the SoC's half: the Exynos 9810's clocks, power isolation and USB PHY, brought up for the
 * device-neutral gadget driver (drivers/core/hakios.dwc3.c, which owns the boot-args: usb_gadget=N). This file is the
 * glue (sys: hakios.usb_glue.h); the DWC3 controller itself is the gadget driver's.
 *
 * The hardware. The DWC3 (DesignWare USB 3.0 DRD) at 0x10C00000, interrupt SPI 244 (the gadget driver polls). Its
 * USB 2.0 PHY and link control ("USBCON", Samsung's USB 3.1 CAL, version 0x300) at 0x11100000; the USB/DisplayPort
 * combo PHY for SuperSpeed at 0x110A0000/0x110B0000, which is NOT used: the link runs at high speed with its PIPE3
 * side forced idle, as the BSP itself leaves it until the SuperSpeed PHY is set up. Power: the PMU's USB PHY
 * isolation at 0x14060000 + 0x72C bit 0 (the DP/SuperSpeed one, +0x704, left alone). Clocks: CMU_TOP's
 * CLKCMU_FSYS0_USB30DRD (mux, divider, gate at 0x1A240000 +0x1060/+0x1858/+0x2064) into CMU_FSYS0's user mux
 * (0x11000000 +0x1E0) and the link's Q-channel gates (+0x304C/+0x3050/+0x3054/+0x3058), which Linux leaves to
 * the hardware (composite.c:1375: enabling a VCLK_GATE is a no-op). Supplies: the S2MPS18's LDO9-14, always on
 * (the dt's regulator-always-on, mode 1); Android's USB stack puts them into mode 3 (normal) while USB is in use.
 *
 * What UEFI did. Nothing: Silicium's starlte FD at uefi/BASE (e51cd877) has no USB driver in its DXE list
 * (Platforms/Samsung/starltePkg/Include/DXE.inc), and the S5E9810 has only the null PlatformUsbfnLib, so its
 * UsbfnDwc3Dxe would refuse the SoC even if it were there. What S-Boot did is not known (it has a USB download
 * mode and charger detection): step 1 reads it, and step 3 (the gadget driver) stops a running controller and
 * resets it whatever it finds. The PHY sequence of step 2 resets the link and the PHY itself (CLKRST).
 *
 * THE SEQUENCE (step 2), each write read back and said; the BSP's order (dwc3_core_soft_reset: phy_power_on, then
 * phy_init's exynos_usbdrd_utmi_init: phy_exynos_usb_v3p1_enable then _pipe_ovrd):
 *   a  PMU +0x72C bit 0 set: the PHY out of isolation (phy-exynos-usbdrd.c:415-426, 1495, 1777; dt pmu_offset 0x72C,
 *      pmu_mask 0 -> BIT(0))
 *   b  LINK_CTRL: the Q-channel workaround: DIS_QACT_ID0/VBUS_VALID/BVALID/LINKGATE set, FORCE_QACT clear, 500 us,
 *      then FORCE_QACT set (phy-exynos-usb3p1.c:26-45)
 *   c  CLKRST LINK_SW_RST pulsed 10 us (usb3p1.c:230-239)
 *   d  CLKRST PHY_SW_RST and PHY_RST_SEL set (:101-116)
 *   e  HSP_TEST SIDDQ clear: the 2.0 PHY powered (:87-94, version 3.0.0)
 *   f  UTMI FORCE_SUSPEND, FORCE_SLEEP, DP_PULLDOWN, DM_PULLDOWN clear (:252-257)
 *   g  HSP EN_UTMISUSPEND set, COMMONONN set (dt common_block_disable = 1) (:259-265)
 *   h  100 us, then CLKRST PHY_RST_SEL set, PHY_SW_RST and PORT_RST clear (:279-280, 118-134)
 *   i  VBUS from the PHY's own pad is not used (dt is_not_vbus_pad = 1): LINK_CTRL BUS_FILTER_BYPASS = 0xF, UTMI
 *      FORCE_BVALID and FORCE_VBUSVALID set, HSP VBUSVLDEXTSEL and VBUSVLDEXT set (:56-67, 307-325)
 *   j  LINK_PORT HUB_PORT_SEL_OCD_U3/U2 set (dt use_io_for_ovc = 0) (:327-336)
 *   k  (not done: ReWA, the BSP's hs_rewa = 1 (usbdrd.c:1009, usb3p1.c:339-340), is the wake-up assist of a suspended
 *      link; a link that never suspends does not need it)
 *   l  pipe_ovrd: LINK_CTRL PIPE3_FORCE_EN and PIPE3_FORCE_RX_ELEC_IDLE set, PIPE3_FORCE_PHY_STATUS clear;
 *      COMBO_PMA_CTRL PMA_LOW_PWRN set (:196-212). The BSP undoes this in pipe3_init (pma_ready, :136-165) when it
 *      brings the SuperSpeed PHY up; this driver does not, so the link sees the SuperSpeed lanes as idle.
 * Not done: the PHY tuning (HSP_TUNE from the dt's hs_tune_param; the value the boot left is said), the OTP tuning
 * (CONFIG_EXYNOS_OTP), the Type-C orientation GPIO (SuperSpeed only).
 *
 * Registers: phy-exynos-usb3p1-reg.h (CTRL_VER :22, LINK_CTRL :24-35, LINK_PORT :40, :48-49, CLKRST :64-73, PWR :75,
 * COMBO_PMA_CTRL :139, :146, UTMI :153-161, HSP :163, :173-176, HSP_TUNE :185, HSP_TEST :215, :218-219).
 * Clocks: cmucal-sfr.c (CMU_TOP 0x1A240000 :14, FSYS0 0x11000000 :24; +0x1060/+0x2064/+0x1858 :456-458; FSYS0 user
 * mux +0x1E0 :1060, REF_CLK gate +0x206C :1063, the Q-channels :1087-1090; MUX SELECT [1:0], BUSY 16 :3133-3135; gate
 * CG_VAL 21, MANUAL 20 :3136-3137; divider ratio [3:0] :3141; user mux MUX_SEL bit 4, BUSY 7 :5064-5065; Q-channel
 * ENABLE 0, CLOCK_REQ 1 :5151-5164); Android's setting, mux 1 (PLL_SHARED0 / 4) and divider 7: cmucal-vclklut.c:158-163
 * through cmucal-vclk.c:187-190, 1833-1836; parents cmucal-node.c:195-200, 609-611; the dt's clocks 0x2C0 and 0x2C7 are
 * GATE_USB30DRD_USB30DRD_LINK and USB30DRD (include/dt-bindings/clock/exynos9810.h:260, 265, 272; clk-exynos9810.c:191,
 * 416). PMU 0x14060000: the dt's system-controller@14060000 (starlte.dts:4969-4971), the phy node's pmu_offset
 * (starlte.dts:5340-5342). The LDOs: s2mps18.c:127-148 (s2m_ldo_set_mode: L9CTRL + n - 9, mode << 6, mask 0xC0),
 * s2mps18-private.h:116, 272; dwc3/otg.c:196-210 (mode 3 on, 1 off); the dt's LDO9-14 (starlte_eur_open_26.dts:8997-9062).
 * All of Samsung's kernel fork (Scion-Project/android_kernel_samsung_exynos9810, lineage-24.0, e5906667068e), GPL-2.0:
 * read for facts only, no code taken.
 *
 * THE EXYNOS 9610 (Motorola One Action, troika; usb_gadget_soc=exynos9610). The same USB 2.0 link control (the dt's
 * phy@131D0000, phy_version 0x300, common_block_disable = 1, is_not_vbus_pad = 1, use_io_for_ovc = 0), so the same
 * sequence; what differs is in `soc9610` below: the DWC3 at 0x13200000 and USBCON at 0x131D0000 (the phone's dt), the
 * PHY's isolation at PMU 0x11860000 + 0x704 bit 3 (the dt's pmu_mask 0x3 is a bit NUMBER: the BSP's probe does
 * BIT(pmu_mask)), and the clocks in CMU_TOP (0x12100000) and CMU_USB (0x13030000, cmucal-sfr.c). Its PMIC is an
 * S2MPU09: the supplies are neither read nor changed (usb_gadget_ldo does nothing). The dividers Android sets are not
 * known: usb_gadget_clk=1 opens a shut gate and selects the user mux, and leaves mux and divider as the boot left them.
 * The PMU is written only if the bit is not already set (the boot loader's fastboot had the port up). BSP facts from
 * vizPilot/kernel_motorola_exynos9610 (twelve), GPL-2.0: read for facts only, no code taken. First run 28 December:
 * steps 1 and 2 ran, the PMU write read back 0, step 3's first SETTRANSFRESOURCE got no answer (docs/troika/USB.md).
 *
 * Status (the 9810's): run on the phone since 1 November (usb_gadget=5 max77705_usbsw=1, the S9's default: the USB log and
 * console); not in QEMU (which has no such PHY). Compiled in and out.
 */
#include <stdarg.h>
#include <stdint.h>
#include <libkern/libkern.h>
#include <mach/mach_types.h>
#include <pexpert/pexpert.h>
#include <sys/errno.h>
#include <sys/systm.h>
#include <sys/hakios.exynos_acpm.h>

#include "hakios.usb_glue.h"

extern vm_offset_t ml_io_map(vm_offset_t phys_addr, vm_size_t size);
extern void delay(int usec);

#define DWC3_SIZE               0x10000u
#define USBCON_SIZE             0x1000u         /* the dt's 0x200, mapped as a page */
#define GATE_MANUAL             (1u << 20)
#define GATE_CG_VAL             (1u << 21)
#define USER_MUX_SEL            (1u << 4)

/* USBCON (phy-exynos-usb3p1-reg.h) */
#define CTRL_VER                0x00u
#define LINK_CTRL               0x04u
#define  LC_FORCE_RX_ELEC_IDLE  (1u << 18)
#define  LC_FORCE_PHY_STATUS    (1u << 17)
#define  LC_PIPE3_FORCE_EN      (1u << 16)
#define  LC_DIS_QACT_LINKGATE   (1u << 12)
#define  LC_DIS_QACT_ID0        (1u << 11)
#define  LC_DIS_QACT_VBUS_VALID (1u << 10)
#define  LC_DIS_QACT_BVALID     (1u << 9)
#define  LC_FORCE_QACT          (1u << 8)
#define  LC_BUS_FILTER_BYPASS   (0xFu << 4)
#define LINK_PORT               0x08u
#define  LP_SEL_OCD_U3          (1u << 3)
#define  LP_SEL_OCD_U2          (1u << 2)
#define CLKRST                  0x20u
#define  CR_LINK_PCLK_SEL       (1u << 7)
#define  CR_PHY_SW_RST          (1u << 3)
#define  CR_PHY_RST_SEL         (1u << 2)
#define  CR_PORT_RST            (1u << 1)
#define  CR_LINK_SW_RST         (1u << 0)
#define PWR                     0x24u
#define COMBO_PMA_CTRL          0x48u
#define  PMA_LOW_PWRN           (1u << 4)
#define UTMI                    0x50u
#define  UTMI_FORCE_VBUSVALID   (1u << 5)
#define  UTMI_FORCE_BVALID      (1u << 4)
#define  UTMI_DP_PULLDOWN       (1u << 3)
#define  UTMI_DM_PULLDOWN       (1u << 2)
#define  UTMI_FORCE_SUSPEND     (1u << 1)
#define  UTMI_FORCE_SLEEP       (1u << 0)
#define HSP                     0x54u
#define  HSP_VBUSVLDEXTSEL      (1u << 13)
#define  HSP_VBUSVLDEXT         (1u << 12)
#define  HSP_EN_UTMISUSPEND     (1u << 9)
#define  HSP_COMMONONN          (1u << 8)
#define HSP_TUNE                0x58u
#define HSP_TEST                0x5Cu
#define  HSP_TEST_SIDDQ         (1u << 24)
#define  HSP_TEST_LINESTATE(v)  (((v) >> 20) & 3u)

/* the S2MPS18's LDO9-14 (s2mps18-private.h:116, 272) */
#define S2MPS18_L9CTRL          0x52u
#define LDO_MODE_SHIFT          6
#define LDO_MODE_MASK           0xC0u

/* what differs between the two SoCs */
struct exynos_usb_soc {
	const char *name, *cmu_name;    /* cmu: the block with the controller's user mux (CMU_FSYS0, CMU_USB) */
	uint32_t dwc3_pa, usbcon_pa;
	uint32_t pmu_pa, pmu_phy, pmu_phy_bit, pmu_dp;          /* pmu_dp 0: none to report */
	uint32_t top_pa, top_mux, top_div, top_gate;
	uint32_t cmu_pa, user_mux, refclk_gate, qch[4];         /* user mux bit 4: 0 OSCCLK, 1 from CMU_TOP */
	bool android_clk;       /* CMU_TOP's mux and divider as Android sets them are known */
	uint32_t android_mux, android_div;
	bool s2mps18;           /* the PHY's supplies are the S2MPS18's LDO9-14 */
};

static const struct exynos_usb_soc soc9810 = {
	.name = "exynos9810", .cmu_name = "CMU_FSYS0",
	.dwc3_pa = 0x10C00000u, .usbcon_pa = 0x11100000u,
	.pmu_pa = 0x14060000u, .pmu_phy = 0x072Cu, .pmu_phy_bit = 1u << 0, .pmu_dp = 0x0704u,
	.top_pa = 0x1A240000u, .top_mux = 0x1060u, .top_div = 0x1858u, .top_gate = 0x2064u,
	.cmu_pa = 0x11000000u, .user_mux = 0x01E0u, .refclk_gate = 0x206Cu, .qch = { 0x304Cu, 0x3050u, 0x3054u, 0x3058u },
	.android_clk = true, .android_mux = 1 /* DIV_PLL_SHARED0_DIV4 */, .android_div = 7,
	.s2mps18 = true,
};

static const struct exynos_usb_soc soc9610 = {
	.name = "exynos9610", .cmu_name = "CMU_USB",
	.dwc3_pa = 0x13200000u, .usbcon_pa = 0x131D0000u,
	.pmu_pa = 0x11860000u, .pmu_phy = 0x0704u, .pmu_phy_bit = 1u << 3,
	.top_pa = 0x12100000u, .top_mux = 0x108Cu, .top_div = 0x1894u, .top_gate = 0x2098u,
	.cmu_pa = 0x13030000u, .user_mux = 0x0140u, .refclk_gate = 0x2044u, .qch = { 0x3028u, 0x302Cu, 0x3030u, 0x3034u },
};

static const struct exynos_usb_soc *soc = &soc9810;     /* set by the glue asked for */
static bool deisolated;                                 /* the PHY's isolation was lifted here, not by the boot */
static vm_offset_t usbcon, pmu, top, cmu;
static bool mapped;

static inline uint32_t
rd(vm_offset_t base, uint32_t off)
{
	return *(volatile uint32_t *)(base + off);
}

static inline void
wr(vm_offset_t base, uint32_t off, uint32_t value)
{
	*(volatile uint32_t *)(base + off) = value;
	__asm__ volatile ("dsb sy" ::: "memory");
}

/*
 * PMU registers through EL3 (usb_gadget_pmu=1): the function and its operations as mainline Linux uses them on
 * Google's Exynos-based GS101 (drivers/soc/samsung/gs101-pmu.c, TENSOR_SMC_PMU_SEC_REG). Not known to exist on the
 * 9610's firmware: an unknown function answers an error, and nothing is then written.
 */
#define PMU_SMC                 0x82000504u
#define PMU_SMC_READ            0u
#define PMU_SMC_RMW             2u

static uint64_t
pmu_smc(uint64_t reg_pa, uint64_t op, uint64_t mask, uint64_t value, uint64_t *out)
{
	register uint64_t x0 __asm__("x0") = PMU_SMC;
	register uint64_t x1 __asm__("x1") = reg_pa;
	register uint64_t x2 __asm__("x2") = op;
	register uint64_t x3 __asm__("x3") = mask;
	register uint64_t x4 __asm__("x4") = value;

	__asm__ volatile ("smc #0" : "+r" (x0), "+r" (x1), "+r" (x2), "+r" (x3), "+r" (x4) : : "x5", "x6", "x7", "x8", "x9",
	    "x10", "x11", "x12", "x13", "x14", "x15", "x16", "x17", "memory");
	*out = x2;
	return x0;
}

static bool
map_all(usb_glue_say_t say)
{
	if (mapped) {
		return true;
	}
	pmu = ml_io_map(soc->pmu_pa, 0x1000);
	top = ml_io_map(soc->top_pa, 0x4000);
	cmu = ml_io_map(soc->cmu_pa, 0x4000);
	usbcon = ml_io_map(soc->usbcon_pa, USBCON_SIZE);
	if (pmu == 0 || top == 0 || cmu == 0 || usbcon == 0) {
		say("usb: %s: could not map the PMU, CMU_TOP, %s or USBCON\n", soc->name, soc->cmu_name);
		return false;
	}
	mapped = true;
	return true;
}

static const char *const linestates[4] = { "SE0", "J", "K", "SE1" };

static void
say_usbcon(usb_glue_say_t say, const char *when)
{
	uint32_t test = rd(usbcon, HSP_TEST);

	say("usb: %s: USBCON %s: VER %08x LINK_CTRL %08x LINK_PORT %08x CLKRST %08x PWR %08x PMA %08x\n", soc->name, when,
	    rd(usbcon, CTRL_VER), rd(usbcon, LINK_CTRL), rd(usbcon, LINK_PORT), rd(usbcon, CLKRST), rd(usbcon, PWR),
	    rd(usbcon, COMBO_PMA_CTRL));
	say("usb: %s: USBCON %s: UTMI %08x HSP %08x HSP_TUNE %08x HSP_TEST %08x (SIDDQ %u, line %s)\n", soc->name, when,
	    rd(usbcon, UTMI), rd(usbcon, HSP), rd(usbcon, HSP_TUNE), test, (test & HSP_TEST_SIDDQ) ? 1 : 0,
	    linestates[HSP_TEST_LINESTATE(test)]);
}

static void
say_ldos(usb_glue_say_t say)
{
	char line[160];
	int n = 0;

	if (!hakios_acpm_init(say)) {
		say("usb: %s: ACPM not usable: the S2MPS18's LDO9-14 not read\n", soc->name);
		return;
	}
	for (uint32_t i = 0; i < 6; i++) {
		uint8_t v = 0;
		int e = hakios_acpm_pmic_read(HAKIOS_ACPM_PMIC_PMIC, S2MPS18_L9CTRL + i, &v);

		n += snprintf(line + n, sizeof(line) - (size_t)n, " L%u %s%02x(mode %u)", 9 + i, e ? "err " : "", v,
		    (unsigned)(v >> LDO_MODE_SHIFT));
	}
	say("usb: %s: S2MPS18 LDO9-14 CTRL:%s (mode 1 on with the AP, 3 Android's USB mode)\n", soc->name, line);
}

/* the clocks as the boot left them; true when the DWC3 and USBCON have a clock to be read with */
static bool
say_clocks(usb_glue_say_t say)
{
	uint32_t gate = rd(top, soc->top_gate), mux = rd(top, soc->top_mux), div = rd(top, soc->top_div);
	uint32_t user = rd(cmu, soc->user_mux);
	bool top_shut = (gate & GATE_MANUAL) && !(gate & GATE_CG_VAL);
	bool from_top = (user & USER_MUX_SEL) != 0;

	say("usb: %s: CMU_TOP USB30DRD: mux %08x (select %u), div %08x (ratio %u), gate %08x (MANUAL %u CG_VAL %u)%s\n",
	    soc->name, mux, mux & 3, div, div & 0xf, gate, (gate & GATE_MANUAL) ? 1 : 0, (gate & GATE_CG_VAL) ? 1 : 0,
	    top_shut ? ": SHUT" : "");
	say("usb: %s: %s: user mux %08x (%s), REF_CLK gate %08x, QCH %08x %08x %08x %08x\n", soc->name, soc->cmu_name, user,
	    from_top ? "from CMU_TOP" : "OSCCLK", rd(cmu, soc->refclk_gate), rd(cmu, soc->qch[0]), rd(cmu, soc->qch[1]),
	    rd(cmu, soc->qch[2]), rd(cmu, soc->qch[3]));
	return !(from_top && top_shut);
}

static bool
exynos_look(usb_glue_say_t say, __unused uint32_t flags)
{
	if (!map_all(say)) {
		return false;
	}
	uint32_t iso = rd(pmu, soc->pmu_phy);

	say("usb: %s: PMU USB PHY +%#x %08x (%s)\n", soc->name, soc->pmu_phy, iso,
	    (iso & soc->pmu_phy_bit) ? "out of isolation" : "isolated");
	if (soc->pmu_dp != 0) {
		say("usb: %s: PMU DP/SS PHY +%#x %08x\n", soc->name, soc->pmu_dp, rd(pmu, soc->pmu_dp));
	}
	bool readable = say_clocks(say);
	if (soc->s2mps18) {
		say_ldos(say);
	}
	if (!readable) {
		say("usb: %s: the controller's clock is shut at CMU_TOP: USBCON and the DWC3 are not read (usb_gadget_clk=1 opens it)\n", soc->name);
		return false;
	}
	say_usbcon(say, "as the boot left it");
	return true;
}

/* one register: set and clear bits, read back, said */
static uint32_t
change(usb_glue_say_t say, const char *step, const char *name, uint32_t off, uint32_t set, uint32_t clear)
{
	uint32_t before = rd(usbcon, off), want = (before & ~clear) | set;

	wr(usbcon, off, want);
	uint32_t after = rd(usbcon, off);
	say("usb: %s: 2%s: %s %08x -> %08x%s\n", soc->name, step, name, before, after, after == want ? "" : " (NOT as written)");
	return after;
}

static int
exynos_phy_on(usb_glue_say_t say, uint32_t flags)
{
	if (!map_all(say)) {
		return ENXIO;
	}

	/* the clocks: open only what is shut, and only as Android sets it (where that is known) */
	uint32_t gate = rd(top, soc->top_gate), user = rd(cmu, soc->user_mux);
	if ((gate & GATE_MANUAL) && !(gate & GATE_CG_VAL)) {
		if (!(flags & USB_GLUE_CLK)) {
			say("usb: %s: 2: CMU_TOP's USB30DRD gate is shut and usb_gadget_clk is not 1: stopping here\n", soc->name);
			return ENXIO;
		}
		uint32_t mux = rd(top, soc->top_mux), div = rd(top, soc->top_div);
		if (soc->android_clk && (mux & 3) != soc->android_mux) {
			wr(top, soc->top_mux, (mux & ~3u) | soc->android_mux);
		}
		if (soc->android_clk && (div & 0xf) != soc->android_div) {
			wr(top, soc->top_div, (div & ~0xfu) | soc->android_div);
		}
		wr(top, soc->top_gate, gate | GATE_CG_VAL);
		say("usb: %s: 2: usb_gadget_clk=1: CMU_TOP mux %08x div %08x gate %08x\n", soc->name, rd(top, soc->top_mux),
		    rd(top, soc->top_div), rd(top, soc->top_gate));
		if (!(rd(top, soc->top_gate) & GATE_CG_VAL)) {
			return EIO;
		}
	}
	if (!(user & USER_MUX_SEL) && (flags & USB_GLUE_CLK)) {
		wr(cmu, soc->user_mux, user | USER_MUX_SEL);
		delay(10);
		say("usb: %s: 2: usb_gadget_clk=1: %s user mux %08x -> %08x (from CMU_TOP)\n", soc->name, soc->cmu_name, user,
		    rd(cmu, soc->user_mux));
	}

	/* the supplies: mode 3 (Android's while USB is up), only when asked, each read back */
	if ((flags & USB_GLUE_LDO) && soc->s2mps18 && hakios_acpm_init(say)) {
		for (uint32_t i = 0; i < 6; i++) {
			uint8_t v = 0;

			if (hakios_acpm_pmic_update(HAKIOS_ACPM_PMIC_PMIC, S2MPS18_L9CTRL + i, 3u << LDO_MODE_SHIFT, LDO_MODE_MASK) != 0 ||
			    hakios_acpm_pmic_read(HAKIOS_ACPM_PMIC_PMIC, S2MPS18_L9CTRL + i, &v) != 0) {
				say("usb: %s: 2: usb_gadget_ldo=1: LDO%u: ACPM failed\n", soc->name, 9 + i);
				continue;
			}
			say("usb: %s: 2: usb_gadget_ldo=1: LDO%u CTRL now %02x (mode %u)\n", soc->name, 9 + i, v, (unsigned)(v >> LDO_MODE_SHIFT));
		}
	}

	say_usbcon(say, "before");

	/* a: written only when the boot left the PHY isolated */
	uint32_t iso = rd(pmu, soc->pmu_phy);
	if (!(iso & soc->pmu_phy_bit)) {
		wr(pmu, soc->pmu_phy, iso | soc->pmu_phy_bit);
		deisolated = true;
	}
	uint32_t now = rd(pmu, soc->pmu_phy);
	say("usb: %s: 2a: PMU +%#x %08x -> %08x (%s)\n", soc->name, soc->pmu_phy, iso, now,
	    (now & soc->pmu_phy_bit) ? "the PHY out of isolation" : "NOT as written: the PHY stays isolated");
	if (!(now & soc->pmu_phy_bit) && (flags & USB_GLUE_PMU) && !soc->s2mps18) {
		uint64_t pa = soc->pmu_pa + soc->pmu_phy, value = 0;

		say("usb: %s: 2a: usb_gadget_pmu=1: asking EL3 (SMC %#x) to read the register\n", soc->name, PMU_SMC);
		uint64_t status = pmu_smc(pa, PMU_SMC_READ, 0, 0, &value);
		say("usb: %s: 2a: EL3 read: status %#llx value %#llx\n", soc->name, status, value);
		if (status == 0) {
			status = pmu_smc(pa, PMU_SMC_RMW, soc->pmu_phy_bit, soc->pmu_phy_bit, &value);
			now = rd(pmu, soc->pmu_phy);
			if (now & soc->pmu_phy_bit) {
				deisolated = true;      /* (lifted through EL3: phy_off's plain write may not undo it) */
			}
			say("usb: %s: 2a: EL3 set bit: status %#llx, the register now reads %08x\n", soc->name, status, now);
		}
	}

	/* b: the Q-channel workaround (phy-exynos-usb3p1.c exynos_cal_usbphy_q_ch(, 1)) */
	uint32_t v = rd(usbcon, LINK_CTRL);
	v |= LC_DIS_QACT_ID0 | LC_DIS_QACT_VBUS_VALID | LC_DIS_QACT_BVALID | LC_DIS_QACT_LINKGATE;
	v &= ~LC_FORCE_QACT;
	delay(500);
	wr(usbcon, LINK_CTRL, v);
	delay(500);
	v = rd(usbcon, LINK_CTRL) | LC_FORCE_QACT;
	delay(500);
	wr(usbcon, LINK_CTRL, v);
	say("usb: %s: 2b: LINK_CTRL %08x (Q-channel: QACT forced, its other sources off)\n", soc->name, rd(usbcon, LINK_CTRL));

	/* c: the link reset */
	v = rd(usbcon, CLKRST);
	wr(usbcon, CLKRST, v | CR_LINK_SW_RST);
	delay(10);
	wr(usbcon, CLKRST, v & ~CR_LINK_SW_RST);
	say("usb: %s: 2c: CLKRST %08x (LINK_SW_RST pulsed)\n", soc->name, rd(usbcon, CLKRST));

	change(say, "d", "CLKRST", CLKRST, CR_PHY_SW_RST | CR_PHY_RST_SEL, 0);                 /* d */
	change(say, "e", "HSP_TEST", HSP_TEST, 0, HSP_TEST_SIDDQ);                             /* e */
	change(say, "f", "UTMI", UTMI, 0, UTMI_FORCE_SUSPEND | UTMI_FORCE_SLEEP | UTMI_DP_PULLDOWN | UTMI_DM_PULLDOWN);
	change(say, "g", "HSP", HSP, HSP_EN_UTMISUSPEND | HSP_COMMONONN, 0);                  /* g */
	delay(100);                                                                             /* h */
	change(say, "h", "CLKRST", CLKRST, CR_PHY_RST_SEL, CR_PHY_SW_RST | CR_PORT_RST);
	change(say, "i", "LINK_CTRL", LINK_CTRL, LC_BUS_FILTER_BYPASS, 0);                     /* i */
	change(say, "i", "UTMI", UTMI, UTMI_FORCE_BVALID | UTMI_FORCE_VBUSVALID, 0);
	change(say, "i", "HSP", HSP, HSP_VBUSVLDEXTSEL | HSP_VBUSVLDEXT, 0);
	change(say, "j", "LINK_PORT", LINK_PORT, LP_SEL_OCD_U3 | LP_SEL_OCD_U2, 0);            /* j */
	change(say, "l", "LINK_CTRL", LINK_CTRL, LC_PIPE3_FORCE_EN | LC_FORCE_RX_ELEC_IDLE, LC_FORCE_PHY_STATUS);   /* l */
	change(say, "l", "COMBO_PMA_CTRL", COMBO_PMA_CTRL, PMA_LOW_PWRN, 0);
	if (flags & USB_GLUE_PCLK) {
		change(say, "m (usb_gadget_pclk=1)", "CLKRST", CLKRST, CR_LINK_PCLK_SEL, 0);
	}
	say_usbcon(say, "after");
	return 0;
}

static void
exynos_phy_state(char *out, unsigned size)
{
	if (!mapped) {
		snprintf(out, size, "(not mapped)");
		return;
	}
	uint32_t test = rd(usbcon, HSP_TEST), utmi = rd(usbcon, UTMI);

	snprintf(out, size, "line %s, UTMI %08x (VBUSVALID forced %u), SIDDQ %u", linestates[HSP_TEST_LINESTATE(test)], utmi,
	    (utmi & UTMI_FORCE_VBUSVALID) ? 1 : 0, (test & HSP_TEST_SIDDQ) ? 1 : 0);
}

/* the 2.0 PHY powered down (SIDDQ) and isolated again, as phy_power_en(, 0) and phy_power_off do (usb3p1.c:87-94, usbdrd.c:1502-1511) */
static void
exynos_phy_off(void)
{
	if (!mapped) {
		return;
	}
	wr(usbcon, HSP_TEST, rd(usbcon, HSP_TEST) | HSP_TEST_SIDDQ);
	/* the 9810 isolates it again whatever the boot left; the 9610 only what was lifted here */
	if (soc->s2mps18 || deisolated) {
		wr(pmu, soc->pmu_phy, rd(pmu, soc->pmu_phy) & ~soc->pmu_phy_bit);
	}
}

#define EXYNOS_GLUE(soc_name, pa, awake) { \
	.name = soc_name, .dwc3_pa = pa, .dwc3_size = DWC3_SIZE, .u3_awake = awake, \
	.look = exynos_look, .phy_on = exynos_phy_on, .phy_state = exynos_phy_state, .phy_off = exynos_phy_off }

static const struct hakios_usb_glue exynos9810_glue = EXYNOS_GLUE("exynos9810", 0x10C00000u, false);
static const struct hakios_usb_glue exynos9610_glue = EXYNOS_GLUE("exynos9610", 0x13200000u, true);

const struct hakios_usb_glue *
hakios_usb_glue_exynos9810(void)
{
	soc = &soc9810;
	return &exynos9810_glue;
}

const struct hakios_usb_glue *
hakios_usb_glue_exynos9610(void)
{
	soc = &soc9610;
	return &exynos9610_glue;
}
