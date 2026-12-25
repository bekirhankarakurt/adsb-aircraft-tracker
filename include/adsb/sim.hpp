#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "adsb/crc.hpp"

namespace adsb::sim {

[[nodiscard]] FrameBytes encodeIdentification(std::uint32_t icao, const std::string& callsign,
                                              unsigned typeCode, unsigned category);
[[nodiscard]] FrameBytes encodePosition(std::uint32_t icao, int altitudeFt, double lat, double lon,
                                        bool odd);
[[nodiscard]] FrameBytes encodeGroundVelocity(std::uint32_t icao, double speedKt,
                                              double headingDeg, int verticalRateFpm);
[[nodiscard]] FrameBytes encodeSurfacePosition(std::uint32_t icao, double speedKt, double trackDeg,
                                               double lat, double lon, bool odd);

/// Rewrites a DF17 frame as DF18 with the given CF and reseals parity.
[[nodiscard]] FrameBytes asDf18(FrameBytes frame, unsigned cf);

/// DF11 reply; `interrogatorOverlay` is the 7-bit CL/IC value (0 for an acquisition squitter).
[[nodiscard]] FrameBytes encodeAllCall(std::uint32_t icao, unsigned interrogatorOverlay);
/// DF4 reply with a 25 ft altitude code, airborne.
[[nodiscard]] FrameBytes encodeAltitudeReply(std::uint32_t icao, int altitudeFt);
/// DF5 reply, airborne; `squawk` holds four octal digits.
[[nodiscard]] FrameBytes encodeIdentityReply(std::uint32_t icao, const std::string& squawk);

struct ScenarioOptions {
    unsigned cycles = 5;
    double cycleSeconds = 4.0;
    unsigned corruptEvery = 0;  // flip one bit in every Nth frame (0 = none)
    bool surveillance = false;  // add DF11, DF4 and DF5 replies to every cycle
    bool surface = false;       // add a taxiing aircraft and a DF18 emitter
};

/// Three aircraft near Istanbul; each cycle emits identification, even/odd position, velocity
/// and, on request, the surveillance replies.
[[nodiscard]] std::vector<FrameBytes> buildScenario(const ScenarioOptions& options);

struct IqOptions {
    std::uint64_t seed = 1;
    double noise = 6.0;       // uniform noise amplitude in ADC counts
    double amplitude = 90.0;  // pulse amplitude in ADC counts
    std::size_t gapSamples = 600;
};

/// 2 Msps unsigned 8-bit IQ with a silent gap before, between and after the frames.
[[nodiscard]] std::vector<std::uint8_t> synthesizeIq(const std::vector<FrameBytes>& frames,
                                                     const IqOptions& options);

[[nodiscard]] std::string toHexLines(const std::vector<FrameBytes>& frames);

/// Beast binary messages with a fixed signal level, stamped 1 ms apart.
[[nodiscard]] std::string toBeast(const std::vector<FrameBytes>& frames);

}  // namespace adsb::sim
