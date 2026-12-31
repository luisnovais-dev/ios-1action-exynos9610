/*
 * HakiosWLAN: the registry entries by which Darwin finds the Wi-Fi interface.
 *
 * en0 is made with the BSD interface KPI (drivers/net/hakios.net.c) and has no IOKit object behind
 * it of its own; Darwin looks for two, as IO80211Family would have made them:
 *
 *   - wifid's device is whatever service has the property IO80211InterfaceRole =
 *     "Infrastructure", and IO80211.framework binds to an interface through a service whose
 *     IOInterfaceName is the interface's name. The service has no user client, on purpose:
 *     the framework's attempt to open one fails, it says "Falling back to IOCTL path", and
 *     from then on every request is an ioctl on a socket, which drivers/wifi/hakios.apple80211.c
 *     answers.
 *   - SystemConfiguration (SCNetworkInterfaceCopyAll) lists the network interfaces it finds as
 *     objects of the class IONetworkInterface, and calls one a Wi-Fi interface when its parent
 *     is of the class IO80211Controller; type, unit, name and built-in-ness are properties of
 *     the interface, the hardware address one of the controller. configd makes a network
 *     service (DHCP and the rest) for an interface it has listed, and only an interface with a
 *     service can be the one the system routes through -- which wifid waits for after a join
 *     ("failed to become routable interface") before Settings ticks the network.
 *
 *   - MobileGestalt, which lsd asks for the Wi-Fi address of every bundle it registers, looks the
 *     address up as the property local-mac-address of the device tree's "wlan" node, as a phone
 *     has it; without that it waits, up to 5 s every time, for a service of the class
 *     IONetworkController under that node. With neither, each such question cost 5 s, and a
 *     LaunchServices database rebuilt in full (a first boot on an empty data volume) takes hours,
 *     SpringBoard waiting. (Found by the ios-sapphire port, patches 0157 and 0158, which carries
 *     this file on: github.com/Angelpro09xd/ios-sapphire, APSL 2.0.)
 *
 * So: a controller of the class IO80211Controller -- an IOEthernetController and so an
 * IONetworkController, as in IO80211Family -- under the "wlan" node (the platform when there is
 * none), the radio's address on that node as local-mac-address, and below the controller one
 * object that is both, an IONetworkInterface with wifid's properties. The classes are ours, named
 * as IO80211Family and IONetworkingFamily name theirs; none has anything but properties.
 */

#include <IOKit/IOLib.h>
#include <IOKit/IOPlatformExpert.h>
#include <IOKit/IOService.h>
#include <IOKit/IOUserClient.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <libkern/libkern.h>
#include <sys/errno.h>

#ifndef kIOMessageServicePropertyChange
#define kIOMessageServicePropertyChange  ((unsigned)0xe00001d0) /* iokit_common_msg(0x1d0) */
#endif
#include <libkern/c++/OSData.h>
#include <libkern/c++/OSNumber.h>

extern "C" void HakiosWLANStart(const char * interface, const uint8_t * address);
extern "C" void HakiosWLANSetLink(bool up);

class IONetworkController : public IOService
{
	OSDeclareDefaultStructors(IONetworkController);
};

OSDefineMetaClassAndStructors(IONetworkController, IOService);

class IOEthernetController : public IONetworkController
{
	OSDeclareDefaultStructors(IOEthernetController);
};

OSDefineMetaClassAndStructors(IOEthernetController, IONetworkController);

class IO80211Controller : public IOEthernetController
{
	OSDeclareDefaultStructors(IO80211Controller);
};

OSDefineMetaClassAndStructors(IO80211Controller, IOEthernetController);

class IONetworkInterface : public IOService
{
	OSDeclareDefaultStructors(IONetworkInterface);
};

OSDefineMetaClassAndStructors(IONetworkInterface, IOService);

class IOEthernetInterface : public IONetworkInterface
{
	OSDeclareDefaultStructors(IOEthernetInterface);
};

OSDefineMetaClassAndStructors(IOEthernetInterface, IONetworkInterface);

class IO80211Interface : public IOEthernetInterface
{
	OSDeclareDefaultStructors(IO80211Interface);
};

OSDefineMetaClassAndStructors(IO80211Interface, IOEthernetInterface);

class HakiosWLAN : public IO80211Interface
{
	OSDeclareDefaultStructors(HakiosWLAN);

public:
	virtual IOReturn newUserClient(task_t owningTask, void * securityID, UInt32 type, OSDictionary * properties,
	    IOUserClient ** handler) APPLE_KEXT_OVERRIDE;
};

OSDefineMetaClassAndStructors(HakiosWLAN, IO80211Interface);

/* There is none (see the top); that somebody asked shows that the service was found. */
IOReturn
HakiosWLAN::newUserClient(task_t owningTask, void * securityID, UInt32 type, OSDictionary * properties, IOUserClient ** handler)
{
	static unsigned said;

	if (said++ < 8) {
		IOLog("HakiosWLAN: a user client of type %u is asked for: there is none\n", (unsigned) type);
	}
	return kIOReturnUnsupported;
}

/* attach, start, register: the service, or NULL */
static IOService *
publish(IOService * service, IOService * provider, const char * name)
{
	if (service == NULL || !service->attach(provider)) {
		OSSafeReleaseNULL(service);
		return NULL;
	}
	service->setName(name);
	if (!service->start(provider)) {
		service->detach(provider);
		service->release();
		return NULL;
	}
	service->registerService();
	return service;
}

static IO80211Controller * g_controller;
static HakiosWLAN * g_wlan;

/*
 * configd only starts DHCP for an IONetworkInterface whose controller reports an active link
 * (hakios.wlan.cpp header: "failed to become routable interface"). BSD IFF_UP alone is not enough:
 * scsc20 had link up, RX, and no TX at all.
 */
extern "C" boolean_t ml_get_interrupts_enabled(void);

void
HakiosWLANSetLink(bool up)
{
	UInt32 status = up ? 0x1u | 0x2u : 0x1u;        /* kIONetworkLinkValid | Active */
	OSNumber * number;
	bool notify;

	/*
	 * scsc21 panicked on the way back to the loader: "Console I/O from interrupt-disabled context"
	 * (serial_console.c:168) from IOLog/messageClients here. setProperty only; notify when IRQs are on.
	 */
	/* setProperty/messageClients also print; skip the whole update if IRQs are off (loader return). */
	if (ml_get_interrupts_enabled() == 0) {
		return;
	}
	notify = true;
	if (g_controller != NULL && (number = OSNumber::withNumber((unsigned long long) status, 32)) != NULL) {
		g_controller->setProperty("IOLinkStatus", number);
		number->release();
		if (notify) {
			g_controller->messageClients(kIOMessageServicePropertyChange);
		}
	}
	if (g_wlan != NULL && (number = OSNumber::withNumber(up ? 1ull : 0ull, 32)) != NULL) {
		g_wlan->setProperty("IOInterfaceState", number);
		number->release();
		if (notify) {
			g_wlan->messageClients(kIOMessageServicePropertyChange);
		}
	}
}

/* Once, when the interface of a radio exists. */
void
HakiosWLANStart(const char * interface, const uint8_t * address)
{
	IOService * platform = IOService::getPlatform();
	OSDictionary * match = IOService::nameMatching("wlan");
	IOService * node = match != NULL ? IOService::copyMatchingService(match) : NULL;   /* the device tree's */
	IO80211Controller * controller = OSTypeAlloc(IO80211Controller);
	HakiosWLAN * wlan = OSTypeAlloc(HakiosWLAN);
	OSData * mac;
	OSNumber * number;

	if (platform == NULL || controller == NULL || wlan == NULL || !controller->init() || !wlan->init()) {
		OSSafeReleaseNULL(controller);
		OSSafeReleaseNULL(wlan);
		OSSafeReleaseNULL(node);
		OSSafeReleaseNULL(match);
		IOLog("HakiosWLAN: cannot create the services\n");
		return;
	}
	if ((mac = OSData::withBytes(address, 6)) != NULL) {
		controller->setProperty("IOMACAddress", mac);
		if (node != NULL) {
			node->setProperty("local-mac-address", mac);     /* where MobileGestalt reads it first */
		}
		mac->release();
	}
	controller->setProperty("IOBuiltin", true);
	OSSafeReleaseNULL(match);
	controller = (IO80211Controller *) publish(controller, node != NULL ? node : platform, "HakiosWLANController");
	OSSafeReleaseNULL(node);
	if (controller == NULL) {
		wlan->release();
		IOLog("HakiosWLAN: the controller did not start\n");
		return;
	}
	g_controller = controller;

	wlan->setProperty("IOInterfaceName", interface);
	wlan->setProperty("BSD Name", interface);
	wlan->setProperty("IOInterfaceNamePrefix", "en");
	if ((number = OSNumber::withNumber(0x47ULL, 32)) != NULL) {     /* IFT_IEEE80211: configd's Wi-Fi, not Ethernet */
		wlan->setProperty("IOInterfaceType", number);
		number->release();
	}
	if ((number = OSNumber::withNumber((unsigned long long) (interface[2] - '0'), 32)) != NULL) {
		wlan->setProperty("IOInterfaceUnit", number);
		number->release();
	}
	if ((number = OSNumber::withNumber(1500ULL, 32)) != NULL) {
		wlan->setProperty("IOMaxTransferUnit", number);
		number->release();
	}
	if ((number = OSNumber::withNumber(6ULL, 32)) != NULL) {
		wlan->setProperty("IOMediaAddressLength", number);
		number->release();
	}
	if ((number = OSNumber::withNumber(14ULL, 32)) != NULL) {
		wlan->setProperty("IOMediaHeaderLength", number);
		number->release();
	}
	wlan->setProperty("IOBuiltin", true);
	wlan->setProperty("IOPrimaryInterface", true);
	wlan->setProperty("IO80211InterfaceRole", "Infrastructure");
	{
		OSDictionary * data = OSDictionary::withCapacity(1);

		if (data != NULL) {
			wlan->setProperty("IONetworkData", data);
			data->release();
		}
	}
	if (publish(wlan, controller, interface) == NULL) {             /* registry name en0, as IONetworkingFamily */
		IOLog("HakiosWLAN: the service did not start\n");
	} else {
		g_wlan = wlan;
		wlan->release();
	}
	controller->release();
}

/* ---- AirDrop/AWDL stub (boot-arg awdl_stub=1): AirLink service and its user client ---- */

/*
 * The shape is the ios-hyper's BoardAWDL.cpp (BSD-2-Clause-Patent, from OneiOS/brunostjohn;
 * docs/troika/REFERENCIAS.md): a service with IO80211InterfaceRole "AirLink", a user client
 * with a 64 KiB event ring, and selector 0 passing an Apple80211 get through. The class keeps
 * our own name, as theirs keeps theirs (BoardAWDLUserClient): what lets wifip2pd open it is
 * the NativeSandboxGrantProcess property below, not the class name -- the classes its
 * entitlement lists (IO80211AsyncEventUserClient, IO80211P2PDaemonUserClient and kin) are
 * Apple's own, and no working port is known to borrow one of those names.
 */
extern "C" int HakiosAWDLGet(int32_t type, int32_t *value, uint8_t *buffer, uint32_t *length, uint32_t capacity);

#define HAKIOS_AWDL_RING_SIZE   (64 * 1024)

class HakiosAWDLUserClient : public IOUserClient
{
	OSDeclareDefaultStructors(HakiosAWDLUserClient);

public:
	virtual bool start(IOService *provider) APPLE_KEXT_OVERRIDE;
	virtual void free() APPLE_KEXT_OVERRIDE;
	virtual IOReturn clientClose() APPLE_KEXT_OVERRIDE;
	virtual IOReturn clientMemoryForType(UInt32 type, IOOptionBits *options, IOMemoryDescriptor **memory) APPLE_KEXT_OVERRIDE;
	virtual IOReturn externalMethod(uint32_t selector, IOExternalMethodArguments *arguments,
	    IOExternalMethodDispatch *dispatch, OSObject *target, void *reference) APPLE_KEXT_OVERRIDE;

private:
	IOReturn passthrough(IOExternalMethodArguments *arguments);

	IOBufferMemoryDescriptor *fRing, *fState;
};

OSDefineMetaClassAndStructors(HakiosAWDLUserClient, IOUserClient);

bool
HakiosAWDLUserClient::start(IOService *provider)
{
	const IOOptionBits options = (IOOptionBits)kIODirectionInOut | (IOOptionBits)kIOMemoryKernelUserShared;

	if (!IOUserClient::start(provider)) {
		return false;
	}
	fRing = IOBufferMemoryDescriptor::withOptions(options, HAKIOS_AWDL_RING_SIZE, PAGE_SIZE);
	fState = IOBufferMemoryDescriptor::withOptions(options, PAGE_SIZE, PAGE_SIZE);
	if (fRing == NULL || fState == NULL) {
		OSSafeReleaseNULL(fRing);
		OSSafeReleaseNULL(fState);
		stop(provider);
		return false;
	}
	bzero(fState->getBytesNoCopy(), PAGE_SIZE);
	return true;
}

void
HakiosAWDLUserClient::free()
{
	OSSafeReleaseNULL(fRing);
	OSSafeReleaseNULL(fState);
	IOUserClient::free();
}

IOReturn
HakiosAWDLUserClient::clientClose()
{
	terminate();
	return kIOReturnSuccess;
}

IOReturn
HakiosAWDLUserClient::clientMemoryForType(UInt32 type, IOOptionBits *options, IOMemoryDescriptor **memory)
{
	IOBufferMemoryDescriptor *md = type == 1 ? fRing : type == 2 ? fState : NULL;

	if (md == NULL) {
		return kIOReturnBadArgument;
	}
	md->retain();
	*memory = md;
	*options = type == 1 ? kIOMapReadOnly : 0;
	return kIOReturnSuccess;
}

/*
 * Selector 0: an Apple80211 get passed through, in the form the ios-hyper's BoardAWDL
 * describes (BSD-2-Clause-Patent): the input begins with the ioctl number (SIOCGA80211)
 * and ends with a 0x28-byte trailer carrying the request's type at +0x10 and its value at
 * +0x14; the answer is the output. Answered by get_awdl() in hakios.apple80211.c, the same
 * answers the awdl0 ioctls get.
 */
IOReturn
HakiosAWDLUserClient::passthrough(IOExternalMethodArguments *arguments)
{
	uint32_t size = arguments->structureInputDescriptor != NULL ?
	    (uint32_t)arguments->structureInputDescriptor->getLength() : arguments->structureInputSize;
	uint8_t head[8], trailer[0x28], out[512];
	uint32_t command = 0, length = 0, capacity;
	int32_t type = 0, value = 0;

	if (size < 0x30 + 8 || size > 0x40000 || arguments->structureOutput == NULL) {
		return kIOReturnBadArgument;
	}
	if (arguments->structureInputDescriptor != NULL) {
		IOMemoryDescriptor *md = arguments->structureInputDescriptor;
		bool ok;

		if (md->prepare() != kIOReturnSuccess) {
			return kIOReturnVMError;
		}
		ok = md->readBytes(0, head, 8) == 8 && md->readBytes(size - 0x28, trailer, 0x28) == 0x28;
		md->complete();
		if (!ok) {
			return kIOReturnVMError;
		}
	} else {
		memcpy(head, arguments->structureInput, 8);
		memcpy(trailer, (const uint8_t *)arguments->structureInput + size - 0x28, 0x28);
	}
	memcpy(&command, head, 4);
	memcpy(&type, trailer + 0x10, 4);
	memcpy(&value, trailer + 0x14, 4);
	if (command != 0xc02869c9u) {           /* SIOCGA80211 */
		return kIOReturnUnsupported;
	}
	bzero(out, sizeof(out));
	capacity = arguments->structureOutputSize < sizeof(out) ? arguments->structureOutputSize : sizeof(out);
	if (HakiosAWDLGet(type, &value, out, &length, capacity) != 0) {
		return kIOReturnUnsupported;
	}
	memcpy(arguments->structureOutput, out, length);
	arguments->structureOutputSize = length;
	return kIOReturnSuccess;
}

IOReturn
HakiosAWDLUserClient::externalMethod(uint32_t selector, IOExternalMethodArguments *arguments,
    IOExternalMethodDispatch *dispatch, OSObject *target, void *reference)
{
	static unsigned said;

	if (said++ < 24) {
		IOLog("HakiosAWDL: selector %u\n", selector);
	}
	switch (selector) {
	case 0:                                 /* Apple80211 get passthrough */
		return passthrough(arguments);
	case 1:
	case 5:
	case 7:                                 /* use user client? / events? / DriverKit? */
		if (arguments->structureOutput == NULL || arguments->structureOutputSize < 1) {
			return kIOReturnBadArgument;
		}
		*(uint8_t *)arguments->structureOutput = (uint8_t)(selector == 5);
		arguments->structureOutputSize = 1;
		return kIOReturnSuccess;
	case 3:
	case 4:                                 /* start/stop watching the event ring: no events yet */
		return kIOReturnSuccess;
	case 2:                                 /* async wake-up reference: accepted, never fired in the stub */
		return kIOReturnSuccess;
	default:
		return kIOReturnUnsupported;
	}
}

class HakiosAWDLInterface : public IOService
{
	OSDeclareDefaultStructors(HakiosAWDLInterface);

public:
	virtual IOReturn newUserClient(task_t task, void *security, UInt32 type, OSDictionary *properties,
	    IOUserClient **handler) APPLE_KEXT_OVERRIDE;
};

OSDefineMetaClassAndStructors(HakiosAWDLInterface, IOService);

IOReturn
HakiosAWDLInterface::newUserClient(task_t task, void *security, UInt32 type, OSDictionary *properties,
    IOUserClient **handler)
{
	HakiosAWDLUserClient *client;

	if (type != 0) {
		return kIOReturnBadArgument;
	}
	client = OSTypeAlloc(HakiosAWDLUserClient);
	if (client == NULL || !client->initWithTask(task, security, type, properties)) {
		OSSafeReleaseNULL(client);
		return kIOReturnNoMemory;
	}
	if (!client->attach(this)) {
		client->release();
		return kIOReturnError;
	}
	if (!client->start(this)) {
		client->detach(this);
		client->release();
		return kIOReturnError;
	}
	*handler = client;
	IOLog("HakiosAWDL: user client opened\n");
	return kIOReturnSuccess;
}

static HakiosAWDLInterface *g_awdl;

extern "C" int
HakiosAWDLStart(const char *name, const uint8_t *mac)
{
	IOService *platform = IOService::getPlatform();
	HakiosAWDLInterface *s;
	OSNumber *n;
	OSData *m;
	const char *ifname = name != NULL ? name : "awdl0";

	if (g_awdl != NULL) {
		return 0;
	}
	s = OSTypeAlloc(HakiosAWDLInterface);
	if (s == NULL || platform == NULL || !s->init()) {
		OSSafeReleaseNULL(s);
		return ENOMEM;
	}
	s->setName(ifname);
	s->setProperty("IOInterfaceName", ifname);
	s->setProperty("BSD Name", ifname);
	s->setProperty("IOInterfaceNamePrefix", "awdl");
	s->setProperty("IO80211InterfaceRole", "AirLink");
	s->setProperty("IO80211VirtualInterfaceRole", "AirLink");
	s->setProperty("NativeSandboxGrantProcess", "wifip2pd,wifid");
	if ((n = OSNumber::withNumber(0ULL, 32)) != NULL) {
		s->setProperty("IOInterfaceUnit", n);
		n->release();
	}
	if ((n = OSNumber::withNumber(6ULL, 32)) != NULL) {
		s->setProperty("IOInterfaceType", n);
		n->release();
	}
	if (mac != NULL && (m = OSData::withBytes(mac, 6)) != NULL) {
		s->setProperty("IOMACAddress", m);
		m->release();
	}
	if (!s->attach(platform)) {
		s->release();
		return ENODEV;
	}
	if (!s->start(platform)) {
		s->detach(platform);
		s->release();
		return ENODEV;
	}
	s->registerService();
	g_awdl = s;
	IOLog("HakiosAWDL: %s published (AirLink stub)\n", ifname);
	return 0;
}

extern "C" void
HakiosAWDLStop(void)
{
	if (g_awdl != NULL) {
		g_awdl->terminate();
		OSSafeReleaseNULL(g_awdl);
		IOLog("HakiosAWDL: AirLink stub removed\n");
	}
}
