/*
 * libhakios.mescal.dylib: sends the store's Mescal/SAP signatures to this fork's own sapd
 * (127.0.0.1:8099, core/userland/src/sapd.mm) instead of the in-process FairPlay stack, which
 * cannot work on the troika: iOS 16.5 (20F66) has no sapd at all (docs/troika/FAIRPLAY-APPSTORE.md,
 * "sapd/Mescal no 20F66"), and the FairPlay context it would ask is fail-fast in inject_store.c.
 *
 * The selector table is iPhone OS 16.5 (20F66) metadata, read from the dyld shared cache, class by
 * class (see docs/troika/FAIRPLAY-APPSTORE.md; the report lists the encodings). The method bodies
 * are this fork's own: a tiny POSIX loopback HTTP client (so the hook never re-enters AMS) and
 * fail-closed wrappers that return nil + NSError when sapd is not answering.
 *
 * Hooks (all return an object; the data ones receive the exact bytes to sign):
 *   AppleMediaServices:
 *     +[AMSMescal signatureFromData:type:bag:error:]             @48@0:8@16q24@32^@40
 *     +[AMSMescal signatureFromData:type:bagContract:error:]     @48@0:8@16q24@32^@40
 *     +[AMSMescal signatureFromData:type:bagContract:logKey:error:] @56@0:8@16q24@32@40^@48
 *     +[AMSMescal signatureUsingRequest:type:bag:error:]         @48@0:8@16q24@32^@40
 *     +[AMSMescal signatureUsingRequest:type:bagContract:error:] @48@0:8@16q24@32^@40
 *     +[AMSMescal signatureUsingRequest:type:bagContract:logKey:error:] @56@0:8@16q24@32@40^@48
 *     -[AMSMescalSession signData:bag:error:]                    @40@0:8@16@24^@32
 *     -[AMSMescalFairPlay signData:error:]                       @32@0:8@16^@24
 *   StoreServices:
 *     -[SSVFairPlaySAPSession signatureWithData:error:]          @32@0:8@16^@24
 *     -[SSVFairPlaySAPContext signData:error:]                   @32@0:8@16^@24
 *
 * Built by build.sh MESCAL=1; put in etc/inject.conf for appstored AppStore storekitd itunesstored
 * amsaccountsd akd accountsd. NOT TRIED ON A PHONE yet: host test core/tools/inject-mescal-test.sh;
 * device run is the next boot.
 */
#import <Foundation/Foundation.h>
#import <objc/message.h>
#import <objc/runtime.h>

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdarg.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static int console = -1;
static const char *who = "?";
static int sapd_port = 8099;

__attribute__((format(printf, 1, 2))) static void
say(const char *format, ...)
{
	char line[500];
	int n = snprintf(line, sizeof(line), "hakios-mescal: %s: ", who);
	va_list arguments;

	va_start(arguments, format);
	vsnprintf(line + n, sizeof(line) - (size_t)n - 1, format, arguments);
	va_end(arguments);
	n = (int)strlen(line);
	line[n++] = '\n';
	(void)write(console >= 0 ? console : 2, line, (size_t)n);
}

/*
 * POST body to sapd's /sign on 127.0.0.1 and return its raw signature, or nil with a short reason.
 * Short timeouts: a missing daemon must fail closed, never pin the caller (iAuth issue #16).
 */
static NSData *
sapd_sign(NSData *body, NSString **reason)
{
	const char *bytes = (const char *)body.bytes;
	const size_t length = body.length;
	if (bytes == NULL && length != 0) {
		*reason = @"sapd: body without bytes";
		return nil;
	}
	int fd = socket(AF_INET, SOCK_STREAM, 0);
	if (fd < 0) {
		*reason = [NSString stringWithFormat:@"sapd: socket: %s", strerror(errno)];
		return nil;
	}
	struct sockaddr_in address;
	memset(&address, 0, sizeof(address));
	address.sin_family = AF_INET;
	address.sin_port = htons((uint16_t)sapd_port);
	address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	if (connect(fd, (struct sockaddr *)&address, sizeof(address)) != 0) {
		*reason = [NSString stringWithFormat:@"sapd: connect 127.0.0.1:%d: %s", sapd_port, strerror(errno)];
		close(fd);
		return nil;
	}
	struct timeval timeout = {20, 0};
	setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
	setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));

	char header[512];
	int n = snprintf(header, sizeof(header),
	                 "POST /sign HTTP/1.1\r\nHost: 127.0.0.1:%d\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n",
	                 sapd_port, length);
	size_t off = 0;
	size_t total = (size_t)n + length;
	while (off < total) {
		const char *source;
		size_t piece;
		if (off < (size_t)n) {
			source = header + off;
			piece = (size_t)n - off;
		} else {
			source = bytes + (off - (size_t)n);
			piece = length - (off - (size_t)n);
		}
		ssize_t written = send(fd, source, piece, 0);
		if (written <= 0) {
			*reason = [NSString stringWithFormat:@"sapd: send: %s", strerror(errno)];
			close(fd);
			return nil;
		}
		off += (size_t)written;
	}
	NSMutableData *response = [NSMutableData data];
	char chunk[4096];
	for (;;) {
		ssize_t got = recv(fd, chunk, sizeof(chunk), 0);
		if (got <= 0) break;
		[response appendBytes:chunk length:(NSUInteger)got];
	}
	close(fd);
	const char *responseBytes = (const char *)response.bytes;
	const size_t responseLength = response.length;
	const char *separator = NULL;
	for (size_t i = 0; i + 3 < responseLength; i++) {
		if (responseBytes[i] == '\r' && responseBytes[i + 1] == '\n' && responseBytes[i + 2] == '\r' &&
		    responseBytes[i + 3] == '\n') {
			separator = responseBytes + i;
			break;
		}
	}
	if (separator == NULL) {
		*reason = @"sapd: malformed answer";
		return nil;
	}
	const char *bodyStart = separator + 4;
	const size_t bodyLength = responseLength - (size_t)(bodyStart - responseBytes);
	char statusLine[64] = "";
	const char *lineEnd = strstr(responseBytes, "\r\n");
	if (lineEnd != NULL) {
		size_t count = (size_t)(lineEnd - responseBytes);
		if (count >= sizeof(statusLine)) count = sizeof(statusLine) - 1;
		memcpy(statusLine, responseBytes, count);
		statusLine[count] = 0;
	}
	int status = 0;
	if (sscanf(statusLine, "HTTP/%*s %d", &status) != 1) status = 0;
	if (status != 200) {
		NSString *detail = [[NSString alloc] initWithBytes:bodyStart
		                                            length:bodyLength
		                                          encoding:NSUTF8StringEncoding];
		if (detail.length > 160) detail = [detail substringToIndex:160];
		*reason = [NSString stringWithFormat:@"sapd: %s%s%@", statusLine, detail.length ? " " : "", detail ?: @""];
		return nil;
	}
	if (bodyLength == 0) {
		*reason = @"sapd: empty signature";
		return nil;
	}
	return [NSData dataWithBytes:bodyStart length:bodyLength];
}

static id
sign_data(NSData *data, NSError **error)
{
	if (![data isKindOfClass:[NSData class]]) {
		if (error != NULL) {
			*error = [NSError errorWithDomain:@"com.hakios.mescal"
			                             code:1
			                         userInfo:@{NSLocalizedDescriptionKey : @"sapd: argument is not NSData"}];
		}
		return nil;
	}
	NSString *reason = nil;
	NSData *signature = sapd_sign(data, &reason);
	if (signature == nil) {
		say("sign(%lu bytes) failed: %s", (unsigned long)data.length, reason.UTF8String);
		if (error != NULL) {
			*error = [NSError errorWithDomain:@"com.hakios.mescal" code:2
			                         userInfo:@{NSLocalizedDescriptionKey : reason ?: @"sapd: failed"}];
		}
		return nil;
	}
	say("sign(%lu bytes) -> %lu bytes", (unsigned long)data.length, (unsigned long)signature.length);
	return signature;
}

static NSData *
request_body(id request)
{
	if (request == nil) return [NSData data];
	if ([request respondsToSelector:@selector(HTTPBody)]) {
		id body = [request performSelector:@selector(HTTPBody)];
		if ([body isKindOfClass:[NSData class]]) return body;
	}
	return [NSData data];
}

// ---- hook entry points (exact 20F66 argument shapes) ----

static id
our_signature_from_data_bag(id self, SEL cmd, id data, long type, id bag, id *error)
{
	(void)self;
	(void)cmd;
	(void)type;
	(void)bag;
	return sign_data((NSData *)data, (NSError **)error);
}

static id
our_signature_from_data_contract(id self, SEL cmd, id data, long type, id contract, id *error)
{
	(void)self;
	(void)cmd;
	(void)type;
	(void)contract;
	return sign_data((NSData *)data, (NSError **)error);
}

static id
our_signature_from_data_logkey(id self, SEL cmd, id data, long type, id contract, id logKey, id *error)
{
	(void)self;
	(void)cmd;
	(void)type;
	(void)contract;
	(void)logKey;
	return sign_data((NSData *)data, (NSError **)error);
}

static id
our_signature_using_request_bag(id self, SEL cmd, id request, long type, id bag, id *error)
{
	(void)self;
	(void)cmd;
	(void)type;
	(void)bag;
	return sign_data(request_body(request), (NSError **)error);
}

static id
our_signature_using_request_contract(id self, SEL cmd, id request, long type, id contract, id *error)
{
	(void)self;
	(void)cmd;
	(void)type;
	(void)contract;
	return sign_data(request_body(request), (NSError **)error);
}

static id
our_signature_using_request_logkey(id self, SEL cmd, id request, long type, id contract, id logKey, id *error)
{
	(void)self;
	(void)cmd;
	(void)type;
	(void)contract;
	(void)logKey;
	return sign_data(request_body(request), (NSError **)error);
}

static id
our_session_sign_data(id self, SEL cmd, id data, id bag, id *error)
{
	(void)self;
	(void)cmd;
	(void)bag;
	return sign_data((NSData *)data, (NSError **)error);
}

static id
our_fairplay_sign_data(id self, SEL cmd, id data, id *error)
{
	(void)self;
	(void)cmd;
	return sign_data((NSData *)data, (NSError **)error);
}

static IMP
swizzle(const char *class_name, const char *selector, IMP ours)
{
	Class cls = objc_getClass(class_name);
	SEL sel = sel_registerName(selector);
	Method method = cls ? class_getInstanceMethod(cls, sel) : NULL;

	if (method == NULL && cls != NULL) {
		method = class_getClassMethod(cls, sel);
	}
	if (method == NULL) {
		say("[%s %s] not found: left alone", class_name, selector);
		return NULL;
	}
	char type[8] = "";
	method_getReturnType(method, type, sizeof(type));
	if (type[0] != '@') {
		say("[%s %s] returns \"%s\", not an object: left alone", class_name, selector, type);
		return NULL;
	}
	return method_setImplementation(method, ours);
}

/* Exported so the host test can install after its fake classes exist; the constructor runs it too. */
void
hakios_mescal_install(void)
{
	static const char *targets[] = {"appstored", "AppStore", "storekitd", "itunesstored",
	                                "accountsd", "amsaccountsd", "akd"};
	const char *name = getprogname();
	bool ours = false;

	if (name == NULL) return;
	for (size_t i = 0; i < sizeof(targets) / sizeof(targets[0]); i++) {
		if (strcmp(name, targets[i]) == 0) {
			ours = true;
			break;
		}
	}
	if (!ours) return;
	const char *port = getenv("HAKIOS_SAPD_PORT");
	if (port != NULL && *port != 0) sapd_port = atoi(port);
	who = name;
	console = open("/dev/console", O_WRONLY | O_NOCTTY);
	say("in (sapd 127.0.0.1:%d)", sapd_port);
	if (swizzle("AMSMescal", "signatureFromData:type:bag:error:", (IMP)our_signature_from_data_bag) != NULL)
		say("[AMSMescal signatureFromData:type:bag:error:] replaced");
	if (swizzle("AMSMescal", "signatureFromData:type:bagContract:error:",
	            (IMP)our_signature_from_data_contract) != NULL)
		say("[AMSMescal signatureFromData:type:bagContract:error:] replaced");
	if (swizzle("AMSMescal", "signatureFromData:type:bagContract:logKey:error:",
	            (IMP)our_signature_from_data_logkey) != NULL)
		say("[AMSMescal signatureFromData:type:bagContract:logKey:error:] replaced");
	if (swizzle("AMSMescal", "signatureUsingRequest:type:bag:error:",
	            (IMP)our_signature_using_request_bag) != NULL)
		say("[AMSMescal signatureUsingRequest:type:bag:error:] replaced");
	if (swizzle("AMSMescal", "signatureUsingRequest:type:bagContract:error:",
	            (IMP)our_signature_using_request_contract) != NULL)
		say("[AMSMescal signatureUsingRequest:type:bagContract:error:] replaced");
	if (swizzle("AMSMescal", "signatureUsingRequest:type:bagContract:logKey:error:",
	            (IMP)our_signature_using_request_logkey) != NULL)
		say("[AMSMescal signatureUsingRequest:type:bagContract:logKey:error:] replaced");
	if (swizzle("AMSMescalSession", "signData:bag:error:", (IMP)our_session_sign_data) != NULL)
		say("[AMSMescalSession signData:bag:error:] replaced");
	if (swizzle("AMSMescalFairPlay", "signData:error:", (IMP)our_fairplay_sign_data) != NULL)
		say("[AMSMescalFairPlay signData:error:] replaced");
	if (swizzle("SSVFairPlaySAPSession", "signatureWithData:error:", (IMP)our_fairplay_sign_data) != NULL)
		say("[SSVFairPlaySAPSession signatureWithData:error:] replaced");
	if (swizzle("SSVFairPlaySAPContext", "signData:error:", (IMP)our_fairplay_sign_data) != NULL)
		say("[SSVFairPlaySAPContext signData:error:] replaced");
}

__attribute__((constructor)) static void
hakios_mescal_init(void)
{
	hakios_mescal_install();
}
