#include <cstdio>
#include <sstream>
#include <string>
#include <vector>

#include "adsb/sim.hpp"

#include "adsb/input.hpp"
#include "check.hpp"

ADSB_TEST(input, parses_all_line_styles) {
    const auto raw = adsb::parseHexLine("*8D4840D6202CC371C32CE0576098;");
    const auto bare = adsb::parseHexLine("  8d4840d6202cc371c32ce0576098\r");
    const auto stamped = adsb::parseHexLine("@000000B71B008D4840D6202CC371C32CE0576098;");
    CHECK(raw && bare && stamped);
    CHECK(raw->bytes == bare->bytes && raw->bytes == stamped->bytes);
    CHECK(!raw->timestamp.has_value());
    CHECK_NEAR(*stamped->timestamp, 1.0, 1e-9);
}

ADSB_TEST(input, rejects_malformed_lines) {
    CHECK(!adsb::parseHexLine("").has_value());
    CHECK(!adsb::parseHexLine("*8D4840D6;").has_value());
    CHECK(!adsb::parseHexLine("*ZZ4840D6202CC371C32CE0576098;").has_value());
    CHECK(!adsb::parseHexLine("@123;").has_value());
}

ADSB_TEST(input, reader_counts_valid_corrected_and_rejected) {
    std::istringstream in(
        "# comment\n"
        "*8D4840D6202CC371C32CE0576098;\n"
        "*8D4840D6202CC371C32CE0576099;\n"  // one bit off
        "*8D4840D6202CC371C32CE057FFFF;\n"  // unrecoverable
        "garbage\n"
        "\n");
    std::vector<adsb::RawFrame> frames;
    const auto stats = adsb::readHex(in, true, [] { return 12.5; },
                                     [&](const adsb::RawFrame& f) { frames.push_back(f); });
    CHECK(stats.lines == 4);
    CHECK(stats.valid == 1 && stats.corrected == 1 && stats.rejected == 2);
    CHECK(frames.size() == 2);
    CHECK(frames[0].time == 12.5);
    CHECK(frames[0].bytes == frames[1].bytes);
}

ADSB_TEST(input, short_frames_must_match_their_downlink_format) {
    const auto bare = adsb::parseHexLine("*5D484FDEA248F5;");
    const auto stamped = adsb::parseHexLine("@000000B71B005D484FDEA248F5;");
    CHECK(bare && stamped && bare->bytes == stamped->bytes);
    CHECK_NEAR(*stamped->timestamp, 1.0, 1e-9);
    CHECK(!adsb::parseHexLine("*8D4840D6202CC3;").has_value());                // DF17 cut short
    CHECK(!adsb::parseHexLine("*5D484FDEA248F500000000000000;").has_value());  // padded DF11
    CHECK(!adsb::parseHexLine("*5D484FDEA248F;").has_value());
    CHECK(!adsb::parseHexLine("*5D484FDEA248FG;").has_value());
    CHECK(!adsb::parseHexLine("@000000B71B00;").has_value());
}

ADSB_TEST(input, df18_hex_line_is_accepted) {
    const auto frame = adsb::sim::asDf18(adsb::sim::encodeIdentification(0xABCDEF, "TEST", 4, 0), 0);
    std::string line = "*";
    for (std::size_t i = 0; i < adsb::frameLength(frame); ++i) {
        char buf[3];
        std::snprintf(buf, sizeof buf, "%02X", static_cast<unsigned>(frame[i]));
        line += buf;
    }
    line += ";";
    CHECK(adsb::parseHexLine(line).has_value());
}

ADSB_TEST(input, reader_accepts_replies_of_confirmed_aircraft_only) {
    std::istringstream in(
        "*5D484FDEA248F5;\n"                // interrogator overlay, aircraft unknown
        "*5D484FDEA248E3;\n"                // plain parity
        "*5D484FDEA248F5;\n"
        "@00002AEA54005D484FDEA248F5;\n");  // 60 s: still valid
    std::vector<adsb::RawFrame> frames;
    const auto stats = adsb::readHex(in, true, [] { return 0.0; },
                                     [&](const adsb::RawFrame& f) { frames.push_back(f); });
    CHECK(stats.lines == 4 && stats.valid == 3 && stats.corrected == 0 && stats.rejected == 1);
    CHECK(frames.size() == 3 && frames.back().time == 60.0);
}
