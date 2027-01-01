/*
 * The modem of the Motorola One Action (troika, Exynos 9610, Samsung SS360AP "Shannon" S337AP): a real driver for the
 * CP, its legacy 4 MB IPC link and the SIT/RCM protocol above it. docs/troika/MODEM.md has what was learned about
 * the hardware and the protocol; the probe that got there is in drivers/core/hakios.troika_pm.c (troika_pm=5..11).
 *
 * troika_modem=1   bring the CP up (stage 2 and 3: image, NV read only from the EFS, secure check, PHONE_START /
 *                  INIT_END through hakios_troika_cp_bringup()), attach the mailbox interrupt (GIC SPI 40, INTID 72;
 *                  mcu_ipc@11920000 in the device tree), then drive the FMT link: EXYNOS frames on FMT0 (channel
 *                  0xF5) with the circular queues of the 4 MB map (fmt tx/rx + raw tx/rx, head/tail and wrap), the
 *                  RCM request/response engine (tokens, one outstanding request, timeout and retry count) and the SIT
 *                  client: radio power, SIM card power and subscription, SIM status / ATR / slot status, IMSI and IMEI
 *                  (only their shape goes to the log), network mode, and periodical CS / PS registration, operator and
 *                  signal strength. What it learns is published in sysctl kern.hakios.cellular_* for the rest of the
 *                  system (the SpringBoard injection in userland/src/inject_sb.c reads _up, _registered, _bars, _dbm,
 *                  _radio and _operator for the status bar's cellular items).
 * troika_modem=2   the same, with every FMT RX frame logged (the bring-up view).
 * troika_modem_order=0  chooses the activation order of sit_start() for the registration tests.
 *                  0 is the current order, 1 subscription first, 2 radio first, 3 wait for the SIM indication
 *                  before any SIT command, 4 subscription first and repeated at its usual point when the first
 *                  one was refused (docs/troika/MODEM.md).
 * troika_modem_nooff=1  skips the initial radio OFF cycle (test switch; ON only if not already on).
 * troika_modem_uicc2=<byte>  also sends SET_UICC_SUBSCRIPTION with this byte on FMT1, the second SIM's channel,
 *                  right after the FMT0 subscription; absent means nothing is sent on FMT1 (test switch).
 * troika_modem_reon=<n>  repeats SET_RADIO_POWER ON every ~15 s while no PLMN has appeared, at most n times
 *                  (test switch, after the s21-modem bring-up).
 * troika_modem_nodual=1  skips SET_DUAL_NTW_AND_PS_TYPE in the network configuration (ablation test switch).
 * troika_modem_noattach=1  skips SET_INITIAL_ATTACH_APN in the network configuration (ablation test switch).
 * troika_modem_vivoapn=1  the initial attach APN (and the data profile, when troika_modem_profile=1) carry the
 *                  home operator's own APN values (Vivo 72411: zap.vivo.com.br, user/password vivo, PAP,
 *                  IPV4V6/IP) instead of the generic "internet"/IP/no-auth ones every run so far sent, and the
 *                  attach message's APN type byte data[3] is 1 (default, as BuildSetInitialAttachApn lays it
 *                  out in docs/troika/MODEM.md) instead of the 0 the current code sends (test switch; the
 *                  Scion S9 comparison of 2026-12-31, docs/troika/MODEM.md).
 * troika_modem_claroapn=1  like troika_modem_vivoapn, with the Claro 72405 public values (java.claro.com.br,
 *                  user/password Claro, PAP, IPV4V6/IP) in the attach APN and data profile (test switch for
 *                  the SIM isolation runs, docs/troika/MODEM.md). If both are set, claroapn wins.
 * troika_modem_autosel=1  sends SET_NTW_MODE_AUTO (0x0704, no payload) once after radio ON (test switch).
 * troika_modem_plmn_rat=<n>  RAT (u32) of the manual PLMN selection 0x0705; default 0, the current behaviour.
 *                  RAT 4 is the form the cp3s/cp3t probes had accepted with cause 0 (docs/troika/MODEM.md).
 * troika_modem_plmn_late=<poll>  send the manual selection (troika_modem_plmn) only at this poll instead of
 *                  after the first one, and only when camped outside the target PLMN; 0/absent keeps the
 *                  current timing (test switch).
 * troika_modem_netlist=<rat>  ask GET_AVAILABLE_NETWORKS (0x0706) once at poll 3 with this u32 RAT, logging
 *                  cause, length and the shape of the answer only; absent means never asked (test switch).
 * troika_modem_dbt=0  how DBT trace frames are captured (default): into a memory buffer while sit_start()
 *                  runs, nothing printed then, and dumped to the console only after sit_start() returns, at a
 *                  bounded rate, so the dump cannot flood the serial or stall the sequence. 1 counts frames
 *                  and bytes only. 2 is the old immediate whole-frame dump, explicit only: with sdm=2 it
 *                  flooded the serial (422 frames of about 1970 bytes) and the sequence died before the polls.
 *
 * Nothing happens without the boot-argument. Nothing here writes the flash: NV is read into the CP's memory by the
 * bring-up (read only), and every message goes to the CP over the IPC map.
 *
 * The link layout (drivers_misc_modem_if_modem_link_device_shmem.h of the GPL kernel, seen in the probe):
 *   +0x000000 magic (0xAA), access (1), fmt_tx_head/tail, fmt_rx_head/tail, raw_tx_head/tail, raw_rx_head/tail
 *   +0x001000 fmt_tx_buff[4096]   +0x002000 fmt_rx_buff[4096]
 *   +0x003000 raw_tx_buff[0x1FD000]   +0x200000 raw_rx_buff[0x200000]
 * The queues are circular with one byte always kept free (space = qsize + tail - head - 1 for the AP's TX queue and
 * usage = head - tail for its RX queue) and frame bytes may wrap around the end of the buffer.
 */
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <kern/clock.h>
#include <kern/sched_prim.h>
#include <kern/thread.h>
#include <libkern/libkern.h>
#include <mach/kern_return.h>
#include <mach/mach_time.h>
#include <mach/mach_types.h>
#include <pexpert/pexpert.h>
#include <sys/errno.h>
#include <sys/systm.h>
#include <sys/sysctl.h>
#include <sys/types.h>

extern vm_offset_t ml_io_map(vm_offset_t phys_addr, vm_size_t size);
extern void IOSleep(unsigned int milliseconds);
extern void loader_log_line(const char *line);   /* the live USB console, as troika_pm's say() does */
extern int hakios_troika_cp_bringup(vm_offset_t *mem_out, vm_offset_t *mbox_out);
extern kern_return_t gic_v3_spi_attach(uint32_t intid, bool edge, void (*handler)(void *context, uint32_t intid), void *context);
extern void gic_v3_spi_mask(uint32_t intid);
extern void gic_v3_spi_unmask(uint32_t intid);
extern void gic_v3_spi_detach(uint32_t intid);
extern uint64_t gic_v3_spi_count(uint32_t intid);

/* The data path's network interface (hakios.troika_cell.c): en1, ARP/DHCP, and the bare IP packets that
 * travel as the payload of the RAW PDP channels 1..10. */
extern void hakios_troika_cell_attach(void);
extern void hakios_troika_cell_receive(const uint8_t *packet, size_t length);
extern void hakios_troika_cell_drain(void);
extern void hakios_troika_cell_session(bool up, uint32_t address, uint32_t mask, uint32_t gateway, uint32_t dns1,
    uint32_t dns2, uint32_t mtu);

static int sit_say(const char *format, ...) __printflike(1, 2);

/* ---- the link and the mailbox ---------------------------------------------------------------------------------- */
#define IPC_OFFSET      0x8000000ULL    /* inside the CP's memory (0xF0000000), as the shmem node says: ipc_offset */
#define IPC_MAP_BYTES   0x400000u

#define FMT_TX_OFF      0x1000u
#define FMT_RX_OFF      0x2000u
#define RAW_TX_OFF      0x3000u
#define RAW_RX_OFF      0x200000u
#define FMT_TX_SIZE     4096u
#define FMT_RX_SIZE     4096u
#define RAW_TX_SIZE     2084864u        /* 0x1FD000 */
#define RAW_RX_SIZE     2097152u        /* 0x200000 */

#define CH_BOOT         0xF1u
#define CH_FMT0         0xF5u           /* umts_ipc0: the SIT RIL channel of SIM 1 */
#define CH_FMT1         0xF6u           /* umts_ipc1: SIM 2 */
#define FRAG_SINGLE     0xC000u

#define MBOX_BASE       0x11920000ULL
#define MB_INTGR0       0x08u
#define MB_INTCR0       0x0cu
#define MB_INTMR0       0x10u
#define MB_INTSR0       0x14u
#define MB_INTGR1       0x1cu
#define MB_ISSR0        0x80u
#define MB_ISSR1        0x84u           /* CP-to-AP message word */
#define MB_ISSR2        0x88u           /* AP-to-CP state word */
#define MB_ISSR3        0x8cu           /* CP state word */
#define MBOX_IRQ_SPI    40u             /* mcu_ipc@11920000: interrupts = <0 0x28 0> (SPI 40) */
#define MBOX_IRQ_INTID  (32u + MBOX_IRQ_SPI)

#define RCM_REQ         0u
#define RCM_RESP        1u
#define RCM_IND         2u
#define RCM_HDR_REQ     12u
#define RCM_HDR_RESP    12u
#define RCM_HDR_IND     6u
#define RCM_MAX_DATA    320u

static vm_offset_t g_mem, g_mbox;
static volatile uint32_t *ipc_map;
static volatile uint8_t *fmt_tx, *fmt_rx, *raw_tx, *raw_rx;

static uint16_t fmt_frame_seq;
static uint16_t fmt_ch_seq[2];          /* [0] FMT0, [1] FMT1 */
static volatile uint32_t irq_pending;
static volatile uint64_t irq_count;
static uint32_t rx_frames, rx_bad, tx_frames, rx_indications;
static uint32_t raw_frames, raw_bad, raw_cplog_frames, raw_cplog_bytes, raw_cplog_shown, raw_cplog_printed, raw_dbt_shown;
static uint32_t dbt_captured, dbt_captured_bytes, dbt_dropped, dbt_dropped_bytes;
static uint32_t raw_pdp_frames, raw_pdp_bytes, raw_tx_frames;
static uint16_t raw_frame_seq;
static uint8_t raw_ch_seq[16];
static int troika_pdp_ch = 1;    /* RAW channel of the first PDP context (EXYNOS_CH_ID_PDP_0) */
static bool verbose;
static bool irq_attached;
static int troika_uicc = 0;      /* troika_modem_uicc: ActivationStatus of SET_UICC_SUBSCRIPTION: 0 = DEACTIVATE
				  * (default, maintainer decision 2026-12-30: 0 is the value that camps, 1 does
				  * not), 1 = ACTIVATE, 2 = do not send it */
static int troika_rat = 9;       /* troika_modem_rat: RIL preferred network type (9 = LTE/GSM/WCDMA auto, 4 = LTE only) */
static char troika_plmn[8];      /* troika_modem_plmn: manual PLMN selection after the radio is on (e.g. "72411") */
static char troika_sms_pdu[260]; /* troika_modem_sms: PDU hex to send once registered (test path) */
static bool troika_time;         /* troika_modem_time=1: send SET_AP_SYSTEM_TIME before radio ON (test switch) */
static bool troika_profile;      /* troika_modem_profile=1: send SET_DATA_PROFILE (0x0613) with a default 3GPP profile
                                  * before the attach APN (test switch for the operator data profiles) */
static int troika_simflow;       /* troika_modem_sim: 0 = the power-cycle flow; 1 = keep the SIM the CP brought up
                                  * (skip SET_SIM_CARD_POWER OFF/ON and the slot mapping; test switch) */
static bool troika_sdm;          /* troika_modem_sdm=1: start an SDM diagnostic session on RAW channel 0x51 (CPLOG) */
static int troika_dbt_mode;      /* troika_modem_dbt: 0 = buffered, throttled dump after sit_start() (default);
                                  * 1 = count only; 2 = immediate whole-frame dump (the flooding old way) */
static int troika_order;         /* troika_modem_order: 0 = the current sit_start() order; 1 = SET_UICC_SUBSCRIPTION
                                  * before any radio power command; 2 = radio configured and on, subscription after
                                  * the 3 s wait; 3 = no SIT command before the 0x0210 SIM indication or 10 s;
                                  * 4 = like 1, but a refused early subscription is repeated at its usual point */
static bool sdm_started;
static bool troika_nooff;       /* troika_modem_nooff=1: no initial radio OFF cycle (Android comparison) */
static int troika_uicc2 = -1;   /* troika_modem_uicc2: byte for SET_UICC_SUBSCRIPTION on FMT1; -1 = send nothing */
static int troika_reon;         /* troika_modem_reon: max SET_RADIO_POWER ON repeats while no PLMN appears */
static bool troika_nodual;      /* troika_modem_nodual=1: skip SET_DUAL_NTW_AND_PS_TYPE (ablation) */
static bool troika_noattach;    /* troika_modem_noattach=1: skip SET_INITIAL_ATTACH_APN (ablation) */
static bool troika_vivoapn;     /* troika_modem_vivoapn=1: home operator APN values in attach/profile */
static bool troika_claroapn;    /* troika_modem_claroapn=1: Claro APN values in attach/profile (SIM isolation) */
static bool troika_autosel;     /* troika_modem_autosel=1: SET_NTW_MODE_AUTO once after radio ON */
static int troika_plmn_rat;     /* troika_modem_plmn_rat: RAT u32 of SET_NTW_MODE_MANUAL; 0 = current behaviour */
static int troika_plmn_late;    /* troika_modem_plmn_late: poll of the late manual selection; 0 = after poll 1 */
static int troika_netlist = -1; /* troika_modem_netlist: RAT u32 of GET_AVAILABLE_NETWORKS; -1 = never ask */
static bool uicc2_sent;
static int reon_done;
static uint32_t sit_radio_initial_state = 0xffffffffu;
static bool sit_radio_initial_read;

/* Phase 1 registration tests (docs/troika/MODEM.md, hypotheses 2 and 3): where sit_start() is, so a RAW frame on
 * a channel this driver does not speak (RFS is 0x29) can be logged with the step that was running, and when the
 * SIM/radio indications arrived, counted from the start of the initial drain. Recording only: nothing is answered
 * on those RAW channels, and no indication payload is logged. */
enum sit_phase {
	SIT_PHASE_BEFORE_RADIO_OFF = 0,
	SIT_PHASE_RADIO_OFF_SETTLE,
	SIT_PHASE_AFTER_SUBSCRIPTION,
	SIT_PHASE_AFTER_RADIO_ON,
	SIT_PHASE_NO_OFF_SETTLE,
};
static enum sit_phase sit_phase = SIT_PHASE_BEFORE_RADIO_OFF;
static const char *const sit_phase_names[] = {
	"before-radio-off", "radio-off-settle", "after-subscription", "after-radio-on", "no-off-settle",
};
static uint64_t drain_start_abs;        /* mach_absolute_time() when the initial drain began; 0 until then */
static uint32_t ind_sim_count, ind_radio_count, ind_radio_ready_count;
static uint32_t raw_other_ch_frames[256];
static uint32_t raw_other_frames, raw_other_logged;

static uint64_t
ms_since_drain(void)
{
	uint64_t ns = 0;

	if (drain_start_abs == 0)
		return 0;
	absolutetime_to_nanoseconds(mach_absolute_time() - drain_start_abs, &ns);
	return ns / 1000000;
}

/* A marker line for one activation order, with the RAW frame number and the DBT frame count of this instant, so
 * the console log and the DBT dump can be aligned offline. Orders 1..3 only: order 0 keeps the current log. */
static void
order_marker(const char *what)
{
	sit_say("modem: ORDER%d MARKER %s raw_frame %u dbt_frames %u dbt_captured %u dbt_dropped %u uicc %d "
	    "at %llu ms since initial drain\n", troika_order, what, raw_frames, raw_dbt_shown, dbt_captured,
	    dbt_dropped, troika_uicc, (unsigned long long)ms_since_drain());
}
/* A marker line for one Android-comparison variant, in the same shape as order_marker so the console log and
 * the DBT dump align offline the same way. Only emitted when the variant's boot-arg is set. */
static void
variant_marker(const char *what)
{
	sit_say("modem: VARIANT MARKER %s raw_frame %u dbt_frames %u dbt_captured %u dbt_dropped %u uicc %d "
	    "uicc2 %d at %llu ms since initial drain\n", what, raw_frames, raw_dbt_shown, dbt_captured,
	    dbt_dropped, troika_uicc, troika_uicc2, (unsigned long long)ms_since_drain());
}
static bool sdm_dump;            /* dump DBT frames once radio is on (set at poll 1) */
static bool sms_sent;

static inline uint16_t
get16(const uint8_t *p)
{
	return (uint16_t)(p[0] | p[1] << 8);
}

static inline uint32_t
get32(const uint8_t *p)
{
	return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static inline void
put16(uint8_t *p, uint16_t v)
{
	p[0] = (uint8_t)v;
	p[1] = (uint8_t)(v >> 8);
}

static inline void
put32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)v;
	p[1] = (uint8_t)(v >> 8);
	p[2] = (uint8_t)(v >> 16);
	p[3] = (uint8_t)(v >> 24);
}

static inline uint32_t
mbox_rd(uint32_t off)
{
	return *(volatile uint32_t *)(g_mbox + off);
}

static inline void
mbox_wr(uint32_t off, uint32_t v)
{
	*(volatile uint32_t *)(g_mbox + off) = v;
}

static void
hexdump(const char *what, const uint8_t *p, uint32_t n)
{
	char line[161];

	for (uint32_t off = 0; off < n; off += 48) {
		uint32_t len = (n - off) > 48 ? 48 : n - off;
		static const char h[] = "0123456789abcdef";

		for (uint32_t i = 0; i < len; i++) {
			line[2 * i] = h[p[off + i] >> 4];
			line[2 * i + 1] = h[p[off + i] & 15];
		}
		line[2 * len] = 0;
		sit_say("modem: %s[%u..%u]: %s\n", what, off, off + len - 1, line);
	}
}

/* The DBT dump, with a space every four bytes: the sanitiser that prepares a console log for the public
 * repository replaces runs of ten or more digits, and unspaced hex is full of them, which destroyed the
 * modem53-60 dumps offline (REDACTED_DIGITS inside the hex, offsets lost). Spaced groups keep every byte. */
static void
hexdump_spaced(const char *what, const uint8_t *p, uint32_t n)
{
	char line[161];

	for (uint32_t off = 0; off < n; off += 48) {
		uint32_t len = (n - off) > 48 ? 48 : n - off;
		static const char h[] = "0123456789abcdef";
		uint32_t w = 0;

		for (uint32_t i = 0; i < len; i++) {
			if (i != 0 && (i & 3) == 0)
				line[w++] = ' ';
			line[w++] = h[p[off + i] >> 4];
			line[w++] = h[p[off + i] & 15];
		}
		line[w] = 0;
		sit_say("modem: %s[%u..%u]: %s\n", what, off, off + len - 1, line);
	}
}

/* ---- DBT capture that cannot flood the serial ------------------------------------------------------------------
 * Seen on the device (docs/troika/MODEM.md, session modem69-72): with troika_modem_sdm=2 and the old immediate
 * whole-frame dump, 422 DBT frames of about 1970 bytes flooded the console, the sequence stopped at SIM card
 * power OFF and the kernel panicked in launchd before the polls, twice identically. The whole session is about
 * 900 frames and 855 KB of payload (modem67 log), which as spaced hex is about 2 MB of console text.
 *
 * Default mode (troika_modem_dbt=0) therefore prints nothing while sit_start() runs: frames are copied into this
 * buffer with their raw frame number, payload size, phase and instant, and the dump starts only after
 * sit_start() returns, sliced by a token bucket of DBT_DUMP_BYTES_PER_SEC payload bytes a second (about
 * 9.4 KB/s of spaced hex), at most one slice per pass of the poll loop. Frames that do not fit are counted as
 * dropped, never printed late in a burst: as the dump drains, compaction frees room and later frames are
 * captured again, so coverage is the first frames whole plus whatever arrives after room frees, with the drop
 * count saying exactly what is missing. Mode 1 counts only. Mode 2 is the old immediate dump, explicit only. */
#define DBT_BUF_BYTES           (512u * 1024u)
#define DBT_MAX_FRAMES          1024u
#define DBT_DUMP_BYTES_PER_SEC  4096u
#define DBT_DUMP_BURST_BYTES    1024u   /* token bucket cap: the largest burst one slice can print */

struct dbt_frame {
	uint32_t raw;           /* RAW frame number, for offline alignment with the console milestones */
	uint32_t off;           /* offset of the stored bytes in dbt_buf */
	uint32_t ms;            /* ms since the initial drain, when the frame arrived */
	uint16_t plen;          /* payload bytes the CP sent */
	uint16_t stored;        /* bytes kept here (the sample cap is 2048) */
	uint8_t phase;          /* enum sit_phase at arrival */
};
static uint8_t dbt_buf[DBT_BUF_BYTES];
static struct dbt_frame dbt_frames[DBT_MAX_FRAMES];
static uint32_t dbt_used;               /* bytes stored in dbt_buf */
static uint32_t dbt_count;              /* frames stored, dumped or not */
static uint32_t dbt_dump_idx;           /* next frame to dump */
static uint32_t dbt_dump_off;           /* bytes of that frame already printed */
static bool dbt_dump_allowed;           /* set once sit_start() has returned */
static bool dbt_drained_said;
static uint64_t dbt_last_slice_ms;
static uint32_t dbt_tokens;

/* Make room by dropping the frames already dumped: move what is left to the front. Only called from capture,
 * which runs in the modem thread, the same thread that dumps, so no locking. */
static void
dbt_compact(void)
{
	uint32_t keep_from, i;

	if (dbt_dump_idx == 0)
		return;
	keep_from = dbt_dump_idx < dbt_count ? dbt_frames[dbt_dump_idx].off : dbt_used;
	if (keep_from != 0 && keep_from < dbt_used)
		memmove(dbt_buf, dbt_buf + keep_from, dbt_used - keep_from);
	dbt_used -= keep_from;
	for (i = dbt_dump_idx; i < dbt_count; i++) {
		dbt_frames[i - dbt_dump_idx] = dbt_frames[i];
		dbt_frames[i - dbt_dump_idx].off -= keep_from;
	}
	dbt_count -= dbt_dump_idx;
	dbt_dump_idx = 0;
	dbt_dump_off = 0;
}

/* Capture one DBT frame in the default mode: copy only, print nothing. */
static void
dbt_capture(const uint8_t *sample, uint32_t take, uint32_t plen)
{
	struct dbt_frame *f;

	if (dbt_count == DBT_MAX_FRAMES || take > DBT_BUF_BYTES - dbt_used)
		dbt_compact();
	if (dbt_count == DBT_MAX_FRAMES || take > DBT_BUF_BYTES - dbt_used) {
		dbt_dropped++;
		dbt_dropped_bytes += plen;
		return;
	}
	f = &dbt_frames[dbt_count++];
	f->raw = raw_frames;
	f->off = dbt_used;
	f->ms = (uint32_t)ms_since_drain();
	f->plen = plen > 0xffffu ? 0xffffu : (uint16_t)plen;
	f->stored = (uint16_t)take;
	f->phase = (uint8_t)sit_phase;
	memcpy(dbt_buf + dbt_used, sample, take);
	dbt_used += take;
	dbt_captured++;
	dbt_captured_bytes += plen;
	dbt_drained_said = false;
}

/* Print one slice of the buffered dump, bounded by the token bucket. Called from the poll loop after
 * sit_start() returned; never from the capture path, so the sequence itself cannot be stalled by printing. */
static void
dbt_dump_slice(void)
{
	uint64_t now;
	uint32_t budget;

	if (!dbt_dump_allowed || troika_dbt_mode != 0)
		return;
	now = ms_since_drain();
	if (dbt_last_slice_ms != 0 && now > dbt_last_slice_ms) {
		uint64_t add = (now - dbt_last_slice_ms) * DBT_DUMP_BYTES_PER_SEC / 1000;

		dbt_tokens = add >= DBT_DUMP_BURST_BYTES ? DBT_DUMP_BURST_BYTES :
		    dbt_tokens + (uint32_t)add > DBT_DUMP_BURST_BYTES ? DBT_DUMP_BURST_BYTES :
		    dbt_tokens + (uint32_t)add;
	}
	dbt_last_slice_ms = now;
	budget = dbt_tokens;
	while (budget != 0 && dbt_dump_idx < dbt_count) {
		struct dbt_frame *f = &dbt_frames[dbt_dump_idx];
		uint32_t n;

		n = f->stored - dbt_dump_off;
		if (n > budget)
			n = budget;
		if (n < f->stored - dbt_dump_off)
			n -= n % 48;    /* whole 48 byte lines only, except the frame tail */
		if (n == 0)
			break;          /* wait for tokens; the header is not printed yet */
		if (dbt_dump_off == 0)
			sit_say("modem: DBT frame %u payload %u stored %u phase %s at %u ms since initial drain\n",
			    f->raw, f->plen, f->stored, sit_phase_names[f->phase], f->ms);
		{
			/* Spaced hex in 48 byte lines, offsets absolute in the frame, as the offline
			 * analyser (core/tools/troika-dbt.py) reads them. A slice may end mid-line-group;
			 * lines stay whole because n is rounded down to a line, except the frame tail. */
			uint32_t done = 0;

			while (done < n) {
				uint32_t line_n = n - done > 48 ? 48 : n - done;
				char line[161];
				uint32_t w = 0;
				static const char h[] = "0123456789abcdef";
				const uint8_t *p = dbt_buf + f->off + dbt_dump_off + done;

				for (uint32_t i = 0; i < line_n; i++) {
					if (i != 0 && (i & 3) == 0)
						line[w++] = ' ';
					line[w++] = h[p[i] >> 4];
					line[w++] = h[p[i] & 15];
				}
				line[w] = 0;
				sit_say("modem: dbt[%u..%u]: %s\n", dbt_dump_off + done,
				    dbt_dump_off + done + line_n - 1, line);
				done += line_n;
			}
			dbt_dump_off += n;
			budget -= n;
		}
		if (dbt_dump_off >= f->stored) {
			dbt_dump_idx++;
			dbt_dump_off = 0;
			raw_dbt_shown++;
		} else {
			break;
		}
	}
	dbt_tokens = budget;
	if (dbt_dump_idx >= dbt_count && dbt_captured != 0 && !dbt_drained_said) {
		dbt_drained_said = true;
		sit_say("modem: DBT dump drained: captured %u frames/%u payload bytes, dropped %u/%u, "
		    "shown %u\n", dbt_captured, dbt_captured_bytes, dbt_dropped, dbt_dropped_bytes,
		    raw_dbt_shown);
	}
}

/* ---- circular queues, as the GPL link device has them ---------------------------------------------------------- */
static uint32_t
ring_usage(uint32_t qsize, uint32_t in, uint32_t out)
{
	return in >= out ? in - out : qsize - out + in;
}

static uint32_t
ring_space(uint32_t qsize, uint32_t in, uint32_t out)
{
	return in < out ? out - in - 1 : qsize + out - in - 1;
}

static uint32_t
ring_next(uint32_t qsize, uint32_t p, uint32_t len)
{
	p += len;
	return p < qsize ? p : p - qsize;
}

static void
ring_write(volatile uint8_t *buf, uint32_t qsize, uint32_t in, const uint8_t *src, uint32_t len)
{
	if (in + len <= qsize) {
		for (uint32_t i = 0; i < len; i++)
			buf[in + i] = src[i];
	} else {
		uint32_t first = qsize - in;

		for (uint32_t i = 0; i < first; i++)
			buf[in + i] = src[i];
		for (uint32_t i = first; i < len; i++)
			buf[i - first] = src[i];
	}
}

static void
ring_read(uint8_t *dst, const volatile uint8_t *buf, uint32_t qsize, uint32_t out, uint32_t len)
{
	if (out + len <= qsize) {
		for (uint32_t i = 0; i < len; i++)
			dst[i] = buf[out + i];
	} else {
		uint32_t first = qsize - out;

		for (uint32_t i = 0; i < first; i++)
			dst[i] = buf[out + i];
		for (uint32_t i = first; i < len; i++)
			dst[i] = buf[i - first];
	}
}

/* ---- the RCM/SIT client ---------------------------------------------------------------------------------------- */
struct sit_reply {
	bool done;
	uint16_t msg_id;
	uint16_t cause;
	uint32_t len;
	uint8_t data[RCM_MAX_DATA];
};
static struct sit_reply sit_reply;
static uint32_t sit_token_next = 0x6001;
static uint8_t sit_channel = CH_FMT0;

/* What the last poll learned, and what goes to the sysctls. */
static int sit_voice_state = -1, sit_ps_state = -1, sit_rat = 0;
static uint32_t sit_lac, sit_cell;
static char sit_operator_raw[24];
static bool sit_sim_ok, sit_imei_ok, sit_imsi_ok;
static uint32_t sit_sim_apps;
static uint32_t sit_signal_len;

static int cellular_up, cellular_registered, cellular_bars, cellular_dbm, cellular_radio, cellular_data, cellular_mtu;
static char cellular_operator[40];
static char cellular_ip[20], cellular_gateway[20], cellular_dns[44];

SYSCTL_DECL(_kern_hakios);
SYSCTL_INT(_kern_hakios, OID_AUTO, cellular_up, CTLFLAG_RD | CTLFLAG_LOCKED, &cellular_up, 0,
    "the modem runs and its network access service answers");
SYSCTL_INT(_kern_hakios, OID_AUTO, cellular_registered, CTLFLAG_RD | CTLFLAG_LOCKED, &cellular_registered, 0,
    "registered with a network");
SYSCTL_INT(_kern_hakios, OID_AUTO, cellular_bars, CTLFLAG_RD | CTLFLAG_LOCKED, &cellular_bars, 0, "signal, 0 to 4 bars");
SYSCTL_STRING(_kern_hakios, OID_AUTO, cellular_operator, CTLFLAG_RD | CTLFLAG_LOCKED, cellular_operator, 0,
    "the serving network: its name; empty when none");
SYSCTL_INT(_kern_hakios, OID_AUTO, cellular_data, CTLFLAG_RD | CTLFLAG_LOCKED, &cellular_data, 0, "1: the data session is up");
SYSCTL_INT(_kern_hakios, OID_AUTO, cellular_mtu, CTLFLAG_RD | CTLFLAG_LOCKED, &cellular_mtu, 0, "the data session's MTU");
SYSCTL_STRING(_kern_hakios, OID_AUTO, cellular_ip, CTLFLAG_RD | CTLFLAG_LOCKED, cellular_ip, 0, "the data session's IPv4 address");
SYSCTL_STRING(_kern_hakios, OID_AUTO, cellular_gateway, CTLFLAG_RD | CTLFLAG_LOCKED, cellular_gateway, 0, "its gateway");
SYSCTL_STRING(_kern_hakios, OID_AUTO, cellular_dns, CTLFLAG_RD | CTLFLAG_LOCKED, cellular_dns, 0, "its DNS servers, space-separated");
SYSCTL_INT(_kern_hakios, OID_AUTO, cellular_dbm, CTLFLAG_RD | CTLFLAG_LOCKED, &cellular_dbm, 0, "signal, dBm; 0: none read");
SYSCTL_INT(_kern_hakios, OID_AUTO, cellular_radio, CTLFLAG_RD | CTLFLAG_LOCKED, &cellular_radio, 0,
    "the radio: 4 GSM, 5 UMTS, 8 LTE, 12 NR");

static const char *
plmn_name(const char *plmn)
{
	if (!strcmp(plmn, "72411")) return "Vivo";
	if (!strcmp(plmn, "72402")) return "TIM";
	if (!strcmp(plmn, "72405")) return "Claro";
	if (!strcmp(plmn, "72410")) return "Vivo";
	if (!strcmp(plmn, "72403") || !strcmp(plmn, "72404")) return "TIM";
	if (!strcmp(plmn, "72431")) return "Oi";
	return plmn;
}

static void
modem_pump_rx(void);

/* Send one RCM request on the FMT ring. Layout: EXYNOS header (12 bytes: sync 0xABCD, frame_seq, frag 0xC000 single,
 * len, channel, channel_seq) + RCM request (12 bytes: type 0, msg_id, total_len, token, reserved) + data. The ring
 * advances by the rounded-up length; the CP is told by ISSR0=0x82 and INTGR1 bit 0. */
static int
fmt_send(uint8_t channel, const uint8_t *rcm, uint32_t rlen, int timeout_ms)
{
	uint8_t frame[12 + RCM_HDR_REQ + RCM_MAX_DATA];
	uint32_t flen, wire, seqidx = channel == CH_FMT1 ? 1 : 0;
	int waited = 0;

	if (rlen == 0 || rlen > RCM_HDR_REQ + RCM_MAX_DATA)
		return -1;
	flen = 12 + rlen;
	wire = (flen + 7) & ~7u;
	frame[0] = 0xcd;
	frame[1] = 0xab;
	put16(frame + 2, ++fmt_frame_seq);
	put16(frame + 4, FRAG_SINGLE);
	put16(frame + 6, (uint16_t)flen);
	frame[8] = channel;
	frame[9] = (uint8_t)++fmt_ch_seq[seqidx];
	frame[10] = frame[11] = 0;
	memcpy(frame + 12, rcm, rlen);
	for (uint32_t i = flen; i < wire; i++)
		frame[i] = 0;

	for (;;) {
		uint32_t head = ipc_map[2], tail = ipc_map[3], space;

		if (head >= FMT_TX_SIZE || tail >= FMT_TX_SIZE) {
			sit_say("modem: FMT TX pointers invalid (head %u tail %u); resetting both to 0\n", head, tail);
			ipc_map[2] = ipc_map[3] = 0;
			head = tail = 0;
		}
		space = ring_space(FMT_TX_SIZE, head, tail);
		if (space >= wire)
			break;
		if (waited >= timeout_ms) {
			sit_say("modem: FMT TX ring full (head %u tail %u, need %u); request dropped\n", head, tail, wire);
			return -1;
		}
		IOSleep(1);
		waited++;
		modem_pump_rx();
	}
	{
		uint32_t head = ipc_map[2];

		ring_write(fmt_tx, FMT_TX_SIZE, head, frame, wire);
		__asm__ volatile ("dsb sy" ::: "memory");
		ipc_map[2] = ring_next(FMT_TX_SIZE, head, wire);
		__asm__ volatile ("dsb sy" ::: "memory");
	}
	mbox_wr(MB_ISSR0, 0x82);
	mbox_wr(MB_INTGR1, 1u << 0);
	__asm__ volatile ("dsb sy" ::: "memory");
	tx_frames++;
	if (verbose)
		sit_say("modem: TX FMT ch %#x id %#x rlen %u wire %u\n", channel, get16(rcm + 2), rlen, wire);
	return 0;
}

/* Send one bare IP packet on a RAW PDP channel: EXYNOS header (12 bytes: sync 0xABCD, frame seq, frag single
 * 0xC000, total length, channel id, channel seq) + the IP packet, padded to 8, on the raw_tx ring
 * (ipc_map[6]/[7], +0x200000 bytes).  hakios.troika_cell.c calls this from the interface's transmit with
 * the Ethernet header already removed. */
bool
hakios_troika_data_transmit(const uint8_t *packet, size_t length)
{
	uint8_t frame[12 + 1520];
	uint32_t flen, wire, head, tail, space;
	int waited = 0, ch = troika_pdp_ch;

	if (packet == NULL || length < 20 || length > 1500 || ch < 1 || ch > 10)
		return false;
	flen = 12 + (uint32_t)length;
	wire = (flen + 7) & ~7u;
	frame[0] = 0xcd;
	frame[1] = 0xab;
	put16(frame + 2, ++raw_frame_seq);
	put16(frame + 4, FRAG_SINGLE);
	put16(frame + 6, (uint16_t)flen);
	frame[8] = (uint8_t)ch;
	frame[9] = ++raw_ch_seq[ch & 15];
	frame[10] = frame[11] = 0;
	memcpy(frame + 12, packet, length);
	for (uint32_t i = flen; i < wire; i++)
		frame[i] = 0;

	for (;;) {
		head = ipc_map[6];
		tail = ipc_map[7];
		if (head >= RAW_TX_SIZE || tail >= RAW_TX_SIZE) {
			sit_say("modem: RAW TX pointers invalid (head %u tail %u); resetting both to 0\n", head, tail);
			ipc_map[6] = ipc_map[7] = 0;
			head = tail = 0;
		}
		space = ring_space(RAW_TX_SIZE, head, tail);
		if (space >= wire)
			break;
		if (waited >= 500) {
			sit_say("modem: RAW TX ring full (head %u tail %u, need %u); PDP packet dropped\n", head, tail, wire);
			return false;
		}
		IOSleep(1);
		waited++;
		modem_pump_rx();
	}
	ring_write(raw_tx, RAW_TX_SIZE, head, frame, wire);
	__asm__ volatile ("dsb sy" ::: "memory");
	ipc_map[6] = ring_next(RAW_TX_SIZE, head, wire);
	__asm__ volatile ("dsb sy" ::: "memory");
	mbox_wr(MB_ISSR0, 0x82);
	mbox_wr(MB_INTGR1, 1u << 0);
	__asm__ volatile ("dsb sy" ::: "memory");
	raw_tx_frames++;
	if (verbose)
		sit_say("modem: TX RAW PDP ch %d len %zu wire %u\n", ch, length, wire);
	return true;
}

/* One EXYNOS frame on any RAW channel: used for the SDM diagnostic session on 0x51 (EXYNOS_CH_ID_CPLOG, the
 * Android "umts_dm0"): a write() to that misc device becomes exactly this, a single 0xC000 frame whose payload is
 * the SDM packet (7F <header> ... 7E), on the raw_tx ring with the channel in hdr[8]. */
static bool
raw_ch_send(uint8_t ch, const uint8_t *payload, uint32_t plen)
{
	uint8_t frame[12 + 1600];
	uint32_t flen, wire, head, tail, space;
	int waited = 0;

	if (payload == NULL || plen == 0 || plen > 1500)
		return false;
	flen = 12 + plen;
	wire = (flen + 7) & ~7u;
	frame[0] = 0xcd;
	frame[1] = 0xab;
	put16(frame + 2, ++raw_frame_seq);
	put16(frame + 4, FRAG_SINGLE);
	put16(frame + 6, (uint16_t)flen);
	frame[8] = ch;
	frame[9] = ++raw_ch_seq[ch & 15];
	frame[10] = frame[11] = 0;
	memcpy(frame + 12, payload, plen);
	for (uint32_t i = flen; i < wire; i++)
		frame[i] = 0;

	for (;;) {
		head = ipc_map[6];
		tail = ipc_map[7];
		if (head >= RAW_TX_SIZE || tail >= RAW_TX_SIZE) {
			ipc_map[6] = ipc_map[7] = 0;
			head = tail = 0;
		}
		space = ring_space(RAW_TX_SIZE, head, tail);
		if (space >= wire)
			break;
		if (waited >= 500) {
			sit_say("modem: RAW TX ring full for ch %#x (head %u tail %u, need %u); dropped\n", ch, head, tail, wire);
			return false;
		}
		IOSleep(1);
		waited++;
		modem_pump_rx();
	}
	ring_write(raw_tx, RAW_TX_SIZE, head, frame, wire);
	__asm__ volatile ("dsb sy" ::: "memory");
	ipc_map[6] = ring_next(RAW_TX_SIZE, head, wire);
	__asm__ volatile ("dsb sy" ::: "memory");
	mbox_wr(MB_ISSR0, 0x82);
	mbox_wr(MB_INTGR1, 1u << 0);
	__asm__ volatile ("dsb sy" ::: "memory");
	raw_tx_frames++;
	return true;
}

/* SCAT's SDM start sequence on the DM channel (0x51): a packet is 7F, <u16 len1, u8 0, u16 len2, u16 stamp,
 * u8 direction, u8 group, u8 command, u32 timestamp>, payload, 7E; len2 = 3 + 5 + payload + 2 and len1 = len2 + 3.
 * CONTROL_START (group 0, cmd 0) carries the magic 0x41414141 big-endian; then CHANGE_UPDATE_PERIOD (5), the
 * ITEM_SELECT requests with 0xFF (everything), and the REFRESH requests with 0xFF.  The modem answers with
 * CONTROL_START_RESPONSE (01) and then streams the SDM records (the CP's debug log/DBT) on the same channel. */
static void
sdm_start(void)
{
	static const struct { uint8_t group, command; uint8_t payload[6]; uint8_t plen; } cmds[] = {
		{ 0x00, 0x00, { 0x41, 0x41, 0x41, 0x41 }, 4 },          /* CONTROL_START, magic 0x41414141 */
		{ 0x00, 0x06, { 0x05 }, 1 },                            /* CHANGE_UPDATE_PERIOD_REQUEST */
		/* Common: BASIC 0x00 + SIGNALING 0x03; LTE: NAS/EMM 0x5A, RRC OTA 0x52, NAS SIM 0x58, NAS status 0x59,
		 * chosen explicitly (0xff selected the whole trace set and drowned the log in PHY records). */
		{ 0x00, 0x10, { 4, 0x00, 1, 0x03, 1 }, 5 },             /* COMMON_ITEM_SELECT_REQUEST: BASIC, SIGNALING */
		{ 0x00, 0x20, { 4, 0x5a, 1, 0x52, 1 }, 5 },             /* LTE_ITEM_SELECT_REQUEST: NAS_EMM, RRC_OTA */
		{ 0x00, 0x30, { 0xff }, 1 },                            /* EDGE_ITEM_SELECT_REQUEST */
		{ 0x00, 0x40, { 0xff }, 1 },                            /* HSPA_ITEM_SELECT_REQUEST */
		{ 0x00, 0x44, { 0xff }, 1 },                            /* CDMA_ITEM_SELECT_REQUEST */
		{ 0x00, 0x12, { 0xff }, 1 },                            /* COMMON_ITEM_REFRESH_REQUEST */
		{ 0x00, 0x22, { 0xff }, 1 },                            /* LTE_ITEM_REFRESH_REQUEST */
		{ 0x00, 0x32, { 0xff }, 1 },                            /* EDGE_ITEM_REFRESH_REQUEST */
		{ 0x00, 0x42, { 0xff }, 1 },                            /* HSPA_ITEM_REFRESH_REQUEST */
		{ 0x00, 0x46, { 0xff }, 1 },                            /* CDMA_ITEM_REFRESH_REQUEST */
		{ 0x00, 0x56, { 0x00 }, 0 },                            /* TRACE_TABLE_GET_REQUEST (no payload) */
		{ 0x00, 0x50, { 0x01 }, 1 },                            /* TRACE_START_REQUEST (01) */
		{ 0x00, 0x50, { 0x02 }, 1 },                            /* TRACE_START_REQUEST (02) */
	};

	for (unsigned k = 0; k < sizeof(cmds) / sizeof(cmds[0]); k++) {
		uint8_t pkt[64];
		uint16_t len2 = (uint16_t)(3 + 5 + cmds[k].plen + 2);

		memset(pkt, 0, sizeof(pkt));
		pkt[0] = 0x7f;
		put16(pkt + 1, (uint16_t)(len2 + 3));
		pkt[3] = 0;
		put16(pkt + 4, len2);
		put16(pkt + 6, 0);
		pkt[8] = 0xa0;          /* direction */
		pkt[9] = cmds[k].group;
		pkt[10] = cmds[k].command;
		put32(pkt + 11, 0);     /* timestamp */
		memcpy(pkt + 15, cmds[k].payload, cmds[k].plen);
		pkt[15 + cmds[k].plen] = 0x7e;
		if (!raw_ch_send(0x51, pkt, 16 + cmds[k].plen)) {
			sit_say("modem: SDM start: could not send group %#x cmd %#x\n", cmds[k].group, cmds[k].command);
			return;
		}
		IOSleep(20);
	}
	sit_say("modem: SDM start sequence sent on RAW channel 0x51 (%u commands)\n", (unsigned)(sizeof(cmds) / sizeof(cmds[0])));

	/* TRACE_ITEM_SELECT_REQUEST (group 0, cmd 0x58): the response to the table get lists 333 trace groups
	 * with their masks; the defaults (0xcff) leave TraceModule/TraceFunction (bits 4,5) and DumpAlert/DumpWarning
	 * (bits 6,7) off — the DBT trace entries.  Turn every bit on for every group: the payload is the count (u32)
	 * followed by one u32 mask per group, as in the response layout (the leading u8 is the response's "unk"). */
	{
		static uint8_t pkt[15 + 8 + 333 * 4];
		uint32_t num = 333, plen = 1 + 4 + num * 4;
		uint16_t len2 = (uint16_t)(3 + 5 + plen + 2);

		memset(pkt, 0, sizeof(pkt));
		pkt[0] = 0x7f;
		put16(pkt + 1, (uint16_t)(len2 + 3));
		put16(pkt + 4, len2);
		pkt[8] = 0xa0;
		pkt[9] = 0x00;
		pkt[10] = 0x58;
		put32(pkt + 15, num);   /* variant: no leading unk byte */
		for (uint32_t i = 0; i < num; i++)
			put32(pkt + 19 + i * 4, 0xffffu);
		pkt[19 + num * 4] = 0x7e;
		raw_ch_send(0x51, pkt, 20 + num * 4);
		sit_say("modem: SDM TRACE_ITEM_SELECT sent (%u groups, masks 0xffff, no unk)\n", num);
	}
}

/* Handle an RCM message received on FMT. plen is the EXYNOS payload length (= the RCM message length). */
static void
rcm_dispatch(const uint8_t *rcm, uint32_t plen, uint8_t channel)
{
	uint8_t type;
	uint16_t msg_id, total;

	if (plen < RCM_HDR_IND) {
		sit_say("modem: RCM message too short (%u bytes)\n", plen);
		return;
	}
	type = rcm[0];
	msg_id = get16(rcm + 2);
	total = get16(rcm + 4);
	if (total > plen)
		total = (uint16_t)plen;
	if (type == RCM_RESP) {
		uint32_t token;
		uint16_t cause;
		uint32_t dlen;

		if (plen < RCM_HDR_RESP) {
			sit_say("modem: RCM response too short (id %#x, %u bytes)\n", msg_id, plen);
			return;
		}
		token = get32(rcm + 6);
		cause = get16(rcm + 10);
		dlen = total > RCM_HDR_RESP ? total - RCM_HDR_RESP : 0;
		if (dlen > plen - RCM_HDR_RESP)
			dlen = plen - RCM_HDR_RESP;
		if (token != sit_token_next - 1 || sit_reply.done) {
			sit_say("modem: unexpected response id %#x token %#x (waiting %#x); dropped\n", msg_id, token,
			    sit_token_next - 1);
			return;
		}
		if (dlen > sizeof(sit_reply.data))
			dlen = sizeof(sit_reply.data);
		sit_reply.msg_id = msg_id;
		sit_reply.cause = cause;
		sit_reply.len = dlen;
		if (dlen != 0)
			memcpy(sit_reply.data, rcm + RCM_HDR_RESP, dlen);
		sit_reply.done = true;
		if (verbose)
			sit_say("modem: RX response ch %#x id %#x cause %#x len %u token %#x\n", channel, msg_id, cause, dlen, token);
		return;
	}
	if (type == RCM_IND) {
		uint32_t dlen = total > RCM_HDR_IND ? total - RCM_HDR_IND : 0;
		const uint8_t *data = rcm + RCM_HDR_IND;

		if (dlen > plen - RCM_HDR_IND)
			dlen = plen - RCM_HDR_IND;
		rx_indications++;
		switch (msg_id) {
		case 0x0210:            /* SIM indication: counted and timed for troika_modem_order=3; payload not logged */
			ind_sim_count++;
			sit_say("modem: indication 0x0210 SIM count %u len %u at %llu ms since initial drain\n",
			    ind_sim_count, dlen, (unsigned long long)ms_since_drain());
			break;
		case 0x0802:            /* radio indication: counted and timed; payload not logged */
			ind_radio_count++;
			sit_say("modem: indication 0x0802 radio count %u len %u at %llu ms since initial drain\n",
			    ind_radio_count, dlen, (unsigned long long)ms_since_drain());
			break;
		case 0x0803:            /* radio-ready indication: counted and timed; payload not logged */
			ind_radio_ready_count++;
			sit_say("modem: indication 0x0803 radio-ready count %u len %u at %llu ms since initial drain\n",
			    ind_radio_ready_count, dlen, (unsigned long long)ms_since_drain());
			break;
		case 0x0906: {          /* IND_SIGNAL_STRENGTH: logged with the shape of the probe's; the sysctl takes it from GET */
			if (verbose && sit_signal_len == 0)
				hexdump("IND 0x906 data", data, dlen > 64 ? 64 : dlen);
			sit_signal_len = dlen;
			break;
		}
		case 0x0248:            /* IND_ICCID_INFO: an identity, never logged */
			if (verbose)
				sit_say("modem: indication 0x248 ICCID info (%u bytes, not logged)\n", dlen);
			break;
		case 0x0303:            /* IND_STK_PROACTIVE_COMMAND: SIM menu text, not ours */
			if (verbose)
				sit_say("modem: indication 0x303 STK (%u bytes, not logged)\n", dlen);
			break;
		case 0x000d:            /* IND_EMERGENCY_CALL_LIST */
			if (verbose)
				sit_say("modem: indication 0x00d emergency call list (%u bytes)\n", dlen);
			break;
		case 0x0009:            /* IND_CALL_STATE_CHANGED */
			sit_say("modem: indication 0x009 CALL_STATE_CHANGED len %u\n", dlen);
			if (verbose && dlen != 0)
				hexdump("IND 0x9 data", data, dlen > 32 ? 32 : dlen);
			break;
		case 0x000a:            /* IND_CALL_RING */
			sit_say("modem: indication 0x00a CALL_RING len %u\n", dlen);
			if (verbose && dlen != 0)
				hexdump("IND 0xa data", data, dlen > 32 ? 32 : dlen);
			break;
		case 0x010c:            /* IND_NEW_SMS: carries the SMS PDU, never logged */
			sit_say("modem: indication 0x10c NEW_SMS len %u (not logged)\n", dlen);
			break;
		case 0x010d:            /* IND_NEW_SMS_STATUS_REPORT */
			sit_say("modem: indication 0x10d NEW_SMS_STATUS_REPORT len %u (not logged)\n", dlen);
			break;
		default:
			if (verbose) {
				sit_say("modem: indication id %#x len %u\n", msg_id, dlen);
				if (dlen != 0)
					hexdump("IND data", data, dlen > 64 ? 64 : dlen);
			}
			break;
		}
		return;
	}
	sit_say("modem: RCM message with unknown type %u (id %#x, %u bytes)\n", type, msg_id, plen);
}

/* True when a CPLOG text run mentions one of the things that explain the registration state. */
static bool
cplog_key(const char *s)
{
	static const char *const keys[] = {
		"IMEI", "SIM", "PLMN", "REG", "START", "SERVICE", "CERT", "DENIED", "REJECT", "USIM", "PIN", "ATTACH",
		"SEARCH", "CAMP", "GMM", "EMM", "FAIL", "ERROR", "DBT", "NETWORK", "LOCATION", "Certi", "FullService",
		"PSS", "LUP", "MM_", "UPDATE", "LOC", "RRC", "NAS", "MCC", "MNC", "IMSI", "OOS",
	};

	for (unsigned k = 0; k < sizeof(keys) / sizeof(keys[0]); k++) {
		uint32_t n = (uint32_t)strlen(keys[k]);

		for (uint32_t i = 0; s[i] != 0; i++) {
			uint32_t j = 0;

			while (j < n && s[i + j] != 0) {
				char c = s[i + j];

				if (c >= 'a' && c <= 'z')
					c = (char)(c - 'a' + 'A');
				if (c != keys[k][j])
					break;
				j++;
			}
			if (j == n)
				return true;
		}
	}
	return false;
}

/* Read and drop every complete RAW RX frame (same EXYNOS 12 byte header as FMT).  The CP log channel is 81
 * (EXYNOS_CH_ID_CPLOG, "umts_dm0"): its payload is the modem's own debug trace, which is what tells why the
 * network stack refuses the SIM.  The first three CPLOG payloads are shown whole (hex + printable runs); after
 * that only runs that mention IMEI/SIM/PLMN/registration/etc. are printed, up to a budget, so the critical
 * "IMEI Certi" line is caught even if it comes after many boot log frames.  The rest of the RAW traffic is RFS
 * and data, which this driver does not speak yet. */
static void
raw_pump_rx(void)
{
	uint8_t hdr[12], sample[2048];

	for (uint32_t budget = 0; budget < 64; budget++) {
		uint32_t head = ipc_map[8], tail = ipc_map[9], used, len, wire, plen, take;
		uint16_t sync;
		uint8_t ch, ch_seq;

		if (head == tail)
			break;
		if (head >= RAW_RX_SIZE || tail >= RAW_RX_SIZE) {
			sit_say("modem: RAW RX pointers invalid (head %u tail %u); resetting the tail\n", head, tail);
			ipc_map[9] = head < RAW_RX_SIZE ? head : 0;
			raw_bad++;
			break;
		}
		used = ring_usage(RAW_RX_SIZE, head, tail);
		if (used < 12)
			break;
		ring_read(hdr, raw_rx, RAW_RX_SIZE, tail, 12);
		sync = get16(hdr);
		len = get16(hdr + 6);
		if (sync != 0xabcd || len < 12 || len > used || len > RAW_RX_SIZE) {
			sit_say("modem: RAW RX bad frame at %u: head %u used %u sync %#x cfg %#x len %u\n", tail, head, used,
			    sync, get16(hdr + 4), len);
			raw_bad++;
			ipc_map[9] = head;
			__asm__ volatile ("dsb sy" ::: "memory");
			break;
		}
		ch = hdr[8];
		ch_seq = hdr[9];
		plen = len - 12;
		if (ch == 0x51 || (ch >= 1 && ch <= 10) || ch == 0x29) {
			take = plen < sizeof(sample) ? plen : sizeof(sample);
		} else {
			/* An unknown channel other than RFS: only the first 8 payload bytes are read. */
			take = plen < 8 ? plen : 8;
		}
		if (take != 0)
			ring_read(sample, raw_rx, RAW_RX_SIZE, ring_next(RAW_RX_SIZE, tail, 12), take);
		wire = (len + 7) & ~7u;
		ipc_map[9] = ring_next(RAW_RX_SIZE, tail, wire);
		__asm__ volatile ("dsb sy" ::: "memory");
		raw_frames++;
		if (ch != 0x51 && !(ch >= 1 && ch <= 10)) {
			raw_other_frames++;
			raw_other_ch_frames[ch]++;
			if (raw_other_ch_frames[ch] <= 3 && raw_other_logged < 64) {
				char head[17];
				static const char h[] = "0123456789abcdef";

				raw_other_logged++;
				for (uint32_t i = 0; i < (take < 8 ? take : 8); i++) {
					head[2 * i] = h[sample[i] >> 4];
					head[2 * i + 1] = h[sample[i] & 15];
				}
				head[2 * (take < 8 ? take : 8)] = 0;
				if (ch == 0x29) {
					/* Hypothesis 3 body shape, never body content: an RFS request body may carry
					 * NV data, so the log gets only counts that separate a file path (mostly
					 * printable, one long run) from binary NV (mostly not), plus the header. */
					uint32_t printable = 0, zeros = 0, run = 0, longest = 0, distinct = 0;
					bool seen[256] = { false };
					for (uint32_t i = 8; i < take; i++) {
						uint8_t b = sample[i];
						if (!seen[b]) {
							seen[b] = true;
							distinct++;
						}
						if (b == 0)
							zeros++;
						if (b >= 0x20 && b < 0x7f) {
							printable++;
							if (++run > longest)
								longest = run;
						} else {
							run = 0;
						}
					}
					sit_say("modem: RAW other channel %#x frame %u ch_seq %u payload %u phase %s head %s "
					    "body %u printable %u zeros %u longest-printable %u distinct %u "
					    "(channel count %u, unanswered)\n", ch, raw_frames, ch_seq, plen,
					    sit_phase_names[sit_phase], take != 0 ? head : "-",
					    take > 8 ? take - 8 : 0, printable, zeros, longest, distinct,
					    raw_other_ch_frames[ch]);
				} else {
					sit_say("modem: RAW other channel %#x frame %u ch_seq %u payload %u phase %s head %s "
					    "(channel count %u, unanswered)\n", ch, raw_frames, ch_seq, plen,
					    sit_phase_names[sit_phase], take != 0 ? head : "-", raw_other_ch_frames[ch]);
				}
			}
		}
		if (ch >= 1 && ch <= 10 && take >= 20 && plen <= 1514) {
			raw_pdp_frames++;
			raw_pdp_bytes += plen;
			hakios_troika_cell_receive(sample, plen);
		}
		if (ch == 0x51) {
			raw_cplog_frames++;
			raw_cplog_bytes += plen;
			if (troika_sdm && sdm_dump && take >= 16 && sample[0] == 0x7f && sample[9] == 0x05 && sample[10] == 0x10) {
				/* A DBT trace record (group 5 = TRACE_DATA, 0x10): after the 15 byte SDM header come
				 * trace_item_id/level and DBT entries whose dbt_addr points into the CP's MAIN image
				 * (0x40010000..), resolvable offline against modem_b.img. How it reaches the console is
				 * troika_modem_dbt: the default buffers it and dumps after sit_start() at a bounded
				 * rate, because dumping whole frames here flooded the serial and killed the sequence
				 * before the polls (session modem69-72). */
				if (troika_dbt_mode == 2) {
					if (raw_dbt_shown < 2000) {
						raw_dbt_shown++;
						sit_say("modem: DBT frame %u payload %u\n", raw_frames, plen);
						hexdump_spaced("dbt", sample, take);
					}
				} else if (troika_dbt_mode == 1) {
					dbt_captured++;
					dbt_captured_bytes += plen;
				} else {
					dbt_capture(sample, take, plen);
				}
			} else if (troika_sdm) {
				/* Non-DBT SDM frames are binary trace; skip. */
			} else if (raw_cplog_shown < 120) {
				raw_cplog_shown++;
				sit_say("modem: RAW CPLOG frame %u cfg %#x ch_seq %u payload %u\n", raw_frames, get16(hdr + 4),
				    ch_seq, plen);
				if (take != 0) {
					hexdump("cplog", sample, take > 400 ? 400 : take);
					for (uint32_t i = 0; i < take; ) {
						uint32_t start, run;
						char text[301];

						while (i < take && (sample[i] < 0x20 || sample[i] >= 0x7f))
							i++;
						start = i;
						while (i < take && sample[i] >= 0x20 && sample[i] < 0x7f)
							i++;
						run = i - start;
						if (run >= 6) {
							uint32_t show = run > 300 ? 300 : run;

							memcpy(text, sample + start, show);
							text[show] = 0;
							sit_say("modem: cplog text[%u..%u]: %s\n", start, i - 1, text);
						}
					}
				}
			} else if (take != 0) {
				for (uint32_t i = 0; i < take && raw_cplog_printed < 2500; ) {
					uint32_t start, run;
					char text[301];

					while (i < take && (sample[i] < 0x20 || sample[i] >= 0x7f))
						i++;
					start = i;
					while (i < take && sample[i] >= 0x20 && sample[i] < 0x7f)
						i++;
					run = i - start;
					if (run >= 6) {
						uint32_t show = run > 300 ? 300 : run;

						memcpy(text, sample + start, show);
						text[show] = 0;
						if (troika_sdm || cplog_key(text)) {
							raw_cplog_printed++;
							sit_say("modem: cplog[%u] %s\n", raw_frames, text);
						}
					}
				}
			}
		}
	}
}

/* Read and dispatch every complete FMT RX frame; the AP moves the RX tail past what it read. */
static void
modem_pump_rx(void)
{
	static uint8_t payload[FMT_RX_SIZE];
	uint8_t hdr[12];

	for (uint32_t budget = 0; budget < 32; budget++) {
		uint32_t head = ipc_map[4], tail = ipc_map[5], used, len, wire;
		uint16_t sync;

		if (head == tail)
			break;
		if (head >= FMT_RX_SIZE || tail >= FMT_RX_SIZE) {
			sit_say("modem: FMT RX pointers invalid (head %u tail %u); resetting the tail\n", head, tail);
			ipc_map[5] = head < FMT_RX_SIZE ? head : 0;
			rx_bad++;
			break;
		}
		used = ring_usage(FMT_RX_SIZE, head, tail);
		if (used < 12)
			break;
		ring_read(hdr, fmt_rx, FMT_RX_SIZE, tail, 12);
		sync = get16(hdr);
		len = get16(hdr + 6);
		if (sync != 0xabcd || len < 12 || len > used || len > FMT_RX_SIZE || get16(hdr + 4) != FRAG_SINGLE) {
			sit_say("modem: FMT RX bad frame at %u: head %u used %u sync %#x frag %#x len %u\n", tail, head, used,
			    sync, get16(hdr + 4), len);
			rx_bad++;
			ipc_map[5] = head;      /* give up on the queue up to the CP's head, as the vendor does on reset */
			__asm__ volatile ("dsb sy" ::: "memory");
			break;
		}
		ring_read(payload, fmt_rx, FMT_RX_SIZE, tail, len);
		wire = (len + 7) & ~7u;
		ipc_map[5] = ring_next(FMT_RX_SIZE, tail, wire);
		__asm__ volatile ("dsb sy" ::: "memory");
		rx_frames++;
		if (verbose)
			sit_say("modem: RX FMT frame %u ch %#x ch_seq %u len %u\n", rx_frames, hdr[8], hdr[9], len);
		rcm_dispatch(payload + 12, len - 12, hdr[8]);
	}
	raw_pump_rx();
}

/* One SIT request, blocking the engine thread until the response with our token arrives or the timeout passes.
 * Pumps RX while waiting so indications are handled in time. Cause 0 is success. */
static int
sit_call_ch(uint8_t channel, uint16_t msg_id, const uint8_t *data, uint32_t dlen, uint16_t *cause_out,
    uint8_t *out, uint32_t out_max, uint32_t *out_len, int timeout_ms)
{
	uint8_t rcm[RCM_HDR_REQ + RCM_MAX_DATA];
	uint32_t rlen = RCM_HDR_REQ + dlen, token;
	int waited = 0;

	if (dlen > RCM_MAX_DATA)
		return -1;
	token = sit_token_next++;
	if (sit_token_next == 0)
		sit_token_next = 1;
	rcm[0] = RCM_REQ;
	rcm[1] = 0;
	put16(rcm + 2, msg_id);
	put16(rcm + 4, (uint16_t)rlen);
	put32(rcm + 6, token);
	rcm[10] = rcm[11] = 0;
	if (dlen != 0 && data != NULL)
		memcpy(rcm + 12, data, dlen);
	sit_reply.done = false;
	sit_reply.len = 0;
	sit_reply.cause = 0;
	sit_reply.msg_id = msg_id;
	if (fmt_send(channel, rcm, rlen, 200) != 0) {
		sit_say("modem: could not send id %#x (TX ring)\n", msg_id);
		return -1;
	}
	while (!sit_reply.done) {
		modem_pump_rx();
		if (sit_reply.done)
			break;
		if (waited >= timeout_ms) {
			sit_say("modem: timeout waiting for id %#x (token %#x) after %d ms\n", msg_id, token, timeout_ms);
			return -2;      /* the token stays spent: a late answer must not match the next request */
		}
		IOSleep(1);
		waited++;
	}
	if (cause_out != NULL)
		*cause_out = sit_reply.cause;
	if (out != NULL && out_max != 0) {
		uint32_t n = sit_reply.len > out_max ? out_max : sit_reply.len;

		memcpy(out, sit_reply.data, n);
		if (out_len != NULL)
			*out_len = n;
	} else if (out_len != NULL) {
		*out_len = sit_reply.len;
	}
	if (verbose)
		sit_say("modem: SIT id %#x cause %#x len %u (%d ms)\n", msg_id, sit_reply.cause, sit_reply.len, waited);
	return 0;
}

static int
sit_call(uint16_t msg_id, const uint8_t *data, uint32_t dlen, uint16_t *cause_out, uint8_t *out, uint32_t out_max,
    uint32_t *out_len, int timeout_ms)
{
	return sit_call_ch(sit_channel, msg_id, data, dlen, cause_out, out, out_max, out_len, timeout_ms);
}

/* ---- indications and the state they publish -------------------------------------------------------------------- */

/* From ProtocolMiscSigStrengthAdapter: the response of GET_SIGNAL_STRENGTH starts with a 16-bit set of present
 * groups, then int32 fields. The ones the RIL uses for the radio's strength are negative dBm values; the rest are
 * 0 or 99/255 sentinels. Pick the plausible negative value for the bars (the exact profile is refined in MODEM.md). */
static void
signal_take(const uint8_t *d, uint32_t len, const char *when)
{
	static int dumped;
	int best = 0;

	uint16_t flags;
	int dbm = 0;

	if (len < 6)
		return;
	flags = get16(d);
	if (dumped < 3) {
		dumped++;
		sit_say("modem: signal %s: flags %#x len %u (decoding; raw follows)\n", when, flags, len);
		hexdump("signal data", d, len > 64 ? 64 : len);
	} else if (verbose) {
		sit_say("modem: signal %s: flags %#x len %u\n", when, flags, len);
	}
	/* The probe of modem5: flags 0x1, len 62, data[2..5] = 12, data[6..9] = 99, data[58..61] = 40, the rest zero.
	 * The adapter (ProtocolMiscSigStrengthAdapter) reads the first group at data+2 and data+6 for bit 0: RSSI in
	 * ASU (0..31, 99 unknown) and the bit error rate. So dBm = -113 + 2 * ASU and the bars follow from it. */
	if (flags & 0x0001) {
		int32_t asu = (int32_t)get32(d + 2);

		if (asu >= 0 && asu <= 31)
			dbm = -113 + 2 * asu;
		else if (asu != 99)
			sit_say("modem: signal %s: ASU %d out of range; ignored\n", when, asu);
	}
	if (dbm == 0 && (flags & 0x0008)) {
		/* LTE group: data[30..53] (signal strength, RSRP, RSRQ, RSSNR, CQI, ...); RSRP is the second word. */
		int32_t f[6];

		for (int i = 0; i < 6; i++)
			f[i] = (int32_t)get32(d + 30 + 4 * i);
		if (f[1] >= -140 && f[1] <= -40)
			dbm = f[1];
	}
	if (dbm == 0) {
		for (uint32_t off = 2; off + 4 <= len && off <= 110; off += 4) {
			int32_t v = (int32_t)get32(d + off);

			if (v >= -120 && v <= -40 && (best == 0 || v > best))
				best = v;
		}
		dbm = best;
	}
	if (dbm != 0) {
		int bars;

		cellular_dbm = -dbm;
		if (dbm >= -85) bars = 4;
		else if (dbm >= -95) bars = 3;
		else if (dbm >= -105) bars = 2;
		else bars = 1;
		cellular_bars = bars;
		sit_say("modem: signal %s: %d dBm, %d bars\n", when, dbm, bars);
	} else if (verbose) {
		sit_say("modem: signal %s: no usable field in %u bytes\n", when, len);
	}
}

static uint8_t
radio_to_sysctl(uint8_t rat)
{
	switch (rat) {
	case 1: case 2: return 4;       /* GPRS/EDGE: GSM */
	case 3: case 4: case 5: case 6: case 7: case 8: case 9: case 10: case 11: case 12: case 14: case 15: return 5; /* UMTS family */
	case 13: return 8;              /* LTE */
	default: return 0;
	}
}

static void
update_operator(const uint8_t *d, uint32_t len)
{
	char raw[24];
	uint32_t n = 0;

	for (uint32_t i = 0; i < len && i < sizeof(raw) - 1; i++) {
		if (d[i] == 0 || d[i] == '#')
			break;
		raw[n++] = (char)d[i];
	}
	raw[n] = 0;
	if (!strcmp(raw, sit_operator_raw))
		return;
	strlcpy(sit_operator_raw, raw, sizeof(sit_operator_raw));
	if (raw[0] != 0)
		snprintf(cellular_operator, sizeof(cellular_operator), "%s", plmn_name(raw));
	else
		cellular_operator[0] = 0;
	sit_say("modem: operator now \"%s\" (PLMN %s)\n", cellular_operator, raw[0] ? raw : "-");
}

/* The periodical poll: CS and PS registration, operator and signal strength. */
static void
sit_poll(void)
{
	uint8_t d[RCM_MAX_DATA];
	uint32_t len = 0;
	uint16_t cause = 0;
	int cs_state = -1, ps_state = -1, cs_cause = -1, ps_cause = -1, rat = sit_rat;

	if (sit_call(0x0700, NULL, 0, &cause, d, sizeof(d), &len, 1500) == 0 && cause == 0 && len >= 4) {
		cs_state = d[0];
		cs_cause = d[1];
		rat = d[2];
		sit_rat = rat;
		sit_lac = d[3] | d[4] << 8;
		if (len >= 11)
			sit_cell = d[7] | d[8] << 8 | d[9] << 16 | (uint32_t)d[10] << 24;
	}
	if (sit_call(0x0701, NULL, 0, &cause, d, sizeof(d), &len, 1500) == 0 && cause == 0 && len >= 1) {
		ps_state = d[0];
		if (len >= 2)
			ps_cause = d[1];
	}
	if (sit_call(0x0702, NULL, 0, &cause, d, sizeof(d), &len, 1500) == 0 && cause == 0)
		update_operator(d, len);
	if (sit_call(0x0900, NULL, 0, &cause, d, sizeof(d), &len, 1500) == 0 && cause == 0) {
		signal_take(d, len, "GET");
	} else if (cellular_dbm == 0 && len == 0) {
		/* nothing */
	}
	sit_voice_state = cs_state;
	sit_ps_state = ps_state;
	cellular_registered = (cs_state == 1 || cs_state == 5) ? 1 : 0;
	cellular_radio = radio_to_sysctl((uint8_t)rat);
	sit_say("modem: poll: CS %d (cause %d) PS %d (cause %d) RAT %u (radio %d) LAC %#x cell %#x operator %s signal %d dBm "
	    "%d bars\n", cs_state, cs_cause, ps_state, ps_cause, rat, cellular_radio, sit_lac, sit_cell,
	    sit_operator_raw[0] ? sit_operator_raw : "-", -cellular_dbm, cellular_bars);
}

/* Bring the SIM and the network up, one step at a time, as the probe did; the waits are the probe's (the SIM power
 * and the subscription need their time before the CP answers). */
static void sit_diag(void);
static void sit_manual(void);

/* What the RIL sends to keep the CP's calendar in step (ProtocolMiscBuilder::BuildSetApSystemTime): six bytes
 * [year - 1900, month 0..11, day, hour, minute, second].  The CP validates the IMEI certificate when the
 * network starts, so a CP stuck in 2000 or 2019 may refuse the certificate before it even looks at the SIM. */
static void
sit_send_time(void)
{
	clock_sec_t secs = 0;
	clock_usec_t usec = 0;
	uint64_t days, rem, z, era, doe, yoe, y, doy, mp, m, d;
	uint8_t t[6];
	uint16_t cause = 0;
	unsigned hour, min, sec, year;

	clock_get_calendar_microtime(&secs, &usec);
	days = (uint64_t)secs / 86400;
	rem = (uint64_t)secs % 86400;
	hour = (unsigned)(rem / 3600);
	min = (unsigned)(rem / 60 % 60);
	sec = (unsigned)(rem % 60);
	/* civil_from_days (Howard Hinnant): Unix days to a Gregorian calendar date */
	z = days + 719468;
	era = z / 146097;
	doe = z - era * 146097;
	yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
	y = yoe + era * 400;
	doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
	mp = (5 * doy + 2) / 153;
	d = doy - (153 * mp + 2) / 5 + 1;
	m = mp + (mp < 10 ? 3 : -9);
	y += (m <= 2);
	year = (unsigned)y;
	t[0] = (uint8_t)(year - 1900);
	t[1] = (uint8_t)(m - 1);
	t[2] = (uint8_t)d;
	t[3] = (uint8_t)hour;
	t[4] = (uint8_t)min;
	t[5] = (uint8_t)sec;
	if (sit_call(0x0949, t, sizeof(t), &cause, NULL, 0, NULL, 1500) == 0)
		sit_say("modem: SET_AP_SYSTEM_TIME %04u-%02u-%02u %02u:%02u:%02u UTC: cause %#x\n", year, (unsigned)m,
		    (unsigned)d, hour, min, sec, cause);
	else
		sit_say("modem: SET_AP_SYSTEM_TIME: no answer\n");
}

/* One SMS through SIT_SEND_SMS (0x0100), as the RIL's ProtocolSmsBuilder::BuildSendSms lays it out: 259 data
 * bytes, [format, SMSC length (0 = default), SMSC (12), PDU length, PDU hex ASCII up to 244].  The PDU is
 * built by the userland/modem side; this helper is the test path (boot-arg troika_modem_sms) for after the
 * network registers, and logs only the PDU length and the CP's cause. */
static void
sit_send_sms_pdu(const char *pdu)
{
	uint8_t d[259];
	uint32_t n = 0;
	uint16_t cause = 0;

	while (pdu[n] != 0) {
		char c = pdu[n];

		if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')) || n >= 244) {
			sit_say("modem: SEND_SMS: bad PDU hex at %u (length %u); not sent\n", n, (unsigned)strlen(pdu));
			return;
		}
		n++;
	}
	if (n == 0 || (n & 1)) {
		sit_say("modem: SEND_SMS: PDU must be non-empty even hex (%u chars); not sent\n", n);
		return;
	}
	memset(d, 0, sizeof(d));
	d[0] = 0;               /* format / default SMSC path */
	d[1] = 0;               /* SMSC length 0: use the SIM/CP default */
	d[14] = (uint8_t)n;
	memcpy(d + 15, pdu, n);
	if (sit_call(0x0100, d, sizeof(d), &cause, NULL, 0, NULL, 5000) == 0)
		sit_say("modem: SEND_SMS (%u hex chars): cause %#x\n", n, cause);
	else
		sit_say("modem: SEND_SMS (%u hex chars): no answer\n", n);
}

/* SET_DATA_PROFILE (0x0613), as ProtocolPsBuilder::BuildSetDataProfile / prepareSetDataProfileRequest (RIL
 * DataProfileInfo v15) lay it out: 234 data bytes (0xf6 with the 12 byte RCM header), zero padded.
 *   0..3     profileId (int)
 *   4..103   APN (100)
 *   105      protocol (1 = IP, 2 = IPV6, 3 = IPV4V6)
 *   106      roaming protocol
 *   107      auth type (0 = none)
 *   108..156 user (49)
 *   158..206 password (49)
 *   209      u32 300  (builder constants)
 *   213      u32 1023
 *   221      enabled (byte)
 *   222      u32 supported APN types bitmap (default = 1)
 *   226      u32 bearer bitmap (0 = any)
 * Android sends one of these per carrier APN profile (RIL_REQUEST_SET_DATA_PROFILE); the echo probe never
 * did, and the attach APN alone may not give the CP a complete profile. Test path for troika_modem_profile. */
static void
sit_send_data_profile(uint8_t profile_id, const char *apn, uint8_t protocol, uint8_t roaming)
{
	/* troika_modem_vivoapn=1: the profile carries the home operator's user/password and PAP auth too,
	 * in the same fields (user 108..156, password 158..206, auth 107); off keeps the zeros. */
	uint8_t p[234];
	uint16_t cause = 0;

	memset(p, 0, sizeof(p));
	put32(p + 0, profile_id);
	strlcpy((char *)p + 4, apn, 100);
	p[105] = protocol;
	p[106] = roaming;
	p[107] = (troika_vivoapn || troika_claroapn) ? 1 : 0;    /* auth: 1 = PAP (the operator profile's), 0 = none */
	if (troika_claroapn) {
		strlcpy((char *)p + 108, "Claro", 49);
		strlcpy((char *)p + 158, "Claro", 49);
	} else if (troika_vivoapn) {
		strlcpy((char *)p + 108, "vivo", 49);
		strlcpy((char *)p + 158, "vivo", 49);
	}
	p[209] = 0x2c; p[210] = 0x01;    /* 300 */
	p[213] = 0xff; p[214] = 0x03;    /* 1023 */
	p[221] = 1;                      /* enabled */
	p[222] = 1;                      /* supported types: default */
	p[226] = 0;                      /* bearer: unset */
	if (sit_call(0x0613, p, sizeof(p), &cause, NULL, 0, NULL, 3000) == 0)
		sit_say("modem: SET_DATA_PROFILE (profile %u, APN %s, protocol %u%s): cause %#x\n", profile_id, apn,
		    protocol, (troika_vivoapn || troika_claroapn) ? ", PAP" : "", cause);
	else
		sit_say("modem: SET_DATA_PROFILE: no answer\n");
}

/* SET_UICC_SUBSCRIPTION (0x0249) with the byte troika_modem_uicc chose, or the skip when it is 2. One place for
 * every activation order, so the message on the wire is the same wherever in sit_start() it is sent. */
static int
sit_send_uicc(void)
{
	uint16_t cause = 0;
	int answered = -1;

	if (troika_uicc == 2) {
		sit_say("modem: UICC subscription skipped (troika_modem_uicc=2)\n");
	} else {
		uint8_t u = (uint8_t)troika_uicc;

		if (sit_call(0x0249, &u, 1, &cause, NULL, 0, NULL, 1500) == 0) {
			sit_say("modem: UICC subscription (%u): cause %#x\n", u, cause);
			answered = cause;
		} else {
			sit_say("modem: UICC subscription (%u): no answer\n", u);
		}
	}
	/* Android comparison variant: the subscription configuration reaches both slots, each on its own FMT
	 * channel with the same one-byte layout already proven on FMT0 (docs/troika/MODEM.md). Sent once, right
	 * after the FMT0 subscription, only when troika_modem_uicc2 names a byte. */
	if (troika_uicc2 >= 0 && !uicc2_sent) {
		uicc2_sent = true;
		variant_marker("uicc2-second-slot-begin");
		if (troika_uicc2 == 2) {
			sit_say("modem: UICC subscription on FMT1 skipped (troika_modem_uicc2=2)\n");
		} else {
			uint8_t u2 = (uint8_t)troika_uicc2;
			uint16_t cause2 = 0;

			if (sit_call_ch(CH_FMT1, 0x0249, &u2, 1, &cause2, NULL, 0, NULL, 1500) == 0)
				sit_say("modem: UICC subscription on FMT1 (%u): cause %#x\n", u2, cause2);
			else
				sit_say("modem: UICC subscription on FMT1 (%u): no answer\n", u2);
			/* Same GET_SIM_STATUS layout already proven on FMT0, read once on FMT1 so a chip present
			 * in slot 2 shows its appState; only the state fields go to the log, never identifiers. */
			{
				uint8_t st[80];
				uint32_t slen2 = 0;
				uint16_t cause3 = 0;

				if (sit_call_ch(CH_FMT1, 0x0200, NULL, 0, &cause3, st, sizeof(st), &slen2, 2000) == 0 &&
				    cause3 == 0)
					sit_say("modem: SIM status on FMT1: %u bytes, %u app(s), appState %u%s, perso %u\n",
					    slen2, slen2 >= 3 ? st[2] : 0, slen2 >= 6 ? st[4] : 0,
					    slen2 >= 6 && st[4] == 5 ? " (READY)" :
					    slen2 >= 6 && st[4] == 1 ? " (detected)" : "", slen2 >= 6 ? st[5] : 0);
				else
					sit_say("modem: SIM status on FMT1 failed (cause %#x)\n", cause3);
			}
		}
		variant_marker("uicc2-second-slot-done");
	}
	sit_phase = SIT_PHASE_AFTER_SUBSCRIPTION;
	return answered;
}

/* troika_modem_order=3: no SIT command before the CP's 0x0210 SIM indication, or 10 s. The SDM diagnostic
 * session, when asked for, is already open (it is not a SIT command and the DBT has to cover this wait); the
 * indication may also have arrived during the initial drain, which still counts as before any command. */
static void
sit_wait_sim_indication(void)
{
	int waited = 0;

	order_marker("wait-sim-indication-begin");
	while (ind_sim_count == 0 && waited < 10000) {
		modem_pump_rx();
		if (ind_sim_count != 0)
			break;
		IOSleep(10);
		waited += 10;
	}
	if (ind_sim_count != 0)
		order_marker("wait-sim-indication-seen");
	else
		order_marker("wait-sim-indication-timeout-10s");
}

static void
sit_start(void)
{
	uint8_t sim_status[RCM_MAX_DATA], imsi[RCM_MAX_DATA];
	uint8_t atr[RCM_MAX_DATA], slot[RCM_MAX_DATA], d[16];
	uint32_t len = 0, slen = 0;
	uint16_t cause = 0;
	uint8_t one = 1;

	/* For a diagnostic run, capture the DBT trace from before the very first change sit_start makes (radio OFF):
	 * the NS SIM state is known to be Ready before this function and not Ready after it, and only the trace can
	 * say which step flips it. troika_modem_sdm=1 keeps the dump gated to after radio ON (poll 1) instead. */
	if (troika_sdm)
		sdm_dump = true;

	/* Activation order (troika_modem_order, hypothesis 2): 0 keeps the sequence below exactly as it was. 1 sends
	 * the subscription as the first SIT command, before any radio power command, and does not repeat it at its
	 * usual point. 2 holds it until after the radio is on. 3 waits for the SIM indication first. 4 is 1 with
	 * the early refusal repeated at the usual point: in modem54/55/60 the early subscription was refused
	 * with cause 0xb (RCM_E_SIM_ABSENT) for both uicc bytes and never repeated, so the SIM stayed READY and
	 * the radio never camped, exactly like skipping the subscription. */
	int early_uicc_cause = -1;

	if (troika_order == 3)
		sit_wait_sim_indication();
	if (troika_order == 1 || troika_order == 4) {
		order_marker("subscription-before-radio-begin");
		early_uicc_cause = sit_send_uicc();
		order_marker("subscription-before-radio-done");
	}

	/* 1. radio: ask its state and turn it OFF. The CP boots with the radio already on and the SIM not yet
	 * powered: the network registration it starts then is denied, and it stays denied. A clean OFF -> SIM ->
	 * ON sequence is what gives the modem a fresh attach with the SIM ready (2026-12-30; SIM Vivo is valid). */
	{
		uint32_t radio_state = 0xffffffffu;
		bool radio_read = false;

		if (sit_call(0x0801, NULL, 0, &cause, d, sizeof(d), &len, 2000) == 0) {
			radio_read = true;
			radio_state = len >= 4 ? get32(d) : 0xffffffffu;
			sit_say("modem: radio power before: cause %#x len %u state %u\n", cause, len, radio_state);
		}
		if (troika_nooff) {
			/* Android comparison variant: the CP boots with the radio on and the framework only turns on
			 * what is off, with no OFF/ON cycle at boot. State 1 is the reading seen at this point in
			 * every baseline run and state 10 after an early subscription attempt; the meaning of 10 is
			 * not documented, so both are logged and treated as already on, and anything else, or no
			 * answer, still gets the ON at the usual point below. */
			variant_marker("nooff-skip-radio-off");
			sit_say("modem: radio OFF skipped (troika_modem_nooff=1, initial state %u%s)\n", radio_state,
			    radio_read ? "" : ", unread");
			sit_radio_initial_state = radio_state;
			sit_radio_initial_read = radio_read;
			sit_phase = SIT_PHASE_NO_OFF_SETTLE;
		} else {
			memset(d, 0, 6);
			d[0] = 1;               /* BuildRadioPower: 1 = OFF (2 = ON) */
			if (sit_call(0x0800, d, 6, &cause, NULL, 0, NULL, 2000) == 0)
				sit_say("modem: radio power OFF: cause %#x\n", cause);
			else
				sit_say("modem: radio power OFF failed\n");
			sit_phase = SIT_PHASE_RADIO_OFF_SETTLE;
			IOSleep(800);
		}
	}

	/* 2. SIM: power it OFF and ON again (the CP may have evaluated the SIM as invalid at boot, before it was
	 * ready, and camped on "any PLMN"; a power cycle makes it re-read the card), wait for its USIM application
	 * to say READY (appState 5), and only then give the subscription. The byte is ActivationStatus, as the RIL
	 * builds it (SetUiccHandler logs Slot/AppIndex/SubscriptionType/ActivationStatus and BuildSetUicc sends the
	 * last one); IRadio's UiccSubActStatus is DEACTIVATE = 0, ACTIVATE = 1.  On this CP 1 keeps the SIM
	 * READY but the radio does not camp, and 0 camps (docs/troika/MODEM.md, modem46/modem47), so 0 is the
	 * default (maintainer decision 2026-12-30). troika_modem_uicc=2 skips the message (to compare). */
	if (troika_simflow == 0) {
		uint8_t zero = 0;

		if (sit_call(0x024c, &zero, 1, &cause, NULL, 0, NULL, 1500) == 0)
			sit_say("modem: SIM card power OFF: cause %#x\n", cause);
		IOSleep(300);
		if (sit_call(0x024c, &one, 1, &cause, NULL, 0, NULL, 4000) == 0)
			sit_say("modem: SIM card power ON: cause %#x\n", cause);
		IOSleep(300);
		{
			uint8_t smap[3] = { 2, 0, 1 };   /* count 2, logical 0 -> physical 0, logical 1 -> physical 1 */

			if (sit_call(0x0250, smap, sizeof(smap), &cause, NULL, 0, NULL, 1500) == 0)
				sit_say("modem: slot mapping {0,1}: cause %#x\n", cause);
		}
		IOSleep(200);
	} else {
		sit_say("modem: SIM power cycle and slot mapping skipped (troika_modem_sim=%d): the SIM the CP brought up is kept\n",
		    troika_simflow);
	}
	/* The SIM is polled until its USIM application says READY (appState 5; see BuildSimStatus in libsitril.so:
	 * data[3] = appType, data[4] = appState, data[5] = persoState, data[60]/[61] = PIN1/PIN2). The first read
	 * right after powering usually reports DETECTED (1): the radio must not go on before the application is ready. */
	{
		uint32_t app_state = 0, pin1 = 0, pin2 = 0;
		int tries = 0;

		for (;;) {
			slen = 0;
			if (sit_call(0x0200, NULL, 0, &cause, sim_status, sizeof(sim_status), &slen, 2000) == 0 && cause == 0) {
				app_state = slen >= 6 ? sim_status[4] : 0;
				pin1 = slen >= 66 ? sim_status[60] : 0;
				pin2 = slen >= 66 ? sim_status[61] : 0;
				sit_sim_apps = slen >= 3 ? sim_status[2] : 0;
				sit_sim_ok = slen >= 66 && sit_sim_apps != 0 && app_state == 5;
				sit_say("modem: SIM status try %d: %u bytes, %u app(s), appType %u, appState %u%s, perso %u, PIN1 %u, PIN2 %u\n",
				    tries, slen, sit_sim_apps, slen >= 4 ? sim_status[3] : 0, app_state,
				    app_state == 5 ? " (READY)" : app_state == 1 ? " (detected)" : "", slen >= 6 ? sim_status[5] : 0,
				    pin1, pin2);
			} else {
				sit_say("modem: SIM status failed (cause %#x)\n", cause);
			}
			if (app_state == 5 || tries >= 3)
				break;
			tries++;
			IOSleep(500);
		}
	}
	IOSleep(200);
	if (troika_order == 1 || (troika_order == 4 && early_uicc_cause == 0)) {
		order_marker("subscription-not-repeated");
		sit_phase = SIT_PHASE_AFTER_SUBSCRIPTION;
	} else if (troika_order == 4) {
		order_marker("subscription-retry-begin");
		sit_send_uicc();
		order_marker("subscription-retry-done");
	} else if (troika_order == 2) {
		order_marker("subscription-held-until-radio-on");
	} else {
		sit_send_uicc();
	}
	IOSleep(300);
	{
		uint32_t app_state = 0xffffffffu;

		for (int i = 0; i < 8; i++) {
			if (sit_call(0x0200, NULL, 0, &cause, sim_status, sizeof(sim_status), &slen, 2000) == 0 && cause == 0) {
				app_state = slen >= 6 ? sim_status[4] : 0;
				sit_sim_ok = slen >= 66 && sit_sim_apps != 0 && app_state == 5;
				sit_say("modem: SIM status after subscription %d: %u bytes, appState %u%s, PIN1 %u, PIN2 %u\n", i,
				    slen, app_state, app_state == 5 ? " (READY)" : app_state == 1 ? " (detected)" : "",
				    slen >= 66 ? sim_status[60] : 0, slen >= 66 ? sim_status[61] : 0);
			}
			if (app_state == 5)
				break;
			IOSleep(300);
		}
	}
	IOSleep(200);
	if (sit_call(0x0212, NULL, 0, &cause, atr, sizeof(atr), &len, 1500) == 0 && cause == 0) {
		/* data[0] = 1, data[1] = ATR length, data[2..] = the ATR (0x3B ...) */
		if (len >= 3 && atr[2] == 0x3b)
			sit_say("modem: ATR %u bytes (USIM %s)\n", len - 2, len >= 4 && atr[3] == 0x9f ? "yes" : "?");
		else
			sit_say("modem: ATR empty\n");
	}
	IOSleep(200);
	if (sit_call(0x024d, NULL, 0, &cause, slot, sizeof(slot), &slen, 1500) == 0 && cause == 0)
		sit_say("modem: slot status %u bytes (payload not logged)\n", slen);
	IOSleep(200);
	{
		uint8_t zero_arg = 0;

		if (sit_call(0x0400, &zero_arg, 1, &cause, imsi, sizeof(imsi), &len, 1500) == 0 && cause == 0) {
			uint32_t digits = 0;

			for (uint32_t i = 0; i < len; i++)
				if (imsi[i] >= '0' && imsi[i] <= '9')
					digits++;
			sit_imsi_ok = digits >= 6;
			sit_say("modem: IMSI read: %u bytes, %u digits (value not logged)\n", len, digits);
		} else {
			sit_say("modem: IMSI failed (cause %#x)\n", cause);
		}
		if (sit_call(0x0401, NULL, 0, &cause, imsi, sizeof(imsi), &len, 1500) == 0 && cause == 0) {
			uint32_t digits = 0, nz = 0;
			int idig[16], sum = 0, luhn = 0;

			for (uint32_t i = 0; i < len; i++) {
				if (imsi[i] >= '0' && imsi[i] <= '9') {
					if (digits < 16)
						idig[digits] = imsi[i] - '0';
					digits++;
					if (imsi[i] != '0')
						nz++;
				}
			}
			if (digits == 15) {
				for (int i = 0; i < 15; i++) {
					int v = idig[i];

					if (i & 1) {
						v *= 2;
						if (v > 9)
							v -= 9;
					}
					sum += v;
				}
				luhn = (sum % 10) == 0;
			}
			sit_imei_ok = digits == 15 && nz > 0 && luhn;
			sit_say("modem: IMEI read: %u digits, %u nonzero, Luhn %s (value not logged, %s)\n", digits, nz,
			    luhn ? "ok" : "FAIL", sit_imei_ok ? "valid shape" : "NOT a valid IMEI");
		} else {
			sit_say("modem: IMEI failed (cause %#x)\n", cause);
		}
		if (sit_call(0x0402, NULL, 0, &cause, imsi, sizeof(imsi), &len, 1500) == 0 && cause == 0) {
			uint32_t dg = 0, nz = 0;

			for (uint32_t i = 0; i < len; i++) {
				if (imsi[i] >= '0' && imsi[i] <= '9') {
					dg++;
					if (imsi[i] != '0') nz++;
				}
			}
			sit_say("modem: IMEISV read: %u digits, %u nonzero (value not logged)\n", dg, nz);
		} else {
			sit_say("modem: IMEISV failed (cause %#x)\n", cause);
		}
	}

	/* 3. network configuration with the radio still OFF, so that the search starts with the right settings:
	 * preferred type (9 = LTE/GSM/WCDMA auto, 4 = LTE only), PS service on, dual mode, and the initial attach APN.
	 * SET_NTW_MODE_AUTO is NOT sent: it answers GENERIC_FAILURE and GET_NTW_MODE already says automatic (0). */
	{
		uint8_t nettype[4], ps = 1, dual[16], attach[238];

		nettype[0] = (uint8_t)troika_rat; nettype[1] = nettype[2] = nettype[3] = 0;
		dual[0] = (uint8_t)troika_rat; dual[1] = dual[2] = dual[3] = 0;
		dual[4] = (uint8_t)troika_rat; dual[5] = dual[6] = dual[7] = 0;
		dual[8] = 1; dual[9] = dual[10] = dual[11] = 0;
		dual[12] = 1; dual[13] = dual[14] = dual[15] = 0;
		if (sit_call(0x070a, nettype, sizeof(nettype), &cause, NULL, 0, NULL, 1500) == 0)
			sit_say("modem: SET_PREFERRED_NTW_TYPE (%d): cause %#x\n", troika_rat, cause);
		if (sit_call(0x0710, &ps, 1, &cause, NULL, 0, NULL, 1500) == 0)
			sit_say("modem: SET_PS_SERVICE on: cause %#x\n", cause);
		if (troika_nodual) {
			variant_marker("nodual-skip-dual");
			sit_say("modem: SET_DUAL_NTW_AND_PS_TYPE skipped (troika_modem_nodual=1)\n");
		} else if (sit_call(0x072b, dual, sizeof(dual), &cause, NULL, 0, NULL, 1500) == 0)
			sit_say("modem: SET_DUAL_NTW_AND_PS_TYPE: cause %#x\n", cause);
		if (troika_profile) {
			/* The Android data profiles go before the attach APN, as TelephonyProvider's SET_DATA_PROFILE list. */
			if (troika_claroapn)
				variant_marker("claroapn-data-profile");
			else if (troika_vivoapn)
				variant_marker("vivoapn-data-profile");
			sit_send_data_profile(1, troika_claroapn ? "java.claro.com.br" :
			    troika_vivoapn ? "zap.vivo.com.br" : "internet",
			    (troika_claroapn || troika_vivoapn) ? 3 : 1, 1);
			IOSleep(200);
		}
		memset(attach, 0, sizeof(attach));
		attach[0] = 1;
		attach[1] = 14;
		if (troika_claroapn) {
			/* The Claro public attach values in the same proven fields as vivoapn below:
			 * APN java.claro.com.br, user/password Claro, PAP, IPV4V6/IP, APN type default = 1. */
			variant_marker("claroapn-attach-apn");
			attach[3] = 1;
			strlcpy((char *)attach + 4, "java.claro.com.br", 100);
			strlcpy((char *)attach + 105, "Claro", 49);
			strlcpy((char *)attach + 155, "Claro", 49);
			attach[205] = 1;
			attach[206] = 3;
			attach[207] = 1;
			attach[236] = 3;
			attach[237] = 1;
		} else if (troika_vivoapn) {
			/* The home operator's attach values, in the BuildSetInitialAttachApn fields
			 * (docs/troika/MODEM.md): data[3] APN type default = 1 (the current code sends 0),
			 * APN zap.vivo.com.br at 4, user 105..153, password 155..203, auth 205 = 1 (PAP),
			 * protocol/roaming 206/207 = IPV4V6/IP, attach pair 236/237 the same. */
			variant_marker("vivoapn-attach-apn");
			attach[3] = 1;
			strlcpy((char *)attach + 4, "zap.vivo.com.br", 100);
			strlcpy((char *)attach + 105, "vivo", 49);
			strlcpy((char *)attach + 155, "vivo", 49);
			attach[205] = 1;
			attach[206] = 3;
			attach[207] = 1;
			attach[236] = 3;
			attach[237] = 1;
		} else {
			memcpy(attach + 4, "internet", 8);
			attach[205] = 0;
			attach[206] = 1;
			attach[207] = 1;
			attach[236] = 1;
			attach[237] = 1;
		}
		if (troika_noattach) {
			variant_marker("noattach-skip-attach-apn");
			sit_say("modem: SET_INITIAL_ATTACH_APN skipped (troika_modem_noattach=1)\n");
		} else if (sit_call(0x0603, attach, sizeof(attach), &cause, NULL, 0, NULL, 2000) == 0)
			sit_say("modem: SET_INITIAL_ATTACH_APN (%s): cause %#x\n",
			    troika_claroapn ? "java.claro.com.br, IPV4V6, PAP" :
			    troika_vivoapn ? "zap.vivo.com.br, IPV4V6, PAP" : "internet, IP", cause);
	}

	/* 4. radio ON again, now that the SIM and the settings are ready.  SET_AP_SYSTEM_TIME is a test switch:
	 * with it the CP answered RCM_E_UNDEFINED_CMD (0x16) and, in the modem26 runs (UICC 1 and skip), the
	 * radio never camped (CS 0, RAT 0); the modem16 run without it camped normally.  Default off until a run
	 * with and without it decides. */
	if (troika_time)
		sit_send_time();
	if (troika_nooff && sit_radio_initial_read &&
	    (sit_radio_initial_state == 1 || sit_radio_initial_state == 10)) {
		variant_marker("nooff-radio-already-on");
		sit_say("modem: radio power ON skipped (troika_modem_nooff=1, initial state %u already on)\n",
		    sit_radio_initial_state);
	} else {
		memset(d, 0, 6);
		d[0] = 2;               /* ON */
		if (sit_call(0x0800, d, 6, &cause, NULL, 0, NULL, 2000) == 0)
			sit_say("modem: radio power ON: cause %#x\n", cause);
		else
			sit_say("modem: radio power ON failed\n");
	}
	IOSleep(3000);
	sit_phase = SIT_PHASE_AFTER_RADIO_ON;
	if (troika_order == 2) {
		order_marker("subscription-after-radio-on-begin");
		sit_send_uicc();
		sit_phase = SIT_PHASE_AFTER_RADIO_ON;
		order_marker("subscription-after-radio-on-done");
	}
	if (troika_autosel) {
		/* SET_NTW_MODE_AUTO (0x0704): no payload, 12 bytes with the RCM header, as the builder in
		 * libsitril.so lays it out; it answered GENERIC_FAILURE in the old flow before radio ON, which is
		 * exactly what this variant retests after ON. */
		variant_marker("autosel-after-radio-on-begin");
		if (sit_call(0x0704, NULL, 0, &cause, NULL, 0, NULL, 2000) == 0)
			sit_say("modem: SET_NTW_MODE_AUTO after radio ON: cause %#x\n", cause);
		else
			sit_say("modem: SET_NTW_MODE_AUTO after radio ON: no answer\n");
		variant_marker("autosel-after-radio-on-done");
	}
	sit_diag();
}

/* The manual-selection target, with the operator names the boot-arg accepts resolved to PLMN digits. */
static const char *
sit_manual_target(void)
{
	if (!strcmp(troika_plmn, "vivo")) return "72411";
	if (!strcmp(troika_plmn, "tim")) return "72402";
	if (!strcmp(troika_plmn, "claro")) return "72405";
	return troika_plmn;
}

/* Manual PLMN selection, sent once the modem has camped (after the first poll, or at the late poll of
 * troika_modem_plmn_late): the CP answers GENERIC_FAILURE while it is still searching, as seen in modem15-vivo,
 * and with RAT 0 also after camping outside the home network (modem16-vivo). Layout proved in the probes and
 * docs/troika/MODEM.md: u32 RAT, then the PLMN as five ASCII digits and '#'. RAT 4 is the form the cp3s/cp3t
 * probes had accepted with cause 0, then already camped on the target; troika_modem_plmn_rat chooses it. */
static void
sit_manual(void)
{
	uint8_t manual[10];
	uint32_t n = 0;
	const char *plmn = sit_manual_target();
	uint16_t cause = 0;

	if (plmn[0] == 0)
		return;
	memset(manual, 0, sizeof(manual));
	put32(manual, (uint32_t)troika_plmn_rat);
	while (plmn[n] != 0 && plmn[n] != '#' && n < 5)
		n++;
	memcpy(manual + 4, plmn, n);
	manual[4 + n] = '#';
	if (sit_call(0x0705, manual, sizeof(manual), &cause, NULL, 0, NULL, 2000) == 0)
		sit_say("modem: SET_NTW_MODE_MANUAL (%.5s, RAT %d, after camp): cause %#x\n", plmn,
		    troika_plmn_rat, cause);
	else
		sit_say("modem: SET_NTW_MODE_MANUAL (%.5s, RAT %d, after camp): no answer\n", plmn,
		    troika_plmn_rat);
}

/* The late manual selection (troika_modem_plmn_late): only when camped outside the target PLMN, which is the
 * case the RAT 0 form failed in and the RAT 4 form was never tried in. Already on the target, or not camped
 * at all, is logged and nothing is sent, so the log says which case the test actually hit. */
static void
sit_manual_late(void)
{
	const char *plmn = sit_manual_target();

	variant_marker("plmn-late-begin");
	if (plmn[0] == 0) {
		sit_say("modem: late manual selection skipped: no troika_modem_plmn target\n");
	} else if (sit_operator_raw[0] == 0) {
		sit_say("modem: late manual selection skipped: not camped on any PLMN yet\n");
	} else if (!strcmp(sit_operator_raw, plmn)) {
		sit_say("modem: late manual selection skipped: already camped on target %.5s\n", plmn);
	} else {
		sit_say("modem: late manual selection: camped on %s, target %.5s, RAT %d\n",
		    sit_operator_raw, plmn, troika_plmn_rat);
		sit_manual();
	}
	variant_marker("plmn-late-done");
}

/* GET_AVAILABLE_NETWORKS (0x0706) with a u32 RAT, the layout the probes proved; the answer came back empty
 * there, with and without payload. Only cause, length and the shape of the answer go to the log: printable
 * and zero counts, the longest printable run and the distinct values, as with the RFS bodies. The layout of
 * a non-empty answer is not proved, so nothing in it is decoded or printed. */
static void
sit_netlist(void)
{
	uint8_t req[4];
	uint8_t d[RCM_MAX_DATA];
	uint32_t len = 0;
	uint16_t cause = 0;

	variant_marker("netlist-begin");
	put32(req, (uint32_t)troika_netlist);
	if (sit_call(0x0706, req, sizeof(req), &cause, d, sizeof(d), &len, 10000) != 0) {
		sit_say("modem: GET_AVAILABLE_NETWORKS (RAT %d): no answer\n", troika_netlist);
		variant_marker("netlist-done");
		return;
	}
	{
		uint32_t printable = 0, zeros = 0, run = 0, longest = 0, distinct = 0;
		bool seen[256] = { false };

		for (uint32_t k = 0; k < len; k++) {
			if (d[k] >= 0x20 && d[k] < 0x7f) {
				printable++;
				if (++run > longest)
					longest = run;
			} else {
				run = 0;
			}
			if (d[k] == 0)
				zeros++;
			if (!seen[d[k]]) {
				seen[d[k]] = true;
				distinct++;
			}
		}
		sit_say("modem: GET_AVAILABLE_NETWORKS (RAT %d): cause %#x len %u printable %u longest-run %u "
		    "zeros %u distinct %u\n", troika_netlist, cause, len, printable, longest, zeros, distinct);
	}
	variant_marker("netlist-done");
}

/* Read back what the CP thinks its network configuration is, so a wrong or rejected setting shows in the log. */
static void
sit_diag(void)
{
	static const struct { uint16_t id; const char *name; } qs[] = {
		{ 0x0703, "GET_NTW_MODE" }, { 0x070b, "GET_PREFERRED_NTW_TYPE" }, { 0x0711, "GET_PS_SERVICE" },
		{ 0x0718, "GET_RADIO_CAPABILITY" }, { 0x0715, "GET_UPLMN" }, { 0x0709, "GET_BAND_MODE" },
		{ 0x071a, "GET_DUPLEX_MODE" }, { 0x0901, "GET_BASEBAND_VERSION" },
	};

	for (unsigned i = 0; i < sizeof(qs) / sizeof(qs[0]); i++) {
		uint8_t d[RCM_MAX_DATA];
		uint32_t len = 0;
		uint16_t cause = 0;

		d[0] = 0;
		if (sit_call(qs[i].id, NULL, 0, &cause, d, sizeof(d), &len, 1500) == 0) {
			sit_say("modem: %s: cause %#x len %u", qs[i].name, cause, len);
			if (cause == 0 && len != 0) {
				char hex[49];
				static const char h[] = "0123456789abcdef";
				uint32_t n = len > 24 ? 24 : len;

				for (uint32_t k = 0; k < n; k++) {
					hex[2 * k] = h[d[k] >> 4];
					hex[2 * k + 1] = h[d[k] & 15];
				}
				hex[2 * n] = 0;
				sit_say(" data %s", hex);
			}
			sit_say("\n");
		} else {
			sit_say("modem: %s: no answer\n", qs[i].name);
		}
		IOSleep(20);
	}
}

/* Data path, first look: the initial attach profile (LTE) and one PDP context, then the list of data calls. The SIM
 * of this bench is refused by the network (REG_DENIED), so the point of this probe is the wire format and the CP's
 * cause; the payload layouts were taken from libsitril.so (BuildSetInitialAttachApn / BuildSetupDataCall and
 * FillApnInfo), see docs/troika/MODEM.md. */
static bool data_tried;
static uint32_t data_list_last;
static void
sit_data_probe(void)
{
	uint8_t attach[238], setup[228], d[RCM_MAX_DATA];
	uint32_t len = 0;
	uint16_t cause = 0;
	uint8_t rt = sit_rat == 13 ? 13 : 3;     /* RIL radio technology: LTE 13, UMTS 3 */

	(void)attach;                           /* the initial attach APN was already sent in sit_start, before radio ON */
	memset(setup, 0, sizeof(setup));
	setup[0] = 1;                            /* cid */
	setup[1] = rt;                           /* radio technology */
	setup[2] = 0;                            /* isEsmFlagZero: 0 for this operator */
	setup[3] = 0;                            /* GetProtocolApnType(default APN, profile -1) = 0 (was 1) */
	memcpy(setup + 4, "internet", 8);
	setup[205] = 0;                          /* auth: none */
	setup[206] = 1;                          /* protocol IP */
	setup[207] = 1;
	if (sit_call(0x0600, setup, sizeof(setup), &cause, d, sizeof(d), &len, 3000) == 0) {
		sit_say("modem: SETUP_DATA_CALL (cid 1, radioTech %u, internet, IP): cause %#x len %u\n", rt, cause, len);
		if (len != 0)
			hexdump("setup response", d, len > 256 ? 256 : len);
	} else {
		sit_say("modem: SETUP_DATA_CALL: no answer\n");
	}
	IOSleep(200);
	if (sit_call(0x0602, NULL, 0, &cause, d, sizeof(d), &len, 2000) == 0) {
		sit_say("modem: GET_DATA_CALL_LIST: cause %#x len %u\n", cause, len);
		if (len != 0)
			hexdump("data call list", d, len > 320 ? 320 : len);
		data_list_last = len;
	} else {
		sit_say("modem: GET_DATA_CALL_LIST: no answer\n");
	}
	data_tried = true;
}

/* After the first probe, keep reading the data call list every few polls: the PDP may come up a few seconds
 * after SETUP_DATA_CALL.  Printed only when the length changes (the first active session is what we need). */
static void
sit_data_poll(void)
{
	uint8_t d[RCM_MAX_DATA];
	uint32_t len = 0;
	uint16_t cause = 0;

	if (sit_call(0x0602, NULL, 0, &cause, d, sizeof(d), &len, 2000) == 0) {
		if (len != data_list_last) {
			data_list_last = len;
			sit_say("modem: GET_DATA_CALL_LIST (poll): cause %#x len %u\n", cause, len);
			if (len != 0)
				hexdump("data call list", d, len > 320 ? 320 : len);
		}
	}
}

/* ---- the interrupt and the engine ------------------------------------------------------------------------------ */

/* mcu_ipc's handler: INTSR0 bits 16..31 are the CP-to-AP requests; interrupt 0 (bit 16) is "hai mensagem" on
 * word 1. Clear with INTCR0 (write the bits), flag the engine thread and wake it. */
static void
modem_irq(__unused void *context, __unused uint32_t intid)
{
	uint32_t st = mbox_rd(MB_INTSR0) & 0xffff0000u;

	if (st != 0)
		mbox_wr(MB_INTCR0, st);
	irq_count++;
	irq_pending = 1;
	thread_wakeup((event_t)&irq_pending);
}

static void
engine_wait_ms(uint32_t ms)
{
	for (uint32_t waited = 0; waited < ms; waited += 10) {
		assert_wait_timeout((event_t)&irq_pending, THREAD_UNINT, 10, NSEC_PER_MSEC);
		thread_block(THREAD_CONTINUE_NULL);
		modem_pump_rx();
		irq_pending = 0;
	}
}

static void
troika_modem_thread(__unused void *arg, __unused wait_result_t wr)
{
	kern_return_t kr;
	uint32_t waited_ms = 0;

	IOSleep(2500);          /* the UFS and the EFS have to be up before stage 2 reads the modem partition */
	if (hakios_troika_cp_bringup(&g_mem, &g_mbox) != 0) {
		sit_say("modem: the CP did not come up; nothing else to do\n");
		return;
	}
	ipc_map = (volatile uint32_t *)(g_mem + IPC_OFFSET);
	fmt_tx = (volatile uint8_t *)(g_mem + IPC_OFFSET + FMT_TX_OFF);
	fmt_rx = (volatile uint8_t *)(g_mem + IPC_OFFSET + FMT_RX_OFF);
	raw_tx = (volatile uint8_t *)(g_mem + IPC_OFFSET + RAW_TX_OFF);
	raw_rx = (volatile uint8_t *)(g_mem + IPC_OFFSET + RAW_RX_OFF);
	sit_say("modem: CP up; link magic %#x access %#x; fmt h/t tx %#x/%#x rx %#x/%#x raw tx %#x/%#x rx %#x/%#x\n",
	    ipc_map[0], ipc_map[1], ipc_map[2], ipc_map[3], ipc_map[4], ipc_map[5], ipc_map[6], ipc_map[7], ipc_map[8],
	    ipc_map[9]);
	if (ipc_map[0] != 0xaa || ipc_map[1] != 1) {
		sit_say("modem: the link map is not initialised (magic %#x access %#x); stopping\n", ipc_map[0], ipc_map[1]);
		return;
	}

	/* mailbox interrupt 0 (CP to AP message) and the GIC line of mcu_ipc (SPI 40, level) */
	mbox_wr(MB_INTCR0, 0xffff0000u);
	mbox_wr(MB_INTMR0, mbox_rd(MB_INTMR0) & ~(1u << 16));
	__asm__ volatile ("dsb sy" ::: "memory");
	kr = gic_v3_spi_attach(MBOX_IRQ_INTID, false, modem_irq, NULL);
	if (kr == KERN_SUCCESS) {
		gic_v3_spi_unmask(MBOX_IRQ_INTID);
		irq_attached = true;
		sit_say("modem: mailbox interrupt attached: SPI %u (GIC INTID %u), INTSR0 bit 16, unmasked\n", MBOX_IRQ_SPI,
		    MBOX_IRQ_INTID);
	} else {
		sit_say("modem: GIC refused SPI %u (INTID %u): %d; polling only\n", MBOX_IRQ_SPI, MBOX_IRQ_INTID, kr);
	}
	cellular_up = 1;

	/* drain the initial indications the CP sends on its own (radio state, SIM status changed, ...) */
	drain_start_abs = mach_absolute_time();
	while (waited_ms < 1000) {
		engine_wait_ms(20);
		waited_ms += 20;
		if (rx_frames >= 4 || rx_indications >= 3)
			break;
	}
	sit_say("modem: initial frames drained: %u FMT frame(s), %u indication(s)\n", rx_frames, rx_indications);

	/* troika_modem_sdm=2: open the SDM diagnostic session before sit_start(), so the CP log covers the SIM
	 * init and the first network start too (troika_modem_sdm=1 does it at the first poll, after radio ON). */
	if (troika_sdm && !sdm_started) {
		sdm_start();
		sdm_started = true;
	}

	sit_start();

	/* The sequence is done: the buffered DBT dump may now reach the console, sliced and rate bounded, from
	 * this loop, so printing can never stall sit_start() again. */
	dbt_dump_allowed = true;
	if (troika_sdm && troika_dbt_mode == 0)
		sit_say("modem: DBT buffered dump starting: captured %u frames/%u payload bytes, dropped %u/%u, "
		    "rate %u payload bytes/s\n", dbt_captured, dbt_captured_bytes, dbt_dropped,
		    dbt_dropped_bytes, DBT_DUMP_BYTES_PER_SEC);

	uint32_t polls = 0;
	for (;;) {
		engine_wait_ms(10);
		dbt_dump_slice();
		/* pdp_ip0's waiting packets (hakios.troika_cell.c): each one goes to the CP on the RAW PDP channel. */
		hakios_troika_cell_drain();
		if (waited_ms >= 5000) {
			waited_ms = 0;
			sit_poll();
			polls++;
			if (polls == 1) {
				if (troika_plmn_late == 0)
					sit_manual();
				sit_diag();
			}
			/* PLMN variants (docs/troika/MODEM.md): the network list once at poll 3, before the late
			 * manual selection, so the log holds what the CP saw before being told where to go. */
			if (troika_netlist >= 0 && polls == 3)
				sit_netlist();
			if (troika_plmn_late > 0 && polls == (uint32_t)troika_plmn_late)
				sit_manual_late();
			/* Android comparison variant, after the s21-modem bring-up: the first radio ON after boot is
			 * sometimes ignored there, so it repeats every 15 s until a PLMN appears. Here the polls run
			 * every ~5 s, so every third poll is ~15 s; troika_modem_reon caps the repeats and each one
			 * is marked. Stops for good once an operator is read. */
			if (troika_reon > 0 && reon_done < troika_reon && (polls % 3) == 0 &&
			    sit_operator_raw[0] == 0) {
				uint8_t on[6];
				uint16_t cause = 0;

				reon_done++;
				variant_marker("reon-radio-on-repeat");
				memset(on, 0, sizeof(on));
				on[0] = 2;      /* ON */
				if (sit_call(0x0800, on, sizeof(on), &cause, NULL, 0, NULL, 2000) == 0)
					sit_say("modem: radio power ON repeat %d of %d (no PLMN yet): cause %#x\n",
					    reon_done, troika_reon, cause);
				else
					sit_say("modem: radio power ON repeat %d of %d: no answer\n", reon_done,
					    troika_reon);
			}
			/* Wait for PS service before asking for a PDP context: the first polls can be before registration. */
			if (!data_tried && (cellular_registered || sit_ps_state == 1 || sit_ps_state == 5))
				sit_data_probe();
			if (!sms_sent && troika_sms_pdu[0] != 0 &&
			    (cellular_registered || sit_ps_state == 1 || sit_ps_state == 5)) {
				sit_send_sms_pdu(troika_sms_pdu);
				sms_sent = true;
			}
			if (data_tried && !cellular_data && (polls % 4) == 0)
				sit_data_poll();
			if (troika_sdm && !sdm_started) {
				sdm_start();
				sdm_started = true;
			}
			if (polls == 1)
				sdm_dump = true;
			if ((polls % 4) == 0)
				sit_say("modem: link: %u FMT frames, %u bad, %u indications, %llu IRQ hit(s), %s; RAW %u frames, "
				    "%u bad, CPLOG %u frames/%u bytes, PDP %u frames/%u bytes, other channels %u frames "
				    "(RFS 0x29: %u), RAW TX %u (raw rx head %u tail %u); DBT mode %d captured %u/%u "
				    "dropped %u/%u queued %u shown %u\n",
				    rx_frames, rx_bad,
				    rx_indications, (unsigned long long)irq_count, irq_attached ? "IRQ attached" : "polling only",
				    raw_frames, raw_bad, raw_cplog_frames, raw_cplog_bytes, raw_pdp_frames, raw_pdp_bytes,
				    raw_other_frames, raw_other_ch_frames[0x29], raw_tx_frames, ipc_map[8], ipc_map[9],
				    troika_dbt_mode, dbt_captured, dbt_captured_bytes, dbt_dropped, dbt_dropped_bytes,
				    dbt_count - dbt_dump_idx, raw_dbt_shown);
		}
		waited_ms += 10;
	}
}

/* Called while the system starts (drivers/input/hakios.input.c). */
void
hakios_troika_modem_init(void)
{
	uint32_t level = 0;
	thread_t thread;

	if (!PE_parse_boot_argn("troika_modem", &level, sizeof(level)) || level == 0)
		return;
	verbose = level >= 2;
	{
		uint32_t uicc = 0;

		if (PE_parse_boot_argn("troika_modem_uicc", &uicc, sizeof(uicc)))
			troika_uicc = uicc > 2 ? 2 : (int)uicc;
		if (PE_parse_boot_argn("troika_modem_rat", &uicc, sizeof(uicc)))
			troika_rat = uicc > 53 ? 53 : (int)uicc;
		(void)PE_parse_boot_argn("troika_modem_plmn", troika_plmn, sizeof(troika_plmn));
		(void)PE_parse_boot_arg_str("troika_modem_sms", troika_sms_pdu, sizeof(troika_sms_pdu));
		{
			uint32_t t = 0;

			if (PE_parse_boot_argn("troika_modem_time", &t, sizeof(t)))
				troika_time = t != 0;
			if (PE_parse_boot_argn("troika_modem_sdm", &t, sizeof(t)))
				troika_sdm = t != 0;
			if (PE_parse_boot_argn("troika_modem_dbt", &t, sizeof(t)))
				troika_dbt_mode = t > 2 ? 2 : (int)t;
			if (PE_parse_boot_argn("troika_modem_sim", &t, sizeof(t)))
				troika_simflow = t > 2 ? 2 : (int)t;
			if (PE_parse_boot_argn("troika_modem_profile", &t, sizeof(t)))
				troika_profile = t != 0;
			if (PE_parse_boot_argn("troika_modem_order", &t, sizeof(t)))
				troika_order = t > 4 ? 4 : (int)t;
			if (PE_parse_boot_argn("troika_modem_nooff", &t, sizeof(t)))
				troika_nooff = t != 0;
			if (PE_parse_boot_argn("troika_modem_uicc2", &t, sizeof(t)))
				troika_uicc2 = t > 2 ? 2 : (int)t;
			if (PE_parse_boot_argn("troika_modem_reon", &t, sizeof(t)))
				troika_reon = t > 10 ? 10 : (int)t;
			if (PE_parse_boot_argn("troika_modem_nodual", &t, sizeof(t)))
				troika_nodual = t != 0;
			if (PE_parse_boot_argn("troika_modem_noattach", &t, sizeof(t)))
				troika_noattach = t != 0;
			if (PE_parse_boot_argn("troika_modem_vivoapn", &t, sizeof(t)))
				troika_vivoapn = t != 0;
			if (PE_parse_boot_argn("troika_modem_claroapn", &t, sizeof(t)))
				troika_claroapn = t != 0;
			if (PE_parse_boot_argn("troika_modem_autosel", &t, sizeof(t)))
				troika_autosel = t != 0;
			if (PE_parse_boot_argn("troika_modem_plmn_rat", &t, sizeof(t)))
				troika_plmn_rat = t > 53 ? 53 : (int)t;
			if (PE_parse_boot_argn("troika_modem_plmn_late", &t, sizeof(t)))
				troika_plmn_late = t > 60 ? 60 : (int)t;
			if (PE_parse_boot_argn("troika_modem_netlist", &t, sizeof(t)))
				troika_netlist = t > 53 ? 53 : (int)t;
		}
	}
	sit_say("modem: troika_modem=%u: %s (UICC subscription %d%s, preferred type %d, activation order %d)\n", level,
	    verbose ? "FMT frames logged" : "quiet", troika_uicc, troika_uicc == 2 ? ", skipped" : "", troika_rat,
	    troika_order);
	if (troika_sms_pdu[0] != 0)
		sit_say("modem: SMS test queued (%u PDU hex chars) for after registration\n", (unsigned)strlen(troika_sms_pdu));
	if (troika_sdm)
		sit_say("modem: SDM diagnostic session (RAW ch 0x51/CPLOG) will be started after radio ON; "
		    "DBT capture mode %d (%s)\n", troika_dbt_mode,
		    troika_dbt_mode == 0 ? "buffered, throttled dump after sit_start" :
		    troika_dbt_mode == 1 ? "count only" : "immediate whole-frame dump");
	if (kernel_thread_start(troika_modem_thread, NULL, &thread) != KERN_SUCCESS) {
		sit_say("modem: no thread: the modem is not brought up\n");
		return;
	}
	thread_deallocate(thread);
}

/* Like the probe's say(): format into a line and print it with printf, which reaches the raw USB console at once.
 * (vprintf goes to the kernel message buffer only: the driver's lines would show up just in the replay after
 * loader_return, which the loader makes when the run ends.) */
static int
sit_say(const char *format, ...)
{
	char line[400];
	va_list ap;

	va_start(ap, format);
	vsnprintf(line, sizeof(line), format, ap);
	va_end(ap);
	loader_log_line(line);          /* to the USB console now, not at loader_return */
	return printf("%s", line);
}
