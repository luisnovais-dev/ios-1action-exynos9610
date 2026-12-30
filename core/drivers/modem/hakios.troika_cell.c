/*
 * The troika modem's data path as pdp_ip0: a real point-to-point IPv4 interface of Darwin's network
 * stack (MTU 1400, queue of 64 packets, a byte budget for the boot), made by hakios.cell_pdp.c.
 *
 * The modem's bare IPv4 packets arrive on the RAW PDP channels 1..10 of hakios.troika_modem.c (an
 * EXYNOS link frame whose payload is the IP packet): the RAW RX pump calls
 * hakios_troika_cell_receive(), which gives them to the interface (hakios_cell_pdp_input). What the
 * stack sends through pdp_ip0 waits in the pdp's queue and goes to the modem, on the modem's own
 * thread, through hakios_troika_cell_drain(): it calls hakios_cell_pdp_drain(), whose send() is
 * hakios_troika_data_transmit() in hakios.troika_modem.c (EXYNOS header on the raw_tx ring).
 *
 * The session comes from hakios_troika_cell_session(): up puts the context's address on pdp_ip0
 * (SIOCAIFADDR, /32) and a default route through it if there is none; down (or a new address) takes
 * the address and the route off and drops what was waiting. Both call hakios_cell_pdp_attach() /
 * hakios_cell_pdp_detach(). IPv6 is not carried (the session is IPv4).
 *
 * The address, mask, gateway, dns1, dns2 are host order (the same order the log prints them in). As
 * the session is point to point, only the address goes on pdp_ip0: the mask is /32 and the peer is
 * the address itself, as the modem gives it; the modem's mask and gateway are only logged.
 *
 * hakios.cell_pdp.c/.h are the Scion project's (MIT-0), ported here; the old provisional en1 with
 * ARP/DHCP is gone.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <libkern/libkern.h>
#include <pexpert/pexpert.h>
#include <sys/systm.h>
#include "hakios.cell_pdp.h"

/* hakios.troika_modem.c: send one bare IPv4 packet over the RAW PDP channel (its thread, no lock held). */
extern bool hakios_troika_data_transmit(const uint8_t *packet, size_t length);

#define CELL_PDP_BUDGET_KB      2048u   /* bytes through pdp_ip0 both ways for the boot; past it, pdp drops (2 MB, as the S9's default) */

/* The one context of this modem: cid 1, the one SETUP_DATA_CALL (0x0600) asks for. */
static struct cell_pdp cell_pdp = {
	.who = "troika-cell",
	.budget_arg = "built-in 2 MB budget",
	.context = 1,
	.budget_kb = CELL_PDP_BUDGET_KB,
	.send = hakios_troika_data_transmit,
};

static bool cell_ready;                 /* the boot argument was read */
static bool cell_trace;                 /* troika_cell_trace=1: a line per packet from the modem */
static uint32_t cell_address;           /* the address pdp_ip0 was given, host order; 0: none */
static uint32_t cell_mtu;               /* what the modem said, for the log */

void hakios_troika_cell_attach(void);
void hakios_troika_cell_receive(const uint8_t *packet, size_t length);
void hakios_troika_cell_drain(void);
void hakios_troika_cell_session(bool up, uint32_t address, uint32_t mask, uint32_t gateway, uint32_t dns1, uint32_t dns2,
    uint32_t mtu);

/* Read the boot argument once. Kept as the entry the modem driver named before pdp_ip0: the interface itself is made
 * by hakios_troika_cell_session() when the session comes up. */
void
hakios_troika_cell_attach(void)
{
	uint32_t t = 0;

	if (cell_ready) {
		return;
	}
	cell_ready = true;
	if (PE_parse_boot_argn("troika_cell_trace", &t, sizeof(t))) {
		cell_trace = t != 0;
	}
}

/* The RAW RX pump of hakios.troika_modem.c (channels 1..10): one bare IPv4 packet to the stack. */
void
hakios_troika_cell_receive(const uint8_t *packet, size_t length)
{
	if (!cell_ready) {
		hakios_troika_cell_attach();
	}
	if (packet == NULL || length < 20 || length > PDP_PACKET_MAX || (packet[0] >> 4) != 4) {
		cell_pdp.dropped_in++;          /* IPv6 and the rest are not carried */
		return;
	}
	if (cell_trace) {
		printf("troika-cell: %zu bytes from the modem (IPv4, protocol %u)\n", length, packet[9]);
	}
	hakios_cell_pdp_input(&cell_pdp, packet, (uint32_t)length);
}

/* hakios.troika_modem.c's thread: what the stack queued for pdp_ip0, to hakios_troika_data_transmit(). */
void
hakios_troika_cell_drain(void)
{
	hakios_cell_pdp_drain(&cell_pdp);
}

void
hakios_troika_cell_session(bool up, uint32_t address, uint32_t mask, uint32_t gateway, uint32_t dns1, uint32_t dns2, uint32_t mtu)
{
	uint8_t ip[4];
	bool ok = false;

	if (!cell_ready) {
		hakios_troika_cell_attach();
	}
	cell_mtu = mtu;
	if (up && address == 0) {
		up = false;                     /* an activation without an address is no session */
	}
	if (!up) {
		/* the context is gone, or its data is off: address and route off pdp_ip0, and what waited is dropped */
		hakios_cell_pdp_detach(&cell_pdp);
		cell_address = 0;
	} else {
		if (cell_address != 0 && cell_address != address) {
			/* another address: the old one (and its route) comes off first */
			hakios_cell_pdp_detach(&cell_pdp);
			cell_address = 0;
		}
		ip[0] = (uint8_t)(address >> 24);
		ip[1] = (uint8_t)(address >> 16);
		ip[2] = (uint8_t)(address >> 8);
		ip[3] = (uint8_t)address;
		ok = hakios_cell_pdp_attach(&cell_pdp, ip, true);
		cell_address = ok ? address : 0;
	}
	printf("troika-cell: the data session is %s: %u.%u.%u.%u (the modem's mask %u.%u.%u.%u and gateway %u.%u.%u.%u; pdp_ip0 is "
	    "point-to-point /32, peer and address %u.%u.%u.%u), DNS %u.%u.%u.%u %u.%u.%u.%u, MTU %u (pdp_ip0's MTU %u)%s\n",
	    up ? "UP" : "down", address >> 24, (address >> 16) & 0xff, (address >> 8) & 0xff, address & 0xff,
	    mask >> 24, (mask >> 16) & 0xff, (mask >> 8) & 0xff, mask & 0xff,
	    gateway >> 24, (gateway >> 16) & 0xff, (gateway >> 8) & 0xff, gateway & 0xff,
	    address >> 24, (address >> 16) & 0xff, (address >> 8) & 0xff, address & 0xff,
	    dns1 >> 24, (dns1 >> 16) & 0xff, (dns1 >> 8) & 0xff, dns1 & 0xff, dns2 >> 24, (dns2 >> 16) & 0xff, (dns2 >> 8) & 0xff,
	    dns2 & 0xff, mtu, (unsigned)PDP_MTU, (up && !ok) ? " (pdp_ip0 cannot be made)" : "");
}
