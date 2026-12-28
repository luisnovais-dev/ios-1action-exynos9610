/*
 * ufs_test: the two volumes the port mounts off the phone's UFS, tried in QEMU on -device ufs (tools/ufs-qemu-test.sh).
 *
 * A static program with no libc, run as process 1 from a tiny APFS root (as hfs_test.c): it mounts the system
 * volume (APFS, read only, /dev/ufs_system_b) and reads a file of it, then the data volume (HFS Plus,
 * /dev/ufs_userdata_data, there only when the run may write): counts its own boots in a file, writes a megabyte,
 * reads it back, unmounts, mounts again. One line a step; the last is "ufs_test: ALL OK", "ufs_test: no data
 * volume" or the step that failed.
 */
typedef unsigned long u64;
typedef unsigned int u32;
typedef unsigned short u16;

static long
sys6(long num, long a, long b, long c, long d, long e, long f)
{
	register long x16 __asm__("x16") = num;
	register long x0 __asm__("x0") = a;
	register long x1 __asm__("x1") = b;
	register long x2 __asm__("x2") = c;
	register long x3 __asm__("x3") = d;
	register long x4 __asm__("x4") = e;
	register long x5 __asm__("x5") = f;
	long carry;
	__asm__ volatile ("svc #0x80\n cset %1, cs" : "+r" (x0), "=r" (carry) : "r" (x16), "r" (x1), "r" (x2), "r" (x3),
	    "r" (x4), "r" (x5) : "memory", "cc");
	return carry ? -x0 : x0;
}
#define sys3(n, a, b, c) sys6(n, (long)(a), (long)(b), (long)(c), 0, 0, 0)

enum { SYS_exit = 1, SYS_read = 3, SYS_write = 4, SYS_open = 5, SYS_close = 6, SYS_unlink = 10, SYS_fsync = 95,
       SYS_rename = 128, SYS_mkdir = 136, SYS_unmount = 159, SYS_mount = 167, SYS_select = 93, SYS_lseek = 199, SYS_statfs64 = 345 };
#define MNT_RDONLY 1
#define O_RDONLY 0
#define O_RDWR   2
#define O_CREAT  0x200
#define O_TRUNC  0x400

static unsigned long
slen(const char *s)
{
	unsigned long n = 0;
	while (s[n]) {
		n++;
	}
	return n;
}

static long console = -1;

static void
say(const char *s)
{
	sys3(SYS_write, console, s, slen(s));
}

static void
num(long v)
{
	char b[24];
	int i = 23;
	int neg = v < 0;
	b[i] = 0;
	if (neg) {
		v = -v;
	}
	do {
		b[--i] = '0' + v % 10;
		v /= 10;
	} while (v);
	if (neg) {
		b[--i] = '-';
	}
	say(b + i);
}

static void
fail(const char *what, long err)
{
	say("ufs_test: FAILED: ");
	say(what);
	say(" (");
	num(err);
	say(")\n");
	sys3(SYS_exit, 1, 0, 0);
}

/* struct hfs_mount_args as user space passes it (bsd/hfs/hfs_mount.h) */
struct hfs_args {
	const char *fspec;
	u32 uid, gid;
	u16 mask, pad;
	u32 encoding;
	int tz[2];
	int flags, journal_tbuffer_size, journal_flags, journal_disable;
};

static char buf[1 << 20], back[1 << 20];

static long
read_all(const char *path, char *into, unsigned long n)
{
	long fd = sys3(SYS_open, path, O_RDONLY, 0), got = 0, r;
	if (fd < 0) {
		return fd;
	}
	while (got < (long)n && (r = sys3(SYS_read, fd, into + got, n - got)) > 0) {
		got += r;
	}
	sys3(SYS_close, fd, 0, 0);
	return got;
}

static long
mount_data(void)
{
	struct hfs_args a = { .fspec = "/dev/ufs_userdata_data" };
	return sys6(SYS_mount, (long)"hfs", (long)"/mnt", 0, (long)&a, 0, 0);
}

static void
done(void)
{
	/* process 1 does not exit: the loader takes the machine back when the run's time is up */
	for (;;) {
		sys6(SYS_select, 0, 0, 0, 0, 0, 0);
	}
}

void
_start(void)
{
	long r, fd;
	char marker[16] = { 0 };

	console = sys3(SYS_open, "/dev/console", O_RDWR, 0);
	say("ufs_test: start\n");

	if ((r = sys6(SYS_mount, (long)"apfs", (long)"/system", MNT_RDONLY, (long)"/dev/ufs_system_b", 0, 0)) < 0) {
		fail("mount apfs /dev/ufs_system_b", r);
	}
	if ((r = read_all("/system/marker", marker, sizeof(marker) - 1)) <= 0) {
		fail("read /system/marker", r);
	}
	say("ufs_test: system volume mounted read only, marker: ");
	say(marker);
	say("\n");

	if ((r = mount_data()) < 0) {
		say("ufs_test: no data volume (");
		num(r);
		say(")\n");
		done();
	}
	char cnt[8] = { 0 };
	long boots = 0;
	if (read_all("/mnt/boots", cnt, 8) == 8) {
		boots = *(long *)cnt;
	}
	boots++;
	*(long *)cnt = boots;
	if ((fd = sys3(SYS_open, "/mnt/boots", O_RDWR | O_CREAT | O_TRUNC, 0644)) < 0 || sys3(SYS_write, fd, cnt, 8) != 8 ||
	    sys3(SYS_fsync, fd, 0, 0) < 0) {
		fail("write /mnt/boots", fd);
	}
	sys3(SYS_close, fd, 0, 0);
	say("ufs_test: data volume's boot number ");
	num(boots);
	say("\n");

	for (u32 i = 0, seed = (u32)boots; i < sizeof(buf); i++) {
		seed = seed * 1103515245 + 12345;
		buf[i] = (char)(seed >> 16);
	}
	if ((fd = sys3(SYS_open, "/mnt/f", O_RDWR | O_CREAT | O_TRUNC, 0644)) < 0 ||
	    (r = sys3(SYS_write, fd, buf, sizeof(buf))) != (long)sizeof(buf) || (r = sys3(SYS_fsync, fd, 0, 0)) < 0) {
		fail("write 1 MB", fd < 0 ? fd : r);
	}
	sys3(SYS_close, fd, 0, 0);
	if ((r = sys3(SYS_unmount, "/mnt", 0, 0)) < 0 || (r = mount_data()) < 0) {
		fail("unmount and mount again", r);
	}
	if ((r = read_all("/mnt/f", back, sizeof(back))) != (long)sizeof(back)) {
		fail("read the megabyte back", r);
	}
	for (unsigned long i = 0; i < sizeof(buf); i++) {
		if (buf[i] != back[i]) {
			fail("the megabyte is not the one written", (long)i);
		}
	}
	if ((r = sys3(SYS_unmount, "/mnt", 0, 0)) < 0) {
		fail("unmount", r);
	}
	say("ufs_test: ALL OK\n");
	done();
}
