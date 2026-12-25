#include "adsb/input.hpp"
#include "adsb/sim.hpp"
#include "adsb/validator.hpp"
#include "check.hpp"

namespace {

using adsb::Integrity;

adsb::FrameBytes bytes(const char* hex) {
    return adsb::parseHexLine(hex)->bytes;
}

Integrity check(adsb::FrameValidator& v, adsb::FrameBytes frame, double time) {
    return v.check(frame, time);
}

// Published replies; the DF4 address is the remainder of a bit-serial long division by 0x1FFF409.
constexpr const char* kAltitudeReply = "2000171806A983";
constexpr std::uint32_t kAltitudeIcao = 0x4CA7E8;
constexpr const char* kAllCallSi6 = "5D484FDEA248F5";
constexpr std::uint32_t kAllCallIcao = 0x484FDE;

adsb::FrameBytes squitter(std::uint32_t icao) {
    return adsb::sim::encodeIdentification(icao, "TEST", 4, 0);
}

}  // namespace

ADSB_TEST(validator, address_parity_needs_a_confirmed_aircraft) {
    adsb::FrameValidator v(true);
    CHECK(check(v, bytes(kAltitudeReply), 0.0) == Integrity::Invalid);
    CHECK(check(v, squitter(0x123456), 0.0) == Integrity::Valid);
    CHECK(check(v, bytes(kAltitudeReply), 0.0) == Integrity::Invalid);
    CHECK(check(v, squitter(kAltitudeIcao), 1.0) == Integrity::Valid);
    CHECK(check(v, bytes(kAltitudeReply), 2.0) == Integrity::Valid);
}

ADSB_TEST(validator, confirmation_expires_and_replies_do_not_extend_it) {
    adsb::FrameValidator v(true);
    CHECK(check(v, squitter(kAltitudeIcao), 0.0) == Integrity::Valid);
    CHECK(check(v, bytes(kAltitudeReply), 59.0) == Integrity::Valid);
    CHECK(check(v, bytes(kAltitudeReply), 61.0) == Integrity::Invalid);
    CHECK(check(v, squitter(0x123456), 200.0) == Integrity::Valid);  // sweeps old entries
    CHECK(check(v, bytes(kAltitudeReply), 200.0) == Integrity::Invalid);
    CHECK(check(v, squitter(kAltitudeIcao), 201.0) == Integrity::Valid);
    CHECK(check(v, bytes(kAltitudeReply), 201.0) == Integrity::Valid);
}

ADSB_TEST(validator, every_single_bit_error_in_a_reply_is_rejected) {
    adsb::FrameValidator v(true);
    CHECK(check(v, squitter(kAltitudeIcao), 0.0) == Integrity::Valid);
    for (std::size_t bit = 0; bit < 56; ++bit) {
        adsb::FrameBytes f = bytes(kAltitudeReply);
        f[bit / 8] = static_cast<std::uint8_t>(f[bit / 8] ^ (0x80u >> (bit % 8)));
        CHECK(check(v, f, 0.0) == Integrity::Invalid);
    }
}

ADSB_TEST(validator, all_call_with_interrogator_code_needs_a_confirmed_aircraft) {
    adsb::FrameValidator v(true);
    CHECK(check(v, bytes(kAllCallSi6), 0.0) == Integrity::Invalid);
    // The same reply without an overlay is an acquisition squitter: parity ^ 0x16.
    CHECK(check(v, bytes("5D484FDEA248E3"), 0.0) == Integrity::Valid);
    CHECK(check(v, bytes(kAllCallSi6), 1.0) == Integrity::Valid);
}

ADSB_TEST(validator, all_call_overlay_outside_the_code_range_is_rejected) {
    adsb::FrameValidator v(true);
    CHECK(check(v, squitter(kAllCallIcao), 0.0) == Integrity::Valid);
    CHECK(check(v, adsb::sim::encodeAllCall(kAllCallIcao, 0x4F), 0.0) == Integrity::Valid);
    CHECK(check(v, adsb::sim::encodeAllCall(kAllCallIcao, 0x10), 0.0) == Integrity::Invalid);
    CHECK(check(v, adsb::sim::encodeAllCall(kAllCallIcao, 0x50), 0.0) == Integrity::Invalid);
    CHECK(check(v, adsb::sim::encodeAllCall(kAllCallIcao, 0x800000), 0.0) == Integrity::Invalid);
}

ADSB_TEST(validator, repaired_frames_do_not_confirm_an_address) {
    adsb::FrameValidator v(true);
    adsb::FrameBytes damaged = squitter(kAltitudeIcao);
    damaged[6] = static_cast<std::uint8_t>(damaged[6] ^ 0x04u);
    CHECK(check(v, damaged, 0.0) == Integrity::Corrected);
    CHECK(check(v, bytes(kAltitudeReply), 0.0) == Integrity::Invalid);
}

ADSB_TEST(validator, other_short_formats_are_rejected) {
    adsb::FrameValidator v(true);
    CHECK(check(v, adsb::FrameBytes{}, 0.0) == Integrity::Invalid);  // DF0
}

ADSB_TEST(validator, df18_crc_matches_df17_and_repair_keeps_df) {
    adsb::FrameValidator v(true);
    adsb::FrameBytes df18 = adsb::sim::asDf18(squitter(0xABCDEF), 0);
    CHECK(check(v, df18, 0.0) == Integrity::Valid);
    df18[6] = static_cast<std::uint8_t>(df18[6] ^ 0x04u);
    CHECK(check(v, df18, 1.0) == Integrity::Corrected);
    CHECK(adsb::downlinkFormat(df18) == adsb::kDfExtendedSquitterNt);

    adsb::FrameBytes df17 = squitter(0xABCDEF);
    df17[0] = static_cast<std::uint8_t>(df17[0] ^ 0x08u);
    CHECK(check(v, df17, 2.0) == Integrity::Invalid);
}

ADSB_TEST(validator, non_icao_df18_does_not_confirm_an_address) {
    adsb::FrameValidator v(true);
    adsb::FrameBytes anon = adsb::sim::asDf18(squitter(kAltitudeIcao), 1);
    CHECK(check(v, anon, 0.0) == Integrity::Valid);
    CHECK(check(v, bytes(kAltitudeReply), 0.0) == Integrity::Invalid);
}

ADSB_TEST(validator, repair_must_not_change_the_frame_length) {
    adsb::FrameBytes f{};  // DF0 pattern with one flipped bit, which reads as DF16
    f[0] = 0x80;
    adsb::FrameValidator v(true);
    CHECK(check(v, f, 0.0) == Integrity::Invalid);
}
