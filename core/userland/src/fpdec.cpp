/*
 * fpdec: on-device offline FairPlay helper for the App Store install path, loopback only
 * (127.0.0.1:6968). Written from scratch for this fork; the decrypt engine it calls is the
 * MIT-licensed iOSStore subset vendored under userland/vendor/iosstore-fairplay
 * (pin 9883225cbacb7af257477d009eaa2ef1dda2abba, see its README/LICENSE/THIRD_PARTY_NOTICES).
 *
 * Facts and the HTTP shape are adapted, with credit, from tiann/iauth's idroid-fairplayd
 * (GPL-3.0, commit 9e2a1e3) and akshaynexus/OneiOS's oneios-fairplayd; no GPL code is copied.
 * This is NOT a replacement for Apple's fairplayd.H2: it is a local helper the future
 * compatibility hooks call before/while appstored installs a FairPlay-protected IPA.
 *
 * Commands (CLI):
 *   fpdec --state DIR status
 *   fpdec --state DIR import FILE [--replace]      (.fpauth IPATFPA1, or exactly 16 raw bytes)
 *   fpdec --state DIR decrypt IN.ipa OUT.ipa [--report FILE] [--force]
 *   fpdec --state DIR erase
 *   fpdec --state DIR serve [--port N]             loopback HTTP only, default port 6968
 *
 * HTTP (127.0.0.1 only): GET /v1/fairplay/status, POST /v1/fairplay/import, POST /v1/fairplay/erase,
 * GET /v1/fairplay/verified?sha256=<hex> (whether a freshly decrypted output hash is still within its
 * 15-minute window; the future installd hook uses it to accept only what fpdec just verified).
 *
 * The .fpauth or the 16-byte credential is private material from the owner's own devices:
 * it is copied 0600 into <state>/fairplay/ (0700 dir) and never printed, logged, or committed.
 * The input IPA is never modified (the engine writes a new output file).
 */
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include <ctime>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

#include "core/error.h"
#include "core/fs.h"
#include "core/json.h"
#include "fairplay/fairplay_api.h"
#include "fairplay/fairplay_credential.h"

using ipa::Bytes;
using ipa::BytesView;
using ipa::Json;

namespace {

constexpr int kDefaultPort = 6968;
constexpr const char *kStateFile = "fairplay";
constexpr const char *kVersion = "fpdec-1";
constexpr long kVerifiedTtlSeconds = 900;   /* 15 minutes, the window iAuth uses; not a device-proven value */

[[noreturn]] void usage() {
    std::fprintf(stderr,
                 "usage: fpdec --state DIR (status | import FILE [--replace] | decrypt IN OUT [--report F] "
                 "[--force] | erase | serve [--port N])\n");
    std::exit(2);
}

std::string state_dir(const std::string &dir) { return ipa::fs::join(dir, kStateFile); }

bool file_exists(const std::string &p) {
    try {
        return ipa::fs::exists(p);
    } catch (...) {
        return false;
    }
}

Json status_json(const std::string &dir) {
    std::string base = state_dir(dir);
    bool auth_avail = false;
    std::string auth_error;
    try {
        auth_avail = ipa::fairplay::authorization_saved_available(dir);
    } catch (const ipa::Error &e) {
        auth_error = e.message();
    }
    size_t creds = 0;
    try {
        creds = ipa::fairplay::credentials_saved_load(dir).size();
    } catch (...) {
    }
    Json j = Json::object({
        {"ok", true},
        {"version", kVersion},
        {"presentation", "loopback-only"},
        {"state_dir", base},
        {"authorization", auth_avail},
        {"credentials", static_cast<uint64_t>(creds)},
        {"can_decrypt", auth_avail || creds > 0},
    });
    if (!auth_error.empty()) j["authorization_error"] = auth_error;
    return j;
}

// Reads an imported file bounded and private: 16 raw bytes or an IPATFPA1 export.
Bytes read_import(const std::string &path) {
    std::string real = ipa::fs::canonicalize(path);
    if (real.rfind("/", 0) != 0) throw ipa::Error("import path must be absolute after canonicalization");
    auto meta = ipa::fs::metadata(real);
    if (!meta || !meta->is_file()) throw ipa::Error("import is not a regular file");
    if (meta->size == 0 || meta->size > (2u * 1024u * 1024u) + 64u) throw ipa::Error("import size out of range");
    return ipa::fs::read_file(real);
}

std::string do_import(const std::string &dir, const std::string &path, bool replace) {
    Bytes data = read_import(path);
    bool is_auth = data.size() >= 8 && std::memcmp(data.data(), "IPATFPA1", 8) == 0;
    if (data.size() != ipa::fairplay::kCredentialBytes && !is_auth)
        throw ipa::Error("import is neither a 16-byte credential nor an IPATFPA1 authorization");
    /*
     * The engine's authorization reader requires the INPUT's parent directory to be 0700 (and the
     * file private). The caller's file may live in a world-readable share (e.g. /redwood/share/fp),
     * so copy it into a private staging file under <state>/fairplay/staging/ (0700) first. The
     * engine's state root is <dir> (it creates <dir>/fairplay/authorization.fpauth or credentials/).
     */
    ipa::fs::create_dir_all(dir, 0700);
    ipa::fs::set_permissions(dir, 0700);
    std::string stage_dir = ipa::fs::join(state_dir(dir), "staging");
    ipa::fs::create_dir_all(stage_dir, 0700);
    ipa::fs::set_permissions(stage_dir, 0700);
    std::string staged = ipa::fs::join(stage_dir, is_auth ? "import.fpauth" : "credential.bin");
    ipa::fs::write_file(staged, BytesView(data.data(), data.size()), 0600);
    ipa::fs::set_permissions(staged, 0600);
    std::string result;
    try {
        if (is_auth) {
            result = ipa::fairplay::authorization_import_saved(dir, staged, replace);
        } else {
            result = ipa::fairplay::credential_import_saved(dir, BytesView(data.data(), data.size()));
        }
    } catch (...) {
        (void)ipa::fs::remove_file(staged);
        throw;
    }
    (void)ipa::fs::remove_file(staged);
    return result;
}

std::string verified_path(const std::string &dir) { return ipa::fs::join(state_dir(dir), "verified.json"); }

Json verified_load(const std::string &dir) {
    std::string p = verified_path(dir);
    if (!file_exists(p)) return Json::object({});
    try {
        Json j = Json::parse(ipa::fs::read_text(p));
        return j.is_object() ? j : Json::object({});
    } catch (...) {
        return Json::object({});
    }
}

void verified_prune(Json &entries, long now) {
    if (!entries.is_object()) return;
    std::vector<std::string> expired;
    if (const auto *obj = entries.as_object()) {
        for (const auto &kv : *obj) {
            if (kv.second.is_number() && kv.second.as_i64().value_or(0) < now) expired.push_back(kv.first);
        }
    }
    for (const auto &k : expired) entries.remove(k);
}

void verified_add(const std::string &dir, const std::string &sha256, long now) {
    if (sha256.size() != 64) return;
    Json entries = verified_load(dir);
    verified_prune(entries, now);
    entries[sha256] = Json(static_cast<int64_t>(now + kVerifiedTtlSeconds));
    ipa::fs::write_atomic(verified_path(dir), ipa::view(entries.dump()), 0600);
}

Json verified_check(const std::string &dir, const std::string &sha256, long now) {
    Json entries = verified_load(dir);
    verified_prune(entries, now);
    bool ok = false;
    int64_t expires = 0;
    if (const auto *v = entries.get(sha256)) {
        expires = v->as_i64().value_or(0);
        ok = expires > now;
    }
    return Json::object({{"ok", true}, {"verified", ok},
                         {"expires_in", static_cast<int64_t>(ok ? expires - now : 0)}});
}

Json do_decrypt(const std::string &dir, const std::string &input, const std::string &output,
                const std::string &report, bool force) {
    std::string base = state_dir(dir);
    bool auth_avail = false;
    try {
        auth_avail = ipa::fairplay::authorization_saved_available(dir);
    } catch (const ipa::Error &) {
        auth_avail = false;
    }
    std::optional<std::string> report_path =
        report.empty() ? std::nullopt : std::optional<std::string>(report);
    ipa::fairplay::IpaDecryptResult result;
    std::string source;
    if (auth_avail) {
        result = ipa::fairplay::decrypt_ipa_with_authorization(
            input, output, ipa::fairplay::authorization_saved_path(dir), report_path, force);
        source = "authorization";
    } else {
        size_t creds = ipa::fairplay::credentials_saved_load(dir).size();
        if (creds == 0)
            throw ipa::Error(ipa::ErrorKind::AuthorizationMissing,
                             "no authorization or credential imported; run fpdec import first");
        result = ipa::fairplay::decrypt_ipa_with_credentials(input, output, dir, report_path, force);
        source = "credential";
    }
    if (result.plaintext_verified) {
        verified_add(dir, result.output_sha256, static_cast<long>(::time(nullptr)));
    }
    return Json::object({
        {"ok", true},
        {"source", source},
        {"encrypted_images", static_cast<uint64_t>(result.encrypted_images)},
        {"decrypted_pages", static_cast<uint64_t>(result.decrypted_pages)},
        {"output", output},
        {"output_sha256", result.output_sha256},
        {"plaintext_verified", result.plaintext_verified},
    });
}

std::string do_erase(const std::string &dir) {
    std::string base = state_dir(dir);
    size_t creds = 0;
    try {
        creds = ipa::fairplay::credentials_remove_saved(dir);
    } catch (...) {
    }
    bool removed_auth = false;
    try {
        removed_auth = ipa::fs::remove_file(ipa::fairplay::authorization_saved_path(dir));
    } catch (...) {
    }
    bool removed_verified = false;
    try {
        removed_verified = ipa::fs::remove_file(verified_path(dir));
    } catch (...) {
    }
    Json j = Json::object({{"ok", true}, {"credentials_removed", static_cast<uint64_t>(creds)},
                           {"authorization_removed", removed_auth}, {"verified_cleared", removed_verified}});
    return j.dump();
}

// ---- loopback HTTP server --------------------------------------------------------

struct Request {
    std::string method, path;
    std::vector<std::pair<std::string, std::string>> headers;
    std::string body;
};

std::string header_value(const Request &r, std::string_view name) {
    for (const auto &kv : r.headers)
        if (kv.first.size() == name.size() && strncasecmp(kv.first.data(), name.data(), name.size()) == 0)
            return kv.second;
    return "";
}

void send_all(int fd, const std::string &data) {
    size_t off = 0;
    while (off < data.size()) {
        ssize_t n = ::send(fd, data.data() + off, data.size() - off, 0);
        if (n <= 0) break;
        off += static_cast<size_t>(n);
    }
}

std::string http_reply(int status, const std::string &content_type, const std::string &body) {
    const char *reason = status == 200 ? "OK" : status == 400 ? "Bad Request"
                        : status == 404 ? "Not Found" : status == 405 ? "Method Not Allowed"
                        : status == 409 ? "Conflict" : status == 413 ? "Payload Too Large"
                        : status == 422 ? "Unprocessable Entity" : "Internal Server Error";
    return "HTTP/1.1 " + std::to_string(status) + " " + reason + "\r\n"
           "Content-Type: " + content_type + "\r\n"
           "Content-Length: " + std::to_string(body.size()) + "\r\n"
           "Connection: close\r\n"
           "Cache-Control: no-store\r\n\r\n" + body;
}

std::string json_error(int status, const std::string &error) {
    return http_reply(status, "application/json", Json::object({{"ok", false}, {"error", error}}).dump() + "\n");
}

Request read_request(int fd) {
    Request r;
    std::string buf;
    char tmp[4096];
    size_t header_end = std::string::npos;
    while (header_end == std::string::npos && buf.size() < 64 * 1024) {
        ssize_t n = ::recv(fd, tmp, sizeof(tmp), 0);
        if (n <= 0) break;
        buf.append(tmp, static_cast<size_t>(n));
        header_end = buf.find("\r\n\r\n");
    }
    if (header_end == std::string::npos) return r;
    std::string head = buf.substr(0, header_end);
    r.body = buf.substr(header_end + 4);
    size_t line_end = head.find("\r\n");
    std::string first = head.substr(0, line_end == std::string::npos ? head.size() : line_end);
    size_t sp1 = first.find(' '), sp2 = first.find(' ', sp1 + 1);
    if (sp1 == std::string::npos || sp2 == std::string::npos) return r;
    r.method = first.substr(0, sp1);
    r.path = first.substr(sp1 + 1, sp2 - sp1 - 1);
    size_t pos = line_end == std::string::npos ? head.size() : line_end + 2;
    while (pos < head.size()) {
        size_t next = head.find("\r\n", pos);
        std::string line = head.substr(pos, next == std::string::npos ? head.size() - pos : next - pos);
        size_t colon = line.find(':');
        if (colon != std::string::npos) {
            std::string k = line.substr(0, colon), v = line.substr(colon + 1);
            while (!v.empty() && (v[0] == ' ' || v[0] == '\t')) v.erase(0, 1);
            r.headers.emplace_back(k, v);
        }
        pos = next == std::string::npos ? head.size() : next + 2;
    }
    size_t clen = 0;
    try {
        clen = static_cast<size_t>(std::stoull(header_value(r, "Content-Length")));
    } catch (...) {
        clen = 0;
    }
    if (clen > 0 && clen <= 8u * 1024u * 1024u) {
        while (r.body.size() < clen) {
            ssize_t n = ::recv(fd, tmp, sizeof(tmp), 0);
            if (n <= 0) break;
            r.body.append(tmp, static_cast<size_t>(n));
        }
        if (r.body.size() > clen) r.body.resize(clen);
    }
    return r;
}

void handle_client(int fd, const std::string &dir) {
    Request r = read_request(fd);
    if (r.method.empty()) {
        send_all(fd, json_error(400, "bad request"));
        return;
    }
    std::string path_only = r.path.substr(0, r.path.find('?'));
    if (r.method == "GET" && path_only == "/v1/fairplay/status") {
        send_all(fd, http_reply(200, "application/json", status_json(dir).dump() + "\n"));
        return;
    }
    if (r.method == "POST" && path_only == "/v1/fairplay/erase") {
        send_all(fd, http_reply(200, "application/json", do_erase(dir) + "\n"));
        return;
    }
    if (r.method == "GET" && path_only == "/v1/fairplay/verified") {
        std::string sha;
        size_t q = r.path.find("sha256=");
        if (q != std::string::npos) {
            sha = r.path.substr(q + 7);
            size_t amp = sha.find('&');
            if (amp != std::string::npos) sha.resize(amp);
        }
        send_all(fd, http_reply(200, "application/json",
                                verified_check(dir, sha, static_cast<long>(::time(nullptr))).dump() + "\n"));
        return;
    }
    if (r.method == "POST" && path_only == "/v1/fairplay/import") {
        // Body is either 16 raw bytes (credential) or the IPATFPA1 export. A temporary private
        // file receives it so the engine's own validators decide.
        std::string tmp = ipa::fs::join(state_dir(dir), ".import.tmp");
        try {
            ipa::fs::create_dir_all(state_dir(dir), 0700);
            ipa::fs::set_permissions(state_dir(dir), 0700);
            ipa::fs::write_file(tmp, BytesView(reinterpret_cast<const uint8_t *>(r.body.data()), r.body.size()), 0600);
            bool replace = header_value(r, "X-Fpdec-Replace") == "1" || r.path.find("replace=1") != std::string::npos;
            std::string saved = do_import(dir, tmp, replace);
            (void)ipa::fs::remove_file(tmp);
            Json j = Json::object({{"ok", true}, {"saved", true}, {"imported", "private"}});
            send_all(fd, http_reply(200, "application/json", j.dump() + "\n"));
        } catch (const ipa::Error &e) {
            (void)ipa::fs::remove_file(tmp);
            send_all(fd, json_error(e.is(ipa::ErrorKind::AuthorizationExists) ? 409 : 422, e.message()));
        } catch (const std::exception &e) {
            (void)ipa::fs::remove_file(tmp);
            send_all(fd, json_error(500, e.what()));
        }
        return;
    }
    send_all(fd, json_error(404, "unknown path"));
}

int serve_loopback(const std::string &dir, int port) {
    int srv = ::socket(AF_INET, SOCK_STREAM, 0);
    if (srv < 0) return 1;
    int one = 1;
    ::setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<uint16_t>(port));
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);   /* 127.0.0.1 only */
    if (::bind(srv, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0) {
        std::fprintf(stderr, "fpdec: bind 127.0.0.1:%d: %s\n", port, std::strerror(errno));
        ::close(srv);
        return 1;
    }
    if (::listen(srv, 8) != 0) {
        ::close(srv);
        return 1;
    }
    std::fprintf(stderr, "fpdec: serving loopback 127.0.0.1:%d, state %s\n", port, state_dir(dir).c_str());
    signal(SIGPIPE, SIG_IGN);
    for (;;) {
        int c = ::accept(srv, nullptr, nullptr);
        if (c < 0) {
            if (errno == EINTR) continue;
            break;
        }
        handle_client(c, dir);
        ::close(c);
    }
    ::close(srv);
    return 0;
}

}  // namespace

int main(int argc, char **argv) {
    std::string dir, command, file1, file2, report;
    bool replace = false, force = false;
    int port = kDefaultPort;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (a == "--state" && i + 1 < argc) dir = argv[++i];
        else if (a == "--replace") replace = true;
        else if (a == "--force") force = true;
        else if (a == "--report" && i + 1 < argc) report = argv[++i];
        else if (a == "--port" && i + 1 < argc) port = std::atoi(argv[++i]);
        else if (a == "--version") { std::printf("%s\n", kVersion); return 0; }
        else if (command.empty()) command = a;
        else if (file1.empty()) file1 = a;
        else if (file2.empty()) file2 = a;
        else usage();
    }
    if (dir.empty() || command.empty()) usage();
    try {
        ipa::fs::create_dir_all(state_dir(dir), 0700);
        ipa::fs::set_permissions(state_dir(dir), 0700);
        if (command == "status") {
            std::printf("%s\n", status_json(dir).dump().c_str());
            return 0;
        }
        if (command == "import") {
            if (file1.empty()) usage();
            std::string saved = do_import(dir, file1, replace);
            (void)saved; /* path is private metadata; never print key material */
            std::printf("%s\n", Json::object({{"ok", true}, {"imported", true}}).dump().c_str());
            return 0;
        }
        if (command == "decrypt") {
            if (file2.empty()) usage();
            Json j = do_decrypt(dir, file1, file2, report, force);
            std::printf("%s\n", j.dump().c_str());
            return 0;
        }
        if (command == "erase") {
            std::printf("%s\n", do_erase(dir).c_str());
            return 0;
        }
        if (command == "serve") {
            return serve_loopback(dir, port);
        }
        usage();
    } catch (const ipa::Error &e) {
        std::printf("%s\n", Json::object({{"ok", false}, {"error", e.message()}, {"full", e.full()}}).dump().c_str());
        return 1;
    } catch (const std::exception &e) {
        std::printf("%s\n", Json::object({{"ok", false}, {"error", e.what()}}).dump().c_str());
        return 1;
    }
    return 0;
}
