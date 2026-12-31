/*
 * cpustress: sustained CPU load in a known pattern, with nobody at the phone.
 *
 * The sustained run in docs/troika/CPU.md used to be 20 minutes of repeated gestures,
 * which nobody can repeat the same way twice. This program is the load instead: one
 * thread per active core, all in the same phase, in 60 s cycles of load and rest, so
 * the governor, temperature and battery lines already in the log (troika_cpu=4,
 * s2mu106=1) read against a pattern that is the same every run.
 *
 *   cpu_stress=1   moderate, like continuous scrolling: 50 s at 60% duty
 *                  (600 ms of work, 400 ms of rest, each second), then 10 s of rest
 *   cpu_stress=2   maximum, to see where the thermal ceiling holds: 55 s at 100%,
 *                  then 5 s of rest
 *   cpu_stress_s=SECONDS        how long the load runs (1200; 10 to 3600)
 *   cpu_stress_delay_s=SECONDS  quiet time before it starts (60; 0 to 600), so the
 *                               home screen settles and the log has a baseline
 *   cpu_stress_stop_c=C         stop at this hottest-sensor temperature (83; 60 to
 *                               84): at once 1 degree over it, or after 5 s at it.
 *                               The kernel's own stop stays at 85 (tmu_stop=85); this
 *                               one ends the load first, cleanly, and says so.
 *
 * The job com.hakios.cpustress runs it at load in every image; without cpu_stress=
 * it says so once and ends, so the default is off. With it, the temperature must be
 * readable (kern.hakios.thermal_max_mc) and under the stop before the load starts:
 * no thermometer, no stress. The work is checked chunk by chunk (a fixed LCG and
 * floating-point chain whose result is known), so a wrong result stops the run and
 * is counted in the log, the way the clock climb checks itself. The process runs at
 * nice 10, so launchd's watchdog tick and the interface are never starved by the
 * load they are meant to survive.
 *
 * By hand, for the bench: cpustress moderate|max [SECONDS] [--delay S] [--stop-c C]
 * [--bench]. --bench is the only way to run without a temperature reading, and it
 * says so in the log; it exists so the pattern can be timed off the phone.
 *
 * Log lines, all "cpustress: ...", read back by tools/cpu-sustained.py with the
 * governor, temperature and battery of the same file.
 */
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>
#ifdef __APPLE__
#include <sys/sysctl.h>
#endif

#define MOST_THREADS    16
#define CYCLE_S         60
#define CHUNK           2000000ULL     /* iterations of work between checksum checks */

static volatile int stop_now;           /* set by the monitor: time, heat or a wrong result */
static volatile int wrong_results;
static uint64_t chunk_want;             /* the checksum one chunk of work must give */
static int profile_max;                 /* 0 moderate, 1 maximum */
static struct timespec started;         /* when the load phase began */

static uint64_t
now_ms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000;
}

static void
sleep_ms(int ms)
{
	struct timespec ts = { ms / 1000, (long)(ms % 1000) * 1000000L };

	while (nanosleep(&ts, &ts) != 0) {
		/* interrupted: sleep what is left */
	}
}

/* one chunk of work: an integer chain and a floating-point chain, both deterministic */
static uint64_t
chunk(void)
{
	uint64_t x = 88172645463325252ULL;
	double f = 1.0;

	for (uint64_t i = 0; i < CHUNK; i++) {
		x = x * 6364136223846793005ULL + 1442695040888963407ULL;
		f = f * 1.0000001 + 0.5;
		if (f > 1e9) {
			f = 1.0;
		}
	}
	return x ^ (uint64_t)(f * 1000.0);
}

/* where in the 60 s cycle a moment is: 1 load, 0 rest, and the duty inside the load */
static int
in_load(uint64_t elapsed_ms)
{
	int at = (int)(elapsed_ms / 1000) % CYCLE_S;

	return at < (profile_max ? 55 : 50);
}

static void *
worker(void *arg)
{
	uint64_t *chunks = arg;

	while (!stop_now) {
		uint64_t elapsed = now_ms() - ((uint64_t)started.tv_sec * 1000 +
		    (uint64_t)started.tv_nsec / 1000000);

		if (!in_load(elapsed)) {
			sleep_ms(50);
			continue;
		}
		if (!profile_max && (int)(elapsed % 1000) >= 600) {
			sleep_ms(20);   /* the moderate profile's 400 ms of rest each second */
			continue;
		}
		if (chunk() != chunk_want) {
			wrong_results++;
			stop_now = 1;
			break;
		}
		(*chunks)++;
	}
	return NULL;
}

/* the hottest sensor, in millidegrees; -1 when this kernel has no reading */
static int
hottest_mc(void)
{
#ifdef __APPLE__
	int mc = -1;
	size_t len = sizeof(mc);

	if (sysctlbyname("kern.hakios.thermal_max_mc", &mc, &len, NULL, 0) != 0 || mc < 0) {
		return -1;
	}
	return mc;
#else
	return -1;
#endif
}

static const char *
temp_text(int mc, char *buf, size_t len)
{
	if (mc < 0) {
		return "not read";
	}
	snprintf(buf, len, "%d C", mc / 1000);
	return buf;
}

/*
 * One thread for every processor the machine has, not only the ones
 * already online: this job spawns early, and on 2026-12-31 hw.activecpu
 * still read 5 of 8 then, so the first smoke run stressed five cores.
 * hw.ncpu read 8 from the start. Threads for processors still coming
 * online wait in the scheduler and join the load as they arrive.
 */
static int
active_cpus(void)
{
#ifdef __APPLE__
	{
		int n = 0;
		size_t len = sizeof(n);

		if (sysctlbyname("hw.ncpu", &n, &len, NULL, 0) == 0 && n > 0) {
			return n > MOST_THREADS ? MOST_THREADS : n;
		}
	}
#endif
	long n = sysconf(_SC_NPROCESSORS_ONLN);

	return n < 1 ? 1 : n > MOST_THREADS ? MOST_THREADS : (int)n;
}

/* a number among the boot-arguments, or the fallback when it is not there */
static int
boot_number(const char *args, const char *found, int fallback)
{
	if (found == NULL || (found > args && found[-1] != ' ')) {
		return fallback;
	}
	return atoi(strchr(found, '=') + 1);
}

int
main(int argc, char **argv)
{
	int profile = 0, seconds = 1200, delay = 60, stop_c = 83, bench = 0, by_hand = 0;
	char args[1024] = "";

	setvbuf(stdout, NULL, _IOLBF, 0);
#ifdef __APPLE__
	{
		size_t size = sizeof(args) - 1;

		(void)sysctlbyname("kern.bootargs", args, &size, NULL, 0);
	}
#endif
	profile = boot_number(args, strstr(args, "cpu_stress="), 0);
	seconds = boot_number(args, strstr(args, "cpu_stress_s="), seconds);
	delay = boot_number(args, strstr(args, "cpu_stress_delay_s="), delay);
	stop_c = boot_number(args, strstr(args, "cpu_stress_stop_c="), stop_c);

	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "moderate") == 0) {
			profile = 1;
			by_hand = 1;
		} else if (strcmp(argv[i], "max") == 0) {
			profile = 2;
			by_hand = 1;
		} else if (strcmp(argv[i], "--bench") == 0) {
			bench = 1;
		} else if (strcmp(argv[i], "--delay") == 0 && i + 1 < argc) {
			delay = atoi(argv[++i]);
		} else if (strcmp(argv[i], "--stop-c") == 0 && i + 1 < argc) {
			stop_c = atoi(argv[++i]);
		} else if (argv[i][0] >= '0' && argv[i][0] <= '9') {
			seconds = atoi(argv[i]);
			by_hand = 1;
		} else {
			printf("cpustress: usage: cpustress moderate|max [SECONDS] [--delay S] "
			    "[--stop-c C] [--bench]\n");
			return 2;
		}
	}
	if (profile == 0) {
		printf("cpustress: off (no cpu_stress= among the boot-arguments)\n");
		return 0;
	}
	if (profile != 1 && profile != 2) {
		printf("cpustress: cpu_stress=%d is not a profile (1 moderate, 2 max); not running\n",
		    profile);
		return 2;
	}
	profile_max = profile == 2;
	if (seconds < 10 || seconds > 3600 || delay < 0 || delay > 600 ||
	    stop_c < 60 || stop_c > 84) {
		printf("cpustress: out of range (cpu_stress_s=%d, cpu_stress_delay_s=%d, "
		    "cpu_stress_stop_c=%d); not running\n", seconds, delay, stop_c);
		return 2;
	}

	int threads = active_cpus();
	int mc = hottest_mc();

	{
		char text[32];

		printf("cpustress: %s profile, %d s of load on %d threads after %d s quiet, "
		    "stopping at %d C; hottest sensor %s\n",
		    profile_max ? "max" : "moderate", seconds, threads, delay, stop_c,
		    temp_text(mc, text, sizeof(text)));
	}
	if (mc < 0 && !bench) {
		printf("cpustress: no temperature reading (kern.hakios.thermal_max_mc): "
		    "not stressing blind\n");
		return 1;
	}
	if (mc >= stop_c * 1000) {
		printf("cpustress: already at %d C, the stop temperature: not starting hot\n",
		    mc / 1000);
		return 1;
	}
	if (bench) {
		printf("cpustress: bench run: no temperature stop is in force\n");
	}
	if (setpriority(PRIO_PROCESS, 0, 10) != 0) {
		printf("cpustress: could not lower its priority; the load may starve the system\n");
	}

	for (int waited = 0; waited < delay; waited++) {
		sleep_ms(1000);
	}
	mc = hottest_mc();
	if (mc >= stop_c * 1000) {
		printf("cpustress: at %d C after the quiet time, the stop temperature: "
		    "not starting hot\n", mc / 1000);
		return 1;
	}

	chunk_want = chunk();
	clock_gettime(CLOCK_MONOTONIC, &started);
	{
		char text[32];

		printf("cpustress: load started, hottest sensor %s\n",
		    temp_text(mc, text, sizeof(text)));
	}

	pthread_t thread[MOST_THREADS];
	uint64_t chunks[MOST_THREADS] = { 0 };
	int made = 0;

	for (int i = 0; i < threads; i++) {
		if (pthread_create(&thread[i], NULL, worker, &chunks[i]) != 0) {
			printf("cpustress: thread %d of %d did not start\n", i + 1, threads);
			break;
		}
		made++;
	}
	if (made == 0) {
		printf("cpustress: no thread started; nothing ran\n");
		return 1;
	}

	const char *reason = "done";
	int hottest = mc, hot_for = 0, was_load = -1;

	for (int t = 0; t < seconds && !stop_now; t++) {
		uint64_t elapsed = now_ms() - ((uint64_t)started.tv_sec * 1000 +
		    (uint64_t)started.tv_nsec / 1000000);
		int load = in_load(elapsed);
		uint64_t total = 0;

		for (int i = 0; i < made; i++) {
			total += chunks[i];
		}
		mc = hottest_mc();
		if (mc > hottest) {
			hottest = mc;
		}
		if (load != was_load || (t % 10 == 0 && t > 0)) {
			char text[32];

			printf("cpustress: t=%d s, %s phase, hottest sensor %s, "
			    "%llu chunks checked\n", t, load ? "load" : "rest",
			    temp_text(mc, text, sizeof(text)),
			    (unsigned long long)total);
			was_load = load;
		}
		if (!bench && mc < 0) {
			reason = "temperature reading lost";
			stop_now = 1;
			break;
		}
		if (mc >= (stop_c + 1) * 1000 || (mc >= stop_c * 1000 && ++hot_for >= 5)) {
			reason = "temperature stop";
			stop_now = 1;
			break;
		}
		if (mc < stop_c * 1000) {
			hot_for = 0;
		}
		sleep_ms(1000);
	}
	if (wrong_results > 0) {
		reason = "wrong result";
	}
	stop_now = 1;
	for (int i = 0; i < made; i++) {
		pthread_join(thread[i], NULL);
	}

	uint64_t total = 0;
	uint64_t elapsed = now_ms() - ((uint64_t)started.tv_sec * 1000 +
	    (uint64_t)started.tv_nsec / 1000000);

	for (int i = 0; i < made; i++) {
		total += chunks[i];
	}
	{
		char text[32];

		printf("cpustress: stopped (%s) after %llu s of load, hottest sensor %s, "
		    "%llu chunks checked, %d wrong results\n", reason,
		    (unsigned long long)(elapsed / 1000),
		    temp_text(hottest, text, sizeof(text)),
		    (unsigned long long)total, wrong_results);
	}
	(void)by_hand;
	return wrong_results > 0 ? 1 : 0;
}
