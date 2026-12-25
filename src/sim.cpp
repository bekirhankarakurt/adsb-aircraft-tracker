#include "adsb/sim.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

#include "adsb/cpr.hpp"

namespace adsb::sim {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr char kCharset[] = "?ABCDEFGHIJKLMNOPQRSTUVWXYZ????? ???????????????0123456789??????";

/// Places `value` into a 56-bit ME field; bit numbering follows the standard (1 = MSB).
void putBits(std::uint64_t& me, unsigned firstBit, unsigned width, std::uint64_t value) {
    me |= (value & ((std::uint64_t{1} << width) - 1)) << (56u - (firstBit - 1u) - width);
}

FrameBytes assemble(std::uint32_t icao, std::uint64_t me) {
    FrameBytes f{};
    f[0] = static_cast<std::uint8_t>(kDfExtendedSquitter << 3 | 5u);
    f[1] = static_cast<std::uint8_t>(icao >> 16);
    f[2] = static_cast<std::uint8_t>(icao >> 8);
    f[3] = static_cast<std::uint8_t>(icao);
    for (std::size_t i = 0; i < 7; ++i) {
        f[4 + i] = static_cast<std::uint8_t>(me >> (48u - 8u * i));
    }
    sealParity(f);
    return f;
}

unsigned movementCode(double speedKt) {
    if (speedKt < 0.0) {
        return 0;
    }
    if (speedKt < 0.125) {
        return 1;
    }
    if (speedKt < 1.0) {
        return 2u + static_cast<unsigned>((speedKt - 0.125) / 0.125);
    }
    if (speedKt < 2.0) {
        return 9u + static_cast<unsigned>((speedKt - 1.0) / 0.25);
    }
    if (speedKt < 15.0) {
        return 13u + static_cast<unsigned>((speedKt - 2.0) / 0.5);
    }
    if (speedKt < 70.0) {
        return 39u + static_cast<unsigned>(speedKt - 15.0);
    }
    if (speedKt < 100.0) {
        return 94u + static_cast<unsigned>((speedKt - 70.0) / 2.0);
    }
    if (speedKt < 175.0) {
        return 109u + static_cast<unsigned>((speedKt - 100.0) / 5.0);
    }
    return 124;
}

unsigned altitudeCode12(int altitudeFt) {
    const auto n = static_cast<unsigned>((altitudeFt + 1000) / 25);
    return ((n & 0x7F0u) << 1) | 0x10u | (n & 0xFu);
}

/// DF4/DF5 body: flight status, DR and UM stay zero; the address goes into the parity.
FrameBytes assembleReply(unsigned format, std::uint32_t icao, unsigned code13) {
    FrameBytes f{};
    f[0] = static_cast<std::uint8_t>(format << 3);
    f[2] = static_cast<std::uint8_t>(code13 >> 8);
    f[3] = static_cast<std::uint8_t>(code13);
    sealParity(f, icao);
    return f;
}

unsigned charIndex(char c) {
    const char* p = std::find(std::begin(kCharset), std::end(kCharset) - 1, c);
    return p == std::end(kCharset) - 1 ? 0u : static_cast<unsigned>(p - kCharset);
}

class Xorshift {
public:
    explicit Xorshift(std::uint64_t seed) : state_(scramble(seed)) {}
    double uniform() {  // [0, 1)
        state_ ^= state_ >> 12;
        state_ ^= state_ << 25;
        state_ ^= state_ >> 27;
        return static_cast<double>((state_ * 0x2545F4914F6CDD1Dull) >> 11) / 9007199254740992.0;
    }

private:
    static std::uint64_t scramble(std::uint64_t seed) { return seed * 0x9E3779B97F4A7C15ull + 1ull; }

    std::uint64_t state_;
};

std::uint8_t toAdc(double v) {
    return static_cast<std::uint8_t>(std::lround(std::clamp(v, 0.0, 255.0)));
}

struct Plan {
    std::uint32_t icao;
    const char* callsign;
    unsigned category;
    double lat;
    double lon;
    int altitudeFt;
    double speedKt;
    double headingDeg;
    int verticalRateFpm;
    const char* squawk;
};

constexpr Plan kPlans[] = {
    {0x4BA8F2, "THY4KL", 3, 41.2000, 28.7500, 8000, 250.0, 75.0, 1500, "2417"},
    {0x4BC1D5, "PGT2312", 3, 40.9000, 29.4000, 36000, 440.0, 270.0, 0, "5630"},
    {0x4BB3A7, "TKJ77", 2, 41.4500, 28.2000, 22000, 320.0, 150.0, -1800, "1052"},
};

}  // namespace

FrameBytes encodeIdentification(std::uint32_t icao, const std::string& callsign, unsigned typeCode,
                                unsigned category) {
    std::uint64_t me = 0;
    putBits(me, 1, 5, typeCode);
    putBits(me, 6, 3, category);
    for (unsigned i = 0; i < 8; ++i) {
        const char c = i < callsign.size() ? callsign[i] : ' ';
        putBits(me, 9 + 6 * i, 6, charIndex(c));
    }
    return assemble(icao, me);
}

FrameBytes encodePosition(std::uint32_t icao, int altitudeFt, double lat, double lon, bool odd) {
    const CprCoordinates cpr = cprEncode({lat, lon}, odd);
    std::uint64_t me = 0;
    putBits(me, 1, 5, 11);
    putBits(me, 9, 12, altitudeCode12(altitudeFt));
    putBits(me, 22, 1, odd ? 1u : 0u);
    putBits(me, 23, 17, cpr.lat);
    putBits(me, 40, 17, cpr.lon);
    return assemble(icao, me);
}

FrameBytes encodeGroundVelocity(std::uint32_t icao, double speedKt, double headingDeg,
                                int verticalRateFpm) {
    const double rad = headingDeg * kPi / 180.0;
    const long east = std::lround(speedKt * std::sin(rad));
    const long north = std::lround(speedKt * std::cos(rad));
    std::uint64_t me = 0;
    putBits(me, 1, 5, 19);
    putBits(me, 6, 3, 1);
    putBits(me, 14, 1, east < 0 ? 1u : 0u);
    putBits(me, 15, 10, static_cast<std::uint64_t>(std::labs(east)) + 1u);
    putBits(me, 25, 1, north < 0 ? 1u : 0u);
    putBits(me, 26, 10, static_cast<std::uint64_t>(std::labs(north)) + 1u);
    putBits(me, 37, 1, verticalRateFpm < 0 ? 1u : 0u);
    putBits(me, 38, 9, static_cast<std::uint64_t>(std::abs(verticalRateFpm) / 64) + 1u);
    return assemble(icao, me);
}

FrameBytes encodeSurfacePosition(std::uint32_t icao, double speedKt, double trackDeg, double lat,
                                 double lon, bool odd) {
    const CprCoordinates cpr = cprEncodeSurface({lat, lon}, odd);
    const unsigned track = static_cast<unsigned>(std::lround(trackDeg * 128.0 / 360.0)) & 0x7Fu;
    std::uint64_t me = 0;
    putBits(me, 1, 5, 7);
    putBits(me, 6, 7, movementCode(speedKt));
    putBits(me, 13, 1, 1);
    putBits(me, 14, 7, track);
    putBits(me, 22, 1, odd ? 1u : 0u);
    putBits(me, 23, 17, cpr.lat);
    putBits(me, 40, 17, cpr.lon);
    return assemble(icao, me);
}

FrameBytes asDf18(FrameBytes frame, unsigned cf) {
    frame[0] = static_cast<std::uint8_t>((kDfExtendedSquitterNt << 3) | (cf & 7u));
    sealParity(frame);
    return frame;
}

FrameBytes encodeAllCall(std::uint32_t icao, unsigned interrogatorOverlay) {
    FrameBytes f{};
    f[0] = static_cast<std::uint8_t>(kDfAllCallReply << 3 | 5u);
    f[1] = static_cast<std::uint8_t>(icao >> 16);
    f[2] = static_cast<std::uint8_t>(icao >> 8);
    f[3] = static_cast<std::uint8_t>(icao);
    sealParity(f, interrogatorOverlay);
    return f;
}

FrameBytes encodeAltitudeReply(std::uint32_t icao, int altitudeFt) {
    const unsigned code = altitudeCode12(altitudeFt);
    return assembleReply(kDfAltitudeReply, icao, ((code & 0xFC0u) << 1) | (code & 0x3Fu));
}

FrameBytes encodeIdentityReply(std::uint32_t icao, const std::string& squawk) {
    // Bit position of each digit's 1, 2 and 4 pulse, digits in A B C D order.
    constexpr unsigned kPulses[4][3] = {{11, 9, 7}, {5, 3, 1}, {12, 10, 8}, {4, 2, 0}};
    unsigned code = 0;
    for (std::size_t digit = 0; digit < 4 && digit < squawk.size(); ++digit) {
        const auto value = static_cast<unsigned>(squawk[digit] - '0');
        for (unsigned pulse = 0; pulse < 3; ++pulse) {
            code |= ((value >> pulse) & 1u) << kPulses[digit][pulse];
        }
    }
    return assembleReply(kDfIdentityReply, icao, code);
}

std::vector<FrameBytes> buildScenario(const ScenarioOptions& options) {
    std::vector<FrameBytes> frames;
    for (unsigned cycle = 0; cycle < options.cycles; ++cycle) {
        const double t = cycle * options.cycleSeconds;
        for (const Plan& p : kPlans) {
            const double rad = p.headingDeg * kPi / 180.0;
            const double meters = p.speedKt * 0.514444 * t;
            const double lat = p.lat + meters * std::cos(rad) / 111320.0;
            const double lon =
                p.lon + meters * std::sin(rad) / (111320.0 * std::cos(p.lat * kPi / 180.0));
            const int alt = p.altitudeFt + static_cast<int>(p.verticalRateFpm * t / 60.0 / 25.0) * 25;
            frames.push_back(encodeIdentification(p.icao, p.callsign, 4, p.category));
            frames.push_back(encodePosition(p.icao, alt, lat, lon, false));
            frames.push_back(encodePosition(p.icao, alt, lat, lon, true));
            frames.push_back(
                encodeGroundVelocity(p.icao, p.speedKt, p.headingDeg, p.verticalRateFpm));
            if (options.surveillance) {
                frames.push_back(encodeAllCall(p.icao, cycle % 16));
                frames.push_back(encodeAltitudeReply(p.icao, alt));
                frames.push_back(encodeIdentityReply(p.icao, p.squawk));
            }
        }
        if (options.surface) {
            constexpr std::uint32_t kTaxiIcao = 0x4B00A1;
            constexpr std::uint32_t kNtAddress = 0x00F018;
            const double taxiLat = 40.9760 + 0.00015 * static_cast<double>(cycle);
            const double taxiLon = 28.8140 + 0.00040 * static_cast<double>(cycle);
            frames.push_back(encodeIdentification(kTaxiIcao, "TAXI1", 2, 1));
            frames.push_back(encodeSurfacePosition(kTaxiIcao, 12.0, 80.0, taxiLat, taxiLon, false));
            frames.push_back(encodeSurfacePosition(kTaxiIcao, 12.0, 80.0, taxiLat, taxiLon, true));
            frames.push_back(asDf18(encodeIdentification(kNtAddress, "GND17", 2, 3), 1));
            frames.push_back(
                asDf18(encodeSurfacePosition(kNtAddress, 8.0, 270.0, taxiLat + 0.001, taxiLon, false),
                       1));
            frames.push_back(
                asDf18(encodeSurfacePosition(kNtAddress, 8.0, 270.0, taxiLat + 0.001, taxiLon, true),
                       1));
        }
    }
    if (options.corruptEvery > 0) {
        for (std::size_t i = options.corruptEvery - 1; i < frames.size(); i += options.corruptEvery) {
            const std::size_t bit = 8 + (i * 37) % (frameLength(frames[i]) * 8 - 16);  // never touch the DF field
            frames[i][bit / 8] = static_cast<std::uint8_t>(frames[i][bit / 8] ^ (0x80u >> (bit % 8)));
        }
    }
    return frames;
}

std::vector<std::uint8_t> synthesizeIq(const std::vector<FrameBytes>& frames,
                                       const IqOptions& options) {
    Xorshift rng(options.seed);
    std::vector<std::uint8_t> out;
    out.reserve((frames.size() + 1) * (options.gapSamples + 240) * 2);

    const auto emit = [&](double pulseI, double pulseQ) {
        out.push_back(toAdc(127.5 + pulseI + (rng.uniform() * 2.0 - 1.0) * options.noise));
        out.push_back(toAdc(127.5 + pulseQ + (rng.uniform() * 2.0 - 1.0) * options.noise));
    };
    const auto silence = [&](std::size_t n) {
        for (std::size_t i = 0; i < n; ++i) {
            emit(0.0, 0.0);
        }
    };

    silence(options.gapSamples);
    for (const FrameBytes& frame : frames) {
        const double phase = rng.uniform() * 2.0 * kPi;
        const double pi = options.amplitude * std::cos(phase);
        const double pq = options.amplitude * std::sin(phase);
        std::array<bool, 240> chips{};
        for (const std::size_t s : {0u, 2u, 7u, 9u}) {
            chips[s] = true;
        }
        for (std::size_t bit = 0; bit < frameLength(frame) * 8; ++bit) {
            const bool one = (frame[bit / 8] & (0x80u >> (bit % 8))) != 0;
            chips[16 + 2 * bit + (one ? 0 : 1)] = true;
        }
        const std::size_t used = 16 + frameLength(frame) * 16;
        for (std::size_t i = 0; i < used; ++i) {
            emit(chips[i] ? pi : 0.0, chips[i] ? pq : 0.0);
        }
        silence(options.gapSamples);
    }
    return out;
}

std::string toHexLines(const std::vector<FrameBytes>& frames) {
    std::string out;
    for (const FrameBytes& f : frames) {
        out.push_back('*');
        for (std::size_t i = 0; i < frameLength(f); ++i) {
            char buf[3];
            std::snprintf(buf, sizeof buf, "%02X", static_cast<unsigned>(f[i]));
            out += buf;
        }
        out += ";\n";
    }
    return out;
}

std::string toBeast(const std::vector<FrameBytes>& frames) {
    constexpr char kEscape = '\x1A';
    constexpr std::uint64_t kTicksPerFrame = 12000;  // 1 ms at 12 MHz
    constexpr std::uint8_t kSignalLevel = 0x80;
    std::string out;
    const auto put = [&out](std::uint8_t byte) {
        const char c = static_cast<char>(byte);
        out.append(c == kEscape ? 2 : 1, c);
    };
    std::uint64_t ticks = 0;
    for (const FrameBytes& f : frames) {
        ticks += kTicksPerFrame;
        out.push_back(kEscape);
        out.push_back(frameLength(f) == kLongFrameBytes ? '3' : '2');
        for (unsigned shift = 48; shift > 0; shift -= 8) {
            put(static_cast<std::uint8_t>((ticks >> (shift - 8)) & 0xFFu));
        }
        put(kSignalLevel);
        for (std::size_t i = 0; i < frameLength(f); ++i) {
            put(f[i]);
        }
    }
    return out;
}

}  // namespace adsb::sim
