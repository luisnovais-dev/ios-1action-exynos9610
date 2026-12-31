/*
 * wdttick: one tick of watchdog progress, written by a launchd job (com.hakios.wdt).
 *
 * The job is periodic (StartInterval) and this program exits at once, so every tick is
 * launchd itself scheduling work again: a daemon that stayed alive would keep ticking
 * after launchd died, and would prove nothing about it. The kernel's feeder
 * (xnu/files/osfmk/arm64/loader_return.c) feeds the cluster 0 watchdog only while the
 * tick sum advances, so launchd dead, on a lit or a dark screen, stops the feeding and
 * the watchdog resets the phone. Without wdt_progress the tick is a harmless counter.
 * docs/troika/WATCHDOG.md, stage 5.
 */
#include <stddef.h>
#include <sys/sysctl.h>

int
main(void)
{
	int one = 1;

	(void)sysctlbyname("kern.hakios_wdt_progress", NULL, NULL, &one, sizeof(one));
	return 0;
}
