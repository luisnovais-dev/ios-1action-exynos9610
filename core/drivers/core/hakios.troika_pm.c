/*
 * Power and clocks of the Motorola One Action (troika, Exynos 9610, PMIC S2MPU09): a probe that reads, and the gate
 * every ACPM request passes. docs/troika/ENERGIA.md says how to run it.
 *
 * troika_pm=1  passive: the APM's channel table and DVFS map (rates and voltages) read from its SRAM. Nothing is
 *              written: no doorbell, no queue drained, no interrupt cleared.
 * troika_pm=2  also PMIC register reads (ID and buck outputs) through ACPM's PMIC channel: a request is a write to the
 *              APM's queue and mailbox, no PMIC register is written.
 * troika_pm=3  also the two CPU clusters' PLL registers, read from the SoC's CMU.
 * troika_pm=4  levels 1 and 2, then Samsung's "fvp" plugin copied into the APM's SRAM and attached (hakios.exynos_acpm.c,
 *              docs/troika/FVP.md) and the three DVFS rates asked. No CMU read, no rate or voltage set.
 * troika_pm=5  the CP's look (stage 1 of docs/troika/MODEM.md): reads PMU and mailbox words only; no writes, no SMC,
 *              no AP2CP_CFG, no CP memory, no ACPM.
 * troika_pm=6  the CP's first page (stage 1b): reads the TOC magic at 0xF0000000 and the MEM table at +0x2A0;
 *              no writes, no SMC, no AP2CP_CFG.
 * troika_pm=7  the modem partition's TOC (stage 2a): after UFS is up, reads 4 KiB of modem_a/b (read only),
 *              parses the TOC and the MEM table; no writes, no CP memory, no SMC, no AP2CP_CFG.
 * troika_pm=8  what the ABL left in the CP's memory: reads one page at TOC, BOOT, MAIN, NV_NORM, NV_PROT and
 *              VSS's offsets, counts nonzero words and logs only the first words; no writes, no SMC.
 * troika_pm=9  the CP's image (stage 2): reads BOOT/MAIN/VSS from modem_b (read only), copies them into the CP's
 *              memory, loads NV_NORM/NV_PROT from the EFS nv_normal.bin/nv_protected.bin (read only), powers the CP's domain and asks the secure
 *              world (SMC 0x82000700, mode 0) to check BOOT+MAIN; the CP is NOT started (no AP2CP_CFG).
 * troika_pm=10 stage 2, then starts the CP: writes 1 to AP2CP_CFG, waits for the CP's PHONE_START (0xC8 in the
 *              mailbox's word 1), initialises the 4 MB IPC map (magic 0xAA/access 1) and replies INIT_END (0xC2).
 * troika_pm=11 stage 2, then starts the CP with magic 0xBDBD in the IPC map (the BOOT's download mode) and sends
 *              one raw-queue frame with command 0xA400 (stage 4), which makes the BOOT jump to MAIN.
 * Nothing without the boot-argument.
 *
 * troika_pm_write=1 (off by default; no code here writes by itself) lets another driver send: a buck voltage of
 * cpucl0/cpucl1/g3d inside both the device tree's regulator range and the domain's DVFS map, or a DVFS rate that is in
 * the domain's map. Everything else that would change a clock or a voltage is refused.
 *
 * Addresses are the ones in this phone's device tree (acpm_ipc, acpm, s2mpu09mfd regulators).
 */
#include <pexpert/pexpert.h>
#include <stdarg.h>
#include <kern/clock.h>
#include <kern/thread.h>
#include <libkern/libkern.h>
#include <mach/mach_types.h>
#include <sys/errno.h>
#include <sys/hakios.physmap.h>
#include <sys/hakios.exynos_acpm.h>

extern vm_offset_t ml_io_map(vm_offset_t phys_addr, vm_size_t size);
extern void loader_log_line(const char *line);
void hakios_troika_pm_start(void);
int hakios_troika_pm_check(uint32_t channel, const uint32_t cmd[4]);
extern void hakios_acpm_troika_fvp(void);
extern int hakios_acpm_fvp_attached(void);
extern int hakios_ufs_read_partition(const char *name, uint64_t offset, uint8_t *dst, uint64_t len, uint64_t *bytes);
extern int hakios_partition_file(const char *partition, const char *mount, const char *path, uint64_t max,
    const uint8_t **data, uint64_t *size);
extern void IOSleep(unsigned int milliseconds);
static int say(const char *format, ...) __printflike(1, 2);
static void cp_link_watch(vm_offset_t mem, vm_offset_t mbox);
static int cp_stage2_load(vm_offset_t *mem_out);
static void cp_start(vm_offset_t mem, uint32_t level);
static int cp_start_up(vm_offset_t mem, uint32_t level, vm_offset_t *mbox_out);
#define FVP_ATTACH      (1u << 25 | 2u << 26)   /* the firmware's "attach plugin 2" */
#define CP_RD(base, off)	(*(volatile uint32_t *)((base) + (off)))

/* ---- stage 2: the CP's image loaded and checked (docs/troika/MODEM.md) ---- */
#define CP_MEM_PA	0xF0000000ULL
#define CP_MEM_BYTES	0x08A00000ULL
#define CP_BASE		0x40000000u
#define CP_PMU_PA	0x11860000ULL
#define CP_SMC		0x82000700u
#define CP_SSS_CLK	0xC2001011u
#define CP_REG_S	0u
#define CP_REG_NS	1u

static const char *
cp_smc_error(uint32_t e)
{
	static const char *const names[] = {
		"no error", "not aligned to 64 KB", "memory too big", "flag out of range",
		"wrong TZASC region number", "wrong boot loader size", "memory out of range",
		"not aligned to 16 bytes", "memory in secure DRAM", "ASP enable failed",
		"ASP disable failed", "CP not working", "CP already working",
		"CP already in dump mode", "not a valid magic", "CP should be disabled",
		"CP memory already enabled", "window already set", "failed to set the window",
		"invalid CP base", "corrupted CP memory information",
	};
	return e < sizeof(names) / sizeof(names[0]) ? names[e] : "not one of the listed errors";
}

static uint64_t
cp_smc(uint64_t fid, uint64_t a1, uint64_t a2, uint64_t a3)
{
	register uint64_t x0 __asm__("x0") = fid;
	register uint64_t x1 __asm__("x1") = a1;
	register uint64_t x2 __asm__("x2") = a2;
	register uint64_t x3 __asm__("x3") = a3;

	__asm__ volatile ("dsb sy\n\tsmc #0" : "+r" (x0), "+r" (x1), "+r" (x2), "+r" (x3) : :
	    "x4", "x5", "x6", "x7", "x8", "x9", "x10", "x11", "x12", "x13", "x14", "x15", "x16", "x17", "memory");
	return x0;
}

static int
cp_sec_read(uint32_t which, uint32_t *value)
{
	uint32_t lo = (uint32_t)cp_smc(CP_SMC, 3, 0, which);
	uint32_t hi;

	if (lo & 0xffff) {
		say("cp: secure read CP_CTRL_%s low: %#x (%s)\n", which == CP_REG_S ? "S" : "NS", lo, cp_smc_error(lo & 0xffff));
		return -1;
	}
	hi = (uint32_t)cp_smc(CP_SMC, 3, 1, which);
	if (hi & 0xffff) {
		say("cp: secure read CP_CTRL_%s high: %#x (%s)\n", which == CP_REG_S ? "S" : "NS", hi, cp_smc_error(hi & 0xffff));
		return -1;
	}
	*value = (hi & 0xffff0000u) | (lo >> 16);
	return 0;
}

static int
cp_sec_write(uint32_t which, uint32_t value)
{
	uint32_t ans = (uint32_t)cp_smc(CP_SMC, 4, value, which);

	if (ans & 0xffff) {
		say("cp: secure write CP_CTRL_%s: %#x (%s)\n", which == CP_REG_S ? "S" : "NS", ans, cp_smc_error(ans & 0xffff));
		return -1;
	}
	return 0;
}

static uint32_t
cp_crc32(const uint8_t *p, uint32_t n)
{
	static const uint32_t nib[16] = {
		0x00000000, 0x1db71064, 0x3b6e20c8, 0x26d930ac, 0x76dc4190, 0x6b6b51f4, 0x4db26158, 0x5005713c,
		0xedb88320, 0xf00f9344, 0xd6d6a3e8, 0xcb61b38c, 0x9b64c2b0, 0x86d3d2d4, 0xa00ae278, 0xbdbdf21c,
	};
	uint32_t c = 0xffffffffu;

	while (n-- != 0) {
		c ^= *p++;
		c = nib[c & 15] ^ (c >> 4);
		c = nib[c & 15] ^ (c >> 4);
	}
	return ~c;
}

static char cp_toc_name[8][13];
static uint32_t cp_toc_off[8], cp_toc_addr[8], cp_toc_size[8], cp_toc_crc[8];
static int cp_toc_n;
static const char *cp_part_name;

static int
cp_find_toc(const char *name)
{
	char want[13] = { 0 };

	for (uint32_t j = 0; j < 12 && name[j] != 0; j++)
		want[j] = name[j];
	for (int i = 0; i < cp_toc_n; i++) {
		int same = 1;

		for (uint32_t j = 0; j < 12; j++)
			if (want[j] != cp_toc_name[i][j]) {
				same = 0;
				break;
			}
		if (same)
			return i;
	}
	return -1;
}

static uint32_t
cp_rd32le(const uint8_t *p)
{
	return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* docs/troika/MODEM.md, stage 2a: read the modem partition's TOC, after UFS init; no writes. */
static void
cp_ufs_thread(__unused void *arg, __unused wait_result_t wr)
{
	static uint8_t head[0x1000];
	uint64_t part = 0, boot = 0;
	int e;

	IOSleep(2500);
	e = hakios_ufs_read_partition("modem", 0, head, sizeof(head), &part);
	if (e != 0) {
		say("cp: stage 2a: modem partition not read (%d); needs ufs_native=4 ufs_native_soc=exynos9610 "
		    "and the device's ref_fnv\n", e);
		return;
	}
	say("cp: stage 2a (TOC of modem_a/b, read only): partition %llu bytes, first 4 KiB read\n", part);
	if (head[0] != 'T' || head[1] != 'O' || head[2] != 'C' || head[3] != 0) {
		say("cp: stage 2a: no TOC magic at 0 (bytes %02x %02x %02x %02x)\n", head[0], head[1], head[2], head[3]);
		return;
	}
	for (uint32_t i = 0; i < 6; i++) {
		const uint8_t *en = head + 0x20 + 32 * i;
		char name[13];
		uint32_t off, addr, size, crc, num;

		if (en[0] == 0)
			break;
		for (uint32_t j = 0; j < 12; j++)
			name[j] = en[j] >= 0x20 && en[j] < 0x7f ? en[j] : '.';
		name[12] = 0;
		off = cp_rd32le(en + 0x0c);
		addr = cp_rd32le(en + 0x10);
		size = cp_rd32le(en + 0x14);
		crc = cp_rd32le(en + 0x18);
		num = cp_rd32le(en + 0x1c);
		say("cp: TOC[%u] %-12s off %#x addr %#x size %#x crc %#x number %u\n", i, name, off, addr, size, crc, num);
		if (name[0] == 'B' && name[1] == 'O' && name[2] == 'O' && name[3] == 'T')
			boot = off;
	}
	if (boot != 0 && boot + 0xa0 + 16 + 12 * 5 <= sizeof(head)) {
		uint32_t tag = cp_rd32le(head + boot + 0xa0);
		uint32_t dram = cp_rd32le(head + boot + 0xa4);
		uint32_t ext = cp_rd32le(head + boot + 0xa8);
		uint32_t count = cp_rd32le(head + boot + 0xac);
		say("cp: MEM at %#llx: tag %#x (MEM is 0x4d454d00), dram %#x, ext %#x, count %u\n",
		    boot + 0xa0, tag, dram, ext, count);
		for (uint32_t i = 0; i < count && i < 5; i++) {
			uint32_t t = cp_rd32le(head + boot + 0xb0 + 12 * i);
			uint32_t a = cp_rd32le(head + boot + 0xb4 + 12 * i);
			uint32_t s = cp_rd32le(head + boot + 0xb8 + 12 * i);

			say("cp: MEM[%u] tag %#x addr %#x size %#x\n", i, t, a, s);
		}
	}
	say("cp: stage 2a done: read only; no writes, no CP memory, no SMC, no AP2CP_CFG\n");
}

static int
cp_read_part(uint64_t off, uint8_t *dst, uint64_t len)
{
	static const char *const names[] = { "modem_b", "modem_a" };

	for (uint32_t i = 0; i < 2; i++) {
		int e = hakios_ufs_read_partition(names[i], off, dst, len, NULL);

		if (e == 0) {
			if (cp_part_name == NULL) {
				cp_part_name = names[i];
				say("cp: stage 2: reading partition %s (read only)\n", names[i]);
			}
			return 0;
		}
		if (i == 1)
			return e;
	}
	return ENOENT;
}

static int
cp_power_first(void)
{
	vm_offset_t pmu;
	uint32_t ns, s, seq;

	pmu = ml_io_map(CP_PMU_PA, 0x10000);
	if (pmu == 0) {
		say("cp: stage 2: PMU not mapped\n");
		return -1;
	}
	seq = CP_RD(pmu, 0x504) & 7;
	if (seq == 5) {
		say("cp: stage 2: CP domain already up (RESET_SEQUENCER_STATUS 5)\n");
		return 0;
	}
	if (seq != 0) {
		say("cp: stage 2: unexpected RESET_SEQUENCER_STATUS %u; not touching\n", seq);
		return -1;
	}
	if (cp_sec_read(CP_REG_NS, &ns) != 0 || cp_sec_read(CP_REG_S, &s) != 0)
		return -1;
	say("cp: stage 2: CP_CTRL before: NS %#x S %#x\n", ns, s);
	if (cp_sec_write(CP_REG_NS, ns | (1u << 18)) != 0)
		return -1;
	if (cp_sec_write(CP_REG_S, s | (1u << 0)) != 0)
		return -1;
	IOSleep(2);
	for (uint32_t i = 0; i < 500 && (CP_RD(pmu, 0x504) & 7) != 5; i++)
		IOSleep(1);
	say("cp: stage 2: RESET_SEQUENCER_STATUS after start %u\n", CP_RD(pmu, 0x504) & 7);
	for (uint32_t i = 0; i < 500 && (CP_RD(pmu, 0x8004) & 1) == 0; i++)
		IOSleep(1);
	say("cp: stage 2: CP shared power status %#x\n", CP_RD(pmu, 0x8004));
	if (cp_sec_read(CP_REG_NS, &ns) != 0)
		return -1;
	if (cp_sec_write(CP_REG_NS, ns & ~((1u << 20) | (1u << 18))) != 0)
		return -1;
	if (cp_sec_read(CP_REG_NS, &ns) == 0 && cp_sec_read(CP_REG_S, &s) == 0)
		say("cp: stage 2: CP_CTRL after: NS %#x S %#x\n", ns, s);
	return (CP_RD(pmu, 0x504) & 7) == 5 ? 0 : -1;
}

static int
cp_copy_entry(const char *what, uint32_t part_off, vm_offset_t mem, uint32_t mem_off, uint32_t size,
    uint32_t cover, uint32_t expected)
{
	uint8_t *dst = (uint8_t *)(mem + mem_off);
	uint32_t done = 0, crc;

	while (done < size) {
		uint32_t n = size - done;

		if (n > 0x100000)
			n = 0x100000;
		if (cp_read_part(part_off + done, dst + done, n) != 0) {
			say("cp: stage 2: %s read failed at +%#x\n", what, done);
			return -1;
		}
		done += n;
	}
	__asm__ volatile ("dsb sy" ::: "memory");
	crc = cp_crc32(dst, cover);
	say("cp: stage 2: %s %u bytes -> CP +%#x; CRC %#x, TOC %#x: %s\n", what, size, mem_off, crc, expected,
	    crc == expected ? "SAME" : "DIFFERENT");
	return crc == expected ? 0 : -1;
}

/* NV_NORM/NV_PROT of the CP: Android's nv_normal.bin / nv_protected.bin from the EFS ext4 partition, read only
 * through hakios_partition_file() (hakios.ext4.c; nothing written). The content goes straight into the CP's RAM
 * and is never logged: only the size and a CRC. If the file cannot be read, leaves the region zeroed as before. */
static int
cp_load_nv(vm_offset_t mem, uint32_t mem_off, uint32_t size, const char *path)
{
	static const char *const parts[] = { "efs", "EFS" };
	const uint8_t *data = NULL;
	uint64_t got = 0;
	int err = 0;

	for (uint32_t i = 0; i < 2 && data == NULL; i++)
		err = hakios_partition_file(parts[i], "/efs", path, size, &data, &got);
	if (data == NULL || got != size) {
		say("cp: stage 2: %s from EFS not read (err %d, %llu bytes); leaving NV zeroed\n", path, err,
		    (unsigned long long)got);
		for (uint32_t k = 0; k < size; k++)
			*(volatile uint8_t *)(mem + mem_off + k) = 0;
		return -1;
	}
	for (uint32_t k = 0; k < size; k++)
		*(volatile uint8_t *)(mem + mem_off + k) = data[k];
	__asm__ volatile ("dsb sy" ::: "memory");
	say("cp: stage 2: %s %llu bytes from EFS -> CP +%#x; CRC %#x (read only, content not logged)\n", path,
	    (unsigned long long)got, mem_off, cp_crc32((uint8_t *)(mem + mem_off), size));
	return 0;
}

/* Hex string for up to 16 bytes: dst needs 33 bytes. */
static void
cp_hex(char *dst, const volatile uint8_t *src, uint32_t n)
{
	static const char h[] = "0123456789abcdef";

	for (uint32_t i = 0; i < n; i++) {
		uint8_t c = src[i];

		dst[2 * i] = h[c >> 4];
		dst[2 * i + 1] = h[c & 15];
	}
	dst[2 * n] = 0;
}

/* Send one RCM request on FMT0 (ch 0xF5) through the AP->CP ring. Layout: EXYNOS link header (12 bytes) +
 * RCM_HEADER (12 bytes: type=0, u16 msg_id@2, u16 total_len@4, u32 token@6, cause@10) + data. The EXYNOS len
 * excludes padding; the ring advances by the padded total. After writing, tell the CP with ISSR0=0x82 (the
 * vendor's mask for INT_MASK_SEND_F on IPC_FMT) and INTGR1 bit 0. */
static void
cp_fmt_request(vm_offset_t mem, vm_offset_t mbox, uint16_t msg_id, uint32_t token, const uint8_t *data,
    uint32_t dlen)
{
	static uint32_t frame_seq, ch_seq;
	volatile uint32_t *map = (volatile uint32_t *)(mem + 0x8000000);
	volatile uint8_t *buf = (volatile uint8_t *)(mem + 0x8000000 + 0x1000);
	uint32_t rlen = 12 + dlen;
	uint32_t flen = 12 + rlen;
	uint32_t wire = (flen + 7) & ~7u;
	uint32_t head = map[2] % 4096;
	uint32_t i;

	if (head + wire > 4096)
		head = 0;
	for (i = 0; i < wire; i++)
		buf[head + i] = 0;
	buf[head + 0] = 0xcd;
	buf[head + 1] = 0xab; /* sync */
	frame_seq++;
	buf[head + 2] = frame_seq & 0xff;
	buf[head + 3] = frame_seq >> 8;
	buf[head + 4] = 0x00;
	buf[head + 5] = 0xc0; /* frag: single frame */
	buf[head + 6] = flen & 0xff;
	buf[head + 7] = flen >> 8;
	buf[head + 8] = 0xf5; /* FMT0 */
	ch_seq++;
	buf[head + 9] = ch_seq;
	/* RCM header at +12: type 0 (request), msg_id, total len, token; bytes 10-11 stay 0 */
	buf[head + 14] = msg_id & 0xff;
	buf[head + 15] = msg_id >> 8;
	buf[head + 16] = rlen & 0xff;
	buf[head + 17] = rlen >> 8;
	buf[head + 18] = token & 0xff;
	buf[head + 19] = (token >> 8) & 0xff;
	buf[head + 20] = (token >> 16) & 0xff;
	buf[head + 21] = (token >> 24) & 0xff;
	for (i = 0; i < dlen; i++)
		buf[head + 24 + i] = data[i];
	__asm__ volatile ("dsb sy" ::: "memory");
	map[2] = (head + wire) % 4096;
	__asm__ volatile ("dsb sy" ::: "memory");
	CP_RD(mbox, 0x80) = 0x82;
	CP_RD(mbox, 0x1c) = 1u << 0;
	__asm__ volatile ("dsb sy" ::: "memory");
	say("cp: link: sent FMT req id %#x token %#x rlen %u exynos_len %u wire %u; tx head %#x\n", msg_id, token,
	    rlen, flen, wire, map[2]);
}

/* After INIT_END: watch FMT RX and RAW RX for 12 s, log each frame's EXYNOS header and the first bytes of its
 * payload (hex), and the mailbox/interrupt words once a second. Advances the rx tails past what was read, as the
 * vendor driver does on receive; no other writes. */
static void
cp_link_watch(vm_offset_t mem, vm_offset_t mbox)
{
	volatile uint32_t *map = (volatile uint32_t *)(mem + 0x8000000);
	volatile uint8_t *fmt_rx = (volatile uint8_t *)(mem + 0x8000000 + 0x2000);
	volatile uint8_t *raw_rx = (volatile uint8_t *)(mem + 0x8000000 + 0x200000);
	const uint32_t fmt_sz = 4096, raw_sz = 0x200000;
	uint32_t nfmt = 0, nraw = 0, bad = 0, sent = 0, t_sent = 0, seen_ntw = 0, stage = 0, t_stage = 0;
	uint32_t sim_absent = 0, t_absent = 0, polls = 0;

	say("cp: link: map h/t: fmt tx %#x/%#x rx %#x/%#x; raw tx %#x/%#x rx %#x/%#x; magic %#x access %#x\n",
	    map[2], map[3], map[4], map[5], map[6], map[7], map[8], map[9], map[0], map[1]);
	uint32_t t = 0;

	for (t = 0; t < 5000 && bad == 0; t++) {
		uint32_t h = map[4], tl = map[5];

		while (h != tl && nfmt < 120 && tl < fmt_sz && h < fmt_sz) {
			uint32_t n = (h + fmt_sz - tl) % fmt_sz;
			volatile uint8_t *p = fmt_rx + tl;
			uint16_t sync = p[0] | p[1] << 8;
			uint16_t len = p[6] | p[7] << 8;
			uint32_t plen, show, step;

			if (sync != 0xabcd || len < 12 || len > n) {
				say("cp: link: FMT RX bad at %u: n %u sync %#x len %u\n", tl, n, sync, len);
				bad = 1;
				break;
			}
			plen = len - 12;
			show = plen > 320 ? 320 : plen;
			say("cp: link: FMT RX #%u at %u: seq %u frag %#x len %u ch %#x ch_seq %#x | rcm t%u id %#x rlen %u tok %#x\n",
			    nfmt, tl, p[2] | p[3] << 8, p[4] | p[5] << 8, len, p[8], p[9], plen >= 1 ? p[12] : 0,
			    plen >= 4 ? (p[14] | p[15] << 8) : 0, plen >= 6 ? (p[16] | p[17] << 8) : 0,
			    plen >= 10 ? (p[18] | p[19] << 8 | p[20] << 16 | (uint32_t)p[21] << 24) : 0);
			IOSleep(10);
			if (plen >= 4 && (p[14] | p[15] << 8) == 0x0401) {
				uint32_t dl = plen >= 12 ? plen - 12 : 0, digits = 0, nzdig = 0, nz = 0;
				const volatile uint8_t *d = p + 24;

				for (uint32_t i = 0; i < dl; i++) {
					uint8_t c = d[i];

					if (c >= '0' && c <= '9') {
						digits++;
						if (c != '0') nzdig++;
					}
					if (c != 0) nz++;
				}
				say("cp: link: IMEI response: cause %u data len %u ascii digits %u nonzero digits %u nonzero bytes %u (value not logged)\n",
				    plen >= 12 ? (p[22] | p[23] << 8) : 0, dl, digits, nzdig, nz);
			} else
			for (uint32_t co = 0; co < show; co += 80) {
				uint32_t cn = (show - co) > 80 ? 80 : (show - co);
				char hex[161];

				cp_hex(hex, p + 12 + co, cn);
				say("cp: link: FMT RX #%u payload[%u..%u]: %s\n", nfmt, co, co + cn - 1, hex);
				IOSleep(10);
			}
			if (plen >= 4 && (p[14] | p[15] << 8) == 0x070e)
				seen_ntw = 1;
			if (plen >= 12 && p[12] == 1 && (p[22] | p[23] << 8) == 0x0b)
				sim_absent = 1;
			IOSleep(20);
			nfmt++;
			step = (len + 7) & ~7u;
			tl = (tl + step) % fmt_sz;
			map[5] = tl;
			__asm__ volatile ("dsb sy" ::: "memory");
			h = map[4];
		}
		h = map[8];
		tl = map[9];
		while (h != tl && nraw < 16 && tl < raw_sz && h < raw_sz) {
			uint32_t n = (h + raw_sz - tl) % raw_sz;
			volatile uint8_t *p = raw_rx + tl;
			uint16_t sync = p[0] | p[1] << 8;
			uint16_t len = p[6] | p[7] << 8;
			uint32_t plen, show, step;
			char hex[321];

			if (sync != 0xabcd || len < 12 || len > n) {
				say("cp: link: RAW RX bad at %u: n %u sync %#x len %u\n", tl, n, sync, len);
				bad = 1;
				break;
			}
			plen = len - 12;
			show = plen > 160 ? 160 : plen;
			cp_hex(hex, p + 12, show);
			say("cp: link: RAW RX #%u at %u: seq %u frag %#x len %u ch %#x ch_seq %#x payload[%u] %s\n",
			    nraw, tl, p[2] | p[3] << 8, p[4] | p[5] << 8, len, p[8], p[9], plen, hex);
			IOSleep(20);
			nraw++;
			step = (len + 7) & ~7u;
			tl = (tl + step) % raw_sz;
			map[9] = tl;
			__asm__ volatile ("dsb sy" ::: "memory");
			h = map[8];
		}
		if (!sent && (nfmt >= 4 || t >= 400)) {
			uint8_t on[6] = { 2, 0, 0, 0, 0, 0 }; /* u32 state=2 (ON), u8 0, u8 0 */

			cp_fmt_request(mem, mbox, 0x0801, 0x4101, 0, 0); /* SIT_GET_RADIO_POWER */
			IOSleep(50);
			cp_fmt_request(mem, mbox, 0x0800, 0x4102, on, sizeof(on)); /* SIT_SET_RADIO_POWER ON */
			sent = 1;
			t_sent = t;
		}
		if (sent && stage == 0 && t >= t_sent + 300) {
			uint8_t one = 1, zero = 0;

			cp_fmt_request(mem, mbox, 0x024c, 0x4104, &one, 1); /* SIT_SET_SIM_CARD_POWER on */
			stage = 1;
			t_stage = t;
		}
		if (stage == 1 && t >= t_stage + 40) {
			uint8_t zero = 0; /* 0 kept the network alive (1 left operator/reg empty) */

			cp_fmt_request(mem, mbox, 0x0249, 0x4105, &zero, 1); /* SIT_SET_UICC_SUBSCRIPTION */
			stage = 2;
			t_stage = t;
		}
		if (stage == 2 && t >= t_stage + 30) {
			cp_fmt_request(mem, mbox, 0x0200, 0x4106, 0, 0); /* SIT_GET_SIM_STATUS */
			stage = 3;
			t_stage = t;
		}
		if (stage == 3 && t >= t_stage + 30) {
			cp_fmt_request(mem, mbox, 0x0212, 0x4107, 0, 0); /* SIT_GET_ATR */
			stage = 4;
			t_stage = t;
		}
		if (stage == 4 && t >= t_stage + 30) {
			cp_fmt_request(mem, mbox, 0x024d, 0x4108, 0, 0); /* SIT_GET_SLOT_STATUS */
			stage = 5;
			t_stage = t;
		}
		if (stage == 5 && t >= t_stage + 30) {
			uint8_t zero = 0;

			cp_fmt_request(mem, mbox, 0x0400, 0x4109, &zero, 1); /* SIT_GET_IMSI */
			IOSleep(20);
			cp_fmt_request(mem, mbox, 0x0401, 0x410a, 0, 0); /* SIT_GET_IMEI (stats only; never logged) */
			stage = 6;
			t_stage = t;
		}
		/* if the CP says SIM_ABSENT, try the logical->physical slot map (0x250: u8 count + physical map)
		 * and ask again after the card had time to power up */
		if (stage >= 4 && sim_absent && t >= t_absent + 200) {
			uint8_t map[3] = { 2, 0, 1 };
			uint8_t one = 1;

			cp_fmt_request(mem, mbox, 0x0250, 0x4110, map, sizeof(map));
			IOSleep(60);
			cp_fmt_request(mem, mbox, 0x024c, 0x4111, &one, 1);
			stage = 7;
			sim_absent = 0;
			t_absent = t;
		}
		if (stage == 7 && t >= t_absent + 120) {
			cp_fmt_request(mem, mbox, 0x0200, 0x4112, 0, 0); /* SIT_GET_SIM_STATUS again */
			stage = 8;
			t_stage = t;
		}
		if (stage == 6 && t >= t_stage + 200) {
			uint8_t nettype[4] = { 4, 0, 0, 0 }; /* RIL preferred type 4 = LTE only (was 9 = LTE/GSM/WCDMA auto) */
			uint8_t ps[1] = { 1 };
			uint8_t dual[16] = { 4, 0, 0, 0, 4, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0 };

			cp_fmt_request(mem, mbox, 0x070a, 0x4113, nettype, sizeof(nettype)); /* SET_PREFERRED_NTW_TYPE */
			IOSleep(30);
			cp_fmt_request(mem, mbox, 0x0704, 0x4114, 0, 0); /* SET_NTW_MODE_AUTO */
			IOSleep(30);
			cp_fmt_request(mem, mbox, 0x0710, 0x4115, ps, sizeof(ps)); /* SET_PS_SERVICE on */
			IOSleep(30);
			cp_fmt_request(mem, mbox, 0x072b, 0x4116, dual, sizeof(dual)); /* SET_DUAL_NTW_AND_PS_TYPE */
			stage = 9;
			t_stage = t;
		}
		if (stage == 9 && t >= t_stage + 400) {
			cp_fmt_request(mem, mbox, 0x0700, 0x4117, 0, 0); /* GET_CS_REG_STATE */
			IOSleep(20);
			cp_fmt_request(mem, mbox, 0x0701, 0x4118, 0, 0); /* GET_PS_REG_STATE */
			IOSleep(20);
			cp_fmt_request(mem, mbox, 0x0702, 0x4119, 0, 0); /* GET_OPERATOR */
			stage = 10;
			t_stage = t;
		}
		if (stage == 10 && t >= t_stage + 300) {
			if (polls < 6) {
				uint32_t tok = 0x4120 + polls * 3;

				cp_fmt_request(mem, mbox, 0x0700, tok, 0, 0);
				IOSleep(20);
				cp_fmt_request(mem, mbox, 0x0701, tok + 1, 0, 0);
				IOSleep(20);
				cp_fmt_request(mem, mbox, 0x0702, tok + 2, 0, 0);
				if (polls == 1) {
					uint8_t rat[4] = { 3, 0, 0, 0 };

					cp_fmt_request(mem, mbox, 0x0706, 0x5000, rat, sizeof(rat)); /* GET_AVAILABLE_NETWORKS with RAT */
					IOSleep(20);
				}
				if (polls == 2) {
					uint8_t m11[10] = { 4, 0, 0, 0, '7', '2', '4', '1', '1', '#' };

					cp_fmt_request(mem, mbox, 0x0705, 0x5001, m11, sizeof(m11)); /* manual home 72411 (RAT/LTE 4) */
					IOSleep(20);
				}
				if (polls == 3) {
					uint8_t m02[10] = { 4, 0, 0, 0, '7', '2', '4', '0', '2', '#' };

					cp_fmt_request(mem, mbox, 0x0705, 0x5002, m02, sizeof(m02)); /* manual visiting 72402 (RAT/LTE 4) */
					IOSleep(20);
				}
				polls++;
				t_stage = t;
			} else {
				stage = 11;
				t_stage = t;
			}
		}
		if (stage == 11 && t >= t_stage + 300) {
			uint8_t attach[238], setup[228];

			memset(attach, 0, sizeof(attach));
			attach[0] = 1;        /* profile/cid */
			attach[1] = 14;       /* constant the attach builder writes */
			memcpy(attach + 4, "internet", 8);
			attach[205] = 0;      /* auth: none */
			attach[206] = 1;      /* protocol IP */
			attach[207] = 1;
			attach[236] = 1;      /* attach's protocol fields */
			attach[237] = 1;
			cp_fmt_request(mem, mbox, 0x0603, 0x5100, attach, sizeof(attach)); /* SIT_SET_INITIAL_ATTACH_APN */
			IOSleep(40);
			memset(setup, 0, sizeof(setup));
			setup[0] = 1;         /* cid */
			setup[1] = 13;        /* radio tech: LTE */
			setup[2] = 0;
			setup[3] = 1;         /* APN type: default */
			memcpy(setup + 4, "internet", 8);
			setup[205] = 0;       /* auth: none */
			setup[206] = 1;       /* protocol IP */
			setup[207] = 1;
			cp_fmt_request(mem, mbox, 0x0600, 0x5101, setup, sizeof(setup)); /* SIT_SETUP_DATA_CALL */
			IOSleep(40);
			cp_fmt_request(mem, mbox, 0x0602, 0x5102, 0, 0); /* SIT_GET_DATA_CALL_LIST */
			stage = 12;
			t_stage = t;
		}
		if ((t % 100) == 0)
			say("cp: link: t=%u.%u s msg %#x state %#x INTSR0 %#x ISSR0-3 %#x %#x %#x %#x fmt %#x/%#x raw %#x/%#x\n",
			    t / 100, (t % 100) / 10, CP_RD(mbox, 0x84), CP_RD(mbox, 0x8c), CP_RD(mbox, 0x14),
			    CP_RD(mbox, 0x80), CP_RD(mbox, 0x84), CP_RD(mbox, 0x88), CP_RD(mbox, 0x8c), map[4],
			    map[5], map[8], map[9]);
		IOSleep(10);
	}
	/* raw bytes of the beginning of each RX buffer, in 32-byte chunks (one line each) */
	for (uint32_t base = 0; base < 0x100; base += 32) {
		char hex[65];

		cp_hex(hex, fmt_rx + base, 32);
		say("cp: link: FMT raw +%#x: %s\n", base, hex);
		IOSleep(30);
	}
	for (uint32_t base = 0; base < 0x60; base += 32) {
		char hex[59];
		uint32_t n = (0x60 - base) > 29 ? 29 : 0x60 - base;

		cp_hex(hex, raw_rx + base, n);
		say("cp: link: RAW raw +%#x: %s\n", base, hex);
		IOSleep(30);
	}
	say("cp: link: watched %u.%u s; saw %u FMT frames, %u RAW frames; CP msg %#x state %#x INTSR0 %#x; final h/t fmt %#x/%#x raw %#x/%#x\n",
	    t / 100, (t % 100) / 10, nfmt, nraw, CP_RD(mbox, 0x84), CP_RD(mbox, 0x8c), CP_RD(mbox, 0x14), map[4], map[5], map[8], map[9]);
}

/* The BOOT's own log: it writes a count at 0x48000c00 and characters from 0x48000c04 (its view; our view is
 * 0xF8000c00/0xF8000c04). Read only: log the count and the printable characters so the next test shows why the
 * BOOT stopped (e.g. "Please check the chip version."). */
static void
cp_boot_log(vm_offset_t mem)
{
	volatile uint32_t *p = (volatile uint32_t *)(mem + 0x8000000 + 0xc00);
	uint32_t n = p[0];
	char buf[65];
	uint32_t i;

	/* the bytes are at p+1 as a byte array, not words: read them directly */
	for (i = 0; i < 64; i++) {
		uint8_t c = ((volatile uint8_t *)(p + 1))[i];

		buf[i] = (c >= 0x20 && c < 0x7f) ? (char)c : '.';
	}
	buf[64] = 0;
	say("cp: stage 3: BOOT log \"%s\"\n", buf);
	say("cp: stage 3: BOOT log count %#x\n", n);
}

/* 16-byte single frame in the AP->CP raw TX ring, then advance its head. The BOOT in download mode (magic
 * 0xBDBD) polls this ring: EXYNOS header (sync 0xABCD, seq, frag 0xC000 single, len 16, ch 241 boot) and a 4-byte
 * payload: command 0xA400 (stage 4) and arg 0. Its stage 4 case calls 0x30c(0x40010000), the jump into MAIN. */
static void
cp_send_boot_frame(vm_offset_t mem)
{
	volatile uint32_t *map = (volatile uint32_t *)(mem + 0x8000000);
	volatile uint8_t *tx = (volatile uint8_t *)(mem + 0x8000000 + 0x3000);
	uint32_t head = map[6];	/* raw_tx_head at map+0x18 */
	uint32_t tail = map[7];	/* raw_tx_tail at map+0x1c */
	uint32_t off = head;

	if (head + 16 > 0x1fd000)
		off = 0;
	tx[off + 0] = 0xcd;
	tx[off + 1] = 0xab;	/* sync */
	tx[off + 2] = 0x01;
	tx[off + 3] = 0x00;	/* frame_seq */
	tx[off + 4] = 0x00;
	tx[off + 5] = 0xc0;	/* frag config: single */
	tx[off + 6] = 0x10;
	tx[off + 7] = 0x00;	/* len: 16 */
	tx[off + 8] = 0xf1;	/* ch 241 (boot) */
	tx[off + 9] = 0x01;	/* ch_seq */
	tx[off + 10] = 0;
	tx[off + 11] = 0;
	tx[off + 12] = 0x00;
	tx[off + 13] = 0xa4;	/* payload cmd 0xA400 */
	tx[off + 14] = 0;
	tx[off + 15] = 0;	/* arg */
	__asm__ volatile ("dsb sy" ::: "memory");
	map[6] = off + 16;
	__asm__ volatile ("dsb sy" ::: "memory");
	say("cp: stage 3: dl: raw TX frame at %#x (head %#x tail %#x -> head %#x): cmd 0xA400\n", off, head, tail,
	    off + 16);
}

static int
cp_start_up(vm_offset_t mem, uint32_t level, vm_offset_t *mbox_out)
{
	vm_offset_t mbox = ml_io_map(0x11920000ULL, 0x1000);
	vm_offset_t cfg = ml_io_map(0x14000000ULL, 0x1000);
	uint32_t magic = level >= 11 ? 0xbdbd : 0;
	uint32_t state, msg, pending;

	if (mbox == 0 || cfg == 0) {
		say("cp: stage 3: mailbox or AP2CP_CFG not mapped\n");
		return -1;
	}
	/* as sh333ap_on does before AP2CP_CFG: clear the mailbox, then the AP's state word:
	 * status 1 (bits 4:1), PDA active (5), sys_rev 0 (13:6), dual SIM 1 (15:14), LCD on (27). */
	for (uint32_t i = 0; i < 64; i++)
		CP_RD(mbox, 0x80 + 4 * i) = 0;
	__asm__ volatile ("dsb sy" ::: "memory");
	CP_RD(mbox, 0x88) = 1u << 1 | 1u << 5 | 1u << 14 | 1u << 27;
	__asm__ volatile ("dsb sy" ::: "memory");
	say("cp: stage 3: mailbox cleared; AP state word %#x\n", CP_RD(mbox, 0x88));
	/* Zero the 4 MB IPC map before starting the CP. The BOOT disassembly checks *(u32 *)0x48000000 (CP view;
	 * 0xF8000000 here) against 0xBDBD: with 0xBDBD it stays in download mode waiting for our raw-queue frames;
	 * with 0 it jumps to MAIN only if *(0x82001004)==0 (on this phone it is not, and the BOOT prints "Unknown"
	 * and stops). Level 11 sets 0xBDBD and sends the stage-4 frame. PHONE_START then makes us set 0xAA/access 1. */
	for (uint32_t k = 0; k < (0x400000 / 4); k++)
		*(volatile uint32_t *)(mem + 0x8000000 + 4 * k) = 0;
	if (magic != 0)
		*(volatile uint32_t *)(mem + 0x8000000) = magic;
	__asm__ volatile ("dsb sy" ::: "memory");
	say("cp: stage 3: IPC map cleared, magic %#x (%s)\n", *(volatile uint32_t *)(mem + 0x8000000),
	    magic == 0xbdbd ? "download mode + stage-4 frame" : "magic 0: boot MAIN only if r4==0");
	say("cp: stage 3: AP2CP_CFG before %#x; writing 1\n", CP_RD(cfg, 0));
	CP_RD(cfg, 0) = 1;
	__asm__ volatile ("dsb sy" ::: "memory");
	say("cp: stage 3: AP2CP_CFG now %#x\n", CP_RD(cfg, 0));
	for (uint32_t i = 0; i < 3000; i++) {
		state = CP_RD(mbox, 0x8c);
		if ((state >> 1 & 0xf) != 0)
			break;
		IOSleep(1);
	}
	say("cp: stage 3: CP state word %#x (status %u, LTE active %u, wake lock %u)\n", state, state >> 1 & 0xf,
	    state >> 5 & 1, state >> 6 & 1);
	if ((state >> 1 & 0xf) == 0) {
		say("cp: stage 3: the CP did not report a state in 3 s; not started\n");
		return -1;
	}
	if (level >= 11) {
		IOSleep(200);
		cp_send_boot_frame(mem);
	}
	for (uint32_t i = 0; i < 15000; i++) {
		msg = CP_RD(mbox, 0x84);
		pending = CP_RD(mbox, 0x14) & 0xffff0000u;
		if ((i == 0 || i % 2000 == 0) && msg != 0)
			say("cp: stage 3: waiting: word1 %#x word3 %#x INTSR0 %#x\n", msg, CP_RD(mbox, 0x8c),
			    CP_RD(mbox, 0x14));
		if ((msg & 0xc0) == 0xc0) {
			uint32_t cmd = msg & 0x3f;

			say("cp: stage 3: CP message %#x (command %#x)\n", msg, cmd);
			if (cmd == 0x07 || cmd == 0x09) {
				say("cp: stage 3: CP says it crashed; stopping\n");
				return -1;
			}
			if (cmd == 0x08) {
				uint32_t *ipc = (uint32_t *)(mem + 0x8000000);
				uint32_t k;

				say("cp: stage 3: PHONE_START (0xC8) received; initialising IPC map and replying INIT_END\n");
				for (k = 0; k < (0x400000 / 4); k++)
					*(volatile uint32_t *)(mem + 0x8000000 + 4 * k) = 0;
				*(volatile uint32_t *)(mem + 0x8000000) = 0xaa;
				*(volatile uint32_t *)(mem + 0x8000004) = 1;
				__asm__ volatile ("dsb sy" ::: "memory");
				say("cp: stage 3: IPC magic %#x access %#x\n", ipc[0], ipc[1]);
				CP_RD(mbox, 0x80) = 0xc2;
				CP_RD(mbox, 0x1c) = 1u << 0;
				__asm__ volatile ("dsb sy" ::: "memory");
				say("cp: stage 3 done: INIT_END (0xC2) sent; CP is up, link map initialised\n");
				*mbox_out = mbox;
				return 0;
			}
		}
		if (pending != 0)
			CP_RD(mbox, 0x0c) = pending;
		IOSleep(1);
	}
	say("cp: stage 3: timeout: word1 %#x word3 %#x INTSR0 %#x ISSR0-3 %#x %#x %#x %#x\n", CP_RD(mbox, 0x84),
	    CP_RD(mbox, 0x8c), CP_RD(mbox, 0x14), CP_RD(mbox, 0x80), CP_RD(mbox, 0x84), CP_RD(mbox, 0x88),
	    CP_RD(mbox, 0x8c));
	cp_boot_log(mem);
	say("cp: stage 3: no PHONE_START (0xC8) in 15 s; CP not on the link\n");
	return -1;
}

/* Probe levels 10/11: bring the CP up and then watch the link (docs/troika/MODEM.md). */
static void
cp_start(vm_offset_t mem, uint32_t level)
{
	vm_offset_t mbox = 0;

	if (cp_start_up(mem, level, &mbox) == 0 && mbox != 0)
		cp_link_watch(mem, mbox);
}

/* The modem driver (drivers/modem/hakios.troika_modem.c) brings the CP up through this: stage 2 (image, NV,
 * secure check) and the stage 3 handshake up to INIT_END, leaving the link and the mailbox mapped. Returns 0 on
 * success with *mem_out and *mbox_out set. The caller sleeps before calling it (the UFS has to be up). */
int
hakios_troika_cp_bringup(vm_offset_t *mem_out, vm_offset_t *mbox_out)
{
	vm_offset_t mem, mbox = 0;

	if (cp_stage2_load(&mem) != 0)
		return -1;
	if (cp_start_up(mem, 11, &mbox) != 0 || mbox == 0)
		return -1;
	*mem_out = mem;
	*mbox_out = mbox;
	return 0;
}

/* docs/troika/MODEM.md, stage 2: load MAIN/VSS, zero NV, power the CP domain and ask the secure world to check. */
static int
cp_stage2_load(vm_offset_t *mem_out)
{
	static uint8_t head[0x1000];
	vm_offset_t mem;
	uint32_t ans;
	int ib, im, iv, inorm, iprot;

	if (cp_read_part(0, head, sizeof(head)) != 0) {
		say("cp: stage 2: modem partition not read; needs ufs_native=4 ufs_native_soc=exynos9610 and ref_fnv\n");
		return -1;
	}
	if (head[0] != 'T' || head[1] != 'O' || head[2] != 'C' || head[3] != 0) {
		say("cp: stage 2: no TOC magic in the partition\n");
		return -1;
	}
	cp_toc_n = 0;
	for (uint32_t i = 0; i < 6 && cp_toc_n < 8; i++) {
		const uint8_t *en = head + 0x20 + 32 * i;
		int k = cp_toc_n;

		if (en[0] == 0)
			break;
		for (uint32_t j = 0; j < 12; j++)
			cp_toc_name[k][j] = en[j];
		cp_toc_name[k][12] = 0;
		cp_toc_off[k] = cp_rd32le(en + 0x0c);
		cp_toc_addr[k] = cp_rd32le(en + 0x10);
		cp_toc_size[k] = cp_rd32le(en + 0x14);
		cp_toc_crc[k] = cp_rd32le(en + 0x18);
		cp_toc_n++;
	}
	for (int i = 0; i < cp_toc_n; i++)
		say("cp: TOC[%d] %-12s off %#x addr %#x size %#x crc %#x\n", i, cp_toc_name[i], cp_toc_off[i],
		    cp_toc_addr[i], cp_toc_size[i], cp_toc_crc[i]);
	ib = cp_find_toc("BOOT");
	im = cp_find_toc("MAIN");
	iv = cp_find_toc("VSS");
	inorm = cp_find_toc("NV_NORM");
	iprot = cp_find_toc("NV_PROT");
	if (ib < 0 || im < 0 || iv < 0) {
		say("cp: stage 2: TOC lacks BOOT/MAIN/VSS\n");
		return -1;
	}
	mem = hakios_physmap_wc(CP_MEM_PA, CP_MEM_BYTES);
	if (mem == 0) {
		say("cp: stage 2: CP memory not mapped\n");
		return -1;
	}
	if (cp_toc_addr[ib] != CP_BASE || cp_toc_addr[im] < CP_BASE || cp_toc_addr[im] + cp_toc_size[im] > CP_BASE + CP_MEM_BYTES ||
	    cp_toc_addr[iv] < CP_BASE || cp_toc_addr[iv] + cp_toc_size[iv] > CP_BASE + CP_MEM_BYTES ||
	    cp_toc_size[ib] <= 284 || cp_toc_size[im] <= 276) {
		say("cp: stage 2: TOC addresses outside CP memory\n");
		return -1;
	}
	say("cp: stage 2: preloaded head at 0xF0000000: TOC %#x at +0, BOOT begins at +0x200; "
	    "will place BOOT at +0, MAIN at +%#x, VSS at +%#x\n", CP_RD(mem, 0), cp_toc_addr[im] - CP_BASE,
	    cp_toc_addr[iv] - CP_BASE);
	if (cp_power_first() != 0) {
		say("cp: stage 2: power init failed; abort before copying\n");
		return -1;
	}
	cp_smc(CP_SSS_CLK, 0, 0, 0);
	ans = (uint32_t)cp_smc(CP_SMC, 2, 0, 0);
	cp_smc(CP_SSS_CLK, 1, 0, 0);
	say("cp: stage 2: SMC open memory (mode 2): %#x (%s)\n", ans, cp_smc_error(ans));
	if (cp_copy_entry("BOOT", cp_toc_off[ib], mem, cp_toc_addr[ib] - CP_BASE, cp_toc_size[ib],
	    cp_toc_size[ib] - 284, cp_toc_crc[ib]) != 0)
		return -1;
	if (cp_copy_entry("MAIN", cp_toc_off[im], mem, cp_toc_addr[im] - CP_BASE, cp_toc_size[im],
	    cp_toc_size[im] - 276, cp_toc_crc[im]) != 0)
		return -1;
	if (cp_copy_entry("VSS", cp_toc_off[iv], mem, cp_toc_addr[iv] - CP_BASE, cp_toc_size[iv],
	    cp_toc_size[iv], cp_toc_crc[iv]) != 0)
		return -1;
	if (inorm >= 0)
		cp_load_nv(mem, cp_toc_addr[inorm] - CP_BASE, cp_toc_size[inorm], "/nv_normal.bin");
	if (iprot >= 0)
		cp_load_nv(mem, cp_toc_addr[iprot] - CP_BASE, cp_toc_size[iprot], "/nv_protected.bin");
	__asm__ volatile ("dsb sy" ::: "memory");
	cp_smc(CP_SSS_CLK, 0, 0, 0);
	ans = (uint32_t)cp_smc(CP_SMC, CP_MEM_PA, cp_toc_size[ib], cp_toc_size[im]);
	cp_smc(CP_SSS_CLK, 1, 0, 0);
	say("cp: stage 2: SECURE CHECK mode 0, memory %#llx, BOOT %u, MAIN %u: %#x (%s)\n", (unsigned long long)CP_MEM_PA,
	    cp_toc_size[ib], cp_toc_size[im], ans, cp_smc_error(ans));
	if (ans != 0) {
		say("cp: stage 2 FAILED: secure world refused; CP not started\n");
		return -1;
	}
	say("cp: stage 2 done: image accepted; CP NOT started (no AP2CP_CFG)\n");
	*mem_out = mem;
	return 0;
}

/* Probe levels 9/10/11: stage 2, then (10/11) start the CP and watch the link. */
static void
cp_stage2_thread(void *arg, __unused wait_result_t wr)
{
	uint32_t level = (uint32_t)(uintptr_t)arg;
	vm_offset_t mem;

	IOSleep(2500);
	if (cp_stage2_load(&mem) == 0 && level >= 10)
		cp_start(mem, level);
}


#define LEVELS_MOST     32
#define BUCK_BASE_UV    300000          /* S2MPU09 buck output: assumed 300 mV + 6.25 mV a step (the A50's); */
#define BUCK_STEP_UV    6250            /* level 2 prints it next to the DVFS map's voltages to check it */

/* the DVFS domains looked at, with their buck's output register and the device tree's regulator-min/max-microvolt */
static const struct domain {
	uint32_t index;
	uint8_t out_reg;
	uint32_t min_uv, max_uv;
	const char *name;
} domains[] = {
	{ 2, 0x1D, 500000, 1300000, "cpucl0 (A53), BUCK3" },
	{ 3, 0x1B, 500000, 1300000, "cpucl1 (A73), BUCK2" },
	{ 4, 0x21, 500000, 1200000, "g3d (Mali), BUCK5" },
};
#define NDOMAINS        (sizeof(domains) / sizeof(domains[0]))

static int say(const char *format, ...) __printflike(1, 2);
static int
say(const char *format, ...)
{
	char line[400];
	va_list list;

	va_start(list, format);
	vsnprintf(line, sizeof(line), format, list);
	va_end(list);
	loader_log_line(line);
	return printf("%s", line);
}

static int quiet(const char *format, ...) __printflike(1, 2);
static int
quiet(__unused const char *format, ...)
{
	return 0;
}

/* 0: the request may be sent; else EPERM. Called by hakios_acpm_request() for every request. */
int
hakios_troika_pm_check(uint32_t channel, const uint32_t cmd[4])
{
	uint32_t allow = 0, khz[LEVELS_MOST], uv[LEVELS_MOST], n;

	if (channel == HAKIOS_ACPM_CH_PMIC && (cmd[1] & 0xff) == 0) {
		return 0;                       /* a register read */
	}
	if (channel == HAKIOS_ACPM_CH_ACPM && cmd[0] == (1u << 22)) {
		return 0;                       /* the firmware's STOP before power-off: no clock, no voltage */
	}
	if (channel == HAKIOS_ACPM_CH_ACPM && cmd[0] == FVP_ATTACH) {
		uint32_t level = 0;

		if (PE_parse_boot_argn("troika_pm", &level, sizeof(level)) && level == 4) {
			return 0;
		}
		goto refused;
	}
	/* a DVFS GET, only with the plugin attached: before that it leaves the APM dead */
	if (channel == HAKIOS_ACPM_CH_DVFS && cmd[2] == 1 && cmd[1] == 0 && cmd[0] >= 2 && cmd[0] <= 4 &&
	    hakios_acpm_fvp_attached()) {
		return 0;
	}
	if (!PE_parse_boot_argn("troika_pm_write", &allow, sizeof(allow)) || allow != 1) {
		goto refused;
	}
	for (uint32_t d = 0; d < NDOMAINS; d++) {
		const struct domain *dom = &domains[d];

		if (channel == HAKIOS_ACPM_CH_PMIC) {
			uint32_t type = cmd[0] >> 8 & 0xf, reg = cmd[0] & 0xff;
			uint32_t want = BUCK_BASE_UV + BUCK_STEP_UV * (cmd[1] >> 8 & 0xff), low = ~0u, high = 0;

			if (type != HAKIOS_ACPM_PMIC_PMIC || reg != dom->out_reg || (cmd[1] & 0xff) != 1) {
				continue;
			}
			n = hakios_acpm_dvfs_table(dom->index, khz, uv, LEVELS_MOST, quiet);
			for (uint32_t l = 0; l < n; l++) {
				low = uv[l] < low ? uv[l] : low;
				high = uv[l] > high ? uv[l] : high;
			}
			if (n != 0 && want >= low && want <= high && want >= dom->min_uv && want <= dom->max_uv) {
				return 0;
			}
		} else if (channel == HAKIOS_ACPM_CH_DVFS && cmd[0] == dom->index && cmd[2] == 0) {
			n = hakios_acpm_dvfs_table(dom->index, khz, uv, LEVELS_MOST, quiet);
			for (uint32_t l = 0; l < n; l++) {
				if (khz[l] == cmd[1]) {
					return 0;
				}
			}
		}
	}
refused:
	say("troika_pm: refused: ACPM channel %u, words %#x %#x %#x\n", channel, cmd[0], cmd[1], cmd[2]);
	return EPERM;
}

static void
pmic_reads(void)
{
	/* register 0 of the top and PMIC blocks: an ID in Samsung's PMICs; the values are only printed */
	for (uint32_t type = HAKIOS_ACPM_PMIC_TOP; type <= HAKIOS_ACPM_PMIC_PMIC; type++) {
		uint8_t v = 0;
		int e = hakios_acpm_pmic_read(type, 0x00, &v);

		say("troika_pm: PMIC block %u register 0x00 = %#x (%d)\n", type, v, e);
	}
	for (uint32_t d = 0; d < NDOMAINS; d++) {
		uint8_t out = 0;
		int e = hakios_acpm_pmic_read(HAKIOS_ACPM_PMIC_PMIC, domains[d].out_reg, &out);

		say("troika_pm: %s: OUT register %#x = %#x (%d), %u uV if 300 mV + 6.25 mV a step\n", domains[d].name,
		    domains[d].out_reg, out, e, BUCK_BASE_UV + BUCK_STEP_UV * (uint32_t)out);
	}
}

/* PLL_CON0 of a cluster's CMU (the Exynos 9610's: M [25:16], P [13:8], S [2:0], mux bit 4; a 26 MHz reference) */
static void
pll_read(const char *name, uint64_t cmu_pa, uint32_t offset)
{
	vm_offset_t cmu;
	uint32_t v, m, p, s;

	say("troika_pm: %s: reading CMU %#llx + %#x\n", name, cmu_pa, offset);
	cmu = ml_io_map(cmu_pa, 0x1000);
	if (cmu == 0) {
		say("troika_pm: %s: CMU not mapped\n", name);
		return;
	}
	v = *(volatile uint32_t *)(cmu + offset);
	m = v >> 16 & 0x3ff;
	p = v >> 8 & 0x3f;
	s = v & 7;
	say("troika_pm: %s: PLL_CON0 %#x (M %u P %u S %u: %u MHz; %s, the cluster on the %s)\n", name, v, m, p, s,
	    p ? (26 * m / p) >> s : 0, (v & (1u << 31)) ? "enabled" : "off", (v & (1u << 4)) ? "PLL" : "oscillator");
}

void
hakios_troika_pm_start(void)
{
	uint32_t level = 0, khz[LEVELS_MOST], uv[LEVELS_MOST];

	if (!PE_parse_boot_argn("troika_pm", &level, sizeof(level)) || level == 0) {
		return;
	}
	if (level == 5) {
		/* docs/troika/MODEM.md, Teste 1: the CP as the bootloader left it, read only. */
		vm_offset_t pmu, mbox;
		uint32_t v, msg, state, ap;

		say("cp: stage 1 (look, read only): PMU 0x11860000, mailbox 0x11920000; nothing written\n");
		pmu = ml_io_map(0x11860000ULL, 0x10000);
		mbox = ml_io_map(0x11920000ULL, 0x1000);
		if (pmu == 0 || mbox == 0) {
			say("cp: a mapping failed (PMU %d, mailbox %d): nothing read\n", pmu != 0, mbox != 0);
			return;
		}
		v = CP_RD(pmu, 0x504);
		say("cp: PMU CP_STAT %#x; RESET_SEQUENCER_STATUS %#x (seq %u; 0 never powered, 5 powered)\n",
		    CP_RD(pmu, 0x38), v, v & 7);
		say("cp: PMU CENTRAL_SEQ_CP cfg %#x status %#x; SHARED_PWR_REQ_CP_STATUS %#x\n",
		    CP_RD(pmu, 0x280), CP_RD(pmu, 0x284), CP_RD(pmu, 0x8004));
		say("cp: PMU power-down 0x1320..0x1338: %#x %#x %#x %#x %#x %#x %#x\n",
		    CP_RD(pmu, 0x1320), CP_RD(pmu, 0x1324), CP_RD(pmu, 0x1328), CP_RD(pmu, 0x132c),
		    CP_RD(pmu, 0x1330), CP_RD(pmu, 0x1334), CP_RD(pmu, 0x1338));
		say("cp: PMU CLEANY_BUS_CP cfg %#x status %#x\n", CP_RD(pmu, 0x3920), CP_RD(pmu, 0x3924));
		v = CP_RD(pmu, 0x600);
		say("cp: PMU wakeup_stat 0x600 %#x (CP_RESET_REQ %u, INT_MBOX_CP2AP %u, CP_ACTIVE %u, "
		    "INT_MBOX_CP2AP_S %u); 0x60c %#x\n", v, v >> 20 & 1, v >> 24 & 1, v >> 25 & 1, v >> 29 & 1,
		    CP_RD(pmu, 0x60c));
		say("cp: mailbox MCUCTLR %#x INTMR0 %#x INTSR0 %#x INTMR1 %#x INTSR1 %#x\n",
		    CP_RD(mbox, 0x0), CP_RD(mbox, 0x10), CP_RD(mbox, 0x14), CP_RD(mbox, 0x24), CP_RD(mbox, 0x28));
		for (uint32_t i = 0; i < 10; i++) {
			say("cp: mailbox ISSR[%u] %#x\n", i, CP_RD(mbox, 0x80 + 4 * i));
		}
		msg = CP_RD(mbox, 0x84);
		ap = CP_RD(mbox, 0x88);
		state = CP_RD(mbox, 0x8c);
		say("cp: AP state word %#x; CP message word %#x; CP state word %#x (status %u, LTE active %u, "
		    "wake lock %u)\n", ap, msg, state, state >> 1 & 0xf, state >> 5 & 1, state >> 6 & 1);
		if ((msg & 0xc0) == 0xc0)
			say("cp: CP message is a command (%#x)\n", msg & 0x3f);
		if ((v >> 25 & 1) || (state >> 1 & 0xf))
			say("cp: ATTENTION: CP_ACTIVE or CP state is set: the CP may be running; do not load or write\n");
		else
			say("cp: stage 1 done: read only; no SMC, no AP2CP_CFG, no CP memory read\n");
		return;
	}
	if (level == 6) {
		/* docs/troika/MODEM.md, Teste 1b: did the ABL leave the image's TOC and MEM table at 0xF0000000? */
		vm_offset_t mem;
		uint32_t magic, tag, dram, ext, count;

		say("cp: stage 1b (look at 0xF0000000, read only): first page\n");
		mem = ml_io_map(0xF0000000ULL, 0x1000);
		if (mem == 0) {
			say("cp: 0xF0000000 not mapped\n");
			return;
		}
		magic = CP_RD(mem, 0x0);
		tag = CP_RD(mem, 0x2a0);
		dram = CP_RD(mem, 0x2a4);
		ext = CP_RD(mem, 0x2a8);
		count = CP_RD(mem, 0x2ac);
		say("cp: 0xF0000000 +0: %#x %#x %#x %#x (TOC magic is 0x00434f54)\n",
		    magic, CP_RD(mem, 0x4), CP_RD(mem, 0x8), CP_RD(mem, 0xc));
		say("cp: 0xF00002A0: tag %#x (MEM is 0x4d454d00), dram %#x, ext %#x, count %#x\n",
		    tag, dram, ext, count);
		if (magic == 0x00434f54 || tag == 0x4d454d00)
			say("cp: the ABL left TOC/MEM at 0xF0000000 (preload present)\n");
		else if ((magic | tag) == 0)
			say("cp: the CP's first page is zero: no TOC/MEM preloaded (or unreadable as zero)\n");
		else
			say("cp: the CP's first page is neither TOC/MEM nor zero\n");
		say("cp: stage 1b done: read only; no SMC, no AP2CP_CFG\n");
		return;
	}
	if (level == 7) {
		thread_t thread;

		say("cp: stage 2a (TOC read via UFS) starts after UFS init; no writes\n");
		if (kernel_thread_start(cp_ufs_thread, NULL, &thread) == KERN_SUCCESS)
			thread_deallocate(thread);
		else
			say("cp: stage 2a: could not start the UFS probe thread\n");
		return;
	}
	if (level == 8) {
		static const struct { uint32_t off; const char *name; } areas[] = {
			{ 0x0, "TOC" }, { 0x200, "BOOT" }, { 0x10000, "MAIN" },
			{ 0x7300000, "NV_NORM" }, { 0x7380000, "NV_PROT" }, { 0x7900000, "VSS" },
		};

		say("cp: stage 1c (CP memory pages, read only): 0xF0000000 + offsets\n");
		for (uint32_t i = 0; i < sizeof(areas) / sizeof(areas[0]); i++) {
			vm_offset_t p = ml_io_map(0xF0000000ULL + areas[i].off, 0x1000);
			uint32_t nz = 0;

			if (p == 0) {
				say("cp: %s at %#llx: not mapped\n", areas[i].name, 0xF0000000ULL + areas[i].off);
				continue;
			}
			for (uint32_t w = 0; w < 1024; w++)
				nz += CP_RD(p, 4 * w) != 0;
			say("cp: %-8s at %#llx: first %#x %#x %#x %#x, nonzero words %u/1024\n", areas[i].name,
			    0xF0000000ULL + areas[i].off, CP_RD(p, 0), CP_RD(p, 4), CP_RD(p, 8), CP_RD(p, 12), nz);
		}
		say("cp: stage 1c done: read only; no writes, no SMC, no AP2CP_CFG\n");
		return;
	}
	if (level == 9 || level == 10 || level == 11) {
		thread_t thread;

		say("cp: stage %s (load, power, secure check%s) starts after UFS init\n",
		    level >= 10 ? "3" : "2", level >= 10 ? ", start the CP" : "; CP not started");
		if (kernel_thread_start(cp_stage2_thread, (void *)(uintptr_t)level, &thread) == KERN_SUCCESS)
			thread_deallocate(thread);
		else
			say("cp: stage %s: could not start the thread\n", level >= 10 ? "3" : "2");
		return;
	}
	say("troika_pm: level %u (%s)\n", level, level == 4 ? "fvp attach; no rate or voltage set" : "reads only");
	if (!hakios_acpm_init(say)) {
		say("troika_pm: no ACPM\n");
		return;
	}
	for (uint32_t d = 0; d < NDOMAINS; d++) {
		uint32_t n = hakios_acpm_dvfs_table(domains[d].index, khz, uv, LEVELS_MOST, say);

		for (uint32_t l = 0; l < n; l++) {
			say("troika_pm: %s: level %u: %u kHz, %u uV\n", domains[d].name, l, khz[l], uv[l]);
		}
	}
	if (level >= 2) {
		pmic_reads();
	}
	if (level == 3) {
		pll_read("cpucl0 (A53)", 0x10900000ULL, 0x140);
		pll_read("cpucl1 (A73)", 0x10800000ULL, 0x120);
	}
	if (level == 4) {
		hakios_acpm_troika_fvp();
	}
	say("troika_pm: done\n");
}
