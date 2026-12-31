/*
 * Return-to-loader debug channel.
 *
 * On hardware without a serial port there is no way to get the kernel log
 * out. The XNU loader therefore leaves UEFI intact (no ExitBootServices) and
 * publishes the physical address of a return stub in /chosen/loader-return.
 * When the kernel has nothing more to do (panic, halt, timer) it collects its
 * message buffer, the panic buffer and any kprintf output, maps the stub 1:1
 * through TTBR0 and jumps to it with that log. The loader then restores the UEFI environment and writes
 * the log to storage.
 *
 * Only valid while the kernel does not drive hardware that UEFI also uses.
 */
#include <mach/mach_types.h>
#include <machine/atomic.h>
#include <kern/cpu_number.h>
#include <kern/debug.h>
#include <kern/startup.h>
#include <kern/thread_call.h>
#include <kern/clock.h>
#include <arm/cpu_internal.h>
#include <arm/machine_routines.h>
#include <arm64/psci_smp.h>
#include <arm64/proc_reg.h>
#include <pexpert/pexpert.h>
#include <pexpert/arm64/board_config.h>
#include <vm/vm_page.h>
#include <vm/vm_compressor.h>

/*
 * The console log handed back to the loader. A long session writes more than fits, and both
 * ends matter: the start of the boot is kept as it is, and of everything after it the most
 * recent part (a ring); room is left for what is appended on the way out (the kernel message
 * buffer, a panic's text). loader_log_linearize() puts the pieces in order before returning.
 */
#define LOADER_LOG_SIZE (1536 * 1024)
#define LOADER_LOG_HEAD (256 * 1024)
#define LOADER_LOG_RING (1024 * 1024)

#if defined(GENERIC_GIC_V3_IRQ)
extern void gic_v3_irq_quiesce(void);
extern void gic_v3_irq_cpu_shutdown(void);
#endif

void loader_log_putc(char c);
void loader_return(void);
extern void hakios_adreno_quiesce(void);
extern void hakios_adreno_stop(void);
extern void hakios_adreno_minute(void);
extern void hakios_wifi_stop(void);
extern void hakios_wifi_quiesce(void);
extern void hakios_adsp_stop(void);
extern void hakios_adsp_quiesce(void);
extern void hakios_mpss_stop(void);
extern void hakios_mpss_quiesce(void);
extern void hakios_ddr_quiesce(void);
extern void hakios_haptic_quiesce(void);
extern void hakios_torch_quiesce(void);
extern void hakios_camera_quiesce(void);
extern void hakios_mic_quiesce(void);
extern void hakios_max98512_quiesce(void);
extern void hakios_exynos_abox_quiesce(void);
extern void hakios_cs47l93_quiesce(void);
extern void hakios_exynos_camera_quiesce(void);
extern void hakios_s2mpb02_torch_quiesce(void);
extern void hakios_exynos_pcie_quiesce(void);
extern void hakios_ufs_quiesce(void);
extern void hakios_var_save_on_return(void);   /* drivers/storage/hakios.ufs.c: the data volume into the flash */
void loader_checkpoint(uint64_t n);

/* Also referenced from the early exception vector in start.s. */
char     loader_log[LOADER_LOG_SIZE];
uint32_t loader_log_len;
static bool     loader_return_entered;

/* One L1 table and one L2 table are enough to map a single 2 MB block. */
static uint64_t loader_l1[512] __attribute__((aligned(4096)));
static uint64_t loader_l2[512] __attribute__((aligned(4096)));

static uint32_t loader_log_ring_at;      /* where the next character goes in the ring */
static bool     loader_log_wrapped;
static bool     loader_log_linear;       /* the pieces have been put in order: only appending from now on */
static char     loader_log_scratch[LOADER_LOG_RING];

/*
 * Characters come from every processor, and from interrupt handlers on top of whatever was
 * writing one. The lock is of the simplest kind, good from the first line of C code to the
 * last of a panic; whoever cannot have it for a long while (its holder is gone: a panic
 * inside this very function) goes ahead without it.
 */
static uint32_t loader_log_lock;

static void loader_log_put_locked(char c);

void
loader_log_putc(char c)
{
	uint64_t daif;
	bool locked = false;

	if (c == '\r') {
		return;
	}
	daif = __builtin_arm_rsr64("DAIF");
	__builtin_arm_wsr("DAIFSet", DAIFSC_IRQF | DAIFSC_FIQF);
	for (uint32_t tries = 0; !locked && tries < 10000000; tries++) {
		locked = os_atomic_cmpxchg(&loader_log_lock, 0, 1, acquire);
	}
	loader_log_put_locked(c);
	if (locked) {
		os_atomic_store(&loader_log_lock, 0, release);
	}
	__builtin_arm_wsr64("DAIF", daif);
}

/*
 * A whole line at once, under the lock: lines written from several processors at the same time
 * (tools/latency.py's "tl:" lines, a frame's on one and a touch's on another) are not mixed up.
 */
void loader_log_line(const char *line);

void
loader_log_line(const char *line)
{
	uint64_t daif;
	bool locked = false;

	daif = __builtin_arm_rsr64("DAIF");
	__builtin_arm_wsr("DAIFSet", DAIFSC_IRQF | DAIFSC_FIQF);
	for (uint32_t tries = 0; !locked && tries < 10000000; tries++) {
		locked = os_atomic_cmpxchg(&loader_log_lock, 0, 1, acquire);
	}
	for (; *line != 0; line++) {
		if (*line != '\r') {
			loader_log_put_locked(*line);
		}
	}
	if (locked) {
		os_atomic_store(&loader_log_lock, 0, release);
	}
	__builtin_arm_wsr64("DAIF", daif);
}

static void
loader_log_put_locked(char c)
{
	if (loader_log_linear || loader_log_len < LOADER_LOG_HEAD) {
		if (loader_log_len < LOADER_LOG_SIZE) {
			loader_log[loader_log_len++] = c;
		}
	} else {
		loader_log[LOADER_LOG_HEAD + loader_log_ring_at] = c;
		if (++loader_log_ring_at == LOADER_LOG_RING) {
			loader_log_ring_at = 0;
			loader_log_wrapped = true;
		}
		if (!loader_log_wrapped) {
			loader_log_len = LOADER_LOG_HEAD + loader_log_ring_at;
		}
	}
}

/* Oldest first: the head, a note about what was dropped, then the ring from its oldest character. */
static void
loader_log_linearize(void)
{
	static const char note[] = "\n\n[... the log between the first 256 KB and the last 1 MB was dropped ...]\n\n";
	uint32_t older = LOADER_LOG_RING - loader_log_ring_at, n = LOADER_LOG_HEAD;

	if (loader_log_linear) {
		return;
	}
	loader_log_linear = true;
	if (!loader_log_wrapped) {
		return;
	}
	__builtin_memcpy(loader_log_scratch, loader_log + LOADER_LOG_HEAD + loader_log_ring_at, older);
	__builtin_memcpy(loader_log_scratch + older, loader_log + LOADER_LOG_HEAD, loader_log_ring_at);
	/* the note takes the place of the oldest characters of the ring */
	__builtin_memcpy(loader_log + n, note, sizeof(note) - 1);
	n += sizeof(note) - 1;
	__builtin_memcpy(loader_log + n, loader_log_scratch + sizeof(note) - 1, LOADER_LOG_RING - (sizeof(note) - 1));
	loader_log_len = LOADER_LOG_HEAD + LOADER_LOG_RING;
}

/* Patched by the loader: { magic, PA of its return stub, checkpoint to stop at, PA - VA }. See start.s. */
extern uint64_t loader_stub_slot[4];

/*
 * For a loader that watches from another processor core while the kernel runs (it starts the
 * kernel on a core of its choice and stays on the first one): a sign of life, and where the log
 * is, so that the log of a kernel that hangs -- or dies before it has said a word through any
 * other channel -- is not lost with it. The loader finds this by its first word in the kernel
 * it has loaded. The addresses are the kernel's virtual ones, filled in by the linker and so
 * valid from the first instruction; the loader knows the distance to the physical ones.
 */
struct loader_live {
	uint64_t magic;                 /* "XNULIVE!" */
	uint64_t heartbeat;             /* goes up every HV_WDT_PET_SECONDS while the kernel is alive */
	const char *log;                /* loader_log */
	const uint32_t *log_len;        /* how much of it is in use */
	const uint32_t *log_ring_at;    /* where the ring part is being written */
	const bool *log_wrapped;        /* the ring has gone round */
	uint64_t log_head, log_ring;    /* sizes of the two parts */
	const uint64_t *recording;      /* loader_recording: { physical address, length } of a screen recording */
	volatile uint64_t stop;         /* the loader's to write: the host has asked for the run to end */
	uint64_t magic2;                /* "XNULIVE2": what follows is there (a loader may meet an older kernel) */
	const uint64_t *sound;          /* loader_sound: the same for a recording of the sound */
};

/*
 * A screen recording (the display driver makes one with boot-arg rec_secs): where it is, for the
 * loader to hand to the host once the kernel is back. { physical address, bytes, kernel address }.
 */
uint64_t loader_recording[3];
/* ... and of the sound (/dev/hakios-audio makes one with boot-arg rec_sound). */
uint64_t loader_sound[3];

struct loader_live loader_live = {
	.magic = 0x214556494c554e58ULL, .log = loader_log, .log_len = &loader_log_len, .log_ring_at = &loader_log_ring_at,
	.log_wrapped = &loader_log_wrapped, .log_head = LOADER_LOG_HEAD, .log_ring = LOADER_LOG_RING,
	.recording = loader_recording,
	.magic2 = 0x324556494c554e58ULL, .sound = loader_sound,
};

/* Valid from the first instruction of C code: does not depend on gVirtBase/gPhysBase being set up. */
static inline uint64_t
static_kvtophys(const void *va)
{
	return (uint64_t)va + loader_stub_slot[3];
}

/*
 * Jump to the loader's return stub. reason: 0 = orderly end, 2 = checkpoint.
 * Returns only if no loader is listening.
 */
static void
loader_jump(uint64_t reason, uint64_t code)
{
#if ARM_PGSHIFT == 12
	uint64_t stub = loader_stub_slot[1];
	uint64_t tcr, t0sz;
	uint32_t own_core = 0;

	if (stub == 0 || loader_return_entered) {
		return;
	}

	tcr = __builtin_arm_rsr64("TCR_EL1");
	t0sz = tcr & 0x3f;
	/* The TTBR0 walk must start at L1 (1 GB per entry) and reach the stub. */
	if (t0sz < 25 || t0sz > 33 || (stub >> (64 - t0sz)) != 0) {
		return;
	}
	loader_return_entered = true;
#if defined(GENERIC_GIC_V3_IRQ)
	gic_v3_irq_quiesce();
	/*
	 * With a core of its own (bootcpu=) the kernel does not go back into the loader's code on
	 * this processor: the stub leaves the log where the loader's core finds it and has the
	 * firmware switch this one off. It must go as the other cores do (psci_smp_cpu_off()), with
	 * nothing pending: after a panic the "stop" signal and the timer are.
	 */
	if (PE_parse_boot_argn("bootcpu", &own_core, sizeof(own_core))) {
		__builtin_arm_wsr64("CNTV_CTL_EL0", CNTV_CTL_EL0_IMASKED);
		gic_v3_irq_cpu_shutdown();
	}
#endif

	loader_l1[stub >> 30] = static_kvtophys(loader_l2) | ARM_TTE_TYPE_TABLE | ARM_TTE_VALID;
	loader_l2[(stub >> 21) & 0x1ff] = (stub & ~0x1fffffULL) | ARM_TTE_VALID | ARM_TTE_TYPE_BLOCK |
	    ARM_TTE_BLOCK_AF | ARM_TTE_BLOCK_SH(SH_OUTER_MEMORY) | ARM_TTE_BLOCK_AP(AP_RWNA) |
	    ARM_TTE_BLOCK_ATTRINDX(CACHE_ATTRINDX_WRITEBACK);

	/*
	 * The stub turns the MMU off, and on real hardware dirty cache lines do
	 * not survive that: write the log back to RAM first.
	 */
	for (uintptr_t p = (uintptr_t)loader_log & ~63UL; p < (uintptr_t)loader_log + loader_log_len; p += 64) {
		__asm__ volatile ("dc cvac, %0" : : "r" (p));
	}
	/* ... and a screen recording, and the note of where it is */
	for (uintptr_t p = loader_recording[2] & ~63UL; p < loader_recording[2] + loader_recording[1]; p += 64) {
		__asm__ volatile ("dc cvac, %0" : : "r" (p));
	}
	__asm__ volatile ("dc cvac, %0" : : "r" ((uintptr_t)loader_recording));
	__asm__ volatile ("dc cvac, %0" : : "r" ((uintptr_t)loader_recording + 16));
	for (uintptr_t p = loader_sound[2] & ~63UL; p < loader_sound[2] + loader_sound[1]; p += 64) {
		__asm__ volatile ("dc cvac, %0" : : "r" (p));
	}
	__asm__ volatile ("dc cvac, %0" : : "r" ((uintptr_t)loader_sound));
	__asm__ volatile ("dc cvac, %0" : : "r" ((uintptr_t)loader_sound + 16));
	__asm__ volatile ("dsb sy");

	register uint64_t r_ttbr0 __asm__("x0") = static_kvtophys(loader_l1);
	register uint64_t r_log __asm__("x2") = static_kvtophys(loader_log);
	register uint64_t r_len __asm__("x3") = loader_log_len;
	register uint64_t r_tcr __asm__("x4") = tcr;
	register uint64_t r_stub __asm__("x5") = stub;
	register uint64_t r_reason __asm__("x6") = reason;
	register uint64_t r_code __asm__("x7") = code;

	__asm__ volatile (
                "msr DAIFSet, #0xf\n"
                "bic x4, x4, #0x80\n"           /* TCR_EL1.EPD0: allow TTBR0 walks */
                "msr TCR_EL1, x4\n"
                "msr TTBR0_EL1, x0\n"
                "isb\n"
                "tlbi vmalle1\n"
                "dsb sy\n"
                "isb\n"
                "mov x0, x2\n"
                "mov x1, x3\n"
                "mov x2, x6\n"
                "mov x3, x7\n"
                "br x5\n"
                : : "r" (r_ttbr0), "r" (r_log), "r" (r_len), "r" (r_tcr), "r" (r_stub), "r" (r_reason), "r" (r_code));
	__builtin_unreachable();
#else
	(void)reason; (void)code;
#endif /* ARM_PGSHIFT == 12 */
}

extern char *debug_buf_base, *debug_buf_ptr;

/* bsd/sys/msgbuf.h (not includable from osfmk) */
struct msgbuf {
	int   msg_magic;
	int   msg_size;
	int   msg_bufx;         /* write pointer */
	int   msg_bufr;         /* read pointer */
	char *msg_bufc;         /* buffer */
};
extern struct msgbuf *msgbufp;

static void
loader_log_puts(const char *s)
{
	for (; *s; s++) {
		loader_log_putc(*s);
	}
}

/*
 * Everything printf()/IOLog()/os_log wrote ends up in the kernel message
 * buffer (what dmesg shows), whether or not a console displayed it.
 */
static void
loader_log_append_msgbuf(void)
{
	struct msgbuf *mb = msgbufp;

	if (mb == NULL || mb->msg_bufc == NULL || mb->msg_size <= 0 || mb->msg_bufx < 0 || mb->msg_bufx > mb->msg_size) {
		return;
	}
	loader_log_puts("\n--- kernel message buffer ---\n");
	/* oldest data first: [bufx, size) is only meaningful once the buffer has wrapped */
	for (int pass = 0; pass < 2; pass++) {
		int from = pass == 0 ? mb->msg_bufx : 0;
		int to = pass == 0 ? mb->msg_size : mb->msg_bufx;
		for (int i = from; i < to; i++) {
			if (mb->msg_bufc[i] != 0) {
				loader_log_putc(mb->msg_bufc[i]);
			}
		}
	}
}

/* On demand, for the USB console's "msgbuf": what printf()/IOLog() wrote so far, without ending the run. */
void
loader_log_dump_msgbuf(void)
{
	loader_log_append_msgbuf();
}

void
loader_return(void)
{
#if defined(GENERIC_PSCI_SMP)
	/*
	 * With more than one processor: the others switch themselves off first, and the rest of
	 * this is done by the boot processor, the one the loader gave us. This call comes back
	 * on that processor only (on another one it has it call loader_return() in its turn).
	 */
	psci_smp_stop_others();
#endif
	hakios_ufs_quiesce();          /* this kernel's requests to the storage done, UEFI's list as it was, for the log */
	hakios_adreno_quiesce();       /* the GPU block, if it was started, has tables in memory that is about to be reused */
	hakios_wifi_quiesce();         /* the Wi-Fi DSP, if it still runs (a panic), is not left to itself */
	hakios_adsp_quiesce();         /* nor the audio DSP */
	hakios_mpss_quiesce();         /* nor the modem */
	hakios_ddr_quiesce();          /* and the vote for the memory's bandwidth taken away */
	hakios_haptic_quiesce();       /* the vibration motor's chip back into reset, if it was let out */
	hakios_torch_quiesce();        /* the flashlight off, if it was lit */
	hakios_camera_quiesce();       /* the camera powered down, if it was powered up */
	hakios_mic_quiesce();          /* (what the microphones' path did, said again: it happens in the log's middle) */
	hakios_max98512_quiesce();     /* the S9's speaker amplifiers shut down, while UAIF1's clocks still run */
	hakios_exynos_abox_quiesce();  /* then ABOX's RDMA0 and UAIF1: no more reading of memory the loader reuses */
	hakios_cs47l93_quiesce();      /* the S9's audio codec held in reset */
	hakios_s2mpb02_torch_quiesce(); /* the S9's flashlight off */
	hakios_exynos_camera_quiesce(); /* the S9's front camera powered down */
	hakios_exynos_pcie_quiesce();  /* the S9's Wi-Fi chip held in reset, unpowered: no DMA into the loader's memory */
	/*
	 * A panic's text is first collected in the panic buffer and only later
	 * flushed to the console; if the console itself is what failed, that
	 * never happens. Append the buffer so the loader gets it either way.
	 */
	loader_log_linearize();
	if (!loader_return_entered) {
		loader_log_append_msgbuf();
	}
	if (!loader_return_entered && debug_buf_base != NULL && debug_buf_ptr > debug_buf_base &&
	    (size_t)(debug_buf_ptr - debug_buf_base) < 256 * 1024) {
		loader_log_puts("\n--- panic buffer ---\n");
		for (const char *c = debug_buf_base; c < debug_buf_ptr; c++) {
			loader_log_putc(*c);
		}
	}
	loader_jump(0, 0);
}

/* Bring-up aid: stop here if the loader asked for checkpoint n. */
void
loader_checkpoint(uint64_t n)
{
	if (loader_stub_slot[2] == n) {
		loader_jump(2, n);
	}
}

/*
 * boot-arg loader_return_after=<seconds>: hand control back to the loader
 * after that long, whatever the kernel is doing. This is how the log gets out
 * when the kernel does not panic but simply waits (e.g. for a root device).
 */
/*
 * For trying the ways out when there is more than one processor: boot-arg return_cpu=<n> has
 * that processor make the timed return, from an interrupt handler -- any but the boot processor
 * has to hand it over (psci_smp_stop_others()) --, and return_panic=1 makes a panic of it.
 */
static void
loader_return_test(void *as_panic)
{
	if (as_panic != (void *)1) {
		panic("return_panic: the panic that was asked for, on cpu %d", cpu_number());
	}
	loader_return();
}

static void
loader_return_timer(__unused thread_call_param_t p0, __unused thread_call_param_t p1)
{
	static const char banner[] = "\n--- loader_return_after expired ---\n";
	uint32_t cpu = 0, as_panic = 0;

	for (const char *c = banner; *c; c++) {
		loader_log_putc(*c);
	}
	PE_parse_boot_argn("return_panic", &as_panic, sizeof(as_panic));
	if (!as_panic) {
		hakios_var_save_on_return();   /* the data volume kept, while the system is still whole */
		hakios_adreno_stop();          /* a GPU kept for the system is given back while there is a thread to wait in */
		hakios_wifi_stop();            /* and the Wi-Fi DSP, if it runs, shut down */
		hakios_adsp_stop();            /* and the audio DSP */
		hakios_mpss_stop();            /* and the modem */
	}
	if (PE_parse_boot_argn("return_cpu", &cpu, sizeof(cpu)) && cpu <= (uint32_t)ml_get_max_cpu_number() &&
	    cpu_xcall((int)cpu, loader_return_test, (void *)(uintptr_t)(as_panic ? 2 : 1)) == KERN_SUCCESS) {
		for (;;) {
			delay_for_interval(1000, NSEC_PER_MSEC);        /* that processor ends it */
		}
	}
	loader_return_test((void *)(uintptr_t)(as_panic ? 2 : 1));
}

/*
 * Boot-arg wdt_progress=1 (the loader's wdt=progressSECONDS): the Exynos 9610 cluster 0 watchdog at
 * 0x10050000 is armed and this kernel feeds it, but only while real progress advances. Progress is not
 * the heartbeat timer: it is ticks of kern.hakios_wdt_progress plus frames actually presented by the
 * framebuffer driver. The ticks are PID 1 once a second in the hello of stage 4, and in iOS a periodic
 * launchd job (com.hakios.wdt, userland/src/wdttick.c) that exits at once, so each tick is launchd
 * itself scheduling work again; a daemon that stayed alive would prove nothing about launchd. With
 * the screen on, a tick or a frame feeds, so an idle home screen is fed by launchd alone. With the
 * screen off (hakios_panel_is_on(), as iOS last asked), frames stop counting and only the launchd
 * tick feeds: launchd dead on a dark screen is exactly the hang this watch exists to catch, and it
 * expires. A feeder thread call looks every five seconds and rewrites WTCNT only if the counted
 * progress moved since the last feed, so a dead PID 1, a dead launchd or a kernel spinning with
 * interrupts masked all stop the feeding and the watchdog resets the phone; a hung interface with
 * launchd alive is not caught, and is not claimed. At 85 degrees the feeding stops too: the thermal
 * stop hands the phone back cleanly first, and the watchdog is only the backstop if that path itself
 * hangs. System sleep stops every thread that could feed it, so the sleep path calls
 * hakios_wdt_progress_pause() around suspend (patch 1525, psci_smp_sleep_boot_cpu()): pausing the
 * feeding alone would only guarantee the expiry, so the pause is in the hardware -- the reset is
 * masked in the PMU first, then the count is stopped, and on waking the count is reloaded in full,
 * the watchdog re-armed and the reset unmasked last, with the progress snapshot taken again so the
 * full period after waking still has to be earned by new ticks or frames. That is the method of
 * Linux's s3c2410_wdt suspend (save WTCON/WTDAT, mask the reset, restore on resume; GPL-2.0-or-later,
 * read for the method, no code copied; docs/troika/REFERENCIAS.md). It is off unless the boot-arg
 * wdt_sleep_pause=1 asks for it beside wdt_progress=1 and syssleep=1: without it nothing here
 * touches the PMU and the behaviour is exactly what it was, expiry in sleep included, so the two
 * must still not be combined without it. docs/troika/WATCHDOG.md, docs/troika/SONO-NUCLEOS.md
 */
#define WDT_PROGRESS_PA          0x10050000u
#define WDT_PROGRESS_WTCON       0x0
#define WDT_PROGRESS_WTDAT       0x4
#define WDT_PROGRESS_WTCNT       0x8
#define WDT_PROGRESS_WTCLRINT    0xC
#define WDT_PROGRESS_RUN         0x21u
#define WDT_PROGRESS_LOOK_S      5
#define WDT_PROGRESS_STOP_MC     85000
/* the PMU (0x11860000) and cluster 0's bit in it, as the loader arms them (xnuloader/loader.c) */
#define WDT_PROGRESS_PMU_PA      0x11860000u
#define WDT_PROGRESS_PMU_DISABLE 0x408
#define WDT_PROGRESS_PMU_MASK    0x40C
#define WDT_PROGRESS_PMU_BIT     (1u << 23)

extern vm_offset_t ml_io_map(vm_offset_t phys_addr, vm_size_t size);
extern void loader_log_printf(const char *fmt, ...);    /* xnu/patches/1503-early-log-and-panic.patch */
extern int hakios_thermal_max_mc(void) __attribute__((weak));
extern uint64_t hakios_frame_progress(void) __attribute__((weak));
extern _Bool hakios_panel_is_on(void) __attribute__((weak));    /* drivers/gpu/hakios.backlight.cpp */

static _Atomic uint64_t wdt_progress_ticks;
static _Atomic int wdt_progress_paused;
static vm_offset_t wdt_progress_base;
static vm_offset_t wdt_progress_pmu;
static uint32_t wdt_progress_count;
static uint32_t wdt_progress_wtcon;     /* as armed by the loader, to put back after sleep */
static uint64_t wdt_progress_last_ticks;
static uint64_t wdt_progress_last_frames;
static int wdt_progress_screen_on = 1;
static int wdt_progress_active;
static int wdt_progress_sleep_pause;    /* wdt_sleep_pause=1: the pause may touch the hardware */
static int wdt_progress_hw_paused;
static thread_call_t wdt_progress_call;

void
hakios_wdt_progress_tick(void)
{
	os_atomic_add(&wdt_progress_ticks, 1, relaxed);
}

static uint64_t
wdt_progress_frames(void)
{
	return hakios_frame_progress != NULL ? hakios_frame_progress() : 0;
}

static uint32_t
wdt_progress_rd(vm_offset_t base, uint32_t off)
{
	return *(volatile uint32_t *)(base + off);
}

static void
wdt_progress_wr(vm_offset_t base, uint32_t off, uint32_t value)
{
	*(volatile uint32_t *)(base + off) = value;
	__builtin_arm_dsb(0xf);         /* DSB SY: the write lands before the next step is taken */
}

/*
 * Around system sleep (patch 1525): with wdt_sleep_pause=1 the watchdog itself is paused, not
 * just its feeding. Pausing masks the reset in the PMU before stopping the count, so no order of
 * the two writes can reset the phone on the way in; resuming reloads the full count, re-arms and
 * unmasks last, so the period after waking is whole and still has to be earned. Without the
 * boot-arg, or without the feeder active, this does nothing at all. Called on the boot processor
 * with the other processors already down (in) or not yet back (out); the feeder's thread call does
 * not run across sleep, and wdt_progress_paused keeps it from feeding in the moments either side.
 */
void
hakios_wdt_progress_pause(int paused)
{
	if (!wdt_progress_active || !wdt_progress_sleep_pause) {
		return;
	}
	if (paused && !wdt_progress_hw_paused) {
		os_atomic_store(&wdt_progress_paused, 1, relaxed);
		wdt_progress_wr(wdt_progress_pmu, WDT_PROGRESS_PMU_MASK,
		    wdt_progress_rd(wdt_progress_pmu, WDT_PROGRESS_PMU_MASK) | WDT_PROGRESS_PMU_BIT);
		wdt_progress_wr(wdt_progress_base, WDT_PROGRESS_WTCON,
		    wdt_progress_rd(wdt_progress_base, WDT_PROGRESS_WTCON) & ~WDT_PROGRESS_RUN);
		wdt_progress_hw_paused = 1;
		loader_log_printf("wdt_progress: paused for sleep (WTCON %x, MASK_WDT_RESET_REQUEST %x)\n",
		    wdt_progress_rd(wdt_progress_base, WDT_PROGRESS_WTCON),
		    wdt_progress_rd(wdt_progress_pmu, WDT_PROGRESS_PMU_MASK));
	} else if (!paused && wdt_progress_hw_paused) {
		wdt_progress_wr(wdt_progress_base, WDT_PROGRESS_WTCNT, wdt_progress_count);
		wdt_progress_wr(wdt_progress_base, WDT_PROGRESS_WTCLRINT, 1);
		wdt_progress_wr(wdt_progress_base, WDT_PROGRESS_WTCON, wdt_progress_wtcon);
		wdt_progress_wr(wdt_progress_pmu, WDT_PROGRESS_PMU_DISABLE,
		    wdt_progress_rd(wdt_progress_pmu, WDT_PROGRESS_PMU_DISABLE) & ~WDT_PROGRESS_PMU_BIT);
		wdt_progress_wr(wdt_progress_pmu, WDT_PROGRESS_PMU_MASK,
		    wdt_progress_rd(wdt_progress_pmu, WDT_PROGRESS_PMU_MASK) & ~WDT_PROGRESS_PMU_BIT);
		wdt_progress_hw_paused = 0;
		wdt_progress_last_ticks = os_atomic_load(&wdt_progress_ticks, relaxed);
		wdt_progress_last_frames = wdt_progress_frames();
		os_atomic_store(&wdt_progress_paused, 0, relaxed);
		loader_log_printf("wdt_progress: resumed after sleep (WTCON %x, WTCNT %x, "
		    "MASK_WDT_RESET_REQUEST %x)%s\n",
		    wdt_progress_rd(wdt_progress_base, WDT_PROGRESS_WTCON),
		    wdt_progress_rd(wdt_progress_base, WDT_PROGRESS_WTCNT),
		    wdt_progress_rd(wdt_progress_pmu, WDT_PROGRESS_PMU_MASK),
		    (wdt_progress_rd(wdt_progress_base, WDT_PROGRESS_WTCON) & WDT_PROGRESS_RUN) ==
		    WDT_PROGRESS_RUN &&
		    !(wdt_progress_rd(wdt_progress_pmu, WDT_PROGRESS_PMU_MASK) & WDT_PROGRESS_PMU_BIT) ?
		    "" : ": NOT RE-ARMED, the watch is off until the next boot");
	}
}

static void
wdt_progress_look(__unused thread_call_param_t p0, __unused thread_call_param_t p1)
{
	uint64_t deadline, ticks = os_atomic_load(&wdt_progress_ticks, relaxed);
	uint64_t frames = wdt_progress_frames();
	int mc = hakios_thermal_max_mc != NULL ? hakios_thermal_max_mc() : -273000;
	int screen_on = hakios_panel_is_on == NULL || hakios_panel_is_on();
	int advanced = ticks != wdt_progress_last_ticks ||
	    (screen_on && frames != wdt_progress_last_frames);

	if (screen_on != wdt_progress_screen_on) {
		wdt_progress_screen_on = screen_on;
		loader_log_printf("wdt_progress: screen %s, %s\n", screen_on ? "on" : "off",
		    screen_on ? "ticks or frames feed" : "frames paused, only the launchd tick feeds");
	}
	if (!os_atomic_load(&wdt_progress_paused, relaxed) && advanced &&
	    mc < WDT_PROGRESS_STOP_MC) {
		*(volatile uint32_t *)(wdt_progress_base + WDT_PROGRESS_WTCNT) = wdt_progress_count;
		wdt_progress_last_ticks = ticks;
		wdt_progress_last_frames = frames;
	}
	clock_interval_to_deadline(WDT_PROGRESS_LOOK_S, NSEC_PER_SEC, &deadline);
	thread_call_enter_delayed(wdt_progress_call, deadline);
}

static void
wdt_progress_init(void)
{
	uint32_t enabled = 0, sleep_pause = 0, wtcon;

	if (wdt_progress_active || !PE_parse_boot_argn("wdt_progress", &enabled, sizeof(enabled)) ||
	    enabled == 0) {
		return;
	}
	wdt_progress_base = ml_io_map(WDT_PROGRESS_PA, 0x1000);
	wtcon = *(volatile uint32_t *)(wdt_progress_base + WDT_PROGRESS_WTCON);
	wdt_progress_count = *(volatile uint32_t *)(wdt_progress_base + WDT_PROGRESS_WTDAT);
	if ((wtcon & WDT_PROGRESS_RUN) != WDT_PROGRESS_RUN || wdt_progress_count == 0) {
		loader_log_printf("wdt_progress: refused, the watchdog is not armed (WTCON %x, WTDAT %x)\n",
		    wtcon, wdt_progress_count);
		return;
	}
	wdt_progress_wtcon = wtcon;
	if (PE_parse_boot_argn("wdt_sleep_pause", &sleep_pause, sizeof(sleep_pause)) && sleep_pause != 0) {
		/* only where the PMU is as the loader left it armed: this bit clear in both registers */
		wdt_progress_pmu = ml_io_map(WDT_PROGRESS_PMU_PA, 0x1000);
		if (wdt_progress_pmu != 0 &&
		    !(wdt_progress_rd(wdt_progress_pmu, WDT_PROGRESS_PMU_DISABLE) & WDT_PROGRESS_PMU_BIT) &&
		    !(wdt_progress_rd(wdt_progress_pmu, WDT_PROGRESS_PMU_MASK) & WDT_PROGRESS_PMU_BIT)) {
			wdt_progress_sleep_pause = 1;
		} else {
			loader_log_printf("wdt_progress: wdt_sleep_pause refused, the PMU does not show the "
			    "watchdog armed (DISABLE_WDT %x, MASK_WDT_RESET_REQUEST %x); sleep and "
			    "wdt_progress must not be combined\n",
			    wdt_progress_pmu != 0 ?
			    wdt_progress_rd(wdt_progress_pmu, WDT_PROGRESS_PMU_DISABLE) : 0,
			    wdt_progress_pmu != 0 ?
			    wdt_progress_rd(wdt_progress_pmu, WDT_PROGRESS_PMU_MASK) : 0);
		}
	}
	wdt_progress_last_ticks = os_atomic_load(&wdt_progress_ticks, relaxed);
	wdt_progress_last_frames = wdt_progress_frames();
	wdt_progress_active = 1;
	wdt_progress_call = thread_call_allocate(wdt_progress_look, NULL);
	wdt_progress_look(NULL, NULL);
	loader_log_printf("wdt_progress: feeding the cluster 0 watchdog only while progress advances%s\n",
	    wdt_progress_sleep_pause ? "; paused in hardware across sleep (wdt_sleep_pause=1)" : "");
}

__startup_func
static /*
 * Boot-arg hang_after=S, a test of the boot loader's watch over the kernel: S seconds into the run every core masks its
 * interrupts and spins, so the heartbeat stops. Only with bootcpu=N (N not the loader's core) is there anyone watching,
 * or with the hardware watchdog armed and fed on progress (wdt_progress, stage 4: bootcpu=0, all 8 cores):
 * without either, only the power key ends the run, so the test is refused. docs/troika/SMP.md
 */
static void
loader_hang_core(__unused void *arg)
{
	(void)ml_set_interrupts_enabled(FALSE);
	for (;;) {
		__builtin_arm_wfe();
	}
}

static void
loader_hang_timer(__unused thread_call_param_t p0, __unused thread_call_param_t p1)
{
	loader_log_printf("hang_after: every core now masks its interrupts and spins (a test of the loader's watch)\n");
	(void)ml_set_interrupts_enabled(FALSE);
	static int all;    /* (the call asserts on a NULL argument) */
	(void)cpu_broadcast_xcall(NULL, FALSE, loader_hang_core, &all);
	loader_hang_core(NULL);
}

static void
loader_hang_test_init(void)
{
	uint32_t seconds = 0, own_core = 0;

	if (!PE_parse_boot_argn("hang_after", &seconds, sizeof(seconds)) || seconds == 0) {
		return;
	}
	if ((!PE_parse_boot_argn("bootcpu", &own_core, sizeof(own_core)) || own_core == 0) &&
	    !wdt_progress_active) {
		loader_log_printf("hang_after: refused, nobody is watching (bootcpu=N or wdt_progress needed)\n");
		return;
	}
	thread_call_t call = thread_call_allocate(loader_hang_timer, NULL);
	uint64_t deadline;
	clock_interval_to_deadline(seconds, NSEC_PER_SEC, &deadline);
	thread_call_enter_delayed(call, deadline);
}

void
loader_return_timer_init(void)
{
	wdt_progress_init();    /* before the hang test, whose bootcpu=0 exception needs the feeder active */
	loader_hang_test_init();

	uint32_t seconds = 0;
	uint64_t deadline;

	if (!PE_parse_boot_argn("loader_return_after", &seconds, sizeof(seconds)) || seconds == 0) {
		return;
	}
	thread_call_t call = thread_call_allocate(loader_return_timer, NULL);
	clock_interval_to_deadline(seconds, NSEC_PER_SEC, &deadline);
	thread_call_enter_delayed(call, deadline);
}
STARTUP(EARLY_BOOT, STARTUP_RANK_LAST, loader_return_timer_init);

/*
 * A loader that watches from another core also listens to the host, and passes on a request to
 * end the run ("xl stop") by setting loader_live.stop. Look once a second.
 */
static thread_call_t loader_stop_call;

static void
loader_stop_poll(__unused thread_call_param_t p0, __unused thread_call_param_t p1)
{
	uint64_t deadline;

	if (loader_live.stop) {
		static const char banner[] = "\n--- the host asked for the end of the run: back to the loader ---\n";
		for (const char *c = banner; *c; c++) {
			loader_log_putc(*c);
		}
		hakios_var_save_on_return();
		hakios_adreno_stop();
		hakios_wifi_stop();
		hakios_adsp_stop();
		loader_return();
	}
	clock_interval_to_deadline(1, NSEC_PER_SEC, &deadline);
	thread_call_enter_delayed(loader_stop_call, deadline);
}

__startup_func
static void
loader_stop_poll_init(void)
{
	loader_stop_call = thread_call_allocate(loader_stop_poll, NULL);
	loader_stop_poll(NULL, NULL);
}
STARTUP(EARLY_BOOT, STARTUP_RANK_LAST, loader_stop_poll_init);

/*
 * boot-arg hv_wdt_pet=1: the loader has armed the Qualcomm hypervisor's
 * virtual watchdog (it resets the phone when a kernel hangs, so that test
 * runs need nobody at the device). Its timeout is at most 65 seconds; feed
 * it from a timer so that a healthy kernel can run for as long as it likes.
 */
#define VIRT_WDT_PET            0x86000007u
#define HV_WDT_PET_SECONDS      10

static thread_call_t hv_wdt_call;
static uint32_t hv_wdt_enabled;

#define MEMORY_REPORT_BEATS     6               /* a line about memory every so many heartbeats */

extern unsigned int memorystatus_available_pages, memorystatus_available_pages_critical,
    memorystatus_available_pages_critical_base;
extern uint32_t c_segment_pages_compressed;
extern _Atomic uint64_t ramfs_pages_in_use;
extern void MiniIOSurfaceUsage(uint32_t *count, uint64_t *bytes);

/*
 * Where the memory is, in megabytes: for reading a session's log afterwards. "available" is what
 * the kernel's own count says (free and file-backed): below the first threshold it kills idle
 * daemons, and once none is left and it is below the second, whatever is next in line -- the
 * window server included.
 */
void hakios_memory_line(char *buf, size_t len);

/* The line itself (also kern.hakios_memory, for a job list to keep: bsd/miscfs/apfs/apfs_vfsops.c) */
void
hakios_memory_line(char *buf, size_t len)
{
#define MB(pages)       ((unsigned int)(((uint64_t)(pages) * PAGE_SIZE) >> 20))
	uint32_t surfaces = 0;
	uint64_t surface_bytes = 0;

	MiniIOSurfaceUsage(&surfaces, &surface_bytes);
	snprintf(buf, len, "memory: free %u, files %u, programs %u, wired %u (%u surfaces %u, ramfs %u), compressor %u "
	    "(holding %u) MB; available %u, kills below %u (the idle) and %u (anybody)\n",
	    MB(vm_page_free_count), MB(vm_page_pageable_external_count), MB(vm_page_pageable_internal_count),
	    MB(vm_page_wire_count), surfaces, (unsigned int)(surface_bytes >> 20),
	    MB(os_atomic_load(&ramfs_pages_in_use, relaxed)),
	    MB(VM_PAGE_COMPRESSOR_COUNT), MB(c_segment_pages_compressed),
	    MB(memorystatus_available_pages),
	    MB(memorystatus_available_pages_critical), MB(memorystatus_available_pages_critical_base));
#undef MB
}

static void
memory_report(void)
{
	char line[256];

	hakios_memory_line(line, sizeof(line));
	printf("%s", line);
	hakios_adreno_minute();                /* (and how warm the GPU is, if it is in use) */
}

/* Every HV_WDT_PET_SECONDS: feed the watchdog if there is one, and show any watching loader a sign of life. */
static void
hv_wdt_pet(__unused thread_call_param_t p0, __unused thread_call_param_t p1)
{
	uint64_t deadline;

	if (hv_wdt_enabled) {
		register uint64_t x0 __asm__("x0") = VIRT_WDT_PET;
		register uint64_t x1 __asm__("x1") = 0;
		register uint64_t x2 __asm__("x2") = 0;
		register uint64_t x3 __asm__("x3") = 0;

		__asm__ volatile ("smc #0" : "+r" (x0), "+r" (x1), "+r" (x2), "+r" (x3) : :
		    "x4", "x5", "x6", "x7", "x8", "x9", "x10", "x11", "x12", "x13", "x14", "x15", "x16", "x17");
	}
	if (++loader_live.heartbeat % MEMORY_REPORT_BEATS == 0) {
		memory_report();
	}

	clock_interval_to_deadline(HV_WDT_PET_SECONDS, NSEC_PER_SEC, &deadline);
	thread_call_enter_delayed(hv_wdt_call, deadline);
}

__startup_func
static void
hv_wdt_pet_init(void)
{
	PE_parse_boot_argn("hv_wdt_pet", &hv_wdt_enabled, sizeof(hv_wdt_enabled));
	hv_wdt_call = thread_call_allocate(hv_wdt_pet, NULL);
	hv_wdt_pet(NULL, NULL);
}
STARTUP(EARLY_BOOT, STARTUP_RANK_LAST, hv_wdt_pet_init);
