// Vendored from apple-auth/apple-auth@98c862f7bebc8283a9b87f1578e703f0765dc81d (MIT); unmodified except this banner.
#include "adi/internal.hpp"
#include <algorithm>
#include "crypto/backend.hpp"

#include <climits>
#include <fstream>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace apple_auth {
namespace {

Bytes random_bytes(std::size_t size, bool nonzero = false) {
    if (size > INT_MAX) {
        throw Error(ErrorCode::invalid_argument, "Random buffer is too large");
    }
    Bytes result(size);
    crypto::random(result);
    if (nonzero) {
        for (auto& byte : result) {
            while (byte == 0) {
                crypto::random(std::span(&byte, 1));
            }
        }
    }
    return result;
}

template <class Operation> auto checked(Operation&& operation) {
    try {
        return operation();
    } catch (const std::invalid_argument& error) {
        throw Error(ErrorCode::invalid_data, error.what());
    }
}

std::optional<std::uint32_t> binding(std::string_view filename) {
    const auto hash = detail::state_file_profile_hash(filename);
    return hash ? std::optional(detail::native_state_binding(*hash)) : std::nullopt;
}

#ifdef _WIN32
std::optional<Bytes> registry_value(const char* path, const char* name) {
    HKEY raw = nullptr;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_READ, &raw) != ERROR_SUCCESS) {
        return std::nullopt;
    }

    struct RegistryKey {
        HKEY value;

        ~RegistryKey() {
            RegCloseKey(value);
        }
    } key{raw};

    DWORD size = 0;
    if (RegQueryValueExA(raw, name, nullptr, nullptr, nullptr, &size) != ERROR_SUCCESS) {
        return std::nullopt;
    }
    Bytes value(std::max<DWORD>(size, 1));
    if (RegQueryValueExA(raw, name, nullptr, nullptr, value.data(), &size) != ERROR_SUCCESS) {
        return std::nullopt;
    }
    value.resize(size);
    return value;
}
#endif
} // namespace

Error::Error(ErrorCode code, std::string message)
    : std::runtime_error(std::move(message)), code_(code) {}

ErrorCode Error::code() const noexcept {
    return code_;
}

const char* version() noexcept {
    return "0.1.3";
}

HardwareId hardware_id(const HardwareFields& fields) {
    return detail::hash_hardware_inputs({fields.volume_serial, fields.bios, fields.processor});
}

HardwareId local_hardware_id() {
#ifdef _WIN32
    HardwareFields fields;
    DWORD serial = 0;
    if (GetVolumeInformationW(L"C:\\", nullptr, 0, &serial, nullptr, nullptr, nullptr, 0)) {
        fields.volume_serial = serial;
    }
    const auto bios = registry_value("HARDWARE\\DESCRIPTION\\System", "SystemBiosVersion");
    const auto cpu =
        registry_value("HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", "ProcessorNameString");
    if (bios) {
        fields.bios = *bios;
    }
    if (cpu) {
        fields.processor = *cpu;
    }
    return hardware_id(fields);
#else
    constexpr std::string_view binding_domain = "apple-auth:hardware:v1:";
    Bytes material(binding_domain.begin(), binding_domain.end());
    for (const char* path : {"/etc/machine-id",
                             "/sys/class/dmi/id/product_uuid",
                             "/sys/class/dmi/id/board_serial",
                             "/sys/class/dmi/id/bios_version",
                             "/etc/hostid"}) {
        std::ifstream input(path, std::ios::binary);
        std::array<char, 4096> field{};
        if (input) {
            input.read(field.data(), field.size());
            const auto size = input.gcount();
            if (size > 0) {
                material.insert(material.end(), path, path + std::char_traits<char>::length(path));
                material.push_back(0);
                material.insert(material.end(), field.begin(), field.begin() + size);
                material.push_back(0);
            }
        }
    }
    if (material.size() == binding_domain.size()) {
        const auto fallback = random_bytes(32);
        material.insert(material.end(), fallback.begin(), fallback.end());
    }
    return detail::sha1(material);
#endif
}

std::uint32_t time_counter(std::int64_t seconds) {
    if (seconds < 0 || static_cast<std::uint64_t>(seconds / 30) > UINT32_MAX) {
        throw Error(ErrorCode::invalid_argument, "Time is outside the supported OTP counter range");
    }
    return static_cast<std::uint32_t>(seconds / 30);
}

std::string base64(ByteView value) {
    if (value.size() > INT_MAX) {
        throw Error(ErrorCode::invalid_argument, "Base64 input is too large");
    }
    if (value.empty()) {
        return {};
    }
    std::string output(4 * ((value.size() + 2) / 3) + 1, '\0');
    std::size_t written = 0;
    crypto::check(mbedtls_base64_encode(reinterpret_cast<unsigned char*>(output.data()),
                                        output.size(),
                                        &written,
                                        value.data(),
                                        value.size()),
                  "Base64 encoding failed");
    output.resize(written);
    return output;
}

FileEncoding FileEncoding::random() {
    FileEncoding result;
    result.prefix = random_bytes(32);
    const auto iv = random_bytes(16);
    std::copy(iv.begin(), iv.end(), result.iv.begin());
    return result;
}

struct Profile::Impl {
    detail::StateBody state;
    std::array<std::uint8_t, 32> seed{};
    Block key{};

    explicit Impl(detail::StateBody value) : state(std::move(value)) {
        seed = detail::decode_state_seed(state.encrypted_seed,
                                         detail::parameters::state().seed_cipher);
        if (state.profile == UINT64_MAX - 1) {
            if (state.secondary.size() == 400) {
                key = detail::decode_mac_device_key(
                    std::span<const std::uint8_t, 400>(state.secondary.data(), 400));
            } else if (state.secondary.size() == 384) {
                key = detail::decode_android_device_key(
                    std::span<const std::uint8_t, 384>(state.secondary.data(), 384));
            } else {
                key = detail::decode_gsa_device_key(
                    std::span<const std::uint8_t, 208>(state.secondary.data(), 208),
                    detail::parameters::state().key);
            }
        } else {
            const auto decoded = detail::decode_store_secondary(
                state.secondary, detail::parameters::store().secondary_cipher);
            key = detail::decode_store_device_key(
                std::span<const std::uint8_t, 272>(decoded.data(), 272));
        }
    }

    ~Impl() {
        crypto::wipe(seed.data(), seed.size());
        crypto::wipe(key.data(), key.size());
    }
};

Profile::Profile(std::shared_ptr<const Impl> impl) : impl_(std::move(impl)) {}

/* fairplay-134: see core.hpp declaration. No new crypto. */
Profile Profile::from_external_start(ByteView spim, ByteView start_body_160, ByteView setting_info, ByteView transport_key) {
    return checked([&] {
        if (start_body_160.size() != 160 || transport_key.size() != 16) {
            throw Error(ErrorCode::invalid_argument, "External start body must be 160 bytes, transport key 16 bytes");
        }
        std::array<std::uint8_t, 160> body{};
        std::copy(start_body_160.begin(), start_body_160.end(), body.begin());
        Block tk{};
        std::copy(transport_key.begin(), transport_key.end(), tk.begin());
        auto state = detail::finish_provisioning_profile(spim, body, setting_info, tk, detail::parameters::end());
        return Profile(std::make_shared<Impl>(std::move(state)));
    });
}

Profile Profile::import_file(ByteView file, const HardwareId& hardware, std::string_view name) {
    return checked([&] {
        const auto body = detail::decode_bound_state_file(
            file, hardware, detail::parameters::state().body_key, binding(name));
        return Profile(std::make_shared<Impl>(
            detail::parse_state_body(body, detail::parameters::state().schema)));
    });
}

ProfileKind Profile::kind() const noexcept {
    return impl_->state.profile == UINT64_MAX ? ProfileKind::store : ProfileKind::grandslam;
}

ProfilePlatform Profile::platform() const noexcept {
    switch (impl_->state.secondary.size()) {
    case 400:
        return ProfilePlatform::mac;
    case 384:
        return ProfilePlatform::android;
    default:
        return ProfilePlatform::windows;
    }
}

MachineId Profile::machine_id() const noexcept {
    return impl_->state.profile_data;
}

Block Profile::otp(std::uint32_t counter) const {
    if (platform() == ProfilePlatform::mac) {
        return detail::generate_mac_otp(impl_->seed, counter, impl_->key);
    }
    if (platform() == ProfilePlatform::android) {
        return detail::generate_android_otp(impl_->seed, counter, impl_->key);
    }
    return kind() == ProfileKind::grandslam
               ? detail::generate_gsa_otp(impl_->seed, counter, impl_->key)
               : detail::generate_store_otp(impl_->seed, counter, impl_->key);
}

Bytes Profile::otp_envelope(std::uint32_t counter) const {
    // Store uses format version 4 without a GrandSlam ADI platform trailer.
    Bytes result = {
        0, 0, 0, kind() == ProfileKind::grandslam ? std::uint8_t(5) : std::uint8_t(4), 0, 0, 0, 16};
    const auto payload = otp(counter);
    result.insert(result.end(), payload.begin(), payload.end());
    if (kind() == ProfileKind::grandslam) {
        result.insert(result.end(), {0, 0, 0, static_cast<std::uint8_t>(platform())});
    }
    return result;
}

std::string Profile::otp_header(std::uint32_t counter) const {
    return base64(otp_envelope(counter));
}

std::string Profile::machine_id_header() const {
    return base64(machine_id());
}

// ADISynchronize SRM framing and checksum are adapted from hyperion-cs/Appleseum
// (ported from apple-auth 0.1.7; our pin 0.1.3 predates Profile::synchronize).
Bytes Profile::synchronize(ByteView sim, std::uint32_t unix_seconds) const {
    const auto random = random_bytes(13, true);
    std::array<std::uint8_t, 13> padding{};
    std::copy(random.begin(), random.end(), padding.begin());
    return synchronize(sim, unix_seconds, padding);
}

Bytes Profile::synchronize(ByteView sim,
                           std::uint32_t unix_seconds,
                           const std::array<std::uint8_t, 13>& padding) const {
    if (sim.size() != 32) {
        throw Error(ErrorCode::invalid_argument, "Synchronization SIM challenge must be 32 bytes");
    }
    const auto read_be32 = [](ByteView data, std::size_t offset) noexcept -> std::uint32_t {
        return (static_cast<std::uint32_t>(data[offset]) << 24) |
               (static_cast<std::uint32_t>(data[offset + 1]) << 16) |
               (static_cast<std::uint32_t>(data[offset + 2]) << 8) |
               static_cast<std::uint32_t>(data[offset + 3]);
    };
    if (read_be32(sim, 0) != 4U) {
        throw Error(ErrorCode::invalid_data, "Unsupported synchronization SIM version");
    }
    for (const auto byte : padding) {
        if (byte == 0) {
            throw Error(ErrorCode::invalid_argument,
                        "Synchronization padding bytes must be nonzero");
        }
    }
    const auto append_be32 = [](Bytes& out, std::uint32_t value) {
        out.push_back(static_cast<std::uint8_t>((value >> 24) & 0xffU));
        out.push_back(static_cast<std::uint8_t>((value >> 16) & 0xffU));
        out.push_back(static_cast<std::uint8_t>((value >> 8) & 0xffU));
        out.push_back(static_cast<std::uint8_t>(value & 0xffU));
    };
    const auto current_otp = otp(unix_seconds / 30U);
    const auto challenge_otp = otp(read_be32(sim, 8));
    Bytes result;
    result.reserve(kind() == ProfileKind::grandslam ? 121 : 117);
    append_be32(result, kind() == ProfileKind::grandslam ? 5U : 4U);
    append_be32(result, 16U);
    result.insert(result.end(), current_otp.begin(), current_otp.end());
    append_be32(result, 16U);
    result.insert(result.end(), challenge_otp.begin(), challenge_otp.end());
    append_be32(result, 32U);
    result.insert(result.end(), sim.begin(), sim.end());
    append_be32(result, unix_seconds);
    if (kind() == ProfileKind::grandslam) {
        // IdMS appends this four-byte flag (0x80000001), not the bare platform: appleseum's
        // otp.go synchronize writes idmsFlags = 0x80000001 here (their RE of the native SRM;
        // apple-auth upstream wrote platform() here, which differs in the top bit and made the
        // server silently ignore our sync -- fairplay-52).
        append_be32(result, 0x80000001u);
    }
    const auto checksum = detail::transform_provisioning_end_digest(
        detail::sha1(ByteView(result).subspan(4)), detail::parameters::end().authentication_key);
    result.insert(result.end(), checksum.begin(), checksum.end());
    result.insert(result.end(), padding.begin(), padding.end());
    return result;
}

std::string_view Profile::filename() const noexcept {
    return "adi.pb";
}

Bytes Profile::export_file(const HardwareId& hardware,
                           std::string_view name,
                           const FileEncoding& encoding) const {
    return checked([&] {
        const auto& schema = detail::parameters::state().schema;
        // The observed record sizes leave either zero or four alignment bytes.
        const std::size_t size = 12 + 8 + 60 + impl_->state.secondary.size() + 32 + 8 + 5 * 8 +
                                 (impl_->state.option ? 12 : 0);
        const Bytes padding((16 - size % 16) % 16, 0);
        const auto body = detail::serialize_state_body(impl_->state, schema, padding);
        return detail::encode_bound_state_file(encoding.version,
                                               body,
                                               hardware,
                                               encoding.prefix,
                                               encoding.iv,
                                               detail::parameters::state().body_key,
                                               binding(name));
    });
}

ProvisioningEntropy ProvisioningEntropy::random() {
    /* fairplay-133: selector is Bytes (variable-length), not a fixed-size array, but
     * core/tools/native-provision-probe.mm persists a begin()-produced ProvisioningEntropy
     * to disk assuming this function's selector is always exactly 32 bytes -- changing the
     * length below silently breaks that tool's fixed-offset layout (it already happened once
     * with a wrong hardcoded 48, copied from a different probe's own convention). Update that
     * file's offsets if this ever changes. */
    ProvisioningEntropy result;
    result.selector = random_bytes(32, true);
    const auto body = random_bytes(result.body.size(), true);
    const auto nonce = random_bytes(result.nonce.size(), true);
    std::copy(body.begin(), body.end(), result.body.begin());
    std::copy(nonce.begin(), nonce.end(), result.nonce.begin());
    return result;
}

struct ProvisioningSession::Impl {
    Bytes challenge;
    detail::ProvisioningProfileStart start;
    Bytes store_packet;
    bool finished = false;
};

ProvisioningSession::ProvisioningSession(ByteView challenge,
                                         const HardwareId& hardware,
                                         std::uint32_t seconds,
                                         const ProvisioningEntropy& entropy)
    : ProvisioningSession(challenge, hardware, seconds, ProfilePlatform::windows, entropy) {}

ProvisioningSession::ProvisioningSession(ByteView challenge,
                                         const HardwareId& hardware,
                                         std::uint32_t seconds,
                                         ProfilePlatform platform,
                                         const ProvisioningEntropy& entropy)
    : impl_(std::make_unique<Impl>()) {
    checked([&] {
        detail::ProvisioningBodyEntropy body{};
        std::copy_n(entropy.body.begin(), 32, body.session_random.begin());
        std::copy_n(entropy.body.begin() + 32, 20, body.first_nonce.begin());
        std::copy_n(entropy.body.begin() + 52, 20, body.second_nonce.begin());
        std::copy_n(entropy.body.begin() + 72, 12, body.padding.begin());
        impl_->start =
            detail::begin_provisioning_profile(challenge,
                                               entropy.selector,
                                               hardware,
                                               body,
                                               seconds,
                                               entropy.nonce,
                                               detail::parameters::selector_source(),
                                               detail::parameters::request(),
                                               detail::parameters::end().authentication_key,
                                               static_cast<std::uint32_t>(platform));
        impl_->challenge.assign(challenge.begin(), challenge.end());
    });
}

ProvisioningSession::ProvisioningSession(ByteView challenge,
                                         const HardwareId& hardware,
                                         std::uint32_t seconds,
                                         ProfileKind kind,
                                         const ProvisioningEntropy& entropy)
    : ProvisioningSession(challenge, hardware, seconds, ProfilePlatform::windows, entropy) {
    if (kind == ProfileKind::grandslam) {
        return;
    }
    if (kind != ProfileKind::store) {
        throw Error(ErrorCode::invalid_argument, "Unsupported profile kind");
    }
    checked([&] {
        const auto& parameters = detail::parameters::request();
        const auto selected = detail::take_provisioning_selector_entropy(entropy.selector);
        const auto selector = detail::make_provisioning_selector_input(
            selected.bytes, detail::parameters::selector_source(), parameters.selector.input_mask);
        detail::ProvisioningBodyEntropy body_entropy{};
        std::copy_n(entropy.body.begin(), 32, body_entropy.session_random.begin());
        std::copy_n(entropy.body.begin() + 32, 20, body_entropy.first_nonce.begin());
        std::copy_n(entropy.body.begin() + 52, 20, body_entropy.second_nonce.begin());
        std::copy_n(entropy.body.begin() + 72, 12, body_entropy.padding.begin());
        /* fairplay-129b: platform word measured from the real ADI's start body
         * (decrypted offline with the same SP derivation: platform=1/mac, dsid=-1).
         * The vendored store path hardcoded 2 (windows); align to the measured 1. */
        impl_->start.body = detail::make_provisioning_start_body(
            selector, hardware, body_entropy, -1, seconds, parameters, 1);
        /* fairplay-129 (fork deviation from vendored apple-auth, minimal):
         * the vendored store path built a 260-byte CPIM v4 carrying only the first
         * 144 bytes of the 160-byte start body plus a loose SHA256 tag. The real
         * ADI (measured with the same 347-byte SP challenge, host vector 2027-01-02)
         * emits 276 bytes, version byte 8, length field 160 -- i.e. the FULL start
         * body through the shared make_provisioning_cpim assembly, exactly like the
         * GrandSlam path above. Selector/start-body/dsid are unchanged; the packet
         * assembly and (fairplay-129b) the platform word are aligned to the measured
         * real layout/values. */
        auto packet = detail::make_provisioning_cpim(
            challenge, impl_->start.body, entropy.nonce, parameters.response);
        /* fairplay-129 (re-review MÉDIA): the shared assembly writes version byte 5 (its
         * GrandSlam value); the real ADI measured 8 for this store packet. Align only
         * this discriminator byte to the measured value -- everything else stays shared. */
        packet[3] = 8;
        impl_->store_packet.assign(packet.begin(), packet.end());
    });
}

ProvisioningSession::~ProvisioningSession() = default;
ProvisioningSession::ProvisioningSession(ProvisioningSession&&) noexcept = default;
ProvisioningSession& ProvisioningSession::operator=(ProvisioningSession&&) noexcept = default;

ByteView ProvisioningSession::request() const noexcept {
    return !impl_                         ? ByteView{}
           : !impl_->store_packet.empty() ? ByteView(impl_->store_packet)
                                          : ByteView(impl_->start.packet);
}

Profile ProvisioningSession::finish(ByteView ptm, const Block& trust_key) {
    if (!impl_ || impl_->finished) {
        throw Error(ErrorCode::invalid_argument,
                    "Provisioning session is already completed or moved");
    }
    return checked([&] {
        auto body = detail::finish_provisioning_profile(
            impl_->challenge, impl_->start.body, ptm, trust_key, detail::parameters::end());
        Profile profile(std::make_shared<Profile::Impl>(std::move(body)));
        impl_->finished = true;
        return profile;
    });
}

} // namespace apple_auth
