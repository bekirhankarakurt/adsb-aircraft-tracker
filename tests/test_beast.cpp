#include <array>
#include <cstddef>
#include <cstdint>
#include <sstream>
#include <string>
#include <vector>

#include "adsb/beast.hpp"
#include "adsb/input.hpp"
#include "adsb/message.hpp"
#include "adsb/sim.hpp"
#include "check.hpp"

namespace {

constexpr std::uint64_t kSecond = 12000000;
constexpr std::uint64_t kMlatMarker = 0xFF004D4C4154;

const char* const kIdent = "8D4840D6202CC371C32CE0576098";  // published, KLM1023
const char* const kAllCall = "5D484FDEA248E3";               // published reply, plain parity

adsb::FrameBytes frame(const char* hex) {
    const auto parsed = adsb::parseHexLine(hex);
    CHECK(parsed.has_value());
    return parsed ? parsed->bytes : adsb::FrameBytes{};
}

/// Independent encoder, so the tests do not rely on the simulator's.
std::string beast(char type, std::uint64_t ticks, const std::string& payload,
                  std::uint8_t signal = 0x40) {
    std::string body;
    for (int shift = 40; shift >= 0; shift -= 8) {
        body.push_back(static_cast<char>((ticks >> shift) & 0xFF));
    }
    body.push_back(static_cast<char>(signal));
    body += payload;
    std::string out{'\x1A', type};
    for (const char c : body) {
        out.append(c == '\x1A' ? 2 : 1, c);
    }
    return out;
}

std::string rawBytes(const adsb::FrameBytes& bytes) {
    std::string out;
    for (std::size_t i = 0; i < adsb::frameLength(bytes); ++i) {
        out.push_back(static_cast<char>(bytes[i]));
    }
    return out;
}

std::string beast(std::uint64_t ticks, const char* hex) {
    const adsb::FrameBytes bytes = frame(hex);
    return beast(adsb::frameLength(bytes) == adsb::kLongFrameBytes ? '3' : '2', ticks,
                 rawBytes(bytes));
}

struct Result {
    adsb::BeastStats stats;
    std::vector<adsb::RawFrame> frames;
};

Result decode(const std::string& bytes, bool correct = true) {
    std::istringstream in(bytes);
    Result r;
    r.stats = adsb::readBeast(in, correct, [] { return 7.5; },
                              [&](const adsb::RawFrame& f) { r.frames.push_back(f); });
    return r;
}

}  // namespace

ADSB_TEST(beast, reads_long_and_short_frames_with_timestamps) {
    const Result r = decode(beast(kSecond, kIdent) + beast(3 * kSecond / 2, kAllCall));
    CHECK(r.stats.messages == 2 && r.stats.valid == 2 && r.stats.rejected == 0);
    CHECK(r.stats.skipped == 0 && r.stats.malformed == 0);
    CHECK(r.frames.size() == 2);
    if (r.frames.size() == 2) {
        CHECK(r.frames[0].bytes == frame(kIdent) && r.frames[1].bytes == frame(kAllCall));
        CHECK_NEAR(r.frames[0].time, 1.0, 1e-9);
        CHECK_NEAR(r.frames[1].time, 1.5, 1e-9);
    }
}

ADSB_TEST(beast, unescapes_every_field) {
    const adsb::FrameBytes bytes = adsb::sim::encodeIdentification(0x1A1A1A, "TEST1", 4, 3);
    const Result r = decode(beast('3', 0x1A1A1A1A1A1A, rawBytes(bytes), 0x1A) + beast(kSecond, kIdent));
    CHECK(r.stats.valid == 2 && r.stats.malformed == 0);
    CHECK(r.frames.size() == 2);
    if (!r.frames.empty()) {
        CHECK(r.frames[0].bytes == bytes);
        CHECK_NEAR(r.frames[0].time, static_cast<double>(0x1A1A1A1A1A1A) / 12.0e6, 1e-6);
    }
}

ADSB_TEST(beast, skips_other_message_types) {
    const std::string status(14, '\x1A');
    const Result r = decode(beast('1', kSecond, std::string(2, '\x1A')) + beast('4', kSecond, status) +
                          beast('5', kSecond, status) + beast(kSecond, kIdent));
    CHECK(r.stats.skipped == 3 && r.stats.malformed == 0);
    CHECK(r.stats.messages == 1 && r.stats.valid == 1);
}

ADSB_TEST(beast, resynchronizes_after_damage) {
    const std::string good = beast(kSecond, kIdent);
    const std::string unknownType = beast('9', kSecond, std::string(14, 'x'));
    const Result r = decode("noise" + good + good.substr(0, 12) + good + unknownType + good + "tail" +
                          good);
    CHECK(r.stats.valid == 4 && r.stats.rejected == 0);
    CHECK(r.stats.malformed == 2);  // the truncated message and the unknown type
}

ADSB_TEST(beast, any_cut_loses_only_the_cut_message) {
    const adsb::FrameBytes bytes = adsb::sim::encodeIdentification(0x1A1A1A, "TEST1", 4, 3);
    const std::string first = beast('3', kSecond, rawBytes(bytes));
    for (std::size_t cut = 1; cut < first.size(); ++cut) {
        const Result head = decode(first.substr(0, cut));
        CHECK(head.frames.empty() && head.stats.malformed == 1);
        // Joining mid-stream may take the next message with it, never the one after that.
        const Result tail = decode(first.substr(cut) + beast(kSecond, kIdent) + beast(kSecond, kIdent));
        CHECK(!tail.frames.empty() && tail.frames.back().bytes == frame(kIdent));
    }
}

ADSB_TEST(beast, handles_empty_and_escape_only_input) {
    CHECK(decode("").stats.malformed == 0);
    CHECK(decode("\x1A").stats.malformed == 1);
    const Result r = decode(std::string(1001, '\x1A'));
    CHECK(r.stats.messages == 0 && r.stats.malformed == 1 && r.frames.empty());
}

ADSB_TEST(beast, rejects_length_and_parity_errors) {
    const std::string ident = rawBytes(frame(kIdent));
    std::string flipped = ident;
    flipped[13] = static_cast<char>(flipped[13] ^ 0x01);
    std::string broken = ident;
    broken[12] = '\xFF';
    broken[13] = '\xFF';
    const std::string bytes =
        beast('2', kSecond, ident.substr(0, 7)) +                              // DF17 as short
        beast('3', kSecond, rawBytes(frame(kAllCall)) + std::string(7, '\0')) +  // DF11 as long
        beast('3', kSecond, flipped) + beast('3', kSecond, broken);
    const Result fixed = decode(bytes);
    CHECK(fixed.stats.messages == 4 && fixed.stats.corrected == 1 && fixed.stats.rejected == 3);
    CHECK(fixed.frames.size() == 1 && fixed.frames[0].corrected);
    const Result strict = decode(bytes, false);
    CHECK(strict.stats.corrected == 0 && strict.stats.rejected == 4 && strict.frames.empty());
}

ADSB_TEST(beast, frames_without_reception_time_do_not_move_the_clock) {
    const Result r = decode(beast(0, kIdent) + beast(20 * kSecond, kIdent) +
                          beast(kMlatMarker, kIdent) + beast(0, kIdent) +
                          beast(21 * kSecond, kIdent));
    const std::array<double, 5> expected{7.5, 20.0, 20.0, 20.0, 21.0};
    CHECK(r.frames.size() == expected.size());
    for (std::size_t i = 0; i < r.frames.size() && i < expected.size(); ++i) {
        CHECK_NEAR(r.frames[i].time, expected[i], 1e-9);
    }
}

ADSB_TEST(beast, surface_scenario_round_trips) {
    adsb::sim::ScenarioOptions options;
    options.cycles = 1;
    options.surface = true;
    const auto frames = adsb::sim::buildScenario(options);
    const Result r = decode(adsb::sim::toBeast(frames));
    CHECK(r.frames.size() == frames.size());
}

ADSB_TEST(beast, simulator_output_round_trips) {
    adsb::sim::ScenarioOptions options;
    options.surveillance = true;
    const auto frames = adsb::sim::buildScenario(options);
    const Result r = decode(adsb::sim::toBeast(frames));
    CHECK(r.stats.messages == frames.size() && r.stats.malformed == 0 && r.stats.skipped == 0);
    CHECK(r.frames.size() == frames.size());
    for (std::size_t i = 0; i < r.frames.size() && i < frames.size(); ++i) {
        CHECK(r.frames[i].bytes == frames[i]);
        CHECK_NEAR(r.frames[i].time, 0.001 * static_cast<double>(i + 1), 1e-9);
    }
}
