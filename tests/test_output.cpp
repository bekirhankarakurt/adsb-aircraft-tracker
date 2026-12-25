#include <string>

#include "adsb/input.hpp"
#include "adsb/output.hpp"
#include "adsb/sim.hpp"
#include "check.hpp"

namespace {

bool contains(const std::string& haystack, const std::string& needle) {
    return haystack.find(needle) != std::string::npos;
}

std::vector<adsb::Aircraft> fixture() {
    adsb::Tracker t;
    t.update(*adsb::decodeMessage(adsb::sim::encodeIdentification(0xABC123, "TEST1", 4, 3)), 1.0);
    t.update(*adsb::decodeMessage(adsb::sim::encodePosition(0xABC123, 30000, 41.0, 29.0, false)), 1.0);
    t.update(*adsb::decodeMessage(adsb::sim::encodePosition(0xABC123, 30000, 41.0, 29.0, true)), 1.0);
    t.update(*adsb::decodeMessage(adsb::sim::encodeIdentification(0x000001, "BARE", 4, 0)), 1.0);
    return t.snapshot();
}

}  // namespace

ADSB_TEST(output, json_contains_fields_and_escapes) {
    const std::string json = adsb::toJson(fixture(), 3.0);
    CHECK(contains(json, "\"icao\":\"ABC123\""));
    CHECK(contains(json, "\"callsign\":\"TEST1\""));
    CHECK(contains(json, "\"alt_ft\":30000"));
    CHECK(contains(json, "\"lat\":41.00000"));
    CHECK(contains(json, "\"alt_ft\":null"));
    CHECK(contains(json, "\"seen_s\":2.0"));
}

ADSB_TEST(output, json_escapes_special_characters) {
    adsb::Aircraft a;
    a.callsign = "A\"B\\C";
    CHECK(contains(adsb::toJson({a}, 0.0), "\"callsign\":\"A\\\"B\\\\C\""));
}

ADSB_TEST(output, json_for_empty_table) {
    CHECK(adsb::toJson({}, 0.0) == "{\"now\":0.000,\"aircraft\":[]}\n");
}

ADSB_TEST(output, table_has_header_and_rows) {
    const std::string table = adsb::formatTable(fixture(), 3.0);
    CHECK(contains(table, "CALLSIGN"));
    CHECK(contains(table, "ABC123"));
    CHECK(contains(table, "30000"));
    CHECK(contains(table, "41.0000"));
}

ADSB_TEST(output, describe_message) {
    const auto m = *adsb::decodeMessage(adsb::sim::encodeIdentification(0x4BA8F2, "THY4KL", 4, 3));
    CHECK(adsb::describeMessage(m) == "4BA8F2 IDENT    THY4KL (A3)");
}

ADSB_TEST(output, html_embeds_snapshot) {
    const std::string json = adsb::toJson(fixture(), 3.0);
    const std::string page = adsb::renderMapHtml(json);
    CHECK(contains(page, "<canvas"));
    CHECK(contains(page, "let snapshot = {\"now\":3.000"));
    CHECK(!contains(page, "/*SNAPSHOT*/"));
}

ADSB_TEST(output, squawk_appears_only_when_known) {
    auto aircraft = fixture();
    CHECK(!contains(adsb::formatTable(aircraft, 3.0), "SQWK"));
    CHECK(contains(adsb::toJson(aircraft, 3.0), "\"squawk\":null"));
    aircraft[0].squawk = "0356";
    const std::string table = adsb::formatTable(aircraft, 3.0);
    CHECK(contains(table, "CALLSIGN SQWK ALT(ft)"));
    CHECK(contains(table, "0356"));
    CHECK(contains(adsb::toJson(aircraft, 3.0), "\"squawk\":\"0356\""));
}

ADSB_TEST(output, surface_and_source_fields) {
    adsb::Tracker t(adsb::GeoPoint{41.1, 28.9});
    t.update(*adsb::decodeMessage(adsb::sim::encodeIdentification(0x4B00A1, "TAXI1", 2, 1)), 1.0);
    t.update(*adsb::decodeMessage(adsb::sim::encodeSurfacePosition(0x4B00A1, 12.0, 80.0, 41.0, 29.0, false)),
             1.0);
    t.update(*adsb::decodeMessage(adsb::sim::encodeSurfacePosition(0x4B00A1, 12.0, 80.0, 41.0, 29.0, true)),
             1.1);
    auto other = adsb::sim::asDf18(adsb::sim::encodeIdentification(0x00F018, "GND17", 2, 3), 1);
    t.update(*adsb::decodeMessage(other), 1.2);
    const auto aircraft = t.snapshot();
    const std::string json = adsb::toJson(aircraft, 2.0);
    CHECK(contains(json, "\"on_ground\":true"));
    CHECK(contains(json, "\"source\":\"adsb\""));
    CHECK(contains(json, "\"icao\":\"~00F018\""));
    CHECK(contains(json, "\"non_icao\":true"));
    const std::string table = adsb::formatTable(aircraft, 2.0);
    CHECK(contains(table, "GND"));
    CHECK(contains(table, "~00F018"));
    CHECK(contains(table, "SRC"));
    const std::string html = adsb::renderMapHtml(json);
    CHECK(contains(html, "on_ground"));
    CHECK(contains(html, "#f4a261"));
}

ADSB_TEST(output, describe_surface_and_df18) {
    const auto surface = *adsb::decodeMessage(
        adsb::sim::encodeSurfacePosition(0x4B00A1, 12.0, 80.0, 41.0, 29.0, false));
    CHECK(contains(adsb::describeMessage(surface), "SURFACE"));
    const auto anon =
        *adsb::decodeMessage(adsb::sim::asDf18(adsb::sim::encodeIdentification(0x00F018, "GND17", 2, 3), 1));
    CHECK(contains(adsb::describeMessage(anon), "~00F018"));
}

ADSB_TEST(output, describe_surveillance_replies) {
    const auto describe = [](const char* hex) {
        return adsb::describeMessage(*adsb::decodeFrame(adsb::parseHexLine(hex)->bytes));
    };
    CHECK(describe("2000171806A983") == "4CA7E8 ALTITUDE alt=36000 airborne");
    CHECK(describe("2A00516D492B80") == "510AF9 IDENTITY squawk=0356 airborne alert");
    CHECK(describe("5D484FDEA248F5") == "484FDE ALLCALL  ca=5 ic=SI6");
    CHECK(describe("5D484FDEA248E3") == "484FDE ALLCALL  ca=5 ic=II0");
}
