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
static IMP original_using_request_bag;
static IMP original_using_request_contract;
static IMP original_using_request_logkey;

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
sign_data(NSData *data, NSError **error, const char *hook)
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
		say("%s sign(%lu bytes) failed: %s", hook, (unsigned long)data.length, reason.UTF8String);
		if (error != NULL) {
			*error = [NSError errorWithDomain:@"com.hakios.mescal" code:2
			                         userInfo:@{NSLocalizedDescriptionKey : reason ?: @"sapd: failed"}];
		}
		return nil;
	}
	say("%s sign(%lu bytes) -> %lu bytes", hook, (unsigned long)data.length, (unsigned long)signature.length);
	return signature;
}

/* The bytes the request will send. If AMS built the body as a stream (HTTPBody nil, HTTPBodyStream
 * set), read it once and move it to HTTPBody: the same bytes go out and the signature covers them.
 * Only the host and path of the URL are logged; queries can carry tokens. */
static NSData *
request_body(id request, const char **description)
{
	static char label[256];
	label[0] = 0;
	if (request == nil) {
		*description = "nil";
		return [NSData data];
	}
	NSString *method = @"?";
	NSString *host = @"?";
	NSString *path = @"";
	if ([request respondsToSelector:@selector(HTTPMethod)]) {
		id value = [request performSelector:@selector(HTTPMethod)];
		if ([value isKindOfClass:[NSString class]] && ((NSString *)value).length > 0) method = value;
	}
	if ([request respondsToSelector:@selector(URL)]) {
		id value = [request performSelector:@selector(URL)];
		if ([value isKindOfClass:[NSURL class]]) {
			NSURL *url = value;
			host = url.host.length ? url.host : @"?";
			path = url.path.length ? url.path : @"";
		}
	}
	NSData *body = nil;
	if ([request respondsToSelector:@selector(HTTPBody)]) {
		id value = [request performSelector:@selector(HTTPBody)];
		if ([value isKindOfClass:[NSData class]]) body = value;
	}
	if (body == nil && [request respondsToSelector:@selector(HTTPBodyStream)]) {
		id stream = [request performSelector:@selector(HTTPBodyStream)];
		if ([stream isKindOfClass:[NSInputStream class]]) {
			NSInputStream *input = stream;
			NSMutableData *collected = [NSMutableData data];
			unsigned char buffer[4096];
			[input open];
			for (;;) {
				NSInteger got = [input read:buffer maxLength:sizeof(buffer)];
				if (got <= 0) break;
				[collected appendBytes:buffer length:(NSUInteger)got];
			}
			[input close];
			body = collected;
			if ([request respondsToSelector:@selector(setHTTPBodyStream:)]) {
				[request performSelector:@selector(setHTTPBodyStream:) withObject:nil];
			}
			if ([request respondsToSelector:@selector(setHTTPBody:)]) {
				[request performSelector:@selector(setHTTPBody:) withObject:body];
			}
			snprintf(label, sizeof(label), "%s %s%s body-from-stream=%lu", method.UTF8String, host.UTF8String,
			         path.UTF8String, (unsigned long)body.length);
			*description = label;
			return body;
		}
	}
	if (body == nil) body = [NSData data];
	snprintf(label, sizeof(label), "%s %s%s body=%lu", method.UTF8String, host.UTF8String, path.UTF8String,
	         (unsigned long)body.length);
	*description = label;
	return body;
}

// ---- hook entry points (exact 20F66 argument shapes) ----

static id
our_signature_from_data_bag(id self, SEL cmd, id data, long type, id bag, id *error)
{
	(void)self;
	(void)cmd;
	(void)type;
	(void)bag;
	return sign_data((NSData *)data, (NSError **)error, "signatureFromData:type:bag:");
}

static id
our_signature_from_data_contract(id self, SEL cmd, id data, long type, id contract, id *error)
{
	(void)self;
	(void)cmd;
	(void)type;
	(void)contract;
	return sign_data((NSData *)data, (NSError **)error, "signatureFromData:type:bagContract:");
}

static id
our_signature_from_data_logkey(id self, SEL cmd, id data, long type, id contract, id logKey, id *error)
{
	(void)self;
	(void)cmd;
	(void)type;
	(void)contract;
	(void)logKey;
	return sign_data((NSData *)data, (NSError **)error, "signatureFromData:type:bagContract:logKey:");
}

static id
call_original_using_request(IMP original, id self, SEL cmd, id request, long type, id bag, id *error)
{
	if (original == NULL) return nil;
	return ((id (*)(id, SEL, id, long, id, id *))original)(self, cmd, request, type, bag, error);
}

/*
 * The original AMSMescal signatureUsingRequest: computes what the request needs signed (for GETs
 * that is not necessarily the empty HTTP body the hook first assumed; fairplay-9 showed the App
 * Store calling this for sf-api-token-service and apps.mzstatic.com). Let it run first: it may
 * call signatureFromData:type:bag:error: or AMSMescalFairPlay signData:error:, both hooked here and
 * answered by sapd. If it fails (the troika has no FairPlay context), fall back to signing the
 * request body, which is the path fairplay-8/9 exercised.
 */
static id
our_signature_using_request_bag(id self, SEL cmd, id request, long type, id bag, id *error)
{
	id signature = call_original_using_request(original_using_request_bag, self, cmd, request, type, bag, error);
	if (signature != nil) {
		say("signatureUsingRequest:type:bag: original answered (%lu bytes)",
		    (unsigned long)[(NSData *)signature length]);
		return signature;
	}
	if (error != NULL) *error = nil;
	const char *where = "fallback";
	return sign_data(request_body(request, &where), (NSError **)error, where);
}

static id
our_signature_using_request_contract(id self, SEL cmd, id request, long type, id contract, id *error)
{
	id signature = call_original_using_request(original_using_request_contract, self, cmd, request, type, contract, error);
	if (signature != nil) {
		say("signatureUsingRequest:type:bagContract: original answered (%lu bytes)",
		    (unsigned long)[(NSData *)signature length]);
		return signature;
	}
	if (error != NULL) *error = nil;
	const char *where = "fallback-contract";
	return sign_data(request_body(request, &where), (NSError **)error, where);
}

static id
our_signature_using_request_logkey(id self, SEL cmd, id request, long type, id contract, id logKey, id *error)
{
	id signature = call_original_using_request(original_using_request_logkey, self, cmd, request, type, contract, error);
	if (signature != nil) {
		say("signatureUsingRequest:type:bagContract:logKey: original answered (%lu bytes)",
		    (unsigned long)[(NSData *)signature length]);
		return signature;
	}
	if (error != NULL) *error = nil;
	(void)logKey;
	const char *where = "fallback-logkey";
	return sign_data(request_body(request, &where), (NSError **)error, where);
}

static id
our_session_sign_data(id self, SEL cmd, id data, id bag, id *error)
{
	(void)self;
	(void)cmd;
	(void)bag;
	return sign_data((NSData *)data, (NSError **)error, "session signData:bag:");
}

static id
our_fairplay_sign_data(id self, SEL cmd, id data, id *error)
{
	(void)self;
	(void)cmd;
	return sign_data((NSData *)data, (NSError **)error, "fairplay/SSV signData:error:");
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
	if (method_getImplementation(method) == ours) {
		return NULL;    /* already installed: keep whatever original was saved the first time */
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
	IMP captured = swizzle("AMSMescal", "signatureUsingRequest:type:bag:error:",
	                       (IMP)our_signature_using_request_bag);
	if (captured != NULL) {
		original_using_request_bag = captured;
		say("[AMSMescal signatureUsingRequest:type:bag:error:] replaced (original first, body fallback)");
	}
	captured = swizzle("AMSMescal", "signatureUsingRequest:type:bagContract:error:",
	                   (IMP)our_signature_using_request_contract);
	if (captured != NULL) {
		original_using_request_contract = captured;
		say("[AMSMescal signatureUsingRequest:type:bagContract:error:] replaced (original first, body fallback)");
	}
	captured = swizzle("AMSMescal", "signatureUsingRequest:type:bagContract:logKey:error:",
	                   (IMP)our_signature_using_request_logkey);
	if (captured != NULL) {
		original_using_request_logkey = captured;
		say("[AMSMescal signatureUsingRequest:type:bagContract:logKey:error:] replaced (original first, body fallback)");
	}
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
