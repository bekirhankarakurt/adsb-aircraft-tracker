#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <variant>

#include "adsb/crc.hpp"

namespace adsb {

enum class SpeedKind : std::uint8_t { GroundSpeed, IndicatedAirspeed, TrueAirspeed };

/// Origin of an extended squitter: DF17/DF18 ADS-B, ADS-R rebroadcast, or TIS-B.
enum class ReportSource : std::uint8_t { Adsb, Adsr, Tisb };

struct Identification {
    std::string callsign;
    std::string category;  // e.g. "A3"
};

struct AirbornePosition {
    std::optional<int> altitudeFt;  // barometric, 25 ft or Gillham 100 ft steps
    bool odd;
    std::uint32_t cprLat;
    std::uint32_t cprLon;
};

struct SurfacePosition {
    std::optional<double> speedKt;     // from the movement field; empty when unavailable or reserved
    std::optional<double> trackDeg;    // empty when the ground-track status bit is clear
    bool odd = false;
    bool timeSync = false;
    std::uint32_t cprLat = 0;
    std::uint32_t cprLon = 0;
};

struct Velocity {
    SpeedKind kind;
    std::optional<double> speedKt;
    std::optional<double> headingDeg;
    std::optional<int> verticalRateFpm;
};

/// Interrogator code overlaid on DF11 parity: II 0-15 or SI 1-63.
struct InterrogatorCode {
    bool surveillance;  // true = SI code, false = II code
    unsigned value;
};

struct AllCallReply {
    InterrogatorCode interrogator;  // II 0 also marks an unsolicited acquisition squitter
};

struct FlightStatus {
    bool alert;
    bool ident;                    // special position identification (SPI)
    std::optional<bool> onGround;  // not reported while SPI is active
};

struct AltitudeReply {
    std::optional<int> altitudeFt;
    FlightStatus status;
};

struct IdentityReply {
    std::string squawk;  // four octal digits
    FlightStatus status;
};

struct Unsupported {
    unsigned typeCode;
};

struct Message {
    std::uint32_t icao = 0;
    unsigned capability = 0;  // CA field; CF for DF18; zero for DF4/DF5, which do not carry one
    unsigned downlink = kDfExtendedSquitter;
    bool nonIcao = false;
    ReportSource source = ReportSource::Adsb;
    std::variant<Identification, AirbornePosition, SurfacePosition, Velocity, AllCallReply,
                 AltitudeReply, IdentityReply, Unsupported>
        body;
};

/// Ground speed in knots from a surface movement field; nullopt when unavailable or reserved.
[[nodiscard]] std::optional<double> decodeMovement(unsigned movement);

/// True when the 24-bit address of a DF17/DF18 frame is an ICAO aircraft address.
[[nodiscard]] bool icaoAddressAnnounced(const FrameBytes& frame);

/// Decodes a DF17 or DF18 extended squitter. Does not check the CRC; returns nullopt for other formats.
[[nodiscard]] std::optional<Message> decodeMessage(const FrameBytes& frame);

/// Splits a DF11 parity overlay into its code; nullopt when it is not a valid II or SI code.
[[nodiscard]] std::optional<InterrogatorCode> decodeInterrogator(std::uint32_t overlay);

/// Decodes a 56-bit DF4, DF5 or DF11 frame; nullopt for other formats. The DF4/DF5 address is
/// whatever the parity overlay yields, so the frame must have passed a FrameValidator first.
[[nodiscard]] std::optional<Message> decodeShortFrame(const FrameBytes& frame);

/// Decodes any supported frame, choosing the decoder by downlink format.
[[nodiscard]] std::optional<Message> decodeFrame(const FrameBytes& frame);

}  // namespace adsb
