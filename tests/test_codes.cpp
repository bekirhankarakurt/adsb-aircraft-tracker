#include <iterator>
#include <map>
#include <string>

#include "adsb/codes.hpp"
#include "check.hpp"

namespace {

/// Converts a Gillham string in the published D2 D4 A1 A2 A4 B1 B2 B4 C1 C2 C4 order to the
/// 13-bit field C1 A1 C2 A2 C4 A4 M B1 Q B2 D2 B4 D4 with M = Q = 0.
unsigned fieldFromGray(const std::string& gray) {
    constexpr unsigned kShift[] = {2, 0, 11, 9, 7, 5, 3, 1, 12, 10, 8};
    unsigned field = 0;
    for (std::size_t i = 0; i < gray.size(); ++i) {
        field |= (gray[i] == '1' ? 1u : 0u) << kShift[i];
    }
    return field;
}

unsigned bitCount(unsigned v) {
    unsigned n = 0;
    for (; v != 0; v &= v - 1) {
        ++n;
    }
    return n;
}

}  // namespace

// Code/altitude pairs published in the pyModeS test suite.
ADSB_TEST(codes, gillham_published_altitudes) {
    const struct {
        const char* gray;
        int altitudeFt;
    } vectors[] = {
        {"00000000010", -1000}, {"00000001010", -500},  {"00000011011", -100},
        {"00000011010", 0},     {"00000011110", 100},   {"00000010011", 600},
        {"00000110010", 1000},  {"00001001001", 5800},  {"00011100100", 10300},
        {"01100011010", 32000}, {"01110000100", 46300}, {"01010101100", 50200},
        {"11011110100", 73200}, {"10000000011", 126600}, {"10000000001", 126700},
    };
    for (const auto& v : vectors) {
        CHECK(adsb::decodeAltitude13(fieldFromGray(v.gray)) == v.altitudeFt);
    }
}

// Defining properties of the code: every 100 ft step from -1200 to 126700 ft has exactly one
// pattern, and neighbouring steps differ in a single pulse.
ADSB_TEST(codes, gillham_is_a_complete_gray_sequence) {
    std::map<int, unsigned> byAltitude;
    std::size_t assigned = 0;
    for (unsigned field = 0; field < 0x2000; ++field) {
        if ((field & 0x50u) != 0) {
            continue;  // M or Q set
        }
        if (const auto altitude = adsb::decodeAltitude13(field)) {
            ++assigned;
            byAltitude[*altitude] = field;
        }
    }
    CHECK(assigned == 1280);
    CHECK(byAltitude.size() == assigned);
    CHECK(byAltitude.begin()->first == -1200);
    CHECK(byAltitude.rbegin()->first == 126700);
    for (auto it = byAltitude.begin(), next = std::next(it); next != byAltitude.end(); ++it, ++next) {
        CHECK(next->first - it->first == 100);
        CHECK(bitCount(next->second ^ it->second) == 1);
    }
}

ADSB_TEST(codes, unassigned_gillham_patterns_are_rejected) {
    // C1 C2 C4 = 000, 101 and 111 do not occur in the 100 ft cycle.
    CHECK(!adsb::decodeAltitude13(0).has_value());
    CHECK(!adsb::decodeAltitude13(fieldFromGray("00000011000")).has_value());
    CHECK(!adsb::decodeAltitude13(fieldFromGray("00000011101")).has_value());
    CHECK(!adsb::decodeAltitude13(fieldFromGray("00000011111")).has_value());
}

ADSB_TEST(codes, metric_altitude_is_not_reported_as_feet) {
    CHECK(!adsb::decodeAltitude13(0x0040).has_value());
    CHECK(!adsb::decodeAltitude13(0x1758).has_value());
}

ADSB_TEST(codes, q_bit_altitude) {
    CHECK(adsb::decodeAltitude13(0x1718) == 36000);  // AC field of 2000171806A983
    CHECK(adsb::decodeAltitude13(0x14B4) == 32300);  // AC field of A02014B4...
    CHECK(adsb::decodeAltitude13(0x0010) == -1000);  // N = 0
    CHECK(adsb::decodeAltitude13(0x1FBF) == 50175);  // N = 2047
}

ADSB_TEST(codes, twelve_bit_field_omits_the_metric_bit) {
    CHECK(adsb::decodeAltitude12(0xC38) == 38000);  // 8D40621D58C382D690C8AC2863A7
    CHECK(adsb::decodeAltitude12(0x60B) == 32000);  // 01100011010 without M
    CHECK(!adsb::decodeAltitude12(0).has_value());
}

ADSB_TEST(codes, squawk) {
    CHECK(adsb::decodeSquawk(0x116D) == "0356");  // ID field of 2A00516D492B80
    CHECK(adsb::decodeSquawk(0x092D) == "1346");  // ID field of A800292D...
    CHECK(adsb::decodeSquawk(0x0000) == "0000");
    CHECK(adsb::decodeSquawk(0x1FBF) == "7777");
    CHECK(adsb::decodeSquawk(0x0AAA) == "7700");  // A1 A2 A4 B1 B2 B4
}
