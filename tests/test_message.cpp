#include <cmath>
#include <variant>

#include "adsb/input.hpp"
#include "adsb/message.hpp"
#include "adsb/sim.hpp"
#include "check.hpp"

namespace {
adsb::Message decode(const char* hex) {
    return *adsb::decodeMessage(adsb::parseHexLine(hex)->bytes);
}
}  // namespace

ADSB_TEST(message, identification) {
    const adsb::Message m = decode("8D4840D6202CC371C32CE0576098");
    CHECK(m.icao == 0x4840D6);
    const auto* id = std::get_if<adsb::Identification>(&m.body);
    CHECK(id != nullptr);
    CHECK(id->callsign == "KLM1023");
    CHECK(id->category == "A0");
}

ADSB_TEST(message, airborne_position) {
    const adsb::Message m = decode("8D40621D58C382D690C8AC2863A7");
    const auto* p = std::get_if<adsb::AirbornePosition>(&m.body);
    CHECK(p != nullptr);
    CHECK(p->altitudeFt == 38000);
    CHECK(!p->odd);
    CHECK(p->cprLat == 93000);
    CHECK(p->cprLon == 51372);
}

ADSB_TEST(message, ground_velocity) {
    const adsb::Message m = decode("8D485020994409940838175B284F");
    const auto* v = std::get_if<adsb::Velocity>(&m.body);
    CHECK(v != nullptr);
    CHECK(v->kind == adsb::SpeedKind::GroundSpeed);
    CHECK_NEAR(*v->speedKt, 159.2, 0.1);
    CHECK_NEAR(*v->headingDeg, 182.88, 0.01);
    CHECK(v->verticalRateFpm == -832);
}

ADSB_TEST(message, airspeed_velocity) {
    const adsb::Message m = decode("8DA05F219B06B6AF189400CBC33F");
    const auto* v = std::get_if<adsb::Velocity>(&m.body);
    CHECK(v != nullptr);
    CHECK(v->kind == adsb::SpeedKind::TrueAirspeed);
    CHECK(v->speedKt == 375.0);
    CHECK_NEAR(*v->headingDeg, 243.98, 0.01);
    CHECK(v->verticalRateFpm == -2304);
}

ADSB_TEST(message, other_downlink_formats_are_ignored) {
    adsb::FrameBytes f = adsb::parseHexLine("8D4840D6202CC371C32CE0576098")->bytes;
    f[0] = 0x5D;
    CHECK(!adsb::decodeMessage(f).has_value());
}

ADSB_TEST(message, unsupported_type_code) {
    adsb::FrameBytes f = adsb::parseHexLine("8D4840D6202CC371C32CE0576098")->bytes;
    f[4] = 0xF8;  // TC 31
    const auto m = adsb::decodeMessage(f);
    CHECK(m.has_value() && std::holds_alternative<adsb::Unsupported>(m->body));
}

ADSB_TEST(message, encoder_round_trip) {
    const auto f = adsb::sim::encodeIdentification(0xABCDEF, "TEST12", 4, 3);
    CHECK(adsb::crcRemainder(f) == 0);
    const auto m = adsb::decodeMessage(f);
    const auto* id = std::get_if<adsb::Identification>(&m->body);
    CHECK(id != nullptr && id->callsign == "TEST12" && id->category == "A3");

    const auto g = adsb::sim::encodeGroundVelocity(1, 300.0, 225.0, -1280);
    const auto decoded = adsb::decodeMessage(g);
    const auto* v = std::get_if<adsb::Velocity>(&decoded->body);
    CHECK(v != nullptr);
    CHECK_NEAR(*v->speedKt, 300.0, 1.5);
    CHECK_NEAR(*v->headingDeg, 225.0, 0.5);
    CHECK(v->verticalRateFpm == -1280);
}

ADSB_TEST(message, gillham_altitude_in_airborne_position) {
    adsb::FrameBytes f = adsb::parseHexLine("8D40621D58C382D690C8AC2863A7")->bytes;
    f[5] = 0x60;  // 12-bit field 0x60B = 32000 ft
    f[6] = static_cast<std::uint8_t>(0xB0u | (f[6] & 0x0Fu));
    const auto m = adsb::decodeMessage(f);
    const auto* p = std::get_if<adsb::AirbornePosition>(&m->body);
    CHECK(p != nullptr && p->altitudeFt == 32000 && p->cprLat == 93000);
}

ADSB_TEST(message, all_call_reply) {
    const auto m = adsb::decodeFrame(adsb::parseHexLine("5D484FDEA248F5")->bytes);
    CHECK(m.has_value() && m->icao == 0x484FDE && m->capability == 5);
    const auto* reply = std::get_if<adsb::AllCallReply>(&m->body);
    CHECK(reply != nullptr && reply->interrogator.surveillance && reply->interrogator.value == 6);
}

ADSB_TEST(message, interrogator_code_ranges) {
    CHECK(!adsb::decodeInterrogator(0x00)->surveillance);
    CHECK(adsb::decodeInterrogator(0x0F)->value == 15);
    CHECK(!adsb::decodeInterrogator(0x10).has_value());  // SI 0
    CHECK(adsb::decodeInterrogator(0x11)->value == 1);
    CHECK(adsb::decodeInterrogator(0x20)->value == 16);
    CHECK(adsb::decodeInterrogator(0x4F)->value == 63);
    CHECK(!adsb::decodeInterrogator(0x50).has_value());
    CHECK(!adsb::decodeInterrogator(0xFFFFFF).has_value());
}

ADSB_TEST(message, altitude_reply) {
    const auto m = adsb::decodeFrame(adsb::parseHexLine("2000171806A983")->bytes);
    CHECK(m.has_value() && m->icao == 0x4CA7E8);
    const auto* reply = std::get_if<adsb::AltitudeReply>(&m->body);
    CHECK(reply != nullptr && reply->altitudeFt == 36000);
    CHECK(!reply->status.alert && !reply->status.ident && reply->status.onGround == false);
}

ADSB_TEST(message, altitude_reply_with_gillham_code) {
    // AC field 0x0C0B = 32000 ft; parity computed by long division and XORed with 4CA7E8.
    const auto m = adsb::decodeFrame(adsb::parseHexLine("20000C0B7B03C9")->bytes);
    CHECK(m.has_value() && m->icao == 0x4CA7E8);
    const auto* reply = std::get_if<adsb::AltitudeReply>(&m->body);
    CHECK(reply != nullptr && reply->altitudeFt == 32000);
}

ADSB_TEST(message, identity_reply) {
    const auto m = adsb::decodeFrame(adsb::parseHexLine("2A00516D492B80")->bytes);
    CHECK(m.has_value() && m->icao == 0x510AF9);
    const auto* reply = std::get_if<adsb::IdentityReply>(&m->body);
    CHECK(reply != nullptr && reply->squawk == "0356");
    CHECK(reply->status.alert && !reply->status.ident && reply->status.onGround == false);
}

ADSB_TEST(message, flight_status_values) {
    const auto status = [](unsigned fs) {
        adsb::FrameBytes f{};
        f[0] = static_cast<std::uint8_t>((adsb::kDfIdentityReply << 3) | fs);
        const auto m = adsb::decodeShortFrame(f);
        return std::get<adsb::IdentityReply>(m->body).status;
    };
    CHECK(status(1).onGround == true && !status(1).alert);
    CHECK(status(3).onGround == true && status(3).alert);
    CHECK(status(4).alert && status(4).ident && !status(4).onGround.has_value());
    CHECK(!status(5).alert && status(5).ident && !status(5).onGround.has_value());
    CHECK(!status(7).alert && !status(7).ident && !status(7).onGround.has_value());
}

ADSB_TEST(message, unsupported_short_formats_are_ignored) {
    CHECK(!adsb::decodeFrame(adsb::FrameBytes{}).has_value());  // DF0
    CHECK(!adsb::decodeShortFrame(adsb::parseHexLine("8D4840D6202CC371C32CE0576098")->bytes));
}

ADSB_TEST(message, surface_position_fields) {
    const auto even = adsb::parseHexLine("8C4841753AAB238733C8CD4020B1");
    const auto odd = adsb::parseHexLine("8C4841753A8A35323FAEBDAC702D");
    CHECK(even && odd);
    if (!even || !odd) {
        return;
    }
    CHECK(adsb::crcRemainder(even->bytes) == 0);
    CHECK(adsb::crcRemainder(odd->bytes) == 0);
    const auto m = adsb::decodeMessage(even->bytes);
    CHECK(m.has_value() && m->icao == 0x484175 && !m->nonIcao);
    const auto* p = m ? std::get_if<adsb::SurfacePosition>(&m->body) : nullptr;
    CHECK(p != nullptr);
    if (p != nullptr) {
        CHECK(!p->odd);
        CHECK(p->cprLat == 115609);
        CHECK(p->cprLon == 116941);
        CHECK(p->speedKt.has_value());
        CHECK(p->trackDeg.has_value());
    }
}

ADSB_TEST(message, movement_band_boundaries) {
    CHECK(!adsb::decodeMovement(0).has_value());
    CHECK(adsb::decodeMovement(1) == 0.0);
    CHECK_NEAR(*adsb::decodeMovement(2), 0.125, 1e-9);
    CHECK_NEAR(*adsb::decodeMovement(8), 0.875, 1e-9);
    CHECK_NEAR(*adsb::decodeMovement(9), 1.0, 1e-9);
    CHECK_NEAR(*adsb::decodeMovement(12), 1.75, 1e-9);
    CHECK_NEAR(*adsb::decodeMovement(13), 2.0, 1e-9);
    CHECK_NEAR(*adsb::decodeMovement(38), 14.5, 1e-9);
    CHECK_NEAR(*adsb::decodeMovement(39), 15.0, 1e-9);
    CHECK_NEAR(*adsb::decodeMovement(93), 69.0, 1e-9);
    CHECK_NEAR(*adsb::decodeMovement(94), 70.0, 1e-9);
    CHECK_NEAR(*adsb::decodeMovement(108), 98.0, 1e-9);
    CHECK_NEAR(*adsb::decodeMovement(109), 100.0, 1e-9);
    CHECK_NEAR(*adsb::decodeMovement(123), 170.0, 1e-9);
    CHECK(adsb::decodeMovement(124) == 175.0);
    CHECK(!adsb::decodeMovement(125).has_value());
    CHECK(!adsb::decodeMovement(127).has_value());
}

ADSB_TEST(message, surface_encoder_round_trip) {
    const auto f = adsb::sim::encodeSurfacePosition(0x4B00A1, 12.0, 90.0, 41.0, 29.0, true);
    CHECK(adsb::crcRemainder(f) == 0);
    const auto m = adsb::decodeMessage(f);
    const auto* p = std::get_if<adsb::SurfacePosition>(&m->body);
    CHECK(p != nullptr && p->odd);
    CHECK(p->speedKt && std::fabs(*p->speedKt - 12.0) < 0.6);
    CHECK(p->trackDeg && std::fabs(*p->trackDeg - 90.0) < 3.0);
}

ADSB_TEST(message, df18_cf_handling) {
    const auto ident = adsb::sim::encodeIdentification(0xABCDEF, "TEST12", 4, 3);
    const auto cf0 = adsb::decodeMessage(adsb::sim::asDf18(ident, 0));
    CHECK(cf0 && cf0->downlink == 18 && !cf0->nonIcao && cf0->source == adsb::ReportSource::Adsb);
    CHECK(std::get_if<adsb::Identification>(&cf0->body) != nullptr);

    const auto cf1 = adsb::decodeMessage(adsb::sim::asDf18(ident, 1));
    CHECK(cf1 && cf1->nonIcao && cf1->icao == 0xABCDEF);

    auto airborne = adsb::sim::encodePosition(0xABCDEF, 12000, 41.0, 29.0, false);
    airborne[4] = static_cast<std::uint8_t>(airborne[4] | 0x01u);  // IMF = 1
    adsb::sealParity(airborne);
    const auto tisb = adsb::decodeMessage(adsb::sim::asDf18(airborne, 2));
    CHECK(tisb && tisb->source == adsb::ReportSource::Tisb && tisb->nonIcao);
    CHECK(std::get_if<adsb::AirbornePosition>(&tisb->body) != nullptr);

    const auto cf3 = adsb::decodeMessage(adsb::sim::asDf18(ident, 3));
    CHECK(cf3 && cf3->source == adsb::ReportSource::Tisb);
    CHECK(std::get_if<adsb::Identification>(&cf3->body) != nullptr);

    auto velocity = adsb::sim::encodeGroundVelocity(0xABCDEF, 200.0, 90.0, 0);
    const auto tisbVel = adsb::decodeMessage(adsb::sim::asDf18(velocity, 2));
    CHECK(tisbVel && std::holds_alternative<adsb::Unsupported>(tisbVel->body));

    const auto adsr = adsb::decodeMessage(adsb::sim::asDf18(ident, 6));
    CHECK(adsr && adsr->source == adsb::ReportSource::Adsr && !adsr->nonIcao);

    const auto cf4 = adsb::decodeMessage(adsb::sim::asDf18(ident, 4));
    CHECK(cf4 && std::holds_alternative<adsb::Unsupported>(cf4->body));
    const auto cf5 = adsb::decodeMessage(adsb::sim::asDf18(ident, 5));
    CHECK(cf5 && std::holds_alternative<adsb::Unsupported>(cf5->body));
    const auto cf7 = adsb::decodeMessage(adsb::sim::asDf18(ident, 7));
    CHECK(cf7 && std::holds_alternative<adsb::Unsupported>(cf7->body));
}

ADSB_TEST(message, reply_encoder_round_trip) {
    const auto altitude = adsb::decodeFrame(adsb::sim::encodeAltitudeReply(0xABCDEF, 12025));
    CHECK(altitude->icao == 0xABCDEF);
    CHECK(std::get<adsb::AltitudeReply>(altitude->body).altitudeFt == 12025);
    for (const char* squawk : {"0356", "1346", "7700", "0007", "7777"}) {
        const auto identity = adsb::decodeFrame(adsb::sim::encodeIdentityReply(0xABCDEF, squawk));
        CHECK(std::get<adsb::IdentityReply>(identity->body).squawk == squawk);
    }
}
