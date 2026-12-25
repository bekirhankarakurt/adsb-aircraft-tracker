#include "adsb/tracker.hpp"

#include <cmath>
#include <type_traits>

namespace adsb {
namespace {

constexpr double kPairWindowSeconds = 10.0;
constexpr double kLocalWindowSeconds = 60.0;
constexpr double kSurfaceSlowWindowSeconds = 50.0;
constexpr double kSurfaceFastWindowSeconds = 25.0;
constexpr double kSurfaceFastKt = 25.0;

bool validLatitude(const GeoPoint& p) {
    return p.lat >= -90.0 && p.lat <= 90.0;
}

std::uint64_t trackKey(std::uint32_t address, bool nonIcao) {
    return (static_cast<std::uint64_t>(nonIcao) << 32) | address;
}

double surfacePairWindow(const Aircraft& ac) {
    if (ac.speedKt && *ac.speedKt > kSurfaceFastKt) {
        return kSurfaceFastWindowSeconds;
    }
    return kSurfaceSlowWindowSeconds;
}

}  // namespace

Tracker::Tracker(std::optional<GeoPoint> receiver) : receiver_(receiver) {}

void Tracker::update(const Message& message, double time) {
    auto [it, inserted] = aircraft_.try_emplace(trackKey(message.icao, message.nonIcao));
    Aircraft& ac = it->second;
    if (inserted) {
        ac.icao = message.icao;
        ac.nonIcao = message.nonIcao;
        ac.firstSeen = time;
    }
    ac.source = message.source;
    ac.lastSeen = time;
    ++ac.messages;

    std::visit(
        [&](const auto& body) {
            using T = std::decay_t<decltype(body)>;
            if constexpr (std::is_same_v<T, Identification>) {
                ac.callsign = body.callsign;
                ac.category = body.category;
            } else if constexpr (std::is_same_v<T, AirbornePosition>) {
                if (body.altitudeFt) {
                    ac.altitudeFt = body.altitudeFt;
                }
                ac.onGround = false;
                applyPosition(ac, body, time);
            } else if constexpr (std::is_same_v<T, SurfacePosition>) {
                ac.onGround = true;
                ac.speedKind = SpeedKind::GroundSpeed;
                if (body.speedKt) {
                    ac.speedKt = body.speedKt;
                }
                if (body.trackDeg) {
                    ac.headingDeg = body.trackDeg;
                }
                applySurface(ac, body, time);
            } else if constexpr (std::is_same_v<T, AltitudeReply>) {
                if (body.altitudeFt) {
                    ac.altitudeFt = body.altitudeFt;
                }
            } else if constexpr (std::is_same_v<T, IdentityReply>) {
                ac.squawk = body.squawk;
            } else if constexpr (std::is_same_v<T, Velocity>) {
                ac.speedKind = body.kind;
                if (body.speedKt) {
                    ac.speedKt = body.speedKt;
                }
                if (body.headingDeg) {
                    ac.headingDeg = body.headingDeg;
                }
                if (body.verticalRateFpm) {
                    ac.verticalRateFpm = body.verticalRateFpm;
                }
            }
        },
        message.body);
}

void Tracker::applyPosition(Aircraft& ac, const AirbornePosition& p, double time) const {
    CprSample& mine = p.odd ? ac.odd : ac.even;
    const CprSample& other = p.odd ? ac.even : ac.odd;
    mine = CprSample{{p.cprLat, p.cprLon}, time, true};

    std::optional<GeoPoint> fix;
    if (other.valid && std::fabs(time - other.time) <= kPairWindowSeconds) {
        fix = cprDecodeGlobal(p.odd ? other.coords : mine.coords, p.odd ? mine.coords : other.coords,
                              p.odd);
    }
    if (!fix) {
        std::optional<GeoPoint> reference = receiver_;
        if (ac.position && time - ac.positionTime <= kLocalWindowSeconds) {
            reference = ac.position;
        }
        if (reference) {
            fix = cprDecodeLocal(mine.coords, p.odd, *reference);
        }
    }
    if (fix && validLatitude(*fix)) {
        ac.position = fix;
        ac.positionTime = time;
    }
}

void Tracker::applySurface(Aircraft& ac, const SurfacePosition& p, double time) const {
    CprSample& mine = p.odd ? ac.surfaceOdd : ac.surfaceEven;
    const CprSample& other = p.odd ? ac.surfaceEven : ac.surfaceOdd;
    mine = CprSample{{p.cprLat, p.cprLon}, time, true};

    std::optional<GeoPoint> reference = receiver_;
    if (ac.position && time - ac.positionTime <= kLocalWindowSeconds) {
        reference = ac.position;
    }
    if (!reference) {
        return;
    }

    std::optional<GeoPoint> fix;
    if (other.valid && std::fabs(time - other.time) <= surfacePairWindow(ac)) {
        fix = cprDecodeGlobalSurface(p.odd ? other.coords : mine.coords,
                                     p.odd ? mine.coords : other.coords, p.odd, *reference);
    }
    if (!fix) {
        fix = cprDecodeLocalSurface(mine.coords, p.odd, *reference);
    }
    if (fix && validLatitude(*fix)) {
        ac.position = fix;
        ac.positionTime = time;
    }
}

std::size_t Tracker::prune(double now, double ttlSeconds) {
    std::size_t removed = 0;
    for (auto it = aircraft_.begin(); it != aircraft_.end();) {
        if (now - it->second.lastSeen > ttlSeconds) {
            it = aircraft_.erase(it);
            ++removed;
        } else {
            ++it;
        }
    }
    return removed;
}

std::vector<Aircraft> Tracker::snapshot() const {
    std::vector<Aircraft> out;
    out.reserve(aircraft_.size());
    for (const auto& entry : aircraft_) {
        out.push_back(entry.second);
    }
    return out;
}

}  // namespace adsb
