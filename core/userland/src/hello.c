/*
 * First user-space program for the Darwin-on-redwood bring-up.
 *
 * A static arm64 Mach-O with no libc and no dyld: it talks to the kernel with
 * raw system calls. The kernel's mockfs presents the ramdisk (this very file)
 * as /sbin/launchd, so this runs as process 1.
 */
typedef unsigned long u64;

/* XNU arm64 system call: number in x16, arguments in x0.., "svc #0x80"; carry set on error */
static long
syscall3(long num, long a, long b, long c)
{
	register long x16 __asm__("x16") = num;
	register long x0 __asm__("x0") = a;
	register long x1 __asm__("x1") = b;
	register long x2 __asm__("x2") = c;
	__asm__ volatile ("svc #0x80" : "+r" (x0) : "r" (x16), "r" (x1), "r" (x2) : "memory", "cc");
	return x0;
}

/* the same with six arguments, for sysctlbyname(name, namelen, old, &oldlen, new, newlen) */
static long
syscall6(long num, long a, long b, long c, long d, long e, long f)
{
	register long x16 __asm__("x16") = num;
	register long x0 __asm__("x0") = a;
	register long x1 __asm__("x1") = b;
	register long x2 __asm__("x2") = c;
	register long x3 __asm__("x3") = d;
	register long x4 __asm__("x4") = e;
	register long x5 __asm__("x5") = f;
	__asm__ volatile ("svc #0x80" : "+r" (x0) : "r" (x16), "r" (x1), "r" (x2), "r" (x3), "r" (x4), "r" (x5) : "memory", "cc");
	return x0;
}

#define SYS_exit    1
#define SYS_fork    2
#define SYS_wait4   7
#define SYS_write   4
#define SYS_open    5
#define SYS_getpid  20
#define SYS_getuid  24
#define SYS_select  93
#define SYS_mmap    197
#define SYS_sysctlbyname 274
#define O_RDWR      2

static unsigned
length(const char *s)
{
	unsigned n = 0;
	while (s[n]) {
		n++;
	}
	return n;
}

static void
put(int fd, const char *s)
{
	syscall3(SYS_write, fd, (long)s, length(s));
}

static void
put_number(int fd, long v)
{
	char buf[24];
	int i = sizeof(buf);
	buf[--i] = 0;
	do {
		buf[--i] = (char)('0' + v % 10);
		v /= 10;
	} while (v);
	put(fd, buf + i);
}

/* "name=value" for a string sysctl, or nothing at all if the kernel has no such name (the driver is off) */
static void
show_string(int fd, const char *name)
{
	char value[1100];
	u64 size = sizeof(value);

	if (syscall6(SYS_sysctlbyname, (long)name, length(name), (long)value, (long)&size, 0, 0) == 0) {
		put(fd, name);
		put(fd, "=");
		put(fd, value);
		put(fd, "\n");
	}
}

/* ... for an int sysctl (four bytes) */
static void
show_int(int fd, const char *name)
{
	int value = 0;
	u64 size = sizeof(value);

	if (syscall6(SYS_sysctlbyname, (long)name, length(name), (long)&value, (long)&size, 0, 0) == 0) {
		put(fd, name);
		put(fd, "=");
		if (value < 0) {
			put(fd, "-");
			value = -value;
		}
		put_number(fd, value);
		put(fd, "\n");
	}
}

/* name=N in the kernel's command line (kern.bootargs): N, or 0 */
static long
boot_number(const char *name)
{
	char args[700];
	u64 size = sizeof(args);
	long n = 0;

	if (syscall6(SYS_sysctlbyname, (long)"kern.bootargs", 13, (long)args, (long)&size, 0, 0) != 0) {
		return 0;
	}
	for (char *c = args; *c; c++) {
		unsigned i = 0;
		while (name[i] && c[i] == name[i]) {
			i++;
		}
		if (!name[i] && c[i] == '=' && (c == args || c[-1] == ' ')) {
			for (c += i + 1; *c >= '0' && *c <= '9'; c++) {
				n = n * 10 + (*c - '0');
			}
			return n;
		}
	}
	return 0;
}

/*
 * hello_burn=N: N more processes (64 at most) that only compute, so that the cores heat as under load. They end with
 * the run: process 1's exit panics the kernel.
 */
static void
burn(int fd, long n)
{
	long started = 0;

	for (; started < n && started < 64; started++) {
		register long x16 __asm__("x16") = SYS_fork;
		register long x0 __asm__("x0") = 0;
		register long x1 __asm__("x1") = 0;
		long failed;

		/* fork: x1 is 1 in the child; carry set on error */
		__asm__ volatile ("svc #0x80\n\tcset %2, cs" : "+r" (x0), "+r" (x1), "=r" (failed) : "r" (x16) : "memory", "cc");
		if (failed) {
			break;
		}
		if (x1 == 1) {
			__asm__ volatile (
			    "1:\n"
			    "fmla v0.4s, v1.4s, v2.4s\n"
			    "fmla v3.4s, v4.4s, v5.4s\n"
			    "madd x9, x9, x10, x11\n"
			    "b 1b\n");
		}
	}
	put(fd, "hello_burn: processes computing: ");
	put_number(fd, started);
	put(fd, "\n");
}

static u64
pattern(u64 address)
{
	return address * 0x9E3779B97F4A7C15UL;
}

/*
 * hello_mem=MB: take that much memory in 64 MB pieces, write every 16 KB page of it (a word each 256 bytes, made from its
 * own address), then read it all back. More than the bank XNU boots in holds shows that other banks are in use
 * (ram_banks=1, docs/troika/RAM.md). Stops at the first piece the kernel refuses.
 */
static void
memory_test(int fd, long megabytes)
{
	static u64 piece[128];
	const u64 bytes = 64UL << 20;
	long pieces = 0, wrong = 0;
	u64 size = sizeof(u64), memsize = 0;

	if (syscall6(SYS_sysctlbyname, (long)"hw.memsize", 10, (long)&memsize, (long)&size, 0, 0) == 0) {
		put(fd, "hello_mem: hw.memsize=");
		put_number(fd, (long)(memsize >> 20));
		put(fd, " MB\n");
	}
	while (pieces < 128 && (pieces + 1) * 64 <= megabytes) {
		/* mmap: PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANON; an error comes back as a small errno */
		u64 at = (u64)syscall6(SYS_mmap, 0, bytes, 3, 0x1002, -1, 0);

		if (at < 0x100000000UL) {
			break;
		}
		for (u64 a = at; a < at + bytes; a += 256) {
			*(volatile u64 *)a = pattern(a);
		}
		piece[pieces++] = at;
		if (pieces % 8 == 0) {
			put(fd, "hello_mem: written MB ");
			put_number(fd, pieces * 64);
			put(fd, "\n");
		}
	}
	for (long i = 0; i < pieces; i++) {
		for (u64 a = piece[i]; a < piece[i] + bytes; a += 256) {
			wrong += *(volatile u64 *)a != pattern(a);
		}
	}
	put(fd, "hello_mem: checked MB ");
	put_number(fd, pieces * 64);
	put(fd, ", wrong words ");
	put_number(fd, wrong);
	put(fd, "\n");

	/*
	 * 200 processes that write into the memory they share with this one (a copy of each page written) and exit: their
	 * page tables are taken from free memory, in whichever bank, and given back.
	 */
	long ran = 0;
	for (; ran < 200 && pieces > 0; ran++) {
		register long x16 __asm__("x16") = SYS_fork;
		register long x0 __asm__("x0") = 0;
		register long x1 __asm__("x1") = 0;
		long failed;

		__asm__ volatile ("svc #0x80\n\tcset %2, cs" : "+r" (x0), "+r" (x1), "=r" (failed) : "r" (x16) : "memory", "cc");
		if (failed) {
			break;
		}
		if (x1 == 1) {
			for (long i = 0; i < pieces; i++) {
				*(volatile u64 *)piece[i] = 0;
			}
			syscall3(SYS_exit, 0, 0, 0);
		}
		syscall6(SYS_wait4, x0, 0, 0, 0, 0, 0);
	}
	for (long i = 0; i < pieces; i++) {
		wrong += *(volatile u64 *)piece[i] != pattern(piece[i]);
	}
	put(fd, "hello_mem: processes run and ended: ");
	put_number(fd, ran);
	put(fd, ", wrong words ");
	put_number(fd, wrong);
	put(fd, "\n");
}

void
start(void)
{
	int fd = (int)syscall3(SYS_open, (long)"/dev/console", O_RDWR, 0);

	put(fd, "\nHello from user space on Darwin!\n");
	put(fd, "I am process ");
	put_number(fd, syscall3(SYS_getpid, 0, 0, 0));
	put(fd, ", uid ");
	put_number(fd, syscall3(SYS_getuid, 0, 0, 0));
	put(fd, ", console fd ");
	put_number(fd, fd);
	put(fd, ".\n");

	/*
	 * The kernel's own version: sysctl kern.hakios.version, which the loader gave the kernel on its command line
	 * (hakios_kver, from the payload's kernel.ver). The same string the banner shows under hello hakios-kernel!
	 */
	{
		char version[96];
		u64 size = sizeof(version);
		long failed = syscall6(SYS_sysctlbyname, (long)"kern.hakios.version", 19, (long)version, (long)&size, 0, 0);

		put(fd, "kernel.ver=");
		put(fd, failed ? "(sysctl kern.hakios.version not available)" : version);
		put(fd, "\n");
	}

	/* What the drivers that are on say about the chip, through the same door (a driver that is off has no such name) */
	show_string(fd, "kern.hakios.soc_name");
	show_int(fd, "kern.hakios.soc_id");
	show_int(fd, "kern.hakios.pmic_peripherals");
	show_string(fd, "kern.hakios.thermal_sensors");

	/*
	 * hello_wait=N: stay N seconds, and say once in five how warm the SoC is. Process 1 is not supposed to exit (doing so
	 * panics the kernel, which ends the test run), so this is also how a run is made to last.
	 */
	long megabytes = boot_number("hello_mem");
	if (megabytes > 0) {
		memory_test(fd, megabytes);
	}
	long load = boot_number("hello_burn");
	if (load > 0) {
		burn(fd, load);
	}
	for (long second = 0, wait = boot_number("hello_wait"); second < wait; second++) {
		long tv[2] = { 1, 0 };
		int tick = 1;
		const char *progress = "kern.hakios_wdt_progress";

		/* PID 1 alive, once a second: the progress the hardware watchdog is fed on, if armed */
		syscall6(SYS_sysctlbyname, (long)progress, length(progress), 0, 0, (long)&tick, sizeof(tick));
		syscall6(SYS_select, 0, 0, 0, 0, (long)tv, 0);
		if (second % 5 == 4) {
			show_int(fd, "kern.hakios.thermal_max_mc");
			show_string(fd, "kern.hakios.thermal_hottest");
		}
	}

	/* Process 1 is not supposed to exit; doing so panics the kernel, which ends the test run. */
	syscall3(SYS_exit, 0, 0, 0);
	for (;;) {
	}
}
