#include "adsb/message.hpp"

#include <cmath>

#include "adsb/codes.hpp"

namespace adsb {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr char kCharset[] = "?ABCDEFGHIJKLMNOPQRSTUVWXYZ????? ???????????????0123456789??????";

using Me = const std::uint8_t*;

std::optional<Velocity> decodeVelocity(Me me);

Identification decodeIdentification(Me me, unsigned typeCode) {
    std::uint64_t bits = 0;
    for (int i = 1; i <= 6; ++i) {
        bits = (bits << 8) | me[i];
    }
    Identification id;
    for (unsigned c = 0; c < 8; ++c) {
        id.callsign.push_back(kCharset[(bits >> (42u - 6u * c)) & 0x3Fu]);
    }
    while (!id.callsign.empty() && id.callsign.back() == ' ') {
        id.callsign.pop_back();
    }
    const char set = static_cast<char>('A' + (4 - static_cast<int>(typeCode)));
    id.category = std::string{set, static_cast<char>('0' + (me[0] & 7))};
    return id;
}

void decodeCprFields(Me me, bool& odd, std::uint32_t& cprLat, std::uint32_t& cprLon) {
    odd = ((me[2] >> 2) & 1u) != 0;
    cprLat = (static_cast<std::uint32_t>(me[2] & 3u) << 15) |
             (static_cast<std::uint32_t>(me[3]) << 7) | (me[4] >> 1);
    cprLon = (static_cast<std::uint32_t>(me[4] & 1u) << 16) |
             (static_cast<std::uint32_t>(me[5]) << 8) | me[6];
}

AirbornePosition decodePosition(Me me, unsigned typeCode) {
    AirbornePosition p{};
    const unsigned alt = (static_cast<unsigned>(me[1]) << 4) | (me[2] >> 4);
    if (typeCode <= 18) {
        p.altitudeFt = decodeAltitude12(alt);
    }
    decodeCprFields(me, p.odd, p.cprLat, p.cprLon);
    return p;
}

SurfacePosition decodeSurface(Me me) {
    SurfacePosition p{};
    const unsigned movement = ((static_cast<unsigned>(me[0]) & 7u) << 4) | (me[1] >> 4);
    p.speedKt = decodeMovement(movement);
    const bool trackValid = ((me[1] >> 3) & 1u) != 0;
    if (trackValid) {
        const unsigned track = ((static_cast<unsigned>(me[1]) & 7u) << 4) | (me[2] >> 4);
        p.trackDeg = track * 360.0 / 128.0;
    }
    p.timeSync = ((me[2] >> 3) & 1u) != 0;
    decodeCprFields(me, p.odd, p.cprLat, p.cprLon);
    return p;
}

bool tisbLayoutMatchesDf17(unsigned typeCode) {
    return (typeCode >= 1 && typeCode <= 4) || (typeCode >= 5 && typeCode <= 8) ||
           (typeCode >= 9 && typeCode <= 18) || (typeCode >= 20 && typeCode <= 22);
}

bool imfSet(Me me, unsigned typeCode) {
    if (typeCode >= 5 && typeCode <= 8) {
        return ((me[2] >> 3) & 1u) != 0;  // ME bit 21
    }
    if ((typeCode >= 9 && typeCode <= 18) || (typeCode >= 20 && typeCode <= 22)) {
        return (me[0] & 1u) != 0;  // ME bit 8
    }
    if (typeCode == 19) {
        return (me[1] & 0x80u) != 0;  // ME bit 9
    }
    return false;
}

void decodeMe(Message& msg, Me me, bool tisbFine) {
    const unsigned typeCode = me[0] >> 3;
    if (tisbFine && !tisbLayoutMatchesDf17(typeCode)) {
        msg.body = Unsupported{typeCode};
        return;
    }
    if (typeCode >= 1 && typeCode <= 4) {
        msg.body = decodeIdentification(me, typeCode);
    } else if (typeCode >= 5 && typeCode <= 8) {
        msg.body = decodeSurface(me);
    } else if ((typeCode >= 9 && typeCode <= 18) || (typeCode >= 20 && typeCode <= 22)) {
        msg.body = decodePosition(me, typeCode);
    } else if (typeCode == 19) {
        if (const auto v = decodeVelocity(me)) {
            msg.body = *v;
        } else {
            msg.body = Unsupported{typeCode};
        }
    } else {
        msg.body = Unsupported{typeCode};
    }
}

double headingFromComponents(double east, double north) {
    double deg = std::atan2(east, north) * 180.0 / kPi;
    if (deg < 0.0) {
        deg += 360.0;
    }
    return deg;
}

std::optional<Velocity> decodeVelocity(Me me) {
    const unsigned subtype = me[0] & 7u;
    if (subtype < 1 || subtype > 4) {
        return std::nullopt;
    }
    const bool westOrFlag = ((me[1] >> 2) & 1u) != 0;
    const int field1 = ((me[1] & 3) << 8) | me[2];
    const bool southOrType = (me[3] >> 7) != 0;
    const int field2 = ((me[3] & 0x7F) << 3) | (me[4] >> 5);
    const bool descending = ((me[4] >> 3) & 1u) != 0;
    const int vr = ((me[4] & 7) << 6) | (me[5] >> 2);

    Velocity v{};
    if (vr != 0) {
        const int rate = (vr - 1) * 64;
        v.verticalRateFpm = descending ? -rate : rate;
    }
    if (subtype <= 2) {
        v.kind = SpeedKind::GroundSpeed;
        if (field1 != 0 && field2 != 0) {
            const int scale = subtype == 2 ? 4 : 1;
            const double east = (westOrFlag ? -1.0 : 1.0) * (field1 - 1) * scale;
            const double north = (southOrType ? -1.0 : 1.0) * (field2 - 1) * scale;
            v.speedKt = std::hypot(east, north);
            v.headingDeg = headingFromComponents(east, north);
        }
    } else {
        v.kind = southOrType ? SpeedKind::TrueAirspeed : SpeedKind::IndicatedAirspeed;
        if (westOrFlag) {
            v.headingDeg = field1 * 360.0 / 1024.0;
        }
        if (field2 != 0) {
            v.speedKt = (field2 - 1) * (subtype == 4 ? 4.0 : 1.0);
        }
    }
    return v;
}

FlightStatus decodeFlightStatus(unsigned fs) {
    FlightStatus status{};
    status.alert = fs >= 2 && fs <= 4;
    status.ident = fs == 4 || fs == 5;
    if (fs <= 3) {
        status.onGround = (fs & 1u) != 0;
    }
    return status;
}

bool frameImfSet(const FrameBytes& frame) {
    const Me me = frame.data() + 4;
    const unsigned typeCode = me[0] >> 3;
    if (typeCode >= 5 && typeCode <= 8) {
        return ((me[2] >> 3) & 1u) != 0;
    }
    if ((typeCode >= 9 && typeCode <= 18) || (typeCode >= 20 && typeCode <= 22)) {
        return (me[0] & 1u) != 0;
    }
    if (typeCode == 19) {
        return (me[1] & 0x80u) != 0;
    }
    return false;
}

}  // namespace

std::optional<double> decodeMovement(unsigned movement) {
    if (movement == 0 || movement >= 125) {
        return std::nullopt;
    }
    if (movement == 1) {
        return 0.0;
    }
    if (movement <= 8) {
        return 0.125 * static_cast<double>(movement - 1);
    }
    if (movement <= 12) {
        return 1.0 + 0.25 * static_cast<double>(movement - 9);
    }
    if (movement <= 38) {
        return 2.0 + 0.5 * static_cast<double>(movement - 13);
    }
    if (movement <= 93) {
        return 15.0 + static_cast<double>(movement - 39);
    }
    if (movement <= 108) {
        return 70.0 + 2.0 * static_cast<double>(movement - 94);
    }
    if (movement <= 123) {
        return 100.0 + 5.0 * static_cast<double>(movement - 109);
    }
    return 175.0;  // movement == 124: 175 kt or faster
}

bool icaoAddressAnnounced(const FrameBytes& frame) {
    const unsigned df = downlinkFormat(frame);
    if (df == kDfExtendedSquitter) {
        return true;
    }
    if (df != kDfExtendedSquitterNt) {
        return false;
    }
    const unsigned cf = frame[0] & 7u;
    if (cf == 0) {
        return true;
    }
    if (cf == 1 || cf == 5) {
        return false;
    }
    if (cf == 2 || cf == 3 || cf == 6) {
        return !frameImfSet(frame);
    }
    return false;
}

std::optional<Message> decodeMessage(const FrameBytes& frame) {
    const unsigned df = downlinkFormat(frame);
    if (df != kDfExtendedSquitter && df != kDfExtendedSquitterNt) {
        return std::nullopt;
    }
    Message msg{};
    msg.downlink = df;
    msg.capability = frame[0] & 7u;
    msg.icao = announcedAddress(frame);
    const Me me = frame.data() + 4;

    if (df == kDfExtendedSquitter) {
        decodeMe(msg, me, false);
        return msg;
    }

    const unsigned cf = msg.capability;
    if (cf == 0 || cf == 1) {
        msg.nonIcao = cf == 1;
        msg.source = ReportSource::Adsb;
        decodeMe(msg, me, false);
        return msg;
    }
    if (cf == 2 || cf == 3) {
        msg.source = ReportSource::Tisb;
        msg.nonIcao = imfSet(me, me[0] >> 3);
        decodeMe(msg, me, true);
        return msg;
    }
    if (cf == 6) {
        msg.source = ReportSource::Adsr;
        msg.nonIcao = imfSet(me, me[0] >> 3);
        decodeMe(msg, me, false);
        return msg;
    }
    msg.body = Unsupported{cf};
    return msg;
}

std::optional<InterrogatorCode> decodeInterrogator(std::uint32_t overlay) {
    const std::uint32_t label = overlay >> 4;  // CL field: 0 = II code, 1-4 = SI code block
    const std::uint32_t code = overlay & 0xFu;
    if (label == 0) {
        return InterrogatorCode{false, code};
    }
    const std::uint32_t si = (label - 1) * 16 + code;
    if (label > 4 || si == 0) {  // SI 0 is not assignable
        return std::nullopt;
    }
    return InterrogatorCode{true, si};
}

std::optional<Message> decodeShortFrame(const FrameBytes& frame) {
    const std::uint32_t overlay = parityOverlay(frame);
    const unsigned low = frame[0] & 7u;  // CA in DF11, flight status in DF4/DF5
    const unsigned field = ((frame[2] & 0x1Fu) << 8) | frame[3];
    Message msg{};
    msg.downlink = downlinkFormat(frame);
    switch (msg.downlink) {
        case kDfAllCallReply: {
            const auto interrogator = decodeInterrogator(overlay);
            if (!interrogator) {
                return std::nullopt;
            }
            msg.icao = announcedAddress(frame);
            msg.capability = low;
            msg.body = AllCallReply{*interrogator};
            return msg;
        }
        case kDfAltitudeReply:
            msg.icao = overlay;
            msg.body = AltitudeReply{decodeAltitude13(field), decodeFlightStatus(low)};
            return msg;
        case kDfIdentityReply:
            msg.icao = overlay;
            msg.body = IdentityReply{decodeSquawk(field), decodeFlightStatus(low)};
            return msg;
        default:
            return std::nullopt;
    }
}

std::optional<Message> decodeFrame(const FrameBytes& frame) {
    return frameLength(frame) == kShortFrameBytes ? decodeShortFrame(frame) : decodeMessage(frame);
}

}  // namespace adsb
