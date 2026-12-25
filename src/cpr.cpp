#include "adsb/cpr.hpp"

#include <algorithm>
#include <cmath>

namespace adsb {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr int kZonesPerHemisphere = 15;
constexpr double kScale = 131072.0;  // 2^17

double floorMod(double x, double y) {
    return x - y * std::floor(x / y);
}

double latitudeZoneSize(bool odd, bool surface) {
    return (surface ? 90.0 : 360.0) / (odd ? 59.0 : 60.0);
}

double normalizeLongitude(double lon) {
    return lon >= 180.0 ? lon - 360.0 : lon;
}

double normalizeLatitude(double lat) {
    return lat >= 270.0 ? lat - 360.0 : lat;
}

int longitudeZonesForFrame(double lat, bool odd) {
    return std::max(cprLongitudeZones(lat) - (odd ? 1 : 0), 1);
}

double longitudeSpan(bool surface) {
    return surface ? 90.0 : 360.0;
}

double longitudeDistance(double a, double b) {
    double d = std::fabs(a - b);
    if (d > 180.0) {
        d = 360.0 - d;
    }
    return d;
}

GeoPoint resolveSurface(double lat, double lon, GeoPoint reference) {
    double northern = lat;
    while (northern >= 90.0) {
        northern -= 90.0;
    }
    while (northern < 0.0) {
        northern += 90.0;
    }
    const double southern = northern - 90.0;
    const double chosenLat =
        std::fabs(southern - reference.lat) < std::fabs(northern - reference.lat) ? southern
                                                                               : northern;

    double quadrant = lon;
    while (quadrant >= 90.0) {
        quadrant -= 90.0;
    }
    while (quadrant < 0.0) {
        quadrant += 90.0;
    }
    double chosenLon = quadrant;
    double best = longitudeDistance(normalizeLongitude(quadrant), reference.lon);
    for (int k = 1; k < 4; ++k) {
        const double candidate = quadrant + 90.0 * k;
        const double wrapped = candidate >= 180.0 ? candidate - 360.0 : candidate;
        const double dist = longitudeDistance(wrapped, reference.lon);
        if (dist < best) {
            best = dist;
            chosenLon = wrapped;
        }
    }
    if (chosenLon >= 180.0) {
        chosenLon -= 360.0;
    }
    return GeoPoint{chosenLat, chosenLon};
}

CprCoordinates encodeCpr(GeoPoint position, bool odd, bool surface) {
    const double dLat = latitudeZoneSize(odd, surface);
    const double yz = std::floor(kScale * floorMod(position.lat, dLat) / dLat + 0.5);
    const double rLat = dLat * (std::floor(position.lat / dLat) + yz / kScale);
    const double dLon = longitudeSpan(surface) / longitudeZonesForFrame(rLat, odd);
    const double xz = std::floor(kScale * floorMod(position.lon, dLon) / dLon + 0.5);
    constexpr std::uint32_t mask = (1u << kCprBits) - 1u;
    return {static_cast<std::uint32_t>(yz) & mask, static_cast<std::uint32_t>(xz) & mask};
}

double decodeLatitude(CprCoordinates frame, bool odd, double j, bool surface) {
    const double dLat = latitudeZoneSize(odd, surface);
    const double nz = odd ? 59.0 : 60.0;
    return dLat * (floorMod(j, nz) + frame.lat / kScale);
}

std::optional<GeoPoint> decodeGlobalCpr(CprCoordinates even, CprCoordinates odd, bool latestIsOdd) {
    const double lat0 = even.lat / kScale;
    const double lat1 = odd.lat / kScale;
    const double lon0 = even.lon / kScale;
    const double lon1 = odd.lon / kScale;

    const double j = std::floor(59.0 * lat0 - 60.0 * lat1 + 0.5);
    const double latEven = normalizeLatitude(decodeLatitude(even, false, j, false));
    const double latOdd = normalizeLatitude(decodeLatitude(odd, true, j, false));
    if (latEven < -90.0 || latEven > 90.0 || latOdd < -90.0 || latOdd > 90.0) {
        return std::nullopt;
    }
    const int nl = cprLongitudeZones(latEven);
    if (nl != cprLongitudeZones(latOdd)) {
        return std::nullopt;
    }

    const double lat = latestIsOdd ? latOdd : latEven;
    const int n = std::max(nl - (latestIsOdd ? 1 : 0), 1);
    const double dLon = 360.0 / n;
    const double m = std::floor(lon0 * (nl - 1) - lon1 * nl + 0.5);
    const double lon = dLon * (floorMod(m, n) + (latestIsOdd ? lon1 : lon0));
    return GeoPoint{lat, normalizeLongitude(lon)};
}

std::optional<GeoPoint> decodeGlobalSurface(CprCoordinates even, CprCoordinates odd, bool latestIsOdd,
                                            GeoPoint reference) {
    const double lat0 = even.lat / kScale;
    const double lat1 = odd.lat / kScale;
    const double lon0 = even.lon / kScale;
    const double lon1 = odd.lon / kScale;
    const double j = std::floor(59.0 * lat0 - 60.0 * lat1 + 0.5);
    const GeoPoint evenFix = resolveSurface(decodeLatitude(even, false, j, true), 0.0, reference);
    const GeoPoint oddFix = resolveSurface(decodeLatitude(odd, true, j, true), 0.0, reference);
    const int nl = cprLongitudeZones(evenFix.lat);
    if (nl != cprLongitudeZones(oddFix.lat)) {
        return std::nullopt;
    }
    const double lat = latestIsOdd ? oddFix.lat : evenFix.lat;
    const int n = std::max(nl - (latestIsOdd ? 1 : 0), 1);
    const double dLon = 90.0 / n;
    const double m = std::floor(lon0 * (nl - 1) - lon1 * nl + 0.5);
    const double lon = dLon * (floorMod(m, n) + (latestIsOdd ? lon1 : lon0));
    const GeoPoint fix = resolveSurface(lat, lon, reference);
    if (fix.lat < -90.0 || fix.lat > 90.0) {
        return std::nullopt;
    }
    return fix;
}

GeoPoint decodeLocalCpr(CprCoordinates frame, bool odd, GeoPoint reference, bool surface) {
    const double cprLat = frame.lat / kScale;
    const double cprLon = frame.lon / kScale;

    const double dLat = latitudeZoneSize(odd, surface);
    const double j = std::floor(reference.lat / dLat) +
                     std::floor(0.5 + floorMod(reference.lat, dLat) / dLat - cprLat);
    const double lat = dLat * (j + cprLat);

    const double dLon = longitudeSpan(surface) / longitudeZonesForFrame(lat, odd);
    const double m = std::floor(reference.lon / dLon) +
                     std::floor(0.5 + floorMod(reference.lon, dLon) / dLon - cprLon);
    const double lon = dLon * (m + cprLon);
    return GeoPoint{lat, surface ? lon : normalizeLongitude(lon)};
}

}  // namespace

int cprLongitudeZones(double latitudeDeg) {
    const double lat = std::fabs(latitudeDeg);
    if (lat < 1e-9) {
        return 59;
    }
    if (std::fabs(lat - 87.0) < 1e-9) {
        return 2;
    }
    if (lat > 87.0) {
        return 1;
    }
    const double c = std::cos(kPi / 180.0 * lat);
    const double a = 1.0 - (1.0 - std::cos(kPi / (2.0 * kZonesPerHemisphere))) / (c * c);
    return static_cast<int>(std::floor(2.0 * kPi / std::acos(a)));
}

CprCoordinates cprEncode(GeoPoint position, bool odd) {
    return encodeCpr(position, odd, false);
}

std::optional<GeoPoint> cprDecodeGlobal(CprCoordinates even, CprCoordinates odd, bool latestIsOdd) {
    return decodeGlobalCpr(even, odd, latestIsOdd);
}

GeoPoint cprDecodeLocal(CprCoordinates frame, bool odd, GeoPoint reference) {
    return decodeLocalCpr(frame, odd, reference, false);
}

CprCoordinates cprEncodeSurface(GeoPoint position, bool odd) {
    return encodeCpr(position, odd, true);
}

std::optional<GeoPoint> cprDecodeGlobalSurface(CprCoordinates even, CprCoordinates odd,
                                               bool latestIsOdd, GeoPoint reference) {
    return decodeGlobalSurface(even, odd, latestIsOdd, reference);
}

GeoPoint cprDecodeLocalSurface(CprCoordinates frame, bool odd, GeoPoint reference) {
    const GeoPoint raw = decodeLocalCpr(frame, odd, reference, true);
    return resolveSurface(raw.lat, raw.lon, reference);
}

}  // namespace adsb
