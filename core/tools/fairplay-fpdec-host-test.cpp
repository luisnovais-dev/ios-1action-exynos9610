// Host test for fpdec (core/userland/src/fpdec.cpp) over the vendored MIT FairPlay engine
// (core/userland/vendor/iosstore-fairplay, iOSStore pin 9883225...). No device, no real credential.
//
// Uses the engine's public synthetic vectors only: builds an IPATFPA1 export from the two
// recovery controls, a synthetic encrypted IPA (one image), imports it through the real fpdec
// binary, decrypts, and checks plaintext verification and that the input IPA is untouched.
// Also exercises a 16-byte credential import and the erase/status surface.
// Run through core/tools/fairplay-fpdec-host-test.sh FPDEC_BIN. The binary path comes from the
// environment variable FPDEC_BIN so the shared test runner keeps its own main().
#include <arpa/inet.h>
#include <netinet/in.h>
#include <signal.h>
#include <sys/socket.h>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "core/crypto.h"
#include "core/fs.h"
#include "core/json.h"
#include "core/zip.h"
#include "fairplay/current/current.h"
#include "fairplay/fairplay.h"
#include "fairplay/fairplay_api.h"
#include "fairplay/fairplay_authorization.h"
#include "fairplay/fairplay_credential.h"
#include "fairplay/fairplay_key.h"
#include "fairplay/fairplay_page.h"
#include "tests/fairplay/builders.h"
#include "tests/test.h"

using namespace ipa;
using namespace ipa::fairplay;
using namespace fairplay_test;

namespace {

std::string fpdec_bin() {
    const char *b = std::getenv("FPDEC_BIN");
    if (!b || !*b) throw test::Failure{"FPDEC_BIN not set (run through fairplay-fpdec-host-test.sh)"};
    return b;
}

struct Run {
    int code = -1;
    std::string out;
};

Run run_fpdec(const std::vector<std::string> &args) {
    std::string cmd = "'" + fpdec_bin() + "'";
    for (const auto &a : args) cmd += " '" + a + "'";
    cmd += " 2>/dev/null";
    FILE *p = ::popen(cmd.c_str(), "r");
    Run r;
    if (!p) return r;
    char buf[4096];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), p)) > 0) r.out.append(buf, n);
    int st = ::pclose(p);
    r.code = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
    return r;
}

struct ControlVectors {
    Bytes container0, container1, sinf0, sinf1;
    std::array<uint8_t, 6> hardware{};
};

ControlVectors load_controls() {
    Json vectors = Json::parse(fs::read_text(test::data_path("fairplay/fairplay-current-recovery-public-vectors.json")));
    const auto *items = vectors["controls"].as_array();
    if (!items || items->size() < 2) throw test::Failure{"missing recovery vectors"};
    auto to_bytes = [](const Json &v) {
        Bytes b;
        for (const auto &x : *v.as_array()) b.push_back(uint8_t(*x.as_u64()));
        return b;
    };
    ControlVectors c;
    c.container0 = to_bytes((*items)[0]["container"]);
    c.container1 = to_bytes((*items)[1]["container"]);
    c.sinf0 = to_bytes((*items)[0]["sinf"]);
    c.sinf1 = to_bytes((*items)[1]["sinf"]);
    Bytes hw = to_bytes((*items)[0]["hardware"]);
    std::memcpy(c.hardware.data(), hw.data(), 6);
    return c;
}

void write_zip(const std::string &path, const std::vector<std::pair<std::string, Bytes>> &members) {
    fs::File file = fs::File::create(path);
    zip::Writer writer(file);
    for (const auto &[name, data] : members) {
        writer.start_file(name, {});
        writer.write(data);
    }
    writer.finish();
}

void make_ipa(const std::string &path, const ControlVectors &c, size_t index) {
    const Bytes &container = index == 0 ? c.container0 : c.container1;
    const Bytes &sinf = index == 0 ? c.sinf0 : c.sinf1;
    auto recovered = current::recover(container, c.hardware, sinf);
    Key16 logical = CurrentSinfModel::parse(recovered.model).logical_key(sinf);
    auto [encrypted, records, unused] = pre_encryption_fixture(logical);
    (void)unused;
    std::vector<std::pair<std::string, Bytes>> members;
    members.emplace_back("Payload/App0.app/App0", encrypted);
    members.emplace_back("Payload/App0.app/SC_Info/App0.sinf", sinf);
    members.emplace_back("Payload/App0.app/SC_Info/App0.v5.supf", supf_records(records));
    write_zip(path, members);
}

}  // namespace

TEST(fpdec_host_authorization_roundtrip) {
    std::string dir = test::temp_dir();
    std::string state = dir + "/state";
    std::string fpauth = dir + "/exported.fpauth";
    std::string input = dir + "/sample.ipa";
    ControlVectors c = load_controls();
    detail::export_containers(fpauth, c.hardware, {c.container0, c.container1});
    make_ipa(input, c, 0);
    Bytes original = fs::read_file(input);

    Run st = run_fpdec({"--state", state, "status"});
    CHECK_EQ(st.code, 0);
    Json sj = Json::parse(st.out);
    CHECK(sj["ok"] == Json(true));
    CHECK(sj["authorization"] == Json(false));
    CHECK(sj["can_decrypt"] == Json(false));

    Run imp = run_fpdec({"--state", state, "import", fpauth});
    CHECK_EQ(imp.code, 0);
    Run st2 = run_fpdec({"--state", state, "status"});
    Json sj2 = Json::parse(st2.out);
    CHECK(sj2["authorization"] == Json(true));
    CHECK(sj2["can_decrypt"] == Json(true));

    std::string output = dir + "/out.decrypted.ipa";
    std::string report = dir + "/out.decrypted.json";
    Run dec = run_fpdec({"--state", state, "decrypt", input, output, "--report", report});
    if (dec.code != 0) throw test::Failure{"fpdec decrypt failed: " + dec.out};
    Json dj = Json::parse(dec.out);
    CHECK(dj["ok"] == Json(true));
    CHECK(dj["plaintext_verified"] == Json(true));
    CHECK(*dj["encrypted_images"].as_u64() == 1);
    CHECK(fs::read_file(input) == original);  // input IPA never modified
    // The verified registry records the freshly decrypted output hash and erase clears it.
    std::string verified_file = state + "/fairplay/verified.json";
    CHECK(fs::exists(verified_file));
    std::string out_sha = *dj["output_sha256"].as_string();
    CHECK(fs::read_text(verified_file).find(out_sha) != std::string::npos);
    CHECK_EQ(fs::metadata(verified_file)->mode & 0777, 0600u);

    zip::Archive archive = zip::Archive::open_file(output);
    Bytes image = archive.read("Payload/App0.app/App0");
    CHECK_EQ(le32(image.data() + 48), 0u);

    Run er = run_fpdec({"--state", state, "erase"});
    CHECK_EQ(er.code, 0);
    CHECK(!fs::exists(verified_file));
    Run st3 = run_fpdec({"--state", state, "status"});
    Json sj3 = Json::parse(st3.out);
    CHECK(sj3["authorization"] == Json(false));
    CHECK(sj3["credentials"] == Json(uint64_t(0)));

    std::string output2 = dir + "/out2.decrypted.ipa";
    Run dec2 = run_fpdec({"--state", state, "decrypt", input, output2});
    CHECK(dec2.code != 0);
    CHECK(!fs::exists(output2));
}

TEST(fpdec_host_credential_import) {
    std::string dir = test::temp_dir();
    std::string state = dir + "/state";
    Key16 cred = filled16(0x7c);
    std::string credfile = dir + "/cred.bin";
    fs::write_file(credfile, BytesView(cred.data(), cred.size()), 0600);
    Run imp = run_fpdec({"--state", state, "import", credfile});
    CHECK_EQ(imp.code, 0);
    Run st = run_fpdec({"--state", state, "status"});
    Json sj = Json::parse(st.out);
    CHECK(sj["credentials"] == Json(uint64_t(1)));
    CHECK(sj["can_decrypt"] == Json(true));

    std::string bad = dir + "/bad.bin";
    fs::write_file(bad, Bytes(15, 0x11), 0600);
    Run imp2 = run_fpdec({"--state", state, "import", bad});
    CHECK(imp2.code != 0);
}

namespace {

int http_once(int port, const std::string &method, const std::string &path, const std::string &body,
              std::string &response) {
    int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<uint16_t>(port));
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (::connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0) {
        ::close(fd);
        return -1;
    }
    std::string req = method + " " + path + " HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n";
    if (!body.empty()) req += "Content-Length: " + std::to_string(body.size()) + "\r\n";
    req += "\r\n" + body;
    size_t off = 0;
    while (off < req.size()) {
        ssize_t n = ::send(fd, req.data() + off, req.size() - off, 0);
        if (n <= 0) break;
        off += static_cast<size_t>(n);
    }
    char buf[4096];
    for (;;) {
        ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
        if (n <= 0) break;
        response.append(buf, static_cast<size_t>(n));
    }
    ::close(fd);
    return 0;
}

}  // namespace

TEST(fpdec_host_loopback_http) {
    std::string dir = test::temp_dir();
    std::string state = dir + "/state";
    int port = 17000 + (::getpid() % 10000);
    pid_t pid = ::fork();
    if (pid == 0) {
        int devnull = ::open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            ::dup2(devnull, STDOUT_FILENO);
            ::dup2(devnull, STDERR_FILENO);
        }
        std::string bin = fpdec_bin();
        std::string port_s = std::to_string(port);
        ::execl(bin.c_str(), bin.c_str(), "--state", state.c_str(), "serve", "--port", port_s.c_str(),
                static_cast<char *>(nullptr));
        ::_exit(127);
    }
    CHECK(pid > 0);
    struct Reaper {
        pid_t p;
        ~Reaper() {
            ::kill(p, SIGKILL);
            ::waitpid(p, nullptr, 0);
        }
    } reaper{pid};
    std::string resp;
    bool up = false;
    for (int i = 0; i < 100 && !up; ++i) {
        resp.clear();
        if (http_once(port, "GET", "/v1/fairplay/status", "", resp) == 0 && resp.find("200 OK") != std::string::npos)
            up = true;
        else
            ::usleep(30000);
    }
    if (!up) {
        throw test::Failure{"fpdec serve did not come up on loopback"};
    }
    CHECK(resp.find("\"ok\":true") != std::string::npos);
    CHECK(resp.find("\"can_decrypt\":false") != std::string::npos);

    // Import 16 raw bytes over HTTP and confirm status flips.
    std::string cred(16, 'A');
    std::string r2;
    CHECK_EQ(http_once(port, "POST", "/v1/fairplay/import", cred, r2), 0);
    CHECK(r2.find("200 OK") != std::string::npos);
    std::string r3;
    CHECK_EQ(http_once(port, "GET", "/v1/fairplay/status", "", r3), 0);
    CHECK(r3.find("\"credentials\":1") != std::string::npos);
    CHECK(r3.find("\"can_decrypt\":true") != std::string::npos);

    // Erase over HTTP.
    std::string r4;
    CHECK_EQ(http_once(port, "POST", "/v1/fairplay/erase", "", r4), 0);
    CHECK(r4.find("200 OK") != std::string::npos);
    std::string r5;
    CHECK_EQ(http_once(port, "GET", "/v1/fairplay/status", "", r5), 0);
    CHECK(r5.find("\"can_decrypt\":false") != std::string::npos);
    // Verified endpoint: unknown sha is false; erase also leaves no verified record.
    std::string rv;
    CHECK_EQ(http_once(port, "GET", "/v1/fairplay/verified?sha256=0000000000000000000000000000000000000000000000000000000000000000", "",
                       rv), 0);
    CHECK(rv.find("200 OK") != std::string::npos);
    CHECK(rv.find("\"verified\":false") != std::string::npos);

    // Unknown path is 404.
    std::string r6;
    CHECK_EQ(http_once(port, "GET", "/nope", "", r6), 0);
    CHECK(r6.find("404") != std::string::npos);

    /* Reaper kills and waits at scope exit. */
}
