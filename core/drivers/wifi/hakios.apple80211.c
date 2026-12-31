/*
 * Darwin-on-hakios: Apple80211, answered in the kernel.
 *
 * Darwin's Wi-Fi side -- wifid, and through it Settings and the status bar -- talks to a Wi-Fi
 * driver in requests that were once ioctls and are, where the driver offers no user client,
 * ioctls still: SIOCGA80211 and SIOCSA80211 on any socket, with a struct apple80211req that
 * names the interface, a request type, a value, and a buffer in the caller's memory
 * (IO80211.framework: Apple80211Get/Set and their kin all end there). XNU hands an interface
 * ioctl it does not know to the interface, so they arrive in drivers/net/hakios.net.c, which
 * passes them here when its link is a radio.
 *
 * What is asked is answered from the station boundary (sys/hakios.sta.h): the radio's power,
 * its channels, a scan and what it heard, the network joined. What happens there by itself is
 * told to Darwin the way a driver tells it: kernel events of class 6 (IEEE 802.11), subclass 1,
 * whose code is Apple80211's own event number and whose data begins with the interface's name
 * in 16 bytes (IO80211.framework reads them from a PF_SYSTEM socket and compares the name).
 *
 * Every request is still written to the log -- who asks, get or set, the type, the value, the
 * length -- because which of them wifid needs is found that way. Never what a request carries:
 * a network's name or its key may be in there.
 *
 * The request types and the layouts are Apple's. The old ones are as the headers of its open
 * IO80211 sources once described them (apple80211_ioctl.h, apple80211_var.h); where Darwin userland 16.5
 * differs the layout was read out of IO80211.framework of 16.5, which fills and reads the same
 * structures on the other side (Apple80211GetWithIOCTL, _getScanData, _addScanResultToList,
 * _performAssociation, _dispatchAsyncAssocEvent, _dispatchLinkChangedEvent).
 *
 * A join: ASSOCIATE (20) carries the network's name, perhaps its access point, and the
 * passphrase as typed (the framework does not make the key of it), and is answered at once;
 * when the station has joined or failed, event 9 says so, and ASSOCIATE_RESULT (21) gives the
 * outcome as one of Apple80211's result numbers, which the framework turns into its errors:
 * 1 success, 21 "invalid PMK" (a wrong passphrase), 9 a timeout, 2 anything else.
 */
#include <kern/kalloc.h>
#include <kern/locks.h>
#include <kern/thread_call.h>
#include <libkern/libkern.h>
#include <pexpert/pexpert.h>
#include <sys/errno.h>
#include <sys/kern_event.h>
#include <sys/kernel.h>
#include <sys/proc.h>
#include <sys/hakios.input.h>
#include <sys/hakios.net.h>
#include <sys/hakios.sta.h>
#include <sys/sockio.h>
#include <sys/systm.h>

#define SIOCSA80211             0x802869c8u     /* _IOW('i', 200, struct apple80211req) */
#define SIOCGA80211             0xc02869c9u     /* _IOWR('i', 201, struct apple80211req) */

struct apple80211req {
	char req_if_name[16];
	int32_t req_type;
	int32_t req_val;
	uint32_t req_len;
	user_addr_t req_data __attribute__((aligned(8)));
};

/* AirDrop/AWDL stub (boot-arg awdl_stub=1), implemented in drivers/wifi/hakios.wlan.cpp. */
extern int HakiosAWDLStart(const char *name, const uint8_t *mac);
extern void HakiosAWDLStop(void);

/* (as far as they have come by: the names help reading the log) */
static const char *
type_name(int32_t type)
{
	static const struct {
		int32_t type;
		const char *name;
	} names[] = {
		{ 1, "SSID" }, { 2, "AUTH_TYPE" }, { 3, "CIPHER_KEY" }, { 4, "CHANNEL" }, { 5, "POWERSAVE" }, { 6, "PROTMODE" },
		{ 7, "TXPOWER" }, { 8, "RATE" }, { 9, "BSSID" }, { 10, "SCAN_REQ" }, { 11, "SCAN_RESULT" }, { 12, "CARD_CAPABILITIES" },
		{ 13, "STATE" }, { 14, "PHY_MODE" }, { 15, "OP_MODE" }, { 16, "RSSI" }, { 17, "NOISE" }, { 18, "INT_MIT" }, { 19, "POWER" },
		{ 20, "ASSOCIATE" }, { 21, "ASSOCIATE_RESULT" }, { 22, "DISASSOCIATE" }, { 23, "STATUS_DEV_NAME" }, { 24, "IBSS_MODE" },
		{ 25, "HOST_AP_MODE" }, { 26, "AP_MODE" }, { 27, "SUPPORTED_CHANNELS" }, { 28, "LOCALE" }, { 29, "DEAUTH" },
		{ 30, "COUNTERMEASURES" }, { 32, "RATE_SET" }, { 42, "STATION_LIST" }, { 43, "DRIVER_VERSION" },
		{ 44, "HARDWARE_VERSION" }, { 46, "RSN_IE" }, { 47, "BACKGROUND_SCAN" }, { 48, "AP_IE_LIST" }, { 49, "STATS" },
		{ 50, "ASSOCIATION_STATUS" }, { 51, "COUNTRY_CODE" }, { 54, "RADIO_INFO" }, { 57, "MCS" }, { 66, "MCS_INDEX_SET" },
		{ 79, "STA_STATS" }, { 80, "ROAM_THRESH" }, { 85, "IE" }, { 86, "SCAN_REQ_MULTIPLE" }, { 87, "BTCOEX_MODE" },
		{ 90, "SCANCACHE_CLEAR" }, { 94, "VIRTUAL_IF_CREATE" }, { 95, "VIRTUAL_IF_DELETE" }, { 103, "CURRENT_NETWORK" },
		{ 106, "RSSI_BOUNDS" }, { 107, "ROAM" }, { 207, "CHANNELS_INFO" }, { 254, "HW_SUPPORTED_CHANNELS" },
		{ 353, "NSS" }, { 96, "VIRTUAL_IF_ROLE" }, { 97, "VIRTUAL_IF_PARENT" }, { 117, "AWDL_SYNC_ENABLED" },
		{ 120, "AWDL_PEER_SERVICE_REQUEST" }, { 129, "AWDL_SYNC_CHANNEL_SEQUENCE" }, { 148, "AWDL_STRATEGY" },
		{ 163, "AWDL_SOCIAL_TIME_SLOTS" }, { 164, "AWDL_PEER_TRAFFIC_REGISTRATION" }, { 217, "AWDL_OPER_MODE" },
		{ 223, "AWDL_STATISTICS" }, { 229, "AWDL_ADVERTISERS" }, { 244, "AWDL_PREFERRED_CHANNELS" },
		{ 343, "AWDL_LOW_LATENCY_STATISTICS" }, { 364, "LOWLATENCY_STATISTICS" }, { 389, "USERSPACE_P2P_OPTIONS" },
		{ 415, "POST_PRESENCE_DONE" }, { 503, "VIRTUAL_IF_STATE" },
	};

	for (unsigned i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
		if (names[i].type == type) {
			return names[i].name;
		}
	}
	return "?";
}

/* ---- the layouts ------------------------------------------------------------------------------------------ */

#define CHANNEL_20MHZ           0x2u
#define CHANNEL_2GHZ            0x8u
#define CHANNEL_5GHZ            0x10u
#define CHANNEL_ACTIVE          0x80u           /* the radio may send there */
#define CHANNEL_DFS             0x100u
/* The noise floor told beside the signal; ios-hyper and the alioth overlay use -95 dBm so 16.5 has a SNR for its bars. */
#define NOISE_FLOOR_DBM         (-95)

struct apple80211_channel {
	uint32_t version, channel, flags;
};

/* SUPPORTED_CHANNELS (27) and HW_SUPPORTED_CHANNELS (254): 4824 bytes */
struct apple80211_channels {
	uint32_t version, count;
	struct apple80211_channel channels[401];
	uint32_t unused;
};

/* CHANNELS_INFO (207): 10016 bytes; of each channel a byte in each of several rows, and a word of flags */
struct apple80211_channels_info {
	uint8_t unknown_0[12];
	uint16_t count;
	uint8_t unknown_1[800];
	uint8_t number[400], indoor[400], dfs[400], passive[400], wide_40[400], wide_80[400];
	uint8_t unknown_2[1602];
	uint32_t flags[400];
	uint8_t unknown_3[3600];
} __attribute__((packed));

/* SCAN_REQ (10): 5456 bytes */
struct apple80211_scan_request {
	uint32_t version, bss_type;
	uint8_t bssid[6], unused_0[2];
	uint32_t ssid_length;
	uint8_t ssid[32];
	uint32_t scan_type;                     /* 1: asking, 2: listening only */
	uint32_t phy_mode;
	uint16_t dwell_ms, unused_1;
	uint32_t rest_ms;
	uint32_t channel_count;
	struct apple80211_channel channels[400];
	uint64_t flags;
	uint32_t unused_2;
	uint32_t name_count;                    /* networks asked for by name, each in 56 bytes */
	uint8_t names[10][56];
	uint32_t short_ssid, unused_3;
};

/* SCAN_RESULT (11) and CURRENT_NETWORK (103): 1164 bytes */
struct apple80211_scan_result {
	uint32_t version;
	struct apple80211_channel channel;
	uint16_t noise_known;
	int16_t noise, snr, rssi;
	uint16_t beacon_interval, capability;
	uint8_t bssid[6];
	uint8_t rate_count, unused_0;
	uint32_t rates[15];                     /* Mbit/s */
	uint8_t ssid_length, ssid[32], unused_1[3];
	uint32_t age_ms;
	uint8_t flags, unused_2;
	uint16_t elements_length;               /* comes in as the room there is */
	uint8_t elements[1024];
};

/* ASSOCIATE (20): 592 bytes; of what follows the key (the RSN element wifid built, flags) nothing is used */
struct apple80211_assoc {
	uint32_t version;
	uint16_t mode, auth_lower, auth_upper, unused_0;
	uint32_t ssid_length;
	uint8_t ssid[32];
	uint8_t bssid[6], unused_1[2];
	uint32_t key_version, key_length, key_cipher;   /* cipher 10: a passphrase as typed; 6: the key (from 64 hex digits) */
	uint16_t key_flags, key_index;
	uint8_t key[64];
	uint8_t rest[0x250 - 0x88];
};

#define CIPHER_PMK              6
#define CIPHER_PASSPHRASE       10

/* the link event's data (at least 32 bytes, or the framework drops the event) */
struct apple80211_link_changed {
	uint8_t down, unused_0[3];
	int32_t rssi;
	uint16_t snr, noise;
	uint8_t unused_1[4];
	uint8_t involuntary, unused_2[3];
	uint32_t reason, subreason;
	uint8_t unused_3[4];
};

_Static_assert(sizeof(struct apple80211_assoc) == 592 && offsetof(struct apple80211_assoc, key) == 0x48,
    "the association request as Darwin userland 16.5 has it");
_Static_assert(sizeof(struct apple80211_link_changed) == 32 && offsetof(struct apple80211_link_changed, reason) == 0x14,
    "the link event as Darwin userland 16.5 reads it");
_Static_assert(sizeof(struct apple80211_channels) == 4824, "the channel list as Darwin userland 16.5 has it");
_Static_assert(sizeof(struct apple80211_channels_info) == 10016 && offsetof(struct apple80211_channels_info, number) == 0x32e &&
    offsetof(struct apple80211_channels_info, flags) == 0x12d0, "the channels' description as Darwin userland 16.5 has it");
_Static_assert(sizeof(struct apple80211_scan_request) == 5456 && offsetof(struct apple80211_scan_request, channels) == 0x48 &&
    offsetof(struct apple80211_scan_request, flags) == 0x1308 && offsetof(struct apple80211_scan_request, names) == 0x1318,
    "the scan request as Darwin userland 16.5 has it");
_Static_assert(sizeof(struct apple80211_scan_result) == 1164 && offsetof(struct apple80211_scan_result, ssid_length) == 0x60 &&
    offsetof(struct apple80211_scan_result, age_ms) == 0x84 && offsetof(struct apple80211_scan_result, elements) == 0x8c,
    "a scan's result as Darwin userland 16.5 has it");

/* Apple80211's events (APPLE80211_M_...) */
enum { EVENT_POWER_CHANGED = 1, EVENT_SSID_CHANGED = 2, EVENT_BSSID_CHANGED = 3, EVENT_LINK_CHANGED = 4, EVENT_ASSOC_DONE = 9,
       EVENT_SCAN_DONE = 10, EVENT_RSSI_CHANGED = 39 };

static const char interface_name[16] = "en0";   /* (drivers/net/hakios.net.c makes one interface, and that is its name) */

static LCK_GRP_DECLARE(apple80211_lock_group, "hakios-apple80211");
static LCK_MTX_DECLARE(apple80211_lock, &apple80211_lock_group);
static unsigned result_next;                    /* which of what the last scan heard a SCAN_RESULT request gets next */
static uint32_t join_result;                    /* of the last join asked for: 0 while it runs, then Apple80211's number */
/*
 * wifid's COUNTRY_CODE (51), kept and given back as the alioth overlay does (xiongnemo/hakios-alioth,
 * devices/redmi-k40/overlays/xnu/files/bsd/dev/hakios.apple80211.c, APSL 2.0): the radio's regulatory
 * country is the one from fw/scsc_country.bin, not rewritten here.
 */
static uint8_t country[3];
static bool country_set;
static int rssi_event = -1;                     /* (wifi_rssi_event=0 disables the signal event 39) */
static thread_call_t rssi_call;
static bool rssi_running;

/* AirDrop/AWDL stub (boot-arg awdl_stub=1): what awdl0's Apple80211 requests answer. */
static uint32_t awdl_sync_flags, awdl_sync_enabled, awdl_strategy, awdl_strategy_param, awdl_oper_mode, awdl_social;
static uint16_t awdl_preferred = 149, awdl_master = 149, awdl_secondary;

/* ---- channels ---------------------------------------------------------------------------------------- */

static unsigned
channel_number(unsigned frequency)
{
	return frequency == 2484 ? 14 : frequency < 4000 ? (frequency - 2407) / 5 : (frequency - 5000) / 5;
}

static unsigned
channel_frequency(const struct apple80211_channel *channel)
{
	bool low = channel->flags & CHANNEL_2GHZ ? true : channel->flags & CHANNEL_5GHZ ? false : channel->channel <= 14;

	if (channel->channel == 0 || channel->channel > 196 || (channel->flags & 0x2000)) {     /* (0x2000: 6 GHz) */
		return 0;
	}
	return low ? (channel->channel == 14 ? 2484 : 2407 + 5 * channel->channel) : 5000 + 5 * channel->channel;
}

static void
channel_fill(struct apple80211_channel *channel, unsigned frequency, unsigned flags)
{
	channel->version = 1;
	channel->channel = channel_number(frequency);
	channel->flags = CHANNEL_20MHZ | (frequency < 4000 ? CHANNEL_2GHZ : CHANNEL_5GHZ) | (flags & HAKIOS_STA_CHANNEL_PASSIVE ?
	    0 : CHANNEL_ACTIVE) | (flags & HAKIOS_STA_CHANNEL_RADAR ? CHANNEL_DFS : 0);
}

/* The beacon's elements, never past the storage (ios-hyper's bss_elements_length; see REFERENCIAS.md). */
static unsigned
bss_elements_length(const struct hakios_sta_bss *bss)
{
	return bss->elements_length <= sizeof(bss->elements) ? bss->elements_length : sizeof(bss->elements);
}

/* Whether the information elements carry one of this id (the walk stops safely on a short or cut one). */
static bool
elements_have(const uint8_t *elements, unsigned length, unsigned id)
{
	for (unsigned at = 0; at + 2 <= length && elements[at + 1] <= length - at - 2; at += 2 + elements[at + 1]) {
		if (elements[at] == id) {
			return true;
		}
	}
	return false;
}

/* ---- what the caller is given back ------------------------------------------------------------------- */

/* At most as many bytes as it has room for. */
static int
give(const struct apple80211req *request, const void *data, size_t length)
{
	return request->req_data == USER_ADDR_NULL ? 0 : copyout(data, request->req_data, length < request->req_len ? length :
	       request->req_len);
}

/* An access point in the form a scan's result has; the caller has said how much room for elements there is. */
static int
give_network(const struct apple80211req *request, const struct hakios_sta_bss *bss)
{
	struct apple80211_scan_result *result = kalloc_data(sizeof(*result), Z_WAITOK | Z_ZERO);
	unsigned room = sizeof(result->elements);
	unsigned caller_room = 0;
	bool caller_room_read = false;
	unsigned elements;
	int error;

	if (result == NULL) {
		return ENOMEM;
	}
	if (request->req_len >= sizeof(*result) && copyin(request->req_data, result, offsetof(struct apple80211_scan_result,
	    elements)) == 0) {
		caller_room = result->elements_length;
		caller_room_read = true;
		/* (a caller that leaves elements_length zero at full size wants the whole result, not zero elements) */
		if (caller_room != 0 && caller_room < room) {
			room = caller_room;
		}
	}
	bzero(result, sizeof(*result));
	result->version = 1;
	channel_fill(&result->channel, bss->frequency, 0);
	result->rssi = bss->rssi;
	result->noise_known = 1;
	result->noise = NOISE_FLOOR_DBM;
	result->snr = (int16_t)(bss->rssi - NOISE_FLOOR_DBM);
	result->beacon_interval = bss->beacon_interval;
	result->capability = bss->capability;
	memcpy(result->bssid, bss->bssid, sizeof(result->bssid));
	result->ssid_length = bss->ssid_length;
	memcpy(result->ssid, bss->ssid, bss->ssid_length);
	result->age_ms = bss->age_ms;
	elements = bss_elements_length(bss);
	result->elements_length = (uint16_t)(elements <= room ? elements : 0);
	memcpy(result->elements, bss->elements, result->elements_length);
	{
		static unsigned network_said;
		const char *kind = request->req_type == 103 ? "CURRENT_NETWORK" : request->req_type == 11 ? "SCAN_RESULT" : "network";

		if (network_said < 64) {
			network_said++;
			printf("apple80211: %s answer: request %u bytes, caller room %u%s, room %u, cap %#x, bss elements %u "
			    "(RSN %s), sent elements %u (RSN %s)\n", kind, request->req_len, caller_room_read ? caller_room : room,
			    caller_room_read ? (caller_room == 0 ? " (0: full)" : "") : " by default", room, bss->capability, elements,
			    elements_have(bss->elements, elements, 48) ? "yes" : "no", result->elements_length,
			    elements_have(result->elements, result->elements_length, 48) ? "yes" : "no");
		}
	}
	/* the rates it says it has (elements 1 and 50: units of 500 kbit/s, the top bit marks the ones everybody must have) */
	for (unsigned at = 0; at + 2 <= elements && at + 2 + bss->elements[at + 1] <= elements;
	    at += 2 + bss->elements[at + 1]) {
		for (unsigned i = 0; (bss->elements[at] == 1 || bss->elements[at] == 50) && i < bss->elements[at + 1]; i++) {
			unsigned rate = (bss->elements[at + 2 + i] & 0x7f) / 2;

			if (rate != 0 && rate <= 54 && result->rate_count < 15) {
				result->rates[result->rate_count++] = rate;
			}
		}
	}
	error = give(request, result, sizeof(*result));
	kfree_data(result, sizeof(*result));
	return error;
}

/* ---- get ---------------------------------------------------------------------------------------------- */

static bool
is_awdl(const struct apple80211req *request)
{
	return strncmp(request->req_if_name, "awdl", 4) == 0;
}

/*
 * Where an AWDL answer goes: the caller's buffer for an ioctl, or a kernel buffer for the
 * AirLink user client's selector 0 (HakiosAWDLGet below), which has no user buffer to copy to.
 */
struct awdl_answer {
	uint8_t *buffer;
	uint32_t capacity, length;
};

static int
give_awdl(const struct apple80211req *request, const void *data, size_t length, struct awdl_answer *answer)
{
	if (answer == NULL) {
		return give(request, data, length);
	}
	answer->length = (uint32_t)(length < answer->capacity ? length : answer->capacity);
	memcpy(answer->buffer, data, answer->length);
	return 0;
}

/* The AirDrop/AWDL stub's Apple80211 GETs: enough for wifip2pd to see an AWDL interface. */
static int
get_awdl(struct apple80211req *request, struct awdl_answer *answer)
{
	uint32_t w[6] = { 0 };

	switch (request->req_type) {
	case 4: {
		uint32_t ch[4] = { 1, 1, 44, 0x12 };   /* outer version, channel version, channel 44, 20 MHz + 5 GHz */

		return give_awdl(request, ch, sizeof(ch), answer);
	}
	case 9: {
		static const uint8_t bssid[6] = { 0x00, 0x25, 0x00, 0xff, 0x94, 0x73 };

		return give_awdl(request, bssid, sizeof(bssid), answer);
	}
	case 12: {
		static const uint8_t caps[12] = { 0x4c, 0x46, 0x0a, 0, 0x01, 0, 0, 0, 0, 0, 0, 0 };

		return give_awdl(request, caps, sizeof(caps), answer);
	}
	case 13:
		w[0] = 1; w[1] = awdl_sync_enabled ? 4 : 0;
		request->req_val = (int32_t)w[1];
		return request->req_len >= 8 ? give_awdl(request, w, 8, answer) : 0;
	case 19:
		w[0] = 1; w[1] = 1; w[2] = 1; w[3] = 0; w[4] = 0; w[5] = 0;
		return give_awdl(request, w, sizeof(w), answer);
	case 43:
	case 44: {
		char name[256] = { 0 };

		strlcpy(name, request->req_type == 43 ? "Hakios AWDL stub 1" : "SCSC S620 (AWDL stub)", sizeof(name));
		return give_awdl(request, name, sizeof(name), answer);
	}
	case 96:
		w[0] = 1; w[1] = 6;                   /* APPLE80211 VIF role: AWDL */
		request->req_val = 6;
		return request->req_len >= 8 ? give_awdl(request, w, 8, answer) : 0;
	case 97: {
		char parent[16] = { 0 };

		strlcpy(parent, "en0", sizeof(parent));
		return give_awdl(request, parent, sizeof(parent), answer);
	}
	case 117:
		w[0] = 1; w[1] = awdl_sync_flags; w[2] = awdl_sync_enabled;
		return give_awdl(request, w, 12, answer);
	case 129: {
		uint32_t seq[100];
		uint8_t *sb = (uint8_t *)seq;

		memset(seq, 0, sizeof(seq));
		sb[0] = 1; sb[5] = 16; sb[6] = 3; sb[7] = 3; sb[9] = 0xff;
		for (unsigned i = 0; i < 16; i++) {
			seq[3 + i * 3] = 1; seq[4 + i * 3] = 44; seq[5 + i * 3] = 0x12;
		}
		seq[99] = awdl_strategy;
		return give_awdl(request, seq, sizeof(seq), answer);
	}
	case 148:
		w[0] = 1; w[1] = awdl_strategy; w[2] = awdl_strategy_param; w[3] = 0; w[4] = 0; w[5] = 0;
		return give_awdl(request, w, 24, answer);
	case 163:
		w[0] = 1; w[1] = awdl_social;
		return give_awdl(request, w, 8, answer);
	case 217:
		w[0] = 1; w[1] = awdl_oper_mode;
		request->req_val = (int32_t)awdl_oper_mode;
		return request->req_len >= 8 ? give_awdl(request, w, 8, answer) : 0;
	case 244:
		w[0] = 1; w[1] = (uint32_t)awdl_preferred | ((uint32_t)awdl_master << 16); w[2] = awdl_secondary;
		return give_awdl(request, w, 12, answer);
	default:
		return EOPNOTSUPP;
	}
}

/*
 * The same GETs for the AirLink user client's selector 0 (drivers/wifi/hakios.wlan.cpp):
 * the answer lands in a kernel buffer, its length and the request's value go back.
 */
int
HakiosAWDLGet(int32_t type, int32_t *value, uint8_t *buffer, uint32_t *length, uint32_t capacity)
{
	struct apple80211req request = { .req_type = type, .req_val = *value, .req_len = capacity };
	struct awdl_answer answer = { .buffer = buffer, .capacity = capacity };
	int error;

	strlcpy(request.req_if_name, "awdl0", sizeof(request.req_if_name));
	error = get_awdl(&request, &answer);
	*value = request.req_val;
	*length = answer.length;
	return error;
}

static int
get(struct apple80211req *request)
{
	struct hakios_sta_state *state;
	int error = 0;

	if (is_awdl(request)) {
		return get_awdl(request, NULL);
	}

	switch (request->req_type) {
	case 43:
	case 44: {                              /* the driver's and the hardware's name: the text alone, in 256 bytes */
		static const char name[256] = "hakios: SCSC S620 (troika)";

		return give(request, name, sizeof(name));
	}
	case 12: {
		/*
		 * What the card can do, a bit each (apple80211_var.h: APPLE80211_CAP_*): the 13 bytes are the
		 * bits alone, from the first (the framework hands in a buffer that begins after the old
		 * header's version word). AES, AES-CCM, power management, short slot and preamble, WPA2, WME,
		 * short guard interval at 20 MHz. Read wrong, the framework sees no WPA2 and builds no join
		 * for a WPA2 network ("Unable to join").
		 */
		uint8_t bits[13] = { 0 };
		static const uint8_t has[] = { 2, 3, 6, 9, 10, 14, 17, 19 };

		for (unsigned i = 0; i < sizeof(has); i++) {
			bits[has[i] / 8] |= (uint8_t)(1u << (has[i] % 8));
		}
		{
			uint32_t awdl_cap = 0;

			/* Diagnostic only (awdl_cap=1): bit 32 tells wifid/wifip2pd the card can do AWDL.
			 * The AWDL interface and the AirLink user client are not implemented yet. */
			if (PE_parse_boot_argn("awdl_cap", &awdl_cap, sizeof(awdl_cap)) && awdl_cap != 0) {
				bits[4] |= 0x01;
			}
		}
		return give(request, bits, sizeof(bits));
	}
	case 14: {                              /* PHY modes: APPLE80211_MODE_11A 2, 11B 4, 11G 8, 11N 16 */
		struct {
			uint32_t version, phy_mode, active_phy_mode;
		} answer = { .version = 1, .phy_mode = 2 | 4 | 8 | 16, .active_phy_mode = 16 };
		struct hakios_sta_state *s = kalloc_data(sizeof(*s), Z_WAITOK | Z_ZERO);

		if (s == NULL) {
			return ENOMEM;
		}
		hakios_sta_state(s);
		if (s->phase == HAKIOS_STA_JOINED) {
			answer.active_phy_mode = elements_have(s->bss.elements, s->bss.elements_length, 45) ? 16 :
			    s->bss.frequency >= 5000 ? 2 : 8;
		}
		kfree_data(s, sizeof(*s));
		return give(request, &answer, sizeof(answer));
	}
	case 353: {                             /* spatial streams: SCSC S620 is 1x1; iOS asks this as req_val */
		struct {
			uint32_t version;
			uint8_t nss, unused[3];
		} answer = { .version = 1, .nss = 1 };

		request->req_val = answer.nss;
		return request->req_len >= sizeof(answer) ? give(request, &answer, sizeof(answer)) : 0;
	}
	case 19: {                              /* the radio's power: one radio. Until the driver is up it counts as on: it */
		struct {                        /* is being brought up, and Darwin asks this once, early */
			uint32_t version, radios, state[4];
		} answer = { .version = 1, .radios = 1, .state = { !hakios_sta_present() || hakios_sta_powered() } };

		return give(request, &answer, sizeof(answer));
	}
	case 15:                                /* the mode: a station (APPLE80211_M_STA) */
		request->req_val = 1;
		return 0;
	case 5:                                 /* POWERSAVE */
	case 6:                                 /* PROTMODE */
	case 18: {                              /* INT_MIT: none of the three is done by this station, */
		struct {                        /* so each is off: the value, and version + value in the buffer */
			uint32_t version, value;
		} answer = { .version = 1, .value = 0 };

		request->req_val = 0;
		return request->req_len >= sizeof(answer) ? give(request, &answer, sizeof(answer)) : 0;
	}
	case 106: {				/* the RSSI bounds: version, least, most, auto-join threshold (dBm) */
		/*
		 * wifid reads these once as the device opens and refuses to auto-join networks below
		 * the threshold. Left unanswered, its threshold stayed 0 dBm and every network was
		 * "below minimum RSSI threshold" (found by ios-sapphire patch 0297 and the Scion
		 * kernel's RSSI_BOUNDS note; both answer the same four words).
		 */
		struct {
			uint32_t version;
			int32_t least, most, threshold;
		} answer = { .version = 1, .least = -95, .most = -20, .threshold = -85 };

		return give(request, &answer, sizeof(answer));
	}
	case 27:
	case 254: {                             /* the channels the radio may tune to */
		struct apple80211_channels *answer;
		struct hakios_sta_channel channels[96];
		unsigned count = hakios_sta_channels(channels, 96);

		if (count == 0 || (answer = kalloc_data(sizeof(*answer), Z_WAITOK | Z_ZERO)) == NULL) {
			return count == 0 ? ENXIO : ENOMEM;
		}
		answer->version = 1;
		answer->count = count;
		for (unsigned i = 0; i < count; i++) {
			channel_fill(&answer->channels[i], channels[i].frequency, channels[i].flags);
		}
		error = give(request, answer, sizeof(*answer));
		kfree_data(answer, sizeof(*answer));
		return error;
	}
	case 207: {                             /* ... and more of each */
		struct apple80211_channels_info *answer;
		struct hakios_sta_channel channels[96];
		unsigned count = hakios_sta_channels(channels, 96);

		if (count == 0 || (answer = kalloc_data(sizeof(*answer), Z_WAITOK | Z_ZERO)) == NULL) {
			return count == 0 ? ENXIO : ENOMEM;
		}
		answer->count = (uint16_t)count;
		for (unsigned i = 0; i < count; i++) {
			struct apple80211_channel channel;

			channel_fill(&channel, channels[i].frequency, channels[i].flags);
			answer->number[i] = (uint8_t)channel.channel;
			answer->dfs[i] = (channels[i].flags & HAKIOS_STA_CHANNEL_RADAR) != 0;
			answer->passive[i] = (channels[i].flags & HAKIOS_STA_CHANNEL_PASSIVE) != 0;
			answer->flags[i] = channel.flags;
		}
		error = give(request, answer, sizeof(*answer));
		kfree_data(answer, sizeof(*answer));
		return error;
	}
	case 21:                                /* how the last join went (0: not over yet) */
		lck_mtx_lock(&apple80211_lock);
		request->req_val = (int32_t)join_result;
		lck_mtx_unlock(&apple80211_lock);
		return 0;
	case 51: {				/* the country code wifid set last: the code's 3 bytes alone */
		uint8_t code[3];
		bool have;

		lck_mtx_lock(&apple80211_lock);
		have = country_set;
		memcpy(code, country, sizeof(code));
		lck_mtx_unlock(&apple80211_lock);
		return have ? give(request, code, sizeof(code)) : EOPNOTSUPP;
	}
	case 11: {                              /* what the last scan heard, one access point a request; EIO: that was all */
		struct hakios_sta_bss *bss = kalloc_data(sizeof(*bss), Z_WAITOK);
		unsigned index;
		bool there;

		if (bss == NULL) {
			return ENOMEM;
		}
		lck_mtx_lock(&apple80211_lock);
		index = result_next++;
		lck_mtx_unlock(&apple80211_lock);
		there = hakios_sta_heard(index, bss);
		error = there ? give_network(request, bss) : EIO;
		kfree_data(bss, sizeof(*bss));
		return error;
	}
	default:
		break;
	}

	/* the rest is about the network joined, and there is none unless the station says so */
	if ((state = kalloc_data(sizeof(*state), Z_WAITOK)) == NULL) {
		return ENOMEM;
	}
	hakios_sta_state(state);
	switch (request->req_type) {
	case 13:                                /* the state: APPLE80211_S_INIT 0, _SCAN 1, _AUTH 2, _ASSOC 3, _RUN 4 */
		request->req_val = state->phase == HAKIOS_STA_JOINED ? 4 : state->phase == HAKIOS_STA_JOINING ? 2 :
		    state->phase == HAKIOS_STA_SCANNING ? 1 : 0;
		break;
	case 1:                                 /* its name; the length goes back in the request */
		if (state->phase != HAKIOS_STA_JOINED) {
			error = ENXIO;
		} else if ((error = give(request, state->bss.ssid, state->bss.ssid_length)) == 0) {
			request->req_len = state->bss.ssid_length;
		}
		break;
	case 9:                                 /* its access point's address */
		error = state->phase != HAKIOS_STA_JOINED ? ENXIO : give(request, state->bss.bssid, 6);
		break;
	case 4: {                               /* its channel */
		struct {
			uint32_t version;
			struct apple80211_channel channel;
		} answer = { .version = 1 };

		if (state->phase != HAKIOS_STA_JOINED) {
			error = ENXIO;
		} else {
			channel_fill(&answer.channel, state->bss.frequency, 0);
			error = give(request, &answer, sizeof(answer));
		}
		break;
	}
	case 16: {                              /* how strongly it is heard: dBm, per radio and all together, twice over */
		struct {
			uint32_t version, radios, unit;
			int32_t each[4], all, each_ext[4], all_ext;
		} answer = { .version = 1, .radios = 1, .each = { state->bss.rssi }, .all = state->bss.rssi,
			     .each_ext = { state->bss.rssi }, .all_ext = state->bss.rssi };

		error = state->phase != HAKIOS_STA_JOINED ? ENXIO : give(request, &answer, sizeof(answer));
		break;
	}
	case 17: {                              /* the noise floor, in the same shape as RSSI (16) */
		struct {
			uint32_t version, radios, unit;
			int32_t each[4], all, each_ext[4], all_ext;
		} answer = { .version = 1, .radios = 1, .each = { NOISE_FLOOR_DBM }, .all = NOISE_FLOOR_DBM,
			     .each_ext = { NOISE_FLOOR_DBM }, .all_ext = NOISE_FLOOR_DBM };

		error = state->phase != HAKIOS_STA_JOINED ? ENXIO : give(request, &answer, sizeof(answer));
		break;
	}
	case 103:                               /* all of it, as a scan's result */
		error = state->phase != HAKIOS_STA_JOINED ? ENXIO : give_network(request, &state->bss);
		break;
	case 2: {                               /* how it was joined: open system, then WPA2 with a passphrase -- or */
		struct {                        /* nothing more, for a network whose beacon has no RSN element (48) */
			uint32_t version, lower, upper, extended;
		} answer = { .version = 1, .lower = 1, .upper = 8 };
		bool secured = elements_have(state->bss.elements, state->bss.elements_length, 48);

		if (!secured && state->bss.elements_length != 0) {
			answer.upper = 0;
		}
		{
			static unsigned auth_type_said;

			if (auth_type_said < 32) {
				auth_type_said++;
				printf("apple80211: AUTH_TYPE answer: lower %u upper %u extended %u, phase %d, capability %#x, "
				    "elements %u, RSN %s\n", answer.lower, answer.upper, answer.extended, state->phase,
				    state->bss.capability, state->bss.elements_length, secured ? "yes" : "no");
			}
		}

		error = state->phase != HAKIOS_STA_JOINED ? ENXIO : give(request, &answer, sizeof(answer));
		break;
	}
	default:
		error = EOPNOTSUPP;
		break;
	}
	kfree_data(state, sizeof(*state));
	return error;
}

/* ---- set ---------------------------------------------------------------------------------------------- */

static int
set_scan(const struct apple80211req *request, char *said, size_t said_size)
{
	struct apple80211_scan_request *asked;
	struct hakios_sta_scan *what;
	unsigned unknown = 0;
	int error;

	/* (a newer wifid's scan request can be longer; the fields read here are at its start, as ios-hyper does) */
	if (request->req_len < sizeof(*asked)) {
		return EINVAL;
	}
	if (!hakios_sta_present()) {
		return EBUSY;                   /* (the radio is still being brought up: the framework tries again) */
	}
	asked = kalloc_data(sizeof(*asked), Z_WAITOK);
	what = kalloc_data(sizeof(*what), Z_WAITOK | Z_ZERO);
	if (asked == NULL || what == NULL || (error = copyin(request->req_data, asked, sizeof(*asked))) != 0) {
		error = asked == NULL || what == NULL ? ENOMEM : error;
		goto out;
	}
	if (asked->ssid_length > sizeof(what->ssid) || asked->channel_count > 400 || asked->name_count > 10) {
		error = EINVAL;
		goto out;
	}
	what->ssid_length = (uint8_t)asked->ssid_length;
	memcpy(what->ssid, asked->ssid, asked->ssid_length);
	what->passive = asked->scan_type == 2;
	what->dwell_ms = asked->dwell_ms;
	/* (more channels than there is room to name: every channel) */
	for (unsigned i = 0; i < asked->channel_count && i < 400 && asked->channel_count <= 64; i++) {
		unsigned frequency = channel_frequency(&asked->channels[i]);

		if (frequency != 0) {
			what->frequencies[what->frequency_count++] = (uint16_t)frequency;
		} else {
			unknown++;
		}
	}
	snprintf(said, said_size, " (a scan: type %u, %u channels of which %u are not the radio's, %u ms on each, a name of %u bytes, "
	    "%u more names, flags %#llx)", asked->scan_type, asked->channel_count, unknown, asked->dwell_ms, asked->ssid_length,
	    asked->name_count, asked->flags);
	if (asked->channel_count != 0 && asked->channel_count <= 64 && what->frequency_count == 0) {
		error = EINVAL;                 /* (nothing of what is asked for is a channel of this radio's) */
	} else {
		lck_mtx_lock(&apple80211_lock);
		result_next = 0;
		lck_mtx_unlock(&apple80211_lock);
		error = hakios_sta_ask_scan(what);
	}
out:
	if (asked != NULL) {
		kfree_data(asked, sizeof(*asked));
	}
	if (what != NULL) {
		kfree_data(what, sizeof(*what));
	}
	return error;
}

static int
set_join(const struct apple80211req *request, char *said, size_t said_size)
{
	struct apple80211_assoc *asked;
	struct hakios_sta_join *what;
	int error;

	if (request->req_len < offsetof(struct apple80211_assoc, rest)) {
		return EINVAL;
	}
	asked = kalloc_data(sizeof(*asked), Z_WAITOK | Z_ZERO);
	what = kalloc_data(sizeof(*what), Z_WAITOK | Z_ZERO);
	if (asked == NULL || what == NULL || (error = copyin(request->req_data, asked, offsetof(struct apple80211_assoc, rest))) != 0) {
		error = asked == NULL || what == NULL ? ENOMEM : error;
		goto out;
	}
	/* (lengths and kinds only: the name, the access point and the key stay out of the log) */
	snprintf(said, said_size, " (a join: a name of %u bytes, %s access point, authentication %#x/%#x, a key of %u bytes of kind %u)",
	    asked->ssid_length, asked->bssid[0] | asked->bssid[1] | asked->bssid[2] | asked->bssid[3] | asked->bssid[4] |
	    asked->bssid[5] ? "a given" : "any", asked->auth_lower, asked->auth_upper, asked->key_length, asked->key_cipher);
	if (asked->ssid_length == 0 || asked->ssid_length > sizeof(what->ssid)) {
		error = EINVAL;
		goto out;
	}
	what->ssid_length = (uint8_t)asked->ssid_length;
	memcpy(what->ssid, asked->ssid, asked->ssid_length);
	memcpy(what->bssid, asked->bssid, sizeof(what->bssid));
	if (asked->key_length == 0) {
		what->security = HAKIOS_STA_OPEN;
	} else if (asked->key_cipher == CIPHER_PASSPHRASE && asked->key_length >= 8 && asked->key_length <= 63) {
		what->security = HAKIOS_STA_WPA2_PSK;
		what->passphrase_length = (uint8_t)asked->key_length;
		memcpy(what->passphrase, asked->key, asked->key_length);
	} else if (asked->key_cipher == CIPHER_PMK && asked->key_length == sizeof(what->pmk)) {
		what->security = HAKIOS_STA_WPA2_PSK;
		memcpy(what->pmk, asked->key, sizeof(what->pmk));
	} else {
		error = EINVAL;
		goto out;
	}
	lck_mtx_lock(&apple80211_lock);
	join_result = 0;
	lck_mtx_unlock(&apple80211_lock);
	error = hakios_sta_ask_join(what);
out:
	if (asked != NULL) {
		memset_s(asked, sizeof(*asked), 0, sizeof(*asked));
		kfree_data(asked, sizeof(*asked));
	}
	if (what != NULL) {
		memset_s(what, sizeof(*what), 0, sizeof(*what));
		kfree_data(what, sizeof(*what));
	}
	return error;
}

/* The AirDrop/AWDL stub's Apple80211 SETs on awdl0: accept and keep the state wifip2pd sends. */
static int
set_awdl(const struct apple80211req *request, char *said, size_t said_size)
{
	uint32_t p[46];
	int error;

	memset(p, 0, sizeof(p));
	if (request->req_data == 0) {
		return EINVAL;
	}
	switch (request->req_type) {
	case 117:                              /* AWDL_SYNC_ENABLED: version, flags, enabled */
		if (request->req_len < 12 || (error = copyin(request->req_data, p, 12)) != 0) {
			return request->req_len < 12 ? EINVAL : error;
		}
		if (p[0] != 1 || p[2] > 1) {
			return EINVAL;
		}
		lck_mtx_lock(&apple80211_lock);
		awdl_sync_flags = p[1];
		awdl_sync_enabled = p[2];
		lck_mtx_unlock(&apple80211_lock);
		snprintf(said, said_size, " (awdl0 sync %s)", p[2] ? "on" : "off");
		return 0;
	case 148:                              /* AWDL_STRATEGY */
		if (request->req_len < 12 || (error = copyin(request->req_data, p, 12)) != 0) {
			return request->req_len < 12 ? EINVAL : error;
		}
		if (p[0] != 1) {
			return EINVAL;
		}
		lck_mtx_lock(&apple80211_lock);
		awdl_strategy = p[1];
		awdl_strategy_param = p[2];
		lck_mtx_unlock(&apple80211_lock);
		snprintf(said, said_size, " (awdl0 strategy)");
		return 0;
	case 217:                              /* AWDL_OPER_MODE */
		if (request->req_len < 8 || (error = copyin(request->req_data, p, 8)) != 0) {
			return request->req_len < 8 ? EINVAL : error;
		}
		if (p[0] != 1) {
			return EINVAL;
		}
		lck_mtx_lock(&apple80211_lock);
		awdl_oper_mode = p[1];
		lck_mtx_unlock(&apple80211_lock);
		snprintf(said, said_size, " (awdl0 oper mode %u)", p[1]);
		return 0;
	case 163:                              /* AWDL_SOCIAL_TIME_SLOTS */
		if (request->req_len < 8 || (error = copyin(request->req_data, p, 8)) != 0) {
			return request->req_len < 8 ? EINVAL : error;
		}
		if (p[0] != 1 || (p[1] & 0xff) > 1) {
			return EINVAL;
		}
		lck_mtx_lock(&apple80211_lock);
		awdl_social = p[1] & 0xff;
		lck_mtx_unlock(&apple80211_lock);
		snprintf(said, said_size, " (awdl0 social slots %u)", p[1] & 0xff);
		return 0;
	case 244:                              /* AWDL_PREFERRED_CHANNELS */
		if (request->req_len < 10 || (error = copyin(request->req_data, p, 10)) != 0) {
			return request->req_len < 10 ? EINVAL : error;
		}
		if (p[0] != 1) {
			return EINVAL;
		}
		lck_mtx_lock(&apple80211_lock);
		awdl_preferred = (uint16_t)(p[1] & 0xffff);
		awdl_master = (uint16_t)(p[1] >> 16);
		awdl_secondary = (uint16_t)(p[2] & 0xffff);
		lck_mtx_unlock(&apple80211_lock);
		snprintf(said, said_size, " (awdl0 preferred channels)");
		return 0;
	case 389:                              /* USERSPACE_P2P_OPTIONS */
		if (request->req_len < 16 || (error = copyin(request->req_data, p, 16)) != 0) {
			return request->req_len < 16 ? EINVAL : error;
		}
		if (p[0] != 1) {
			return EINVAL;
		}
		snprintf(said, said_size, " (awdl0 userspace p2p options)");
		return 0;
	case 164:                              /* AWDL_PEER_TRAFFIC_REGISTRATION */
		if (request->req_len < 4 || (error = copyin(request->req_data, p, 4)) != 0) {
			return request->req_len < 4 ? EINVAL : error;
		}
		if (p[0] != 1) {
			return EINVAL;
		}
		snprintf(said, said_size, " (awdl0 traffic registration accepted)");
		return 0;
	case 415:                              /* POST_PRESENCE_DONE */
		if (request->req_len < 12 || (error = copyin(request->req_data, p, 12)) != 0) {
			return request->req_len < 12 ? EINVAL : error;
		}
		if (p[0] != 1) {
			return EINVAL;
		}
		snprintf(said, said_size, " (awdl0 presence done)");
		return 0;
	default:
		return EOPNOTSUPP;
	}
}

static int
set_vif(const struct apple80211req *request, char *said, size_t said_size)
{
	uint8_t payload[32] = { 0 };
	size_t length = request->req_type == 94 ? 32 : 20;
	uint32_t stub = 0;
	int error;

	if (!PE_parse_boot_argn("awdl_stub", &stub, sizeof(stub)) || stub == 0) {
		return EOPNOTSUPP;
	}
	if (request->req_data == 0 || request->req_len < length) {
		return EINVAL;
	}
	if ((error = copyin(request->req_data, payload, length)) != 0) {
		return error;
	}
	if (request->req_type == 94) {
		uint32_t unit = 0, role = 0;

		memcpy(&unit, payload + 0, sizeof(unit));
		memcpy(&role, payload + 12, sizeof(role));
		if (role != 6) {                /* A80211_VIF_ROLE_AWDL */
			snprintf(said, said_size, " (awdl0 stub: role %u refused)", role);
			return EOPNOTSUPP;
		}
		if ((error = HakiosAWDLStart("awdl0", payload + 4)) != 0) {
			snprintf(said, said_size, " (awdl0 stub: start error %d)", error);
			return error;
		}
		memset(payload + 16, 0, 16);
		strlcpy((char *)(payload + 16), "awdl0", 16);
		if ((error = copyout(payload, request->req_data, length)) != 0) {
			return error;
		}
		snprintf(said, said_size, " (awdl0 stub: unit %u made)", unit);
		return 0;
	}
	if (request->req_type == 95) {
		HakiosAWDLStop();
		snprintf(said, said_size, " (awdl0 stub: deleted)");
		return 0;
	}
	/* 503 VIRTUAL_IF_STATE: accepted; the stub has no radio state to change. */
	snprintf(said, said_size, " (awdl0 stub: state accepted)");
	return 0;
}

static int
set(const struct apple80211req *request, char *said, size_t said_size)
{
	if (is_awdl(request) && request->req_type != 94 && request->req_type != 95 && request->req_type != 503) {
		return set_awdl(request, said, said_size);
	}
	switch (request->req_type) {
	case 94:
	case 95:
	case 503:
		return set_vif(request, said, said_size);
	case 20:
		return set_join(request, said, said_size);
	case 22:                                /* leave the network */
		return hakios_sta_ask_leave();
	case 19: {                              /* the radio's power */
		struct {
			uint32_t version, radios, state[4];
		} asked;
		int error;

		if (request->req_len < sizeof(asked) || (error = copyin(request->req_data, &asked, sizeof(asked))) != 0) {
			return request->req_len < sizeof(asked) ? EINVAL : error;
		}
		snprintf(said, said_size, " (power: %s)", asked.state[0] ? "on" : "off");
		return hakios_sta_ask_power(asked.state[0] != 0);
	}
	case 10:
		return set_scan(request, said, said_size);
	case 51: {				/* 8 bytes: a version word, then the code's 3 bytes (2 letters and a qualifier) */
		uint8_t asked[8];
		int error;

		if (request->req_len < sizeof(asked) || (error = copyin(request->req_data, asked, sizeof(asked))) != 0) {
			return request->req_len < sizeof(asked) ? EINVAL : error;
		}
		for (unsigned i = 4; i < 6; i++) {
			if (!((asked[i] >= 'A' && asked[i] <= 'Z') || (asked[i] >= '0' && asked[i] <= '9'))) {
				snprintf(said, said_size, " (not a country code at byte 4)");
				return EINVAL;
			}
		}
		lck_mtx_lock(&apple80211_lock);
		memcpy(country, &asked[4], sizeof(country));
		country_set = true;
		lck_mtx_unlock(&apple80211_lock);
		snprintf(said, said_size, " (a country code, kept)");
		return 0;
	}
	/*
	 * Requests of iOS 16's wifid that this driver has no use for (383 every five seconds, 4104 bytes; 365; 419): refused,
	 * wifid retried 383 for 10-15 s, and Settings stood still that long when a network was chosen. Taken and ignored.
	 */
	case 383:
	case 365:
	case 419:
		snprintf(said, said_size, " (taken, ignored)");
		return 0;
	default:
		return EOPNOTSUPP;
	}
}

/* ---- events -------------------------------------------------------------------------------------------- */

static void
post(uint32_t code, const void *data, uint32_t length)
{
	struct kev_msg message = { .vendor_code = KEV_VENDOR_APPLE, .kev_class = KEV_IEEE80211_CLASS, .kev_subclass = 1,
		                   .event_code = code };
	char name[16];

	memcpy(name, interface_name, sizeof(name));
	message.dv[0].data_length = sizeof(name);
	message.dv[0].data_ptr = name;
	if (length != 0) {
		message.dv[1].data_length = length;
		message.dv[1].data_ptr = __DECONST(void *, data);
	}
	kev_post_msg(&message);
}

/*
 * The signal event 39 (APPLE80211_M_RSSI_CHANGED) is what wifid turns into the status bar's Wi-Fi bars
 * (the alioth overlay's post_rssi()): a flag byte then the value for RSSI (0x04), per-core RSSI (0x08),
 * SNR (0x0b) and noise (0x0e). The 16.5 layout is 0xb4 bytes. Enabled by default, off with wifi_rssi_event=0.
 */
static void
post_rssi(int16_t rssi)
{
	uint8_t data[0xb4] = { 0 };
	int32_t all = rssi;
	int16_t noise = NOISE_FLOOR_DBM, snr = (int16_t)(rssi - noise);

	data[0x00] = 1;
	memcpy(data + 0x04, &all, sizeof(all));
	data[0x08] = 1;
	data[0x09] = data[0x0a] = (uint8_t)(int8_t)rssi;
	data[0x0b] = 1;
	memcpy(data + 0x0c, &snr, sizeof(snr));
	data[0x0e] = 1;
	memcpy(data + 0x10, &noise, sizeof(noise));
	post(EVENT_RSSI_CHANGED, data, sizeof(data));
}

static void
rssi_tick(__unused thread_call_param_t p0, __unused thread_call_param_t p1)
{
	struct hakios_sta_state *state = kalloc_data(sizeof(*state), Z_WAITOK | Z_ZERO);
	uint64_t deadline;

	if (state != NULL) {
		hakios_sta_state(state);
		if (state->phase == HAKIOS_STA_JOINED && state->bss.rssi < 0) {
			post_rssi(state->bss.rssi);
		}
		kfree_data(state, sizeof(*state));
	}
	if (rssi_call != NULL && rssi_running) {
		clock_interval_to_deadline(5, NSEC_PER_SEC, &deadline);
		thread_call_enter_delayed(rssi_call, deadline);
	}
}

/* What the station side says has happened (drivers/wifi/hakios.sta.c calls this, on its thread or the station's). */
void
hakios_apple80211_event(enum hakios_sta_event event, int status)
{
	static unsigned said;

	if (said < 200) {
		said++;
		printf("apple80211: the station says: %s, %d\n", event == HAKIOS_STA_POWER ? "power" : event == HAKIOS_STA_SCAN_DONE ?
		    "a scan is over" : event == HAKIOS_STA_JOIN_DONE ? "a join is over" : "the link", status);
	}
	if (event == HAKIOS_STA_SCAN_DONE) {
		/* The Settings page waits on this event after asking for a scan; name it
		 * with a cap of its own so a long run cannot spend the general trace first. */
		static unsigned scan_said;
		if (scan_said++ < 128) {
			printf("apple80211: SCAN_DONE event posted, status %d\n", status);
		}
	}
	switch (event) {
	case HAKIOS_STA_POWER:
		post(EVENT_POWER_CHANGED, NULL, 0);
		break;
	case HAKIOS_STA_SCAN_DONE:
		lck_mtx_lock(&apple80211_lock);
		result_next = 0;
		lck_mtx_unlock(&apple80211_lock);
		post(EVENT_SCAN_DONE, NULL, 0);
		break;
	case HAKIOS_STA_JOIN_DONE:
		lck_mtx_lock(&apple80211_lock);
		join_result = status == 0 ? 1 : status == EAUTH ? 21 : status == ETIMEDOUT ? 9 : 2;
		lck_mtx_unlock(&apple80211_lock);
		post(EVENT_ASSOC_DONE, NULL, 0);
		break;
	case HAKIOS_STA_LINK: {
		struct apple80211_link_changed link = { .down = status != 1, .involuntary = status != 1 && status != 0,
			                                .reason = status != 1 && status != 0 ? 4 : 0 };      /* (4: gone, not asked) */
		struct hakios_sta_state *state = kalloc_data(sizeof(*state), Z_WAITOK | Z_ZERO);

		if (state != NULL) {
			hakios_sta_state(state);
			link.rssi = status == 1 ? state->bss.rssi : 0;
			kfree_data(state, sizeof(*state));
		}
		post(EVENT_SSID_CHANGED, NULL, 0);
		post(EVENT_BSSID_CHANGED, NULL, 0);
		post(EVENT_LINK_CHANGED, &link, sizeof(link));
		if (status == 1 && link.rssi < 0) {
			if (rssi_event < 0) {
				uint32_t on = 1;

				PE_parse_boot_argn("wifi_rssi_event", &on, sizeof(on));
				rssi_event = on != 0;
			}
			if (rssi_event != 0) {
				post_rssi((int16_t)link.rssi);
				if (rssi_call == NULL) {
					rssi_call = thread_call_allocate(rssi_tick, NULL);
				}
				if (rssi_call != NULL && !rssi_running) {
					uint64_t deadline;

					rssi_running = true;
					clock_interval_to_deadline(5, NSEC_PER_SEC, &deadline);
					thread_call_enter_delayed(rssi_call, deadline);
				}
			}
		}
		break;
	}
	}
}

/* ---- the requests as they arrive --------------------------------------------------------------------- */

/*
 * How often each kind of request came and how it fared: said when the run ends, because the
 * lines said along the way can be lost with the middle of a long log.
 */
static struct {
	int32_t type;
	bool set;
	unsigned times, answered;
	int last_error;
} kinds[96];
static unsigned kind_count;

static unsigned
note(const struct apple80211req *request, bool is_set, int error)
{
	unsigned i;

	lck_mtx_lock(&apple80211_lock);
	for (i = 0; i < kind_count && !(kinds[i].type == request->req_type && kinds[i].set == is_set); i++) {
	}
	if (i < sizeof(kinds) / sizeof(kinds[0])) {
		if (i == kind_count) {
			kinds[kind_count++] = (typeof(kinds[0])) { .type = request->req_type, .set = is_set };
		}
		kinds[i].times++;
		kinds[i].answered += error == 0;
		kinds[i].last_error = error != 0 ? error : kinds[i].last_error;
		i = kinds[i].times;
	} else {
		i = 0;
	}
	lck_mtx_unlock(&apple80211_lock);
	return i;
}

void
hakios_apple80211_summary(void)
{
	static bool said;

	if (said) {
		return;
	}
	said = true;
	for (unsigned i = 0; i < kind_count; i++) {
		printf("apple80211: in this run: %s %d (%s) %u times, answered %u times%s", kinds[i].set ? "set" : "get", kinds[i].type,
		    type_name(kinds[i].type), kinds[i].times, kinds[i].answered, kinds[i].last_error == 0 ? "\n" : "");
		if (kinds[i].last_error != 0) {
			printf("; the last refusal: %d%s\n", kinds[i].last_error, kinds[i].last_error == EOPNOTSUPP ? " (not built)" : "");
		}
	}
}

/* An Apple80211 request for the radio's interface, from the process that is running now. */
errno_t
hakios_apple80211_ioctl(u_long command, void *data)
{
	static unsigned said;
	struct apple80211req *request = data;
	char who[32] = "?", what[200] = "";
	bool is_set = command == SIOCSA80211;
	int error;

	if (command != SIOCSA80211 && command != SIOCGA80211) {
		return EOPNOTSUPP;
	}
	proc_selfname(who, sizeof(who));
	error = is_set ? set(request, what, sizeof(what)) : get(request);
	{
		unsigned times = note(request, is_set, error);
		/*
		 * Past the general cap, still name what the Settings page's opening
		 * turns on (bt20): every request from Preferences itself, a scan being
		 * asked for, and the first few refusals of each kind -- the bt17 page
		 * froze with the general trace already spent and the summary only at
		 * the stop, so nothing named where it stopped. Refused kinds keep
		 * being refused: 8 RATE and 57 MCS have no checked public layout and
		 * no real value at the station boundary, and 346/386/387/423 and the
		 * set 422 have neither either.
		 */
		static unsigned page_said;
		bool page = strcmp(who, "Preferences") == 0 || (is_set && request->req_type == 10) ||
		    (error == EOPNOTSUPP && times <= 4);
		if (said < 800 || (page && page_said++ < 256)) {
			said++;
			printf("apple80211: %s %s %d (%s), value %d, %u bytes%s: %s", who, is_set ? "sets" : "gets",
			    request->req_type, type_name(request->req_type), request->req_val, request->req_len,
			    what, error == 0 ? "answered\n" : error == EOPNOTSUPP ? "REFUSED\n" : "");
			if (error != 0 && error != EOPNOTSUPP) {
				printf("error %d\n", error);
			}
		}
		return error;
	}
}
