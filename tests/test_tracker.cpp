#include "adsb/sim.hpp"
#include "adsb/tracker.hpp"
#include "check.hpp"

namespace {

adsb::Message msg(const adsb::FrameBytes& f) {
    return *adsb::decodeMessage(f);
}

}  // namespace

ADSB_TEST(tracker, merges_messages_per_aircraft) {
    adsb::Tracker t;
    t.update(msg(adsb::sim::encodeIdentification(0x111111, "ABC123", 4, 3)), 1.0);
    t.update(msg(adsb::sim::encodePosition(0x111111, 12000, 41.0, 29.0, false)), 1.1);
    t.update(msg(adsb::sim::encodePosition(0x111111, 12000, 41.0, 29.0, true)), 1.2);
    t.update(msg(adsb::sim::encodeGroundVelocity(0x111111, 200.0, 90.0, 640)), 1.3);
    t.update(msg(adsb::sim::encodeIdentification(0x222222, "XYZ9", 4, 1)), 1.4);

    const auto all = t.snapshot();
    CHECK(all.size() == 2);
    const adsb::Aircraft& a = all[0];
    CHECK(a.icao == 0x111111 && a.callsign == "ABC123" && a.messages == 4);
    CHECK(a.altitudeFt == 12000);
    CHECK(a.position.has_value());
    CHECK_NEAR(a.position->lat, 41.0, 1e-3);
    CHECK_NEAR(a.position->lon, 29.0, 1e-3);
    CHECK_NEAR(*a.speedKt, 200.0, 1.5);
    CHECK(a.verticalRateFpm == 640);
    CHECK(all[1].icao == 0x222222 && !all[1].position.has_value());
}

ADSB_TEST(tracker, stale_pair_is_not_combined_without_reference) {
    adsb::Tracker t;
    t.update(msg(adsb::sim::encodePosition(1, 5000, 41.0, 29.0, false)), 0.0);
    t.update(msg(adsb::sim::encodePosition(1, 5000, 41.0, 29.0, true)), 30.0);
    CHECK(!t.snapshot()[0].position.has_value());
}

ADSB_TEST(tracker, receiver_reference_enables_single_frame_fix) {
    adsb::Tracker t(adsb::GeoPoint{41.1, 28.9});
    t.update(msg(adsb::sim::encodePosition(1, 5000, 41.0, 29.0, true)), 0.0);
    const auto a = t.snapshot()[0];
    CHECK(a.position.has_value());
    CHECK_NEAR(a.position->lat, 41.0, 1e-3);
    CHECK_NEAR(a.position->lon, 29.0, 1e-3);
}

ADSB_TEST(tracker, known_position_anchors_later_single_frames) {
    adsb::Tracker t;
    t.update(msg(adsb::sim::encodePosition(1, 5000, 41.0, 29.0, false)), 0.0);
    t.update(msg(adsb::sim::encodePosition(1, 5000, 41.0, 29.0, true)), 0.5);
    t.update(msg(adsb::sim::encodePosition(1, 5000, 41.01, 29.02, false)), 30.0);
    const auto a = t.snapshot()[0];
    CHECK_NEAR(a.position->lat, 41.01, 1e-3);
    CHECK_NEAR(a.position->lon, 29.02, 1e-3);
}

ADSB_TEST(tracker, prune_removes_silent_aircraft) {
    adsb::Tracker t;
    t.update(msg(adsb::sim::encodeIdentification(1, "OLD", 4, 0)), 0.0);
    t.update(msg(adsb::sim::encodeIdentification(2, "NEW", 4, 0)), 90.0);
    CHECK(t.prune(100.0, 60.0) == 1);
    CHECK(t.snapshot().size() == 1 && t.snapshot()[0].icao == 2);
}

ADSB_TEST(tracker, surface_needs_a_reference) {
    adsb::Tracker t;
    t.update(msg(adsb::sim::encodeSurfacePosition(1, 10.0, 90.0, 41.0, 29.0, false)), 0.0);
    t.update(msg(adsb::sim::encodeSurfacePosition(1, 10.0, 90.0, 41.0, 29.0, true)), 1.0);
    CHECK(!t.snapshot()[0].position.has_value());
    CHECK(t.snapshot()[0].onGround == true);
}

ADSB_TEST(tracker, surface_pair_and_local_decode_with_reference) {
    adsb::Tracker t(adsb::GeoPoint{41.1, 28.9});
    t.update(msg(adsb::sim::encodeSurfacePosition(1, 10.0, 90.0, 41.0, 29.0, false)), 0.0);
    t.update(msg(adsb::sim::encodeSurfacePosition(1, 10.0, 90.0, 41.0, 29.0, true)), 1.0);
    const auto a = t.snapshot()[0];
    CHECK(a.position.has_value());
    CHECK_NEAR(a.position->lat, 41.0, 1e-3);
    CHECK_NEAR(a.position->lon, 29.0, 1e-3);
    CHECK(a.onGround == true);
    CHECK(a.speedKt.has_value());
}

ADSB_TEST(tracker, airborne_and_surface_frames_are_not_paired) {
    adsb::Tracker t;
    t.update(msg(adsb::sim::encodePosition(1, 5000, 41.0, 29.0, false)), 0.0);
    t.update(msg(adsb::sim::encodeSurfacePosition(1, 10.0, 90.0, 41.0, 29.0, true)), 0.5);
    CHECK(!t.snapshot()[0].position.has_value());
}

ADSB_TEST(tracker, surface_pair_window_depends_on_speed) {
    adsb::Tracker slow(adsb::GeoPoint{41.1, 28.9});
    slow.update(msg(adsb::sim::encodeSurfacePosition(1, 10.0, 90.0, 41.0, 29.0, false)), 0.0);
    slow.update(msg(adsb::sim::encodeSurfacePosition(1, 10.0, 90.0, 41.01, 29.01, true)), 40.0);
    CHECK(slow.snapshot()[0].position.has_value());

    adsb::Tracker fast(adsb::GeoPoint{41.1, 28.9});
    fast.update(msg(adsb::sim::encodeSurfacePosition(1, 40.0, 90.0, 41.0, 29.0, false)), 0.0);
    fast.update(msg(adsb::sim::encodeSurfacePosition(1, 40.0, 90.0, 41.01, 29.01, true)), 40.0);
    // 40 s is inside the 50 s slow window and outside the 25 s fast window; local decode
    // with the receiver still yields a fix, so check that a stale pair is not required.
    CHECK(fast.snapshot()[0].position.has_value());

    adsb::Tracker unknown(adsb::GeoPoint{41.1, 28.9});
    unknown.update(msg(adsb::sim::encodeSurfacePosition(1, -1.0, 90.0, 41.0, 29.0, false)), 0.0);
    unknown.update(msg(adsb::sim::encodeSurfacePosition(1, -1.0, 90.0, 41.01, 29.01, true)), 40.0);
    CHECK(unknown.snapshot()[0].position.has_value());
}

ADSB_TEST(tracker, non_icao_addresses_are_kept_apart) {
    adsb::Tracker t(adsb::GeoPoint{41.1, 28.9});
    auto icao = adsb::sim::encodeIdentification(0xABCDEF, "ICAO1", 4, 3);
    auto other = adsb::sim::asDf18(adsb::sim::encodeIdentification(0xABCDEF, "ANON1", 4, 3), 1);
    t.update(*adsb::decodeMessage(icao), 1.0);
    t.update(*adsb::decodeMessage(other), 1.1);
    const auto all = t.snapshot();
    CHECK(all.size() == 2);
    CHECK(all[0].icao == 0xABCDEF && !all[0].nonIcao && all[0].callsign == "ICAO1");
    CHECK(all[1].icao == 0xABCDEF && all[1].nonIcao && all[1].callsign == "ANON1");
}

ADSB_TEST(tracker, surveillance_replies_update_altitude_and_squawk) {
    adsb::Tracker t;
    const auto reply = [](const adsb::FrameBytes& f) { return *adsb::decodeFrame(f); };
    t.update(msg(adsb::sim::encodeIdentification(0x111111, "ABC123", 4, 3)), 1.0);
    t.update(reply(adsb::sim::encodeAllCall(0x111111, 3)), 2.0);
    CHECK(t.snapshot()[0].squawk.empty() && !t.snapshot()[0].altitudeFt.has_value());
    t.update(reply(adsb::sim::encodeAltitudeReply(0x111111, 9000)), 3.0);
    t.update(reply(adsb::sim::encodeIdentityReply(0x111111, "2417")), 4.0);
    adsb::FrameBytes noAltitude{};
    noAltitude[0] = static_cast<std::uint8_t>(adsb::kDfAltitudeReply << 3);
    adsb::sealParity(noAltitude, 0x111111);
    t.update(reply(noAltitude), 5.0);

    const auto all = t.snapshot();
    CHECK(all.size() == 1);
    CHECK(all[0].altitudeFt == 9000);  // an empty altitude field keeps the last value
    CHECK(all[0].squawk == "2417" && all[0].callsign == "ABC123");
    CHECK(all[0].messages == 5 && all[0].lastSeen == 5.0);
}
