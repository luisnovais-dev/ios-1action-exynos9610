// gsa-probe-adi.cpp: host-side ADI provisioning for core/tools/gsa-srp-probe.sh (not a phone test,
// not run by the test suite -- a live diagnostic against gsa.apple.com with a made-up account).
//
// It drives the vendored apple-auth ADI module (core/userland/vendor/apple-auth, MIT) through a real
// GrandSlam lookup -> midStartProvisioning -> midFinishProvisioning exchange with libcurl, using
// made-up device values (random hardware id, the synthetic identity from the command line). Prints
// MD=/MID=/RINFO= for gsa-srp-probe.py. Credits: apple-auth (MIT, pinned in the vendor README); the
// HTTP shape is the one core/userland/src/inject_anisette.mm already uses on the phone.
#include "apple_auth/core.hpp"
#include <curl/curl.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <random>
#include <string>
#include <vector>

using namespace apple_auth;

static std::string g_ua, g_ci, g_app, g_serial, g_devid, g_lu;

static std::string now_utc() {
    time_t t = time(nullptr);
    struct tm tm;
    gmtime_r(&t, &tm);
    char b[40];
    strftime(b, sizeof b, "%Y-%m-%dT%H:%M:%SZ", &tm);
    return b;
}

static size_t write_cb(char *ptr, size_t size, size_t nmemb, void *ud) {
    ((std::string *)ud)->append(ptr, size * nmemb);
    return size * nmemb;
}

static long g_last_http = 0;

static std::string post(const std::string &url, const std::string &body) {
    CURL *c = curl_easy_init();
    std::string out;
    struct curl_slist *h = nullptr;
    auto add = [&](const std::string &s) { h = curl_slist_append(h, s.c_str()); };
    add("User-Agent: " + g_ua);
    add("Content-Type: application/x-www-form-urlencoded");
    add("X-Apple-Client-App-Name: " + g_app);
    add("X-Mme-Device-Id: " + g_devid);
    add("X-Apple-I-MD-LU: " + g_lu);
    add("X-MMe-Client-Info: " + g_ci);
    add("X-Apple-I-Client-Time: " + now_utc());
    add("X-Apple-I-TimeZone: UTC");
    add("X-Apple-Locale: en_US");
    if (!g_serial.empty() && g_serial != "0") add("X-Apple-I-SRL-NO: " + g_serial);
    curl_easy_setopt(c, CURLOPT_URL, url.c_str());
    curl_easy_setopt(c, CURLOPT_POST, 1L);
    curl_easy_setopt(c, CURLOPT_POSTFIELDS, body.data());
    curl_easy_setopt(c, CURLOPT_POSTFIELDSIZE, (long)body.size());
    curl_easy_setopt(c, CURLOPT_HTTPHEADER, h);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, write_cb);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &out);
    curl_easy_setopt(c, CURLOPT_TIMEOUT, 30L);
    CURLcode rc = curl_easy_perform(c);
    long code = 0;
    curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &code);
    g_last_http = code;
    if (rc != CURLE_OK) {
        fprintf(stderr, "curl error %s for %s\n", curl_easy_strerror(rc), url.c_str());
        exit(1);
    }
    fprintf(stderr, "POST %s -> HTTP %ld (%zu bytes)\n", url.c_str(), code, out.size());
    curl_slist_free_all(h);
    curl_easy_cleanup(c);
    return out;
}

static std::vector<std::uint8_t> b64decode(const std::string &s) {
    static const signed char T[256] = {
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,62,-1,-1,-1,63,52,53,54,55,56,57,58,59,60,61,-1,-1,-1,-1,-1,-1,
        -1,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,-1,-1,-1,-1,-1,
        -1,26,27,28,29,30,31,32,33,34,35,36,37,38,39,40,41,42,43,44,45,46,47,48,49,50,51,-1,-1,-1,-1,-1
    };
    std::vector<std::uint8_t> out;
    int val = 0, bits = 0;
    for (unsigned char ch : s) {
        if (ch == '=') break;
        int d = T[ch];
        if (d < 0) continue;
        val = (val << 6) | d;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back((std::uint8_t)((val >> bits) & 0xFF));
        }
    }
    return out;
}

static std::string trim(const std::string &s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    size_t b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

static std::string tag_value(const std::string &xml, const std::string &key, const std::string &tag) {
    auto k = "<key>" + key + "</key>";
    size_t p = xml.find(k);
    if (p == std::string::npos) return "";
    p = xml.find("<" + tag + ">", p + k.size());
    if (p == std::string::npos) return "";
    size_t e = xml.find("</" + tag + ">", p);
    if (e == std::string::npos) return "";
    return trim(xml.substr(p + tag.size() + 2, e - p - tag.size() - 2));
}

static std::string env_or(const char *name, const std::string &fallback) {
    const char *v = getenv(name);
    return (v && *v) ? std::string(v) : fallback;
}

int main() {
    curl_global_init(CURL_GLOBAL_DEFAULT);
    g_ua = env_or("PROBE_UA", "akd/1.0");
    g_ci = env_or("PROBE_CI", "<MacBookPro18,3> <macOS;13.1;22C65> <com.apple.AuthKit/1 (com.apple.akd/1.0)>");
    g_app = env_or("PROBE_APP", "Setup");
    g_serial = env_or("PROBE_SERIAL", "");
    g_devid = env_or("PROBE_DEVID", "");
    g_lu = env_or("PROBE_LU", "");
    if (g_devid.empty() || g_lu.empty()) {
        fprintf(stderr, "need PROBE_DEVID and PROBE_LU\n");
        return 2;
    }
    const char *sim_arg = getenv("PROBE_SIM");
    const char *state_arg = getenv("PROBE_STATE_DIR");
    if (sim_arg && *sim_arg && state_arg && *state_arg) {
        /* fairplay-56: PROBE_SIM + saved machine -> build the SRM locally, no provisioning. */
        std::string hw_path = std::string(state_arg) + "/hw.bin";
        std::string pb_path = std::string(state_arg) + "/adi.pb";
        FILE *f = fopen(hw_path.c_str(), "rb");
        HardwareId hw2{};
        if (!f || fread(hw2.data(), 1, hw2.size(), f) != hw2.size()) {
            fprintf(stderr, "cannot read %s\n", hw_path.c_str());
            return 7;
        }
        fclose(f);
        f = fopen(pb_path.c_str(), "rb");
        if (!f) {
            fprintf(stderr, "cannot read %s\n", pb_path.c_str());
            return 7;
        }
        fseek(f, 0, SEEK_END);
        long sz = ftell(f);
        fseek(f, 0, SEEK_SET);
        std::vector<std::uint8_t> pb(sz > 0 ? (size_t)sz : 0);
        if (sz > 0 && fread(pb.data(), 1, (size_t)sz, f) != (size_t)sz) {
            fclose(f);
            fprintf(stderr, "cannot read %s\n", pb_path.c_str());
            return 7;
        }
        fclose(f);
        Profile prof = Profile::import_file(pb, hw2, "adi.pb");
        std::vector<std::uint8_t> sim = b64decode(sim_arg);
        if (sim.size() != 32) {
            fprintf(stderr, "PROBE_SIM is %zu bytes, need 32\n", sim.size());
            return 8;
        }
        auto srm = prof.synchronize(sim, static_cast<std::uint32_t>(time(nullptr)));
        printf("SRM=%s\n", base64(srm).c_str());
        memset(srm.data(), 0, srm.size());
        fprintf(stderr, "srm built from the saved machine, no provisioning\n");
        return 0;
    }

    const std::string empty = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
        "<plist version=\"1.0\"><dict><key>Header</key><dict/><key>Request</key><dict/></dict></plist>\n";

    std::string lookup = post("https://gsa.apple.com/grandslam/GsService2/lookup", empty);
    std::string start_url = tag_value(lookup, "midStartProvisioning", "string");
    std::string finish_url = tag_value(lookup, "midFinishProvisioning", "string");
    if (start_url.empty() || finish_url.empty()) {
        fprintf(stderr, "lookup failed: %s\n", lookup.substr(0, 400).c_str());
        return 3;
    }

    std::string started = post(start_url, empty);
    std::string spim_s = tag_value(started, "spim", "data");
    if (spim_s.empty()) spim_s = tag_value(started, "spim", "string");
    std::vector<std::uint8_t> spim = b64decode(spim_s);
    if (spim.empty()) {
        fprintf(stderr, "no spim: %s\n", started.substr(0, 400).c_str());
        return 4;
    }

    HardwareId hw{};
    std::random_device rd;
    for (auto &b : hw) b = (std::uint8_t)(rd() & 0xFF);
    const std::uint32_t now = (std::uint32_t)time(nullptr);
    ProvisioningSession session(spim, hw, now, ProfilePlatform::mac);
    auto req = session.request();
    std::string cpim = base64(req);
    std::string finish_body = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
        "<plist version=\"1.0\"><dict><key>Header</key><dict/><key>Request</key><dict><key>cpim</key><string>" +
        cpim + "</string></dict></dict></plist>\n";
    std::string finished = post(finish_url, finish_body);

    std::string ptm_s = tag_value(finished, "ptm", "data");
    if (ptm_s.empty()) ptm_s = tag_value(finished, "ptm", "string");
    std::string tk_s = tag_value(finished, "tk", "data");
    if (tk_s.empty()) tk_s = tag_value(finished, "tk", "string");
    std::string rinfo = tag_value(finished, "X-Apple-I-MD-RINFO", "string");
    if (rinfo.empty()) rinfo = tag_value(finished, "X-Apple-I-MD-RINFO", "integer");
    auto ptm = b64decode(ptm_s);
    auto tk = b64decode(tk_s);
    if (ptm.empty() || tk.size() != 16 || rinfo.empty()) {
        fprintf(stderr, "finish missing fields (ptm=%zu tk=%zu rinfo=%s): %s\n", ptm.size(), tk.size(),
                rinfo.c_str(), finished.substr(0, 600).c_str());
        return 5;
    }
    Block trust{};
    memcpy(trust.data(), tk.data(), 16);
    Profile prof = session.finish(ptm, trust);
    std::uint32_t counter = time_counter((std::int64_t)time(nullptr));
    std::string md = prof.otp_header(counter);
    std::string mid = prof.machine_id_header();
    printf("MD=%s\nMID=%s\nRINFO=%s\n", md.c_str(), mid.c_str(), rinfo.c_str());
    fprintf(stderr, "provisioned ok (MD %zu chars, MID %zu chars)\n", md.size(), mid.size());

    /* fairplay-56: keep this machine so a later run can build the resync SRM for the SAME profile
     * (PROBE_STATE_DIR with hw.bin + adi.pb), and honour PROBE_SIM to print the SRM. */
    const char *state_dir = getenv("PROBE_STATE_DIR");
    if (state_dir && *state_dir) {
        std::string hw_path = std::string(state_dir) + "/hw.bin";
        std::string pb_path = std::string(state_dir) + "/adi.pb";
        FILE *f = fopen(hw_path.c_str(), "wb");
        if (!f || fwrite(hw.data(), 1, hw.size(), f) != hw.size()) {
            fprintf(stderr, "cannot write %s\n", hw_path.c_str());
            return 7;
        }
        fclose(f);
        auto encoded = prof.export_file(hw, "adi.pb");
        f = fopen(pb_path.c_str(), "wb");
        if (!f || fwrite(encoded.data(), 1, encoded.size(), f) != encoded.size()) {
            fprintf(stderr, "cannot write %s\n", pb_path.c_str());
            return 7;
        }
        fclose(f);
        printf("STATE=%s\n", state_dir);
    }

    const char *sim_b64 = getenv("PROBE_SIM");
    if (sim_b64 && *sim_b64) {
        std::vector<std::uint8_t> sim = b64decode(sim_b64);
        if (sim.size() != 32) {
            fprintf(stderr, "PROBE_SIM is %zu bytes, need 32\n", sim.size());
            return 8;
        }
        if (state_dir && *state_dir) {
            /* import the saved machine instead of the fresh one above */
            std::string hw_path = std::string(state_dir) + "/hw.bin";
            std::string pb_path = std::string(state_dir) + "/adi.pb";
            FILE *f = fopen(hw_path.c_str(), "rb");
            HardwareId hw2{};
            if (!f || fread(hw2.data(), 1, hw2.size(), f) != hw2.size()) {
                fprintf(stderr, "cannot read %s\n", hw_path.c_str());
                return 7;
            }
            fclose(f);
            f = fopen(pb_path.c_str(), "rb");
            if (!f) {
                fprintf(stderr, "cannot read %s\n", pb_path.c_str());
                return 7;
            }
            fseek(f, 0, SEEK_END);
            long sz = ftell(f);
            fseek(f, 0, SEEK_SET);
            std::vector<std::uint8_t> pb(sz > 0 ? (size_t)sz : 0);
            if (sz > 0 && fread(pb.data(), 1, (size_t)sz, f) != (size_t)sz) {
                fclose(f);
                fprintf(stderr, "cannot read %s\n", pb_path.c_str());
                return 7;
            }
            fclose(f);
            prof = Profile::import_file(pb, hw2, "adi.pb");
        }
        auto srm = prof.synchronize(sim, now);
        printf("SRM=%s\n", base64(srm).c_str());
        memset(srm.data(), 0, srm.size());
        fprintf(stderr, "srm built (%zu bytes)\n", srm.size());
    }
    return 0;
}
